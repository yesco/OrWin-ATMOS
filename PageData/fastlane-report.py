#!/usr/bin/env python3
# fastlane-report.py TABLEDIR [OUT.txt] - FastLanes-style column report.
#
# Not FastLanes itself (its library isn't here): per column of a
# FastLanes_Data table (CSV '|' separated, "null", schema.json) it
# measures nulls, distinct values, runs, ranges, and estimates the
# size of the encodings FastLanes / DuckDB / we would pick from:
#
# - numbers: constant, dict (+ index bits), FOR (bit-packed range),
#   delta (+ FOR), RLE; decimals/doubles scaled to ints when they fit
#   (ALP-like)
# - strings: dict (+ index bits), RLE, pzbpe on the column, pzbpe on
#   the distinct values + index bits (dict first, then compress)
# - 6502 pick: byte aligned only: 1/2/4-bit packing, 1-2 B indices,
#   OAQ (FOR'd) values, no odd bit widths
#
# Sizes in bytes for the whole column (65,536 rows here), nulls as a
# bitmap (rows / 8) or as positions (1 B per null + 1 B per 256-row
# block), whichever is smaller. Per-vector headers ignored.
#
# DuckDB's per column choice and the table totals come from
# ../fastlanes-vldb2025/paper_result when present.

import csv
import json
import math
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PZBPE = os.path.join(REPO, 'pzbpe.x')
RESULTS = os.path.join(REPO, '..', 'fastlanes-vldb2025', 'paper_result', 'compression_ratio', 'public_bi')


def bits(n):
    """Bits to store 0..n."""
    return max(1, math.ceil(math.log2(n + 1))) if n > 0 else 0


def oaq_len(v):
    """OAQ bytes of a 16+ bit unsigned value (oaq.c)."""
    if v <= 127 or v == 0xFFFF:
        return 1
    if v <= 28671 or 0xFF00 <= v <= 0xFFFE:
        return 2
    if v <= 65535:
        return 3
    return 5 if v < 1 << 32 else 9


def packed(n, b):
    """Bytes for n values of b bits, 6502 style: 1/2/4/8/16/.. bits."""
    for w in (1, 2, 4):
        if b <= w:
            return math.ceil(n * w / 8)
    return n * math.ceil(b / 8)


def pzbpe_size(blob):
    if not os.path.exists(PZBPE) or not blob:
        return None
    with tempfile.NamedTemporaryFile(dir=os.environ.get('TMPDIR'), delete=False) as f:
        f.write(blob)
        name = f.name
    try:
        out = subprocess.run([PZBPE, name], capture_output=True).stdout
        return len(out)
    finally:
        os.unlink(name)


def as_ints(vals, typ):
    """Values as ints (scaled for decimals), and the scale; None if not."""
    if typ.startswith(('integer', 'smallint', 'bigint')):
        try:
            return [int(v) for v in vals], 0
        except ValueError:
            return None, 0
    dec = 0
    for v in vals:
        if 'e' in v or 'E' in v:
            return None, 0
        if '.' in v:
            dec = max(dec, len(v.split('.')[1].rstrip('0')))
    if dec > 10:
        return None, dec
    try:
        return [round(float(v) * 10 ** dec) for v in vals], dec
    except ValueError:
        return None, dec


def number_report(vals, n, typ):
    ints, dec = as_ints(vals, typ)
    width = 4 if typ.startswith(('integer', 'smallint')) else 8
    d = len(set(vals))
    runs = 1 + sum(1 for a, b in zip(vals, vals[1:]) if a != b) if vals else 0
    est = {}
    est['raw'] = len(vals) * width
    if d <= 1:
        est['constant'] = width
    est['dict'] = d * width + math.ceil(len(vals) * bits(d - 1) / 8)
    est['rle'] = runs * (width + 2)
    six = {}
    six['dict'] = d * width + packed(len(vals), bits(d - 1))
    six['rle'] = runs * (width + 2)
    info = 'distinct %d, runs %d' % (d, runs)
    if ints is not None and ints:
        lo, hi = min(ints), max(ints)
        b = bits(hi - lo)
        est['for'] = width + math.ceil(len(ints) * b / 8)
        dl = [y - x for x, y in zip(ints, ints[1:])]
        if dl:
            db = bits(max(dl) - min(dl))
            est['delta'] = 2 * width + math.ceil(len(dl) * db / 8)
        six['for'] = width + packed(len(ints), b)
        six['for+oaq'] = width + sum(oaq_len(v - lo) for v in ints)
        info += ', range %d bits%s' % (b, ', x10^%d' % dec if dec else '')
    else:
        info += ', not int-like (raw double)'
    return est, six, info


def string_report(vals, n):
    d = sorted(set(vals))
    runs = 1 + sum(1 for a, b in zip(vals, vals[1:]) if a != b) if vals else 0
    raw = sum(len(v.encode()) + 1 for v in vals)
    dbytes = sum(len(v.encode()) + 1 for v in d)
    idx = math.ceil(len(vals) * bits(len(d) - 1) / 8)
    est = {'raw': raw, 'dict': dbytes + idx, 'rle': runs * 3 + dbytes}
    col = pzbpe_size(b''.join(v.encode() + b'\n' for v in vals))
    dic = pzbpe_size(b''.join(v.encode() + b'\n' for v in d))
    if col:
        est['pzbpe'] = col
    if dic:
        est['dict+pzbpe'] = dic + idx
    six = {'dict': dbytes + packed(len(vals), bits(len(d) - 1)), 'rle': est['rle']}
    if col:
        six['pzbpe'] = col
    if dic:
        six['dict+pzbpe'] = dic + packed(len(vals), bits(len(d) - 1))
    avg = raw / len(vals) if vals else 0
    return est, six, 'distinct %d, runs %d, avg len %.1f' % (len(d), runs, avg)


def duckdb_schemes(table):
    path = os.path.join(RESULTS, 'duckdb_table_size_detailed.csv')
    out = {}
    if os.path.exists(path):
        for r in csv.DictReader(open(path)):
            if r['table_name'] == table:
                out.setdefault(int(r['id']), []).append(r['compression_scheme'])
    return out


def totals(table):
    path = os.path.join(RESULTS, 'table_2_raw_data.csv')
    if os.path.exists(path):
        for line in open(path):
            p = line.strip().split(',')
            if p[0] == table:
                return [int(x) for x in p[1:]]
    return None


def main():
    tdir = sys.argv[1]
    name = os.path.basename(os.path.normpath(tdir))
    table = name.rsplit('_', 1)[0]
    schema = json.load(open(os.path.join(tdir, 'schema.json')))['columns']
    rows = [line.rstrip('\n').split('|') for line in open(os.path.join(tdir, name + '.csv'), encoding='latin1')]
    n = len(rows)
    duck = duckdb_schemes(table)
    out = []
    w = out.append
    w('%s: FastLanes-style column report (PageData/fastlane-report.py)' % name)
    w('%d rows, %d columns; sizes in bytes for the whole column, estimates' % (n, len(schema)))
    w('fls = smallest of the FastLanes-like encodings (bit-packed), 6502 = byte aligned pick')
    w('nulls: bitmap or position list, whichever is smaller (added to both picks)')
    w('')
    tot_raw = tot_fls = tot_six = 0
    lines = []
    for c in schema:
        i = c['index']
        vals_all = [r[i] if i < len(r) else 'null' for r in rows]
        vals = [v for v in vals_all if v != 'null']
        nulls = n - len(vals)
        # nulls: a bitmap (1 bit per row), or positions (1 B per null
        # within 256-row blocks + a count per block): the cheaper one
        nb = min(math.ceil(n / 8), nulls + math.ceil(n / 256)) if nulls else 0
        typ = c['type']
        if typ.startswith('varchar'):
            est, six, info = string_report(vals, n)
        else:
            est, six, info = number_report(vals, n, typ)
        raw = est.pop('raw')
        fk = min(est, key=est.get)
        sk = min(six, key=six.get)
        fls = est[fk] + nb
        sx = six[sk] + nb
        tot_raw += raw
        tot_fls += fls
        tot_six += sx
        lines.append((i, c['name'], typ, nulls, info, raw, fk, fls, sk, sx, est, six, '+'.join(duck.get(i, []))))
    w('%3s %-20s %-16s %6s %9s  %-11s %9s  %-11s %9s  %s' % ('#', 'column', 'type', 'nulls', 'raw', 'fls pick', 'B', '6502 pick', 'B', 'duckdb'))
    w('%3s %-20s %-16s %6s %9s  %-11s %9s  %-11s %9s  %s' % ('-' * 3, '-' * 20, '-' * 16, '-' * 6, '-' * 9, '-' * 11, '-' * 9, '-' * 11, '-' * 9, '-' * 14))
    for (i, nm, typ, nulls, info, raw, fk, fls, sk, sx, est, six, dk) in lines:
        w('%3d %-20.20s %-16.16s %6d %9d  %-11s %9d  %-11s %9d  %s' % (i, nm, typ, nulls, raw, fk, fls, sk, sx, dk))
    w('%3s %-20s %-16s %6s %9d  %-11s %9d  %-11s %9d' % ('', 'total', '', '', tot_raw, '', tot_fls, '', tot_six))
    t = totals(table)
    csvb = os.path.getsize(os.path.join(tdir, name + '.csv'))
    w('')
    w('CSV file %d B. Estimates: fls-like %d B (%.1f%%), 6502 %d B (%.1f%%)' % (csvb, tot_fls, 100 * tot_fls / csvb, tot_six, 100 * tot_six / csvb))
    if t:
        w('Paper (table_2_raw_data.csv): FastLanes %d B (%.1f%%), next %d B (%.1f%%), base %d B' % (t[0], 100 * t[0] / t[2], t[1], 100 * t[1] / t[2], t[2]))
        w('  (their base is their own raw size, not the CSV; the estimates skip per-vector')
        w('  headers, and pzbpe is stronger than FSST on text: expect real files to be bigger)')
    w('')
    w('Per column detail (all candidate sizes, B):')
    w('')
    for (i, nm, typ, nulls, info, raw, fk, fls, sk, sx, est, six, dk) in lines:
        w('%3d %s (%s): %s%s' % (i, nm, typ, info, ', %d nulls' % nulls if nulls else ''))
        w('      fls:  ' + '  '.join('%s %d' % kv for kv in sorted(est.items(), key=lambda kv: kv[1])))
        w('      6502: ' + '  '.join('%s %d' % kv for kv in sorted(six.items(), key=lambda kv: kv[1])))
    text = '\n'.join(out) + '\n'
    if len(sys.argv) > 2:
        open(sys.argv[2], 'w').write(text)
    else:
        sys.stdout.write(text)


main()
