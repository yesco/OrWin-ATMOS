#!/usr/bin/env python3
# gc-cmp.py - the GC's collections in runs of cc65 ./ivm (sim65 -c), one
# row a run: majors and minors (count, ms avg +- sd), the GC's total,
# the run's, its share, the pages
#
#   ./gc-cmp.py BASE.log OTHER.log ...    the first is the baseline (run %)
#
# A log: sim65's output, its [GCms..] (major) and [gcms..] (minor) lines
# and "N cycles" at the end. ms at 1 MHz (sim65's clock: cycles / 1000).
# The program's last output word is shown: a check that it ran right.

import os
import re
import statistics as st
import sys


# the collections' ms by kind, the run's cycles, the most pages, the
# program's last word; None: no "cycles" (the run didn't end)
def read(fn):
    s = open(fn, errors='replace').read()
    c = re.findall(r'(\d+) cycles', s)
    if not c:
        return None
    major = [int(x) for x in re.findall(r'\[(?:GC|BT)ms(\d+)', s)]
    minor = [int(x) for x in re.findall(r'\[(?:gc|bt)ms(\d+)', s)]
    pages = max([int(x) for x in re.findall(r'@(\d+)\]', s)] or [0])
    body = s[s.find('RUN IVM'):s.find('--- END')]
    words = re.sub(r'\[[A-Za-z]{2}ms[^]]*\]', '', body).split()
    return major, minor, int(c[-1]), pages, words[-1] if words else ''


# n (avg+-sd)
def kind(x):
    if not x:
        return '%4d %-11s' % (0, '-')
    return '%4d %-11s' % (len(x), '%.0f+-%.0f' % (st.mean(x), st.pstdev(x)))


print('%-28s %4s %-11s %4s %-11s %6s %6s %4s %6s %3s %s' %
      ('log', 'maj', 'avg+-sd ms', 'min', 'avg+-sd ms',
       'GC s', 'run s', 'GC%', 'run', 'pg', 'out'))
base = None
for fn in sys.argv[1:]:
    e = read(fn)
    if not e:
        print('%-28s (no end: not run, or stopped)' % os.path.basename(fn))
        continue
    major, minor, cyc, pages, out = e
    gc = (sum(major) + sum(minor)) / 1000
    run = cyc / 1e6
    if base is None:
        base = run
    print('%-28s %s %s %6.0f %6.0f %3.0f%% %+5.0f%% %3d %s' %
          (os.path.basename(fn)[:28], kind(major), kind(minor), gc, run,
           100 * gc / run, 100 * (run - base) / base, pages, out[:10]))
