#!/usr/bin/env python3
# gc-frames.py - a program's frames: the time between two prints of
# (clock) (test-lisp-gc-filter-t.l, -bt.l), the GC inside each, a strip
# of their times (a character a frame, its height the frame's time)
#
#   ./gc-frames.py LOG ...
#
# A frame's GC: the collections between its two clock prints, the (gc 0)
# at its end not counted ([bt..]: between frames). Frame 1 (the loading)
# is left out, and the last number printed (the result).

import re
import statistics as st
import sys

BARS = ' ▁▂▃▄▅▆▇█'


# [(ms, its GC ms, its collections' kinds)]
def frames(fn):
    s = open(fn, errors='replace').read()
    s = s[s.find('RUN IVM'):s.find('--- END')]
    out, gc, kinds, last = [], 0, '', None
    for k, ms, num in re.findall(r'\[([A-Za-z]{2})ms(\d+)[^]]*\]|(-?\d+)', s):
        if k:
            if k not in ('bt', 'BT'):
                gc += int(ms)
                kinds += k[0]
        elif num:
            v = int(num) & 0xFFFF
            if last is not None:
                out.append(((v - last) & 0xFFFF, gc, kinds))
            last, gc, kinds = v, 0, ''
    return out[1:-1]


runs = [(fn, frames(fn)) for fn in sys.argv[1:]]
top = max([1] + [f[0] for _, fr in runs for f in fr])
for fn, fr in runs:
    if not fr:
        print('%s: no frames' % fn)
        continue
    t = [f[0] for f in fr]
    g = [f[1] for f in fr]
    print('%s: %d frames  %.0f+-%.0f ms (%d .. %d)  GC a frame %.0f+-%.0f'
          '  none in %d, a major in %d' %
          (fn.split('/')[-1], len(t), st.mean(t), st.pstdev(t), min(t),
           max(t), st.mean(g), st.pstdev(g),
           sum(1 for f in fr if not f[2]), sum(1 for f in fr if 'G' in f[2])))
    print('  |%s|' % ''.join(BARS[min(8, int(8 * x / top + 0.999))]
                            for x in t))
