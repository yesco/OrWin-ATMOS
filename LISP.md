# LISP.md - the Lisp REPL (./mclisp): its functions, sizes, slots

./mclisp compiles read.l + TMP/mclisp-bind.l + repl.l (-DSAFE) into one
program: the reader, eval / apply, the REPL loop. This file: what each
function costs (bytecode, 6502, slots) and how -O packs their frames
into the 254 slots.

Measured 2026-12-19, on HEAD e8a8299 (repl.l, read.l, no FOO.l given).


## The functions

20 functions, 21 frames: the tail proxy (V13) is one too. Source
order is vector order; main is last.

- BC: bytecode bytes after the peephole (the .sym addresses, -O)
- 6502: the 6502 JIT's code (ivm-jit.x -tsim6502, its map)
- slots: the frame's cells: a 4 cell header (ret, val, prev fp, ACC:
  the last param), the other params, locals, temps
- reaches: every function it can call, transitively (gen_reach)

```
 V   fn         file     BC   6502  slots  loc tmp  reaches
 --  ---------  ------  ----  -----  -----  --- ---  ---------------------
 00  more       read.l    27     93     6    0   2   -
 01  peekc      read.l    11     52     5    0   1   -
 02  skipws     read.l    44    162     4    0   0   peekc
 03  skipwsl    read.l    17     59     4    0   0   more peekc skipws
 04  delim      read.l    65    304    10    0   6   -
 05  rdstr      read.l   168    629     9    3   2   peekc
 06  rdatom     read.l   295   1091    13    5   4   peekc delim
 07  rd         read.l   198    881    15    3   8   the reader: 00..06
 08  binds      bind.l     7     20     5    1   0   -
 09  callc      bind.l     3     10     8    0   0   -  (5 params)
 0a  setcodes   repl.l   112    394     9    1   3   rd ...
 0b  codes      repl.l    28     75     5    1   0   setcodes ...
 0c  pr         repl.l    24     81     5    0   1   -  (x 39 prin1)
 0d  pz         repl.l    24     82     4    0   0   -
 0e  shr        repl.l    25     91     7    1   1   -
 0f  shl        repl.l    25     94     7    1   1   -
 10  prim       repl.l   757   2426    13    0   7   pr pz shr shl
 11  store      repl.l    85    396    11    0   2   -  (6 params)
 12  ev         repl.l  1806  13196    35   12   8   callc pr pz shr shl
                                                      prim store
 13  tail proxy            -     44    10    -   -   (inside ev's 35)
 14  main       repl.l    85    267     6    1   1   everything
                        ----  -----
                        3806  20454
```

- The reader (V00..V07): 825 bytecode bytes (22%), 3271 on the 6502
- ev alone: 1806 bytecode (47%), 13196 on the 6502 (65%): 7.3 x its
  bytecode, the rest about 3 x
- The printer is already native: pr pz call prin1 (x 39: ivm-lib.asm
  _opprin1 12 + pr_one 136 bytes). Native too: readline (x 40, 112),
  intern (x 38, 227). The reader's parsing (rd rdatom rdstr ...) is not


## Slots

```
            -O0 (mclisp now)   -O        -O, call_check fixed
 globals          4             4           4
 frames         181           106          93
 consts          48            48          48
 total          233 / 254     158 / 254   145 / 254
```

- Globals are few (pos strs memtop echo), atoms aren't slots (intern:
  mem[] at run time). The frames are the cost
- -O0: every frame its own cells. -O: a frame sits above every frame
  it reaches (fneed), so frames never live together share cells
- With a FOO.l (test-fun-recurse.l: fac fib): -O0 197 frames + 56
  consts, "constants collided with frames"; -O 174 / 254, it runs


## The -O layout

Frames by base (slot), -O with call_check fixed (below):

```
  0 ..  4   globals
  4 .. 56   the reader chain, each above what it calls:
              peekc 4..9   skipws 9..13   skipwsl 13..17
              rdatom 14..27   rd 27..42   setcodes 42..51
              codes 51..56
            and at 4, sharing: more delim binds callc pr pz shr shl
            store (4..15), rdstr 9..18
 11 .. 24   prim (above shr shl, 4..11)
 56 .. 62   main
 62 .. 97   ev: an exclusive band (tail proxy 74..84 inside it)
```

Why main is not on top: ev is exclusive (it holds the tail proxy, it
recurses), and exclusive bands go above all the shared frames. main
counts only the shared frames it reaches (the reader chain), so it is
at 56, ev at 62. Safe: ev's band is no one else's. main does call ev
(through its tail) and prim (through ev); nothing is inlined, each
defun is its own vector.


## call_check: prim made exclusive (a false positive)

call_check (parse.c) is the straddle guard: stores into another
function's param slots, not followed by its call, mark that function
fexcl (own cells). It skips the callee, not the function it scans:

- prim's (decf j) stores its own first param, 40 times: prim looks
  like args staged for a call that never comes, gets fexcl
- prim's band then goes above everything: 62..75, not 11..24
- ev: the same ((setq e ..) in its tail loop), no cost: exclusive
  already

The fix, tried in a copy (test-repl.in the same output as -O0):

```
    if (i == v || i == last_func_vec || i == recurse_vec || fexcl[i]) continue;
```

Not applied: wasted cells only, no overwrite (not the straddle bug).


## Next: ev's band

An exclusive band needs to avoid only what it reaches and what reaches
it, not every frame. ev never runs during rd (only main calls both):

- ev above what it reaches (prim store callc, to 24): 24..59
- main above ev: 59..65
- the stack 65, not 97: about 30 slots more

A gen_pack change, near the straddle code: after that bug is fixed.


## A native reader

rd rdatom rdstr delim skipws ...: 825 bytecode, 3271 bytes of 6502. In
ivm-lib.asm beside readline intern prin1 (an x call, as they are) an
estimate: 400-600 bytes (numbers, strings with \ escapes, |sym|, 'x,
'c', lists, ; comments; intern does the symbol table). It would free
the reader's frames too: the chain under main, 4..56 of the stack.


## Tests

```
 test-repl.in              ./mclisp test-repl.in | diff - test-repl.out
                           every REPL feature
 test-repl-compiled.in     ./mclisp test-fun-recurse.l test-repl-compiled.in
                             | diff - test-repl-compiled.out
                           fac fib compiled in, called from the REPL
```

- No reader test of its own: test-repl.in reads every form kind
- Not in ptest (stdin). ptest's mclisp row runs a .l in the REPL
- Both fail now (2026-12-19):
  - [GC] trace lines on stdout (collection n, conses, heap, total ...)
  - test-repl-compiled: at -O0 out of slots ("constants collided with
    frames"); at -O only the [GC] lines differ
