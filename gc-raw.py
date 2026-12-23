#!/usr/bin/env python3
# gc-raw.py - a run's collections one by one, from GC_TRACE's lines
# (ivm-gc.c "{R ...}"), with the quotients
#
#   ./gc-raw.py LOG [FROM [TO]]     collections FROM .. TO - 1 (default all)
#   ./gc-raw.py -s LOG ...          per kind: n, ms avg+-sd, f/ms, c/mk
#
# The columns:
# - k     M major, m minor, b (gc x)'s
# - why   c cons out, f after a dry minor, o an object's malloc, b (gc x)
# - c     the policy's credit (GC_ST9: its cycle rate x 64)
# - freed a minor: conses since - marked (+ 60 a page it added); a
#         major: old before + conses since - old after
# - f/ms  freed / ms: cells gained a ms of pause
# - c/mk  conses / marked: 1.0 every young cell survived (a dry minor),
#         high most died

import re
import statistics as st
import sys

LINE = (r'\{R (\S) (\S) c(\d+) pg(\d+) b(\d+) ms(\d+) mk(\d+) old(\d+) '
        r'free(\d+) cons(\d+) grow(\d+) on(\d+) of(\d+) ol(\d+)\}')
NAMES = ('c', 'pg', 'b', 'ms', 'mk', 'old', 'free', 'cons', 'grow',
         'on', 'of', 'ol')


# a log's collections, freed and the quotients worked out
def read(fn):
    rows = []
    prev = 0
    for m in re.finditer(LINE, open(fn, errors='replace').read()):
        r = dict(zip(NAMES, (int(x) for x in m.groups()[2:])))
        r['k'], r['why'] = m.group(1), m.group(2)
        if r['k'] == 'M':
            r['freed'] = prev + r['cons'] - r['old']
        else:
            r['freed'] = r['cons'] - r['mk'] + 60 * r['grow']
        r['fms'] = r['freed'] / r['ms'] if r['ms'] else 0
        r['cmk'] = r['cons'] / r['mk'] if r['mk'] else 0
        prev = r['old']
        rows.append(r)
    return rows


# one line a collection
def sequence(fn, a, b):
    rows = read(fn)
    print('%s: %d collections' % (fn, len(rows)))
    print('   #  k why   c  pg    ms  mark   old  free  cons freed'
          '  f/ms c/mk  on  of  ol')
    for i, r in enumerate(rows[a:b], a):
        print('%4d  %s  %s %3d %3d %5d %5d %5d %5d %5d %5d %5.2f %4.1f'
              ' %3d %3d %3d%s' %
              (i, r['k'], r['why'], r['c'], r['pg'], r['ms'], r['mk'],
               r['old'], r['free'], r['cons'], r['freed'], r['fms'],
               r['cmk'], r['on'], r['of'], r['ol'],
               ' +%dpg' % r['grow'] if r['grow'] else ''))


# per kind: n, ms avg+-sd, f/ms (all freed / all ms), c/mk (mean)
def summary(fns):
    print('%-28s %-5s %4s %-11s %5s %5s %7s' %
          ('log', 'kind', 'n', 'ms avg+-sd', 'f/ms', 'c/mk', 'GC s'))
    for fn in fns:
        rows = read(fn)
        for k, name in (('M', 'major'), ('m', 'minor'), ('b', 'beat')):
            x = [r for r in rows if r['k'] == k]
            if not x:
                continue
            ms = [r['ms'] for r in x]
            cmk = [r['cmk'] for r in x if r['cons']]
            print('%-28s %-5s %4d %-11s %5.2f %5s %7.1f' %
                  (fn.split('/')[-1][:28], name, len(x),
                   '%.0f+-%.0f' % (st.mean(ms), st.pstdev(ms)),
                   sum(r['freed'] for r in x) / max(1, sum(ms)),
                   '%.1f' % st.mean(cmk) if cmk else '-', sum(ms) / 1000))


if __name__ == '__main__':
    if len(sys.argv) > 1 and sys.argv[1] == '-s':
        summary(sys.argv[2:])
    elif len(sys.argv) > 1:
        a = int(sys.argv[2]) if len(sys.argv) > 2 else 0
        b = int(sys.argv[3]) if len(sys.argv) > 3 else 1 << 30
        sequence(sys.argv[1], a, b)
    else:
        print(__doc__ or 'usage: ./gc-raw.py LOG [FROM [TO]] | -s LOG ...')
