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
- [vs oscar64: where the gaps are](#vs-oscar64-where-the-gaps-are)
  - [fun-nested-recurse: bloated](#fun-nested-recurse-bloated)
  - [The sorts: it's the printing](#the-sorts-its-the-printing)
  - [Why printing is slow: the division](#why-printing-is-slow-the-division)
- [R and T: optimizations to do](#r-and-t-optimizations-to-do)
  - [R (APPLY)](#r-apply)
  - [5 + 6: which tests, how much (vs cc65, oscar64)](#5--6-which-tests-how-much-vs-cc65-oscar64)
  - [T (goto)](#t-goto)
  - [Both: the compiler](#both-the-compiler)
- [6502 JIT: R saves only what's live after the call](#6502-jit-r-saves-only-whats-live-after-the-call)
- [6502 JIT: R, two ways (B wins)](#6502-jit-r-two-ways-b-wins)
  - [A vs B](#a-vs-b)
  - [The code: test-fun-recurse-two](#the-code-test-fun-recurse-two)
  - [vs cc65, oscar64](#vs-cc65-oscar64)
  - [test-fun-recurse-two, every backend](#test-fun-recurse-two-every-backend)
  - [Next](#next)
- [ARM JIT: R's save area once per function](#arm-jit-rs-save-area-once-per-function)
- [Parked: the 6502 stack (256 B) and deep R](#parked-the-6502-stack-256-b-and-deep-r)
  - [How deep, how much a level](#how-deep-how-much-a-level)
  - [The sample's quicksort is the naive one](#the-samples-quicksort-is-the-naive-one)
  - [Detect it, cheaply](#detect-it-cheaply)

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

## vs oscar64: where the gaps are

2026-12-02, after R's liveness (d97eb11 + the 6502 JIT's fix 1). zsim,
cc65, oscar64: sim65 cycles, whole image bytes.

| test               |     zsim cyc (B) |     cc65 cyc (B) |  oscar64 cyc (B) | zsim vs oscar64      |
| ------------------ | ---------------: | ---------------: | ---------------: | -------------------- |
| fun-recurse        |    224,589 (745) |   516,121 (1342) |    583,032 (994) | 2.6x faster          |
| fun-proxy-frame    |     10,085 (717) |    39,628 (1350) |     15,702 (932) | 1.56x faster         |
| fun-proxy-clobber  |      9,404 (935) |    30,074 (1273) |    10,003 (1243) | 6% faster            |
| fun-nested-recurse |    18,477 (1495) |    61,350 (1611) |     18,557 (798) | even, 1.9x the bytes |
| fun-recurse-two    |      3,273 (344) |     14,258 (888) |      3,135 (604) | 4% slower            |
| fun-recurse-array  |     14,762 (865) |    56,088 (1621) |    11,927 (1030) | 1.24x slower         |
| rax-20-heap-sort   | 2,761,297 (1959) | 5,046,920 (2345) | 1,952,617 (1839) | 1.41x slower         |
| rax-16-quick-sort  | 1,971,319 (1734) | 3,968,391 (2253) |   977,990 (1707) | 2.0x slower          |

### fun-nested-recurse: bloated

Our code 1,159 B: main 765, ack 158, k 147, h 57, foo 14. oscar64:
main 112 B, ack 222 B. main sets the globals x y z w, oscar64 inlines
and folds foo h k: putn(6) putn(10) ... (LDA #$06, JSR putn), only
ack(2, 3) is a real call. We run every nested call, each from main an
R that saves foo's whole frame (R item 3: outside f, only the staged
args are live; or the inner call first, no save).

### The sorts: it's the printing

The sample without the sort call (printing 256 numbers only), the
same flags and I/O files as ptest (cc65 oscar64: _puts.c rax-io.c):

|                 |      zsim |      cc65 | oscar64 |
| --------------- | --------: | --------: | ------: |
| quick-sort, all | 1,971,319 | 3,968,391 | 977,990 |
| printing only   | 1,441,907 | 1,644,061 | 385,657 |
| = the sort      |   529,412 | 2,324,330 | 592,333 |

Our sort is faster than oscar64's; heap-sort the same (its print is
the same: 1,319,390 vs 1,566,960 for the sort). Printing: 3.7x
oscar64's.

### Why printing is slow: the division

raxiss's _putint (their sort-helper.h, C, every compiler compiles it;
it doesn't call our putn): val % 10, val / 10 a digit, a _putc a char.
0..255: 658 digits, 255 commas, a newline: 2,228 lib calls = 1,314
div / mod + 914 _putc.

| printing only                        |     cycles |
| ------------------------------------ | ---------: |
| zsim (the lib in)                    |  1,441,907 |
| zit (lib calls cost 0): our own code |    197,146 |
| = the lib calls                      | ~1,244,761 |
| 914 _putc (~100: pvio + sim65 write) |    ~90,000 |
| 1,314 div / mod (~880 each)          | ~1,150,000 |

Our _opdiv / _opmod: always 16 rounds (up to 1,045 c). oscar64's
__divmod: a fast path for a dividend < 256 (4 loops of 2 bits); it
also makes two calls a digit (__mods16, __divs16). The values here are
all < 256.

Fixes, by payoff (TODO.md):

1. an 8-bit fast path in _opdiv / _opmod
2. % k then / k of the same value: one call (the lib computes both:
   quotient in JT, remainder in ptr1), as our _opputnum does
3. / 10, % 10 by a constant: a div10 (or * reciprocal)
4. output: one _opputchar (pvio + _write) a char, strings too
   (_opputs_loop). Buffering (as arm): at most the ~90K _putc here

## R and T: optimizations to do

Ranked by payoff vs effort (2026-12-01). R is an APPLY (its own args,
its frame saved), T a goto (its args buffered on the proxy). Jonas's
comments and the answers under each, as we go.

"Band" (a term from R as APPLY, step 1): the proxy frame holds two
ranges of staged-arg slots. T's buffer at + FR_ACC + 1 (T owns it),
R's args at + PROXY_R (R's own). "T's band" = T's buffer.

### R (APPLY)

1. Save only what's live after the call. Today: the whole kept frame.
   fib's second call: only the temp (fib(n - 1)) is live after it, n
   is dead but pushed and popped. ~14 cycles, 8 B a dead word a call.

   Jonas: how would you know? It depends on where it is: self
   recursion we know, another function we don't. Safe is the full
   frame.

   So: self only. The saved frame is our own, the code after the call
   is ours to scan (to the function's end, the whole loop if the call
   is in one). Saving another function's frame (straddles, nested
   calls from outside): the full frame, as today (or 3).

2. Back to back R's: don't pop what the next save pushes again. fib:
   fib(n - 1) pops n back, the save for fib(n - 2) pushes it again.
   Keep it on the stack: a pop and a push a word. JIT.

   Jonas: nice idea. It means it's the first argument?

   So: almost. What stays on the stack must be the bottom of both
   saves (pops are in reverse): a common first part of their push
   order, not written between the restore and the next save. The
   push order starts with FR_ACC, the last argument (fib's n, its
   only one), then the other params, the locals, the temps. Pushing
   the never-written ones first (params rarely change) makes it fit
   more often.

3. Outside f: save only the staged params, or reorder. foo(x, foo(y,
   z)) in main saves foo's whole frame, only x is live. The inner
   call first, then C a x: no save at all. ~300 cycles a call in
   test-call-nested. Compiler.

   Jonas: \k knows, right?

   So: yes. \k stages each arg, the parser knows how (a plain variable
   or const, an expression, a call). The decision to reorder is at
   "foo(" though, before the args are parsed: an alt that tries the
   simple shape (5's way) and backtracks if it isn't.

4. T's buffer in R's save only when something is staged there. The
   JIT sees it: an S into T's buffer since the entry / the last T. ack
   needs it, fib and quicksort don't (2-4 B a level, the cycles).

   Jonas: I don't know what band is... new term?

   So: yes, mine (step 1): see "Band" above. Here: T's buffer.

5. R's args straight into the params when safe. Today: pushed, popped
   into the param after the save. ~14 cycles an arg.

   Jonas: a naive alt in c.bnf that assumes it's all ok - structural
   recursion is common in lisp (which we might compile). If any
   modification of a slot related to the args is detected (at \k or
   at \v) the rule fails and backtracks to our safe R.

   So: the plan. The naive alt stages straight into the params; \k
   (each arg) and \v (the call) check that no arg writes a param or
   reads one already overwritten; else fail, the safe R alt runs.

### 5 + 6: which tests, how much (vs cc65, oscar64)

Tests staging args for a T or R of 2+ args (the bytecode):

| test                  | T nn>=2 | R nn>=2 | note                              |
|-----------------------|--------:|--------:|-----------------------------------|
| fun-nested-recurse    |       2 |      10 |                                   |
| fun-proxy-clobber     |       2 |       2 |                                   |
| fun-proxy-frame       |       - |       2 |                                   |
| fun-recurse-array     |       - |       2 |                                   |
| fun-recurse-two       |       - |       1 |                                   |
| call-nested           |       - |       1 |                                   |
| fun-straddle-indirect |       - |       2 | R f|$C0: args in the frame, no 5  |
| rax-16-quick-sort     |       - |       2 |                                   |
| rax-20-heap-sort      |       - |       1 |                                   |
| big-ack big-qsort big-tail |  2 0 1 |   1 2 0 | native (arm) only              |

zsim (HEAD, 2ff3d07's numbers), cc65, oscar64: sim65 cycles.

| test                  |      zsim |      cc65 |     oscar | vs oscar64                |
| --------------------- | --------: | --------: | --------: | ------------------------- |
| fun-nested-recurse    |    19,469 |    61,350 |    18,557 | 1.05x slower              |
| fun-recurse-array     |    16,026 |    56,088 |    11,927 | 1.34x slower              |
| fun-recurse-two       |     3,703 |    14,258 |     3,135 | 1.18x slower              |
| call-nested           |     5,497 |    30,643 |     2,320 | 2.37x: printing, it folds |
| fun-straddle-indirect |     5,306 |    24,363 |     3,526 | 1.50x (5 doesn't apply)   |
| fun-proxy-frame       |    12,569 |    39,628 |    15,702 | faster                    |
| rax-16-quick-sort     | (A/B run) | 3,968,391 |   977,990 | zit 758,977               |
| rax-20-heap-sort      | (A/B run) | 5,046,920 | 1,952,617 | zit 1,941,085             |

The gain: a staged arg today is a push (~7) and a pop into the param
(~7); straight into the param, one sta / stx (~6): ~8-10 cycles an
arg a call. The frame's save stays.

- quick-sort: 336 R's x 2 args x ~9: ~6,000 of 914,000 cycles, ~0.7%
- the small fun-* tests: 1-5%
- call-nested, straddle-indirect: ~nothing

So 5 + 6 doesn't close the gap to oscar64. The gaps: R's frame save
itself (1, 2: 8-16 B pushed and popped a call), printing (putnum,
puts: ~2x oscar64's, test-hello 1,378 vs 562 cycles), oscar64 folding
and inlining what it can see. 5 + 6 still worth it (structural
recursion, lisp: many args, few locals), after 1 + 2.

### T (goto)

6. The same for T: stage straight into the params when no later arg
   reads an earlier param (a parallel assignment), not buffer then
   copy. Most tail loops (f(i + 1, acc + x)): half T's arg cost.

   Jonas: same safe rule as 5.

   So: yes, one mechanism for both: the naive alt, \k \v checks,
   backtrack to the safe T.

7. A rotated T loop on the 6502, as arm does (T to itself, the test at
   the T).

   Jonas: didn't we find tail recursion on arm (maybe the 6502 JIT)
   faster than looping?

   So: on the 6502 JIT, yes (MeteoriC-man.md, ./ptest 'fun-tail-loop*',
   65535 rounds): jit 2,688,819 vs loop 2,951,477 cycles (-4 a round),
   zsim 2,232,102 vs 2,560,298 (-5); smaller too (98 vs 106 B). One
   param: "store AX; JMP", no loop test again. Little left to gain:
   last.

### Both: the compiler

8. The accumulator form: return f(x) + e -> "acc += e; loop with T".
   fib's second call a loop: about half the calls (clang does it:
   most of its 1.3x lead on arm). TODO.md option a. The bytecode, so
   every backend.

Next (re-ranked, see "5 + 6: which tests"): 1 (self only) + 2, then
5 + 6 (one mechanism: the naive alt, backtrack to safe), 8 for fib.
Printing (putnum, puts vs oscar64's): its own item.

## 6502 JIT: R saves only what's live after the call

Change: the commit after d97eb11 (git log -1 -- ivm-jit.c). Only the
6502 JIT (ivm-jit.c): the compiler, the bytecode, the VMs, arm, cc65
oscar64 can't move. The evidence: RECURSE-ab.md.

A self R's save (the frame is the current function's) pushes a slot
only if it may be read after the call (r_live): the code from the call
to the function's end (from a loop's start if a jump back crosses the
call); a read: a short load, 8 1..7 ;, a slot operand (IVM_EACH_SLOT,
not the slot S Z Y s write, not C's target), T or an R call for the
proxy's slots. & of a variable anywhere: all. Nothing live: no save,
no restore, no tay / tya.

test-fun-recurse-two's f: f(a + 1, b - 1) + 1, after the call only
ACC is read: the save and the restore (86 cycles a call) gone.

Before (d97eb11's JIT) / after, the same .ivm, every test (110; 17 don't
compile in ptest either): jit, zit, zsim, outputs against the expected.

- worse: 0 (right -> wrong 0, slower 0, bigger 0) of 296 rows
- better (cycles, all outputs right before and after):

| test               | jit             | zit            | zsim             | bytes jit / zit / zsim |
| ------------------ | --------------- | -------------- | ---------------- | ---------------------- |
| fun-recurse-two    | 1,077 -> 587    | 940 -> 510     | 3,703 -> 3,273   | -52 / -40 / -40        |
| fun-proxy-frame    | 10,116 -> 7,272 | 8,701 -> 6,220 | 12,569 -> 10,085 | -84 / -64 / -64        |
| rax-20-heap-sort   | -21.4%          | -21.9%         | -13.3%           | -164 / -124 / -124     |
| fun-recurse-array  | -17.3%          | -17.6%         | -7.9%            | -132 / -100 / -100     |
| fun-nested-recurse | -13.2%          | -13.6%         | -5.1%            | -32 / -24 / -24        |
| fun-recurse        | -12.4%          | -12.3%         | -11.3%           | -16 / -12 / -12        |
| fun-proxy-clobber  | -10.6%          | -11.0%         | -4.2%            | -84 / -64 / -64        |
| rax-16-quick-sort  | -4.0%           | -4.2%          | -1.6%            | -116 / -88 / -88       |
| peval              | 0               | -0.06%         | 0                | -20 / -16 / -16        |

- the same: 222 rows identical; 30 wrong before and after alike
  (test-big-*: native only, timeouts or 16-bit results; test-string,
  test-dispatch-switch-ifif: DIFFER at HEAD too)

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

## Parked: the 6502 stack (256 B) and deep R

Found 2026-12-01 while doing R as APPLY (its own band on the proxy,
working tree after 0e51062): test-rax-16-quick-sort hung on jit / zit.
Not wrong code: the 6502 stack ran out.

### How deep, how much a level

quickSort (raxiss's sample) on its 256 shuffled values, measured with
clang and a depth counter: 337 calls, max depth 17, sorted. Depth 1 is
main's plain call; 2..17 are 16 nested R's, each pushing R's save and
JSR's return address.

R's save in quickSort (R040307: nn 3, fsz 7), per level:

| bytes | what                                                 |
| ----: | ---------------------------------------------------- |
|     8 | the frame: high (FR_ACC), array, low, the local pi   |
|     4 | the proxy's T band (2 slots), saved for nothing here |
|     2 | JSR's return address                                 |

| version        | a level | 16 levels | fits 256 B?                           |
| -------------- | ------: | --------: | ------------------------------------- |
| 0e51062 (HEAD) |    14 B |     224 B | yes, 32 B left (main, lib, partition) |
| + R's own band |    16 B |     256 B | no: wraps, garbage, hangs             |

With R's band, T's band shrank to 2 B (nothing writes a word there
any more: byte slots), R's band added 4 B. Step 2 (R's args pushed in
the JITs, R's band never written) takes it back to 12 B a level.

### The sample's quicksort is the naive one

Both halves are real calls (R), the pivot is the rightmost element:
the depth follows the bigger half. 17 on this shuffle; on sorted or
reverse sorted input 256 deep, no 6502 stack survives that.

Bounded: recurse into the smaller half, loop on the bigger (a T),
insertion sort at <= 32 elements. Depth <= log2(n / 32): 3 for 256,
11 for 64K.

    void quickSort(int array[], int low, int high)
    {
      int pi;
      while (high - low > 32) {
        pi = partition(array, low, high);
        if (pi - low < high - pi) {      // smaller half: recurse
          quickSort(array, low, pi - 1);
          low = pi + 1;                  // bigger half: loop
        } else {
          quickSort(array, pi + 1, high);
          high = pi - 1;
        }
      }
      insertSort(array, low, high);      // <= 32: cheaper than recursing
    }

The sample stays as it is (every compiler runs the same code). Maybe
our own test of the bounded one later.

### Detect it, cheaply

Only an R recurses, and R's save knows how many bytes it pushes (n):

1. At R's save, before the pushes: 5 B a site, ~6 cycles a call (an R
   is ~100), plain calls / loops / T pay nothing. stkerr: a lib
   routine at the last tier, prints "stack overflow", exits. The
   margin: what the callee does before its own R (its plain JSRs,
   the lib), ~16 B or computed per function.

        tsx                ; 1 B 2 cyc
        cpx #n + margin    ; 2 B 2 cyc
        bcc stkerr         ; 2 B 2/3 cyc

2. The same behind a flag: -Cs, the stack check of the -C (Check)
   flag cluster (TODO.md: -Cb -Cs -Co -Cn -Cp -Ci, -Ca all). Free
   when off, silent then.
3. The simulators only: cpu6502.c (jit, zit) reports SP wrapping.
   Free for the code; ptest says "stack overflow", not a timeout.
