#!/usr/bin/env python3
# gc-pred.py - how well the rate (GC_ST9, GC_VETO) predicts: replayed
# on a GC_TRACE log, for each minor that follows a minor
#
#   ./gc-pred.py LOG ...
#
# The prediction: s the last minor's marked / conses, F the free now,
# a the floor (the 5th smallest minor ms), b the median (ms - a) / marked
# of the majors. The next minor's rate (1 - s) F / (a + b s F) against
# the cycle's R (freed / ms since the last major, it included): go on
# with minors while it's at least R.
#
# A replay on the run as it went: it counts the right and the wrong
# calls, not what the rule would save (each stop changes what follows).

import importlib.util
import os
import statistics as st
import sys

# gc-raw.py's reader (its name has a dash: loaded by path)
spec = importlib.util.spec_from_file_location(
    'gcraw', os.path.join(os.path.dirname(os.path.abspath(__file__)),
                          'gc-raw.py'))
gcraw = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gcraw)

print('%-28s %4s %5s | %-15s %-15s %-15s %s' %
      ('log', 'a', 'b', 'go, right', 'go, wrong (ms)', 'stop, right (ms)',
       'stop, wrong'))
for fn in sys.argv[1:]:
    r = gcraw.read(fn)
    mins = sorted(x['ms'] for x in r if x['k'] == 'm')
    a = mins[min(4, len(mins) - 1)] if mins else 80
    bs = [(x['ms'] - a) / x['mk'] for x in r if x['k'] == 'M' and x['mk'] > 50]
    b = st.median(bs) if bs else 1.3
    rf = rms = 0
    s = None
    gr = gw = sr = sw = 0
    lost = saved = 0
    for i, x in enumerate(r):
        if x['k'] == 'M':
            rf, rms, s = x['freed'], x['ms'], None
        else:
            rf += x['freed']
            rms += x['ms']
            if x['cons']:
                s = x['mk'] / x['cons']
        if x['k'] != 'm' or s is None or i + 1 >= len(r) or r[i + 1]['k'] != 'm':
            continue
        nx, free, R = r[i + 1], x['free'], rf / max(1, rms)
        pred = (1 - s) * free / (a + b * s * free) if free else 0
        worth = nx['freed'] / nx['ms'] >= R if nx['ms'] else False
        if pred >= R:
            if worth:
                gr += 1
            else:
                gw += 1
                lost += nx['ms']
        else:
            if worth:
                sw += 1
            else:
                sr += 1
                saved += nx['ms']
    print('%-28s %4d %5.2f | %-15d %-15s %-15s %d' %
          (fn.split('/')[-1][:28], a, b, gr, '%d (%d)' % (gw, lost),
           '%d (%d)' % (sr, saved), sw))
