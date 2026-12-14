#!/usr/bin/env python3
# gen-mix.py - writes the generated pagez test data in this directory.
#
# - mix.txt: MIX, 26,667 B, words + NUL CR/LF tabs ctrl UTF-8
#   (fixed seed: same bytes every run)
# - mix6k.txt: MIX6K, its first 6,000 B (fast pagez.pl parity runs)
# - slice300k.txt: SLICE300K, first 300,000 B of sherlock-all.txt,
#   when that symlink resolves (not checked in: derived data)
#
# Symlinks here (relative, parallel GIT directories):
# - sherlock-all.txt -> ../../simple6502js/65lisp/Play/sherlock-all.txt
# - dbtext -> ../../fsst/paper/dbtext
#
# Run from anywhere: python3 PageData/gen-mix.py

import os
import random

here = os.path.dirname(os.path.abspath(__file__))

random.seed(1)
w = ['id', 'name', 'Göteborg', '#12', '@x', '{a:1}', '\x01\x02', '\t', '\r\n', '\0',
     '~', '^_^', 'Ölmstad', 'price=', '42', 'null']
s = ''.join(random.choice(w) + random.choice([',', ' ', '\n']) for _ in range(6000))
mix = s.encode()

with open(os.path.join(here, 'mix.txt'), 'wb') as f:
    f.write(mix)
with open(os.path.join(here, 'mix6k.txt'), 'wb') as f:
    f.write(mix[:6000])

sherlock = os.path.join(here, 'sherlock-all.txt')
if os.path.exists(sherlock):
    with open(sherlock, 'rb') as f:
        data = f.read(300000)
    with open(os.path.join(here, 'slice300k.txt'), 'wb') as f:
        f.write(data)
