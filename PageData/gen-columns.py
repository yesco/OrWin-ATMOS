#!/usr/bin/env python3
# gen-columns.py - real columns (one value per line) for pagez tests.
#
# From the symlinked FastLanes CSV (| separated, ../../CityMaxCapita_1.csv),
# string columns with repeats, unlike DBTEXT (deduplicated):
# - cmc-source.txt   col 26: tweet source, 46 distinct
# - cmc-region.txt   col 20: region, 6 distinct
# - cmc-state.txt    col 23: state code, 51 distinct
# - cmc-place.txt    col 22: "Manhattan, NY", 5752 distinct
# - cmc-name.txt     col 29: user name, 28331 distinct
#
# Generated, not checked in (see .gitignore).

import os

here = os.path.dirname(os.path.abspath(__file__))
cols = {
    'cmc-source.txt': 26,
    'cmc-region.txt': 20,
    'cmc-state.txt': 23,
    'cmc-place.txt': 22,
    'cmc-name.txt': 29,
}

src = os.path.join(here, 'CityMaxCapita_1.csv')
if os.path.exists(src):
    with open(src, 'rb') as f:
        rows = [line.rstrip(b'\n').split(b'|') for line in f]
    for name, i in cols.items():
        with open(os.path.join(here, name), 'wb') as f:
            f.write(b''.join(r[i] + b'\n' for r in rows if len(r) > i))
