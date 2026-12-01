# RECURSE - R's speed and size, change by change

The log of R's (real recursion's) improvements: newest first, each
entry headed by its change (the commit) so a run can be reproduced.
The design and status: RECURSE.INSTRUCTION.

Reproduce an entry:

    git checkout CHANGE
    ./ptest fun-recurse-two         # one test, every backend
    ./ptest 'fun-*'                 # the fun tests (ptest-fun-ALL.out)
    ./ptest big-fib; ./ptest big-ack   # native (arm) benchmarks

Timing on arm (us): run trees one after the other, never at the same
time; the ~500 us tests are process start, noise.

ptest's 6502 JIT names (renamed after 59cfc11; older commits print
the old ones): zsim (was zpjit), jit (was hjit), zit (the jit with
mem[] in zero page, -z).

<!-- toc -->

- [Goals](#goals)
- [6502 JIT: R, two ways (B wins)](#6502-jit-r-two-ways-b-wins)
  - [A vs B](#a-vs-b)
  - [The code: test-fun-recurse-two](#the-code-test-fun-recurse-two)
  - [vs cc65, oscar64](#vs-cc65-oscar64)
  - [test-fun-recurse-two, every backend](#test-fun-recurse-two-every-backend)
  - [Next](#next)
- [ARM JIT: R's save area once per function](#arm-jit-rs-save-area-once-per-function)

<!-- /toc -->

## Goals

1. -Os: a small variant, R's save / restore as shared routines (a
   JSR, not inline code). Jonas has templates with experiments that
   may help keep the overhead down.

2. Where we're substantially slower than oscar64: investigate each,
   account for the cycles in detail (as of 2ff3d07, zsim vs oscar):

   | test                   | zsim cyc | oscar cyc | x     |
   |------------------------|----------:|----------:|------:|
   | call-nested            |     5,497 |     2,320 | 2.37x |
   | fun-straddle-indirect  |     5,306 |     3,526 | 1.50x |
   | fun-recurse-array      |    16,026 |    11,927 | 1.34x |
   | fun-recurse-two        |     3,703 |     3,135 | 1.18x |
   | fun-nested-recurse     |    19,469 |    18,557 | 1.05x |

   Known parts so far: the proxy saved for nothing, its copy into
   the params (see Next), printing (test-hello: zsim 1,378, oscar
   562 cycles)

## 6502 JIT: R, two ways (B wins)

Change: 2ff3d07 (2026-12-01).

The 6502 JIT (zsim, jit) had no R: every test that really recurses
DIFFERED there. Now R is done, two ways, both pass every R test:

- B (default): R's save pushes the frame's slots (and the proxy's
  nn - 1 staged args); the call copies the proxy into the params,
  JSRs, pops it all back (A kept in Y, X never touched)
- A (-DJIT_R_SWAP): the args are pushed (S proxy.k: PHA TXA PHA);
  the call swaps them with the params on the stack (TSX, LDA/STA
  $01xx,X), pushes the rest of the frame, JSRs, pops it all back

A has to push the proxy too: ack's T stages its arg into the proxy
before the R save, the recursive call clobbers it otherwise.

### A vs B

nn = 1 (fib): nothing to swap, A and B the same code.

| test                 |  nn | jit B cyc | jit A cyc |   B B |   A B | zsim B cyc | zsim A cyc | B .sim | A .sim |
| -------------------- | --: | --------: | --------: | ----: | ----: | ---------: | ---------: | -----: | -----: |
| fun-recurse          |   1 |   266,010 |   266,010 |   494 |   494 |    253,189 |    253,189 |    757 |    757 |
| fun-nested-recurse   |   2 |     8,620 |     9,036 | 1,525 | 1,615 |     19,469 |     20,001 |  1,519 |  1,657 |
| fun-proxy-frame      |   2 |    10,116 |    10,620 |   426 |   442 |     12,569 |     13,220 |    781 |    805 |
| fun-recurse-array    |   3 |     8,286 |     8,572 |   937 |   959 |     16,026 |     16,416 |    965 |  1,003 |
| call-nested          |   2 |       855 |       873 |   385 |   395 |      5,497 |      5,519 |    669 |    683 |
| fun-recurse-two (r2) |   2 |     1,055 |     1,125 |       |       |            |            |        |        |

The JIT itself (cc65: cl65 -DMEMMAP -DJIT -Oirs, as ./ivm-jit):

| build | ivm-jit .sim | vs cc07954 |
| ----- | -----------: | ---------: |
| HEAD  |       55,124 |            |
| B     |       56,264 |     +1,140 |
| A     |       57,550 |     +2,426 |

### The code: test-fun-recurse-two

f(a, b): f(a + 1, b - 1) + 1. Bytecode: R000205 <05> +15 S0e <04>
-15 R80 +15 X. jit (abs slots): b $0308 (FR_ACC, the last arg), a
$030a, proxy.0 $031c.

    R save    B: tay                    A: (nothing)
                 lda $0308 / pha  (b)
                 lda $0309 / pha
                 lda $030a / pha  (a)
                 lda $030b / pha
                 lda $031c / pha  (proxy)
                 lda $031d / pha
                 tya
    S proxy   B: sta $031c / stx $031d  A: pha / txa / pha
    R call    B: tay                    A: sta $fe / stx $ff / tsx
                 lda $031c / sta $030a     lda $0102,x / ldy $030a / sta $030a / tya / sta $0102,x
                 lda $031d / sta $030b     lda $0101,x / ldy $030b / sta $030b / tya / sta $0101,x
                 tya                       lda $0308 / pha   lda $0309 / pha
                                           lda $031c / pha   lda $031d / pha
                                           lda $fe / ldx $ff
                 jsr f                     jsr f
                 tay                       tay
                 6 x (pla / sta)           6 x (pla / sta)
                 tya                       tya

The swap costs 11 B and ~17 cycles a byte; B's save is lda / pha (4 B,
~6 cycles a word byte). Both save the proxy here for nothing (8 B, ~26
cycles a call): nothing is staged in it at the save.

### vs cc65, oscar64

zsim (B), cc65, oscar64: sim65 cycles, whole image bytes.

| test                   | zsim cyc | cc65 cyc | oscar cyc | zsim B | cc65 B | oscar B |
| ---------------------- | -------: | -------: | --------: | -----: | -----: | ------: |
| fun-recurse (fib fact) |  253,189 |  516,121 |   583,032 |    757 |  1,342 |     994 |
| fun-nested-recurse     |   19,469 |   61,350 |    18,557 |  1,519 |  1,611 |     798 |
| fun-recurse-array      |   16,026 |   56,088 |    11,927 |    965 |  1,621 |   1,030 |
| fun-proxy-frame        |   12,569 |   39,628 |    15,702 |    781 |  1,350 |     932 |
| call-nested            |    5,497 |   30,643 |     2,320 |    669 |  1,287 |     435 |
| fun-straddle-indirect  |    5,306 |   24,363 |     3,526 |    495 |    998 |     495 |
| fun-recurse-two        |    3,703 |   14,258 |     3,135 |    384 |    888 |     604 |

- fib (nn = 1): 2.0x faster than cc65, 2.3x than oscar64, smallest
- cc65: beaten everywhere, 3-6x fewer cycles
- oscar64 wins nn >= 2 cycles: the proxy saved for nothing, its copy
  into the params. Small tests are partly printing (test-hello: zsim
  1,378, oscar 562 cycles)

### test-fun-recurse-two, every backend

./ptest fun-recurse-two (cyc: 6502 cycles, us: arm; B: bytes):

| backend | cyc / us |     B |
| ------- | -------: | ----: |
| pc-O0   |   66 ops |   100 |
| ivm     |  181,711 |    95 |
| asm     |  273,653 |    95 |
| fix     |  272,908 |    95 |
| zsim    |    3,703 |   384 |
| jit     |    1,077 |   202 |
| cc65    |   14,258 |   888 |
| oscar   |    3,135 |   604 |
| arm     |   493 us |   913 |
| arm-Or  |   507 us |   873 |
| clang   | 7,444 us | 5,192 |
| clang.s |   475 us | 1,168 |

### Next

1. Skip the proxy's save when nothing is staged in it at the save
   (decide when compiling; the indirect case needs care)
2. Self-call: stage straight into the params (they're saved), no
   proxy copy - when no later arg reads the old param
3. Shrink B's cc65 size (+1,140 B)
4. Deep recursion (ack): the 6502 stack is 256 B, a software stack
   ((zp),y) or a heap fallback

## ARM JIT: R's save area once per function

Change: 2ff3d07 (2026-12-01).

R's save area reserved at the function's entry (with x29 x30: one stp
/ ldp), not a sub sp / add sp around each call. The slots RKEEP keeps,
packed, two at a time (stp / ldp). Nested saves: after the pending
ones (arm_rarea: the most at once). fib's two calls: 18 -> 12
instructions. Only functions with R change: the rest byte identical.

| test      | backend | before us | after us | change | before B | after B |
| --------- | ------- | --------: | -------: | -----: | -------: | ------: |
| big-fib   | arm-Or  |    97,809 |   84,790 | -13.3% |      809 |     785 |
| big-fib   | arm     |   151,273 |  148,448 |  -1.9% |      841 |     817 |
| big-ack   | arm-Or  |    43,091 |   36,939 | -14.3% |      929 |     913 |
| big-ack   | arm     |    78,801 |   74,859 |  -5.0% |    1,001 |     985 |
| big-qsort | arm-Or  |   223,570 |  223,079 |  -0.2% |    1,753 |   1,673 |

vs clang.s: ack 1.71x -> 1.45x, fib 1.50x -> 1.29x.

Parked (not R): test-fun-recurse-array, rax 16-quick-sort and
20-heap-sort still DIFFER on arm. The cause is arm's 8 byte words in
memory, the compiler's &a[i] is a + i * 2 (a patch: ldrh / strh,
the blob's layout kept; slower matmul +8%, qsort +5%).
