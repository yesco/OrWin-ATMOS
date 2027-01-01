# GC Policy for Memory Constrained Devices (6502)

How the lisp heap's collector decides, on a 6502 with a small heap
shared with others (the cc65 VMs: ./ivm, R records, other processes),
when to do a cheap partial collection (a minor one) and when a full
one (a major one). The measurements, the policies tried, what each
cost. The GC itself: GC-DESIGN.md.

Measured 2026-12-22, -23: cc65 ./ivm (ivm-gc.c's C) on sim65, ms at 1
MHz (sim65's cycles / 1000). The JIT's asm GC (ivm-lib.asm): the
same, an opt-in, measured on zsim 2026-12-24 ("The asm GC").

<!-- toc -->

- [Decision (2026-12-23)](#decision-2026-12-23)
- [The current policy: sticky marks and a credit](#the-current-policy-sticky-marks-and-a-credit)
  - [How a collection works](#how-a-collection-works)
  - [The policy: a credit (gc_pol_cnt)](#the-policy-a-credit-gc_pol_cnt)
  - [What it achieves](#what-it-achieves)
  - [Two fixes (2026-12-23)](#two-fixes-2026-12-23)
  - [With a beat (frames)](#with-a-beat-frames)
  - [What it costs](#what-it-costs)
  - [Repeating it](#repeating-it)
- [The platforms (2026-12-30)](#the-platforms-2026-12-30)
- [The asm GC: the JIT's images (2026-12-24)](#the-asm-gc-the-jits-images-2026-12-24)
- [The signals](#the-signals)
- [Alternatives studied](#alternatives-studied)
  - [The estimate: shadow bits (wrong)](#the-estimate-shadow-bits-wrong)
  - [st - st4: a major when the free is low](#st---st4-a-major-when-the-free-is-low)
  - [st5: lazy, a minor always](#st5-lazy-a-minor-always)
  - [st6: the credit (Jonas) and its tuning](#st6-the-credit-jonas-and-its-tuning)
  - [st7: a backoff](#st7-a-backoff)
  - [st8, st9: the predicted rate](#st8-st9-the-predicted-rate)
  - [st10: the credit with a rate veto](#st10-the-credit-with-a-rate-veto)
  - [Closures: the objects' sweep](#closures-the-objects-sweep)
- [All the policies, measured](#all-the-policies-measured)
- [Problems found, open](#problems-found-open)
- [The variants](#the-variants)

<!-- /toc -->

## Decision (2026-12-23)

Sticky mark bits with a credit counter (st6i, Jonas's counter), H3:
the default on the 6502 (cc65 ./ivm) since 2026-12-23, memory first;
opt out: -DGC_NO_STICKY, -DGC_NO_HEADROOM (GC_K), -DGC_NO_OREUSE. The
host keeps GC_K (a big heap), no sticky, for now.

Against the old default (GC_K: the heap grows freely), the 6502:

| test          | old default | sticky H3 | pages    |
| ------------- | ----------: | --------: | -------- |
| gc-window     |       599 M |     +4.3% | 89 -> 68 |
| gc-filter     |       813 M |    +53.8% | 90 -> 42 |
| gc-churn      |       870 M |    +50.8% | 88 -> 22 |
| gc-strings    |       486 M |    +64.3% | 81 -> 40 |
| gc-array      |       571 M |    +99.3% | 72 -> 41 |
| closure-churn |       242 M |     -1.0% | 8 -> 4   |

- run cycles; the plain GC at H3 would be +54 - 163%: sticky marks
  win back much of a small heap's cost
- sticky marks with GC_K (a big heap): gc-window -2.2%, gc-filter
  -0.6%, gc-churn +9.7%, gc-strings +16.9%, gc-array +26.8%: with
  room to spare, majors are rare anyway

- a minor collection marks only what's new since the last collection
  and reuses the young dead cells. Where a program keeps big data and
  works on it with short-lived temporaries (an editor, a server's
  requests, a query), the majors nearly stop: gc-window's GC time -86%,
  the run -36% (H3, after the two fixes below), its minors 44 ms
  against 2.5 s majors
- the choice of kind is a counter (0 .. 255): minors earn it, majors
  spend it, a minor that gains nothing resets it. Simple, adapts in a
  few collections, keeps trying minors now and then
- every smarter policy tried (free fractions, backoffs, a predicted
  rate, a rate veto) was no better overall, most worse
- where a program replaces all its data all the time (gc-churn): the
  run -2% (H3) to +8% (H2) since the cheaper barrier (+3 - 12%
  before); what's left is cons stepping over more marked cells
- memory: +0 to +5 pages over the plain GC at the same HEADROOM
- code: ivm.sim +1.7 KB (39,594 B against 37,874: the policy, the
  old objects' scan, the barrier ~30 B a store op + its test)

## The current policy: sticky marks and a credit

### How a collection works

A collection runs only when cons is out of cells (the budget's pages
used up), as before. Which kind was decided at the end of the last one.

- the mark bits are kept between collections. Marked: old (live at
  some collection since the last major). Unmarked: free, or young
  (made since the last collection)
- a major collection: the bits cleared, all marked from the roots (the
  plain GC). It frees everything dead, old and young
- a minor collection: the bits kept, marked from the roots, stopping
  at what's marked. It marks only the young survivors; the young dead
  stay unmarked: cons takes them again (no sweep, as before: cons's
  cursor walks the bits)
- old dead cells (floating garbage) stay till the next major
- objects (closures' blocks): a minor one scans the old objects' words
  as roots (the closures' frames are written into their blocks with
  no barrier); unmarked young objects are swept, as before
- the write barrier (gc_store): a store into a marked (old) cell marks
  the stored value on the spot (rplaca, rplacd, slot-set#, !, the swap
  op). Else a minor one, stopping at the old cell, would free what only
  it holds
- `(gc 0)`: a minor collection now, `(gc 1)` a major one (l.bnf's `gc`):
  a program's beat (the end of a frame, a request)

### The policy: a credit (gc_pol_cnt)

After each collection the facts (gc_facts: its kind, ms, cells marked,
conses before it, free cells, pages added, failed) go to the policy,
which says if the next one is a major. The credit c, 0 .. 255:

- a minor: c + GC_CNTUP (5)
- a major: c / 2 + 1, or c + 1 while c is under GC_CNTMIN (4)
- a failed minor (it freed nothing and was the first since a major):
  c = 0 first
- the next one a minor while c >= GC_CNTMIN

And for every policy:

- a minor that frees nothing: a page more if the heap stays under the
  last major's live + 2 x HEADROOM pages (all live: a growth), else a
  major at once
- the old objects past 2x their count after the last major + 8: a major
  (only it frees them)
- HEADROOM's growth rule runs after a major only (the old dead would
  grow the heap)

What c does: where minors pay, they come in long runs and c climbs past
100 (gc-window: 154 on average at a minor, 255 at times); a major only
halves it. Where they don't, c oscillates 10 .. 30 (gc-churn), a major
every few collections; after a failed minor, c restarts at 0 and the
next minor is tried 4 majors later.

### What it achieves

The tests (each a different heap; all outputs right in every run):

| test          | kept              | made and dropped           |
| ------------- | ----------------- | -------------------------- |
| gc-window     | 1,500 numbers     | windows of 3; results      |
| gc-filter     | 1,500 numbers     | filter + map, 100 rounds   |
| gc-churn      | 200 numbers       | copy, reverse, sort (1.6K) |
| gc-strings    | 30 cells, strings | 1,000-list + reverse       |
| gc-array      | a 2,000-word root | 1,000-list + reverse       |
| closure-churn | 2 closures        | 4,000 closures             |

The whole run against the plain GC (baser: the plain GC with GC_OREUSE),
the same HEADROOM:

| test          | H3 run | H2 run | H3 GC s     | H3 pages |
| ------------- | -----: | -----: | ----------- | -------- |
| gc-window     |   -33% |   -38% | 506 -> 89   | 69 -> 68 |
| gc-filter     |    -9% |   -15% | 641 -> 483  | 39 -> 42 |
| gc-churn      |    +2% |   +12% | 462 -> 358  | 17 -> 22 |
| gc-strings    |   -36% |   -36% | 838 -> 383  | 37 -> 40 |
| gc-array      |   -23% |   -27% | 1071 -> 712 | 38 -> 41 |
| closure-churn |    +2% |    +2% | 6 -> 10     | 4 -> 4   |

The collections (H3; M majors, m minors, ms avg +- sd):

| test       | build |   M | M ms        |   m | m ms       |
| ---------- | ----- | --: | ----------- | --: | ---------- |
| gc-window  | baser | 149 | 3395 +-1407 |   0 |            |
|            | st6i  |  21 | 2519 +-1071 | 433 | 84 +-16    |
| gc-filter  | baser | 269 | 2383 +-537  |   0 |            |
|            | st6i  | 138 | 2646 +-299  | 372 | 316 +-151  |
| gc-churn   | baser | 495 | 933 +-171   |   0 |            |
|            | st6i  | 182 | 1058 +-161  | 634 | 261 +-137  |
| gc-strings | baser | 391 | 2143 +-484  |   0 |            |
|            | st6i  | 156 | 2008 +-521  | 129 | 544 +-346  |
| gc-array   | baser | 333 | 3217 +-528  |   0 |            |
|            | st6i  | 158 | 3181 +-478  | 129 | 1627 +-308 |

- a major's pause is the same (the live set, ~1,300 cycles a cell in
  the C GC: gc-window's 5.2 s worst is ~3,900 live cells); there are
  fewer of them. The worst pause doesn't change
- a minor's pause: the roots (a floor: 80 ms gc-churn, ~120 ms
  gc-filter, 1,257 ms gc-array's root array) + its young survivors
- at equal memory (the plain GC given st6i's extra pages) the gain is
  real where old data dominates (gc-window: 4 - 6x less GC at 68
  pages, better than the plain GC at 90), even for gc-filter and
  gc-strings, worse for gc-array (~10%) and gc-churn (the plain GC at
  22 pages: 227 s, st6i 358 s)

### Two fixes (2026-12-23)

- the roots: region_owner (the closures' current blocks) scanned up
  to its highest slot in use, not all 256 (region_set keeps region_hi).
  It was ~46 ms of every collection in cc65's C, major or minor, also
  in the plain GC: gc-churn's tiny minor 80 -> ~35 ms
- the barrier cheaper (GC_STORE, gc_wb): the address and value in
  statics, a call with no arguments, the tests in it

The run against the plain GC before the fixes (baser):

The "both" column: the barrier inline (n6, +523 B). With gc_wb (n7,
+64 B): gc-churn -1.9% / +7.7%, gc-window -35.6% / -39.9%, gc-filter
-10.2% / -16.5% (H3 / H2). With the number test in GC_STORE and the
byte page test (n8, kept, +150 B): gc-churn -2.1% / +7.5%, gc-window
-35.7% / -40.0%, gc-filter -10.4% / -16.7%; the rest as inline.

| test          | H   | base, roots |   st6i | st6i, both |
| ------------- | --- | ----------: | -----: | ---------: |
| gc-window     | H3  |       -0.6% | -33.3% |     -35.9% |
|               | H2  |       -0.7% | -37.8% |     -40.2% |
| gc-filter     | H3  |       -0.8% |  -8.8% |     -10.4% |
|               | H2  |       -0.8% | -15.3% |     -16.7% |
| gc-churn      | H3  |       -1.6% |  +2.7% |      -2.9% |
|               | H2  |       -1.6% | +12.0% |      +6.7% |
| gc-strings    | H3  |       -1.3% | -35.8% |     -36.7% |
|               | H2  |       -1.4% | -36.2% |     -37.1% |
| gc-array      | H3  |       -0.9% | -23.2% |     -24.1% |
|               | H2  |       -1.0% | -27.4% |     -28.2% |
| closure-churn | H3  |       +0.8% |  +2.6% |      +3.1% |
|               | H2  |       +0.7% |  +2.4% |      +2.9% |

- every collection 43 - 44 ms shorter; gc-window's minors 88 -> 44 ms
- closure-churn's +3%: the old blocks' scan in a minor (NEXTGC 2)

### With a beat (frames)

A program that calls `(gc 0)` at its beat (a frame's end, a request's):
then little is in flight, the minor marks almost nothing (the roots'
floor) and tenures nothing. gc-filter-bt.l (the clock printed a round,
then `(gc 0)`), frames 2 - 100, ms a frame:

| H   | build      | frame ms     | GC in a frame | none | major |
| --- | ---------- | ------------ | ------------- | ---: | ----: |
| H3  | baser      | 13372 +-4610 | 5913 +-3581   |    0 |    99 |
|     | st6i, beat | 12192 +-2356 | 4404 +-1418   |    0 |    99 |
| H8  | baser      | 10772 +-2259 | 3391 +-1389   |    0 |    99 |
|     | st6i, beat | 8990 +-2484  | 1390 +-1451   |   33 |    33 |
| H32 | baser      | 8840 +-1989  | 1518 +-1464   |   43 |    56 |
|     | st6i, beat | 7566 +-1185  | 57 +-401      |   97 |     1 |

- the beat's minor: 67 +-1 ms, between the frames
- it pays when the headroom holds a frame's garbage (H32: ~1,900 cells
  free against a round's ~1,000). At H3 every frame has a major: a
  frame's temporaries don't fit in 180 cells
- what matters to a user is the frame, not the total: at H32 with the
  beat, 97 of 99 frames have no collection at all

### What it costs

- the barrier: a word store op of a pointer (a number: nothing) calls
  gc_wb, its input in two statics (GC_STORE: no arguments pushed, a
  jsr). Its page test one byte compare (the page's high byte from the
  first's under the pages' count); a marked cell, only then gc_store. As a call with
  two arguments (the first version) it was ~390 cycles a store,
  gc-churn's 105,259 stores ~41 M cycles; 4,986 of them into an old
  cell. All of it inline: 492 B more for ~1% (below)
- the tail-append cascade: once a list's tail cell is old, each rplacd
  onto it marks the new cell at once (gc-window: 23,946 of 24,450
  stores). Correct, the cell is live; it is tenured at birth
- cons: its cursor steps over more marked cells (the floating
  garbage): ~65 M cycles in gc-churn H8, not measured apart
- floating garbage: what a collection catches in flight is tenured;
  dead later, it waits for a major. In churn this makes most minors
  short-lived wins and the heap a little bigger (17 -> 22 pages)
- code: the facts, the policy, the barrier, the old objects' scan:
  ivm.sim +1.2 KB

### Repeating it

```
./gc-bench base "-DGC_OREUSE" 2 3
./gc-bench st6i "-DGC_STICKY -DGC_OREUSE" 2 3
./gc-bench st6t "-DGC_STICKY -DGC_OREUSE -DGC_TRACE" 3
./gc-cmp.py TMP/gc/gc-window.{base,st6i}.3.log
./gc-raw.py TMP/gc/gc-churn.st6t.3.log 300 330
./gc-raw.py -s TMP/gc/gc-*.st6t.3.log
./gc-pred.py TMP/gc/gc-*.st6t.3.log
./gc-frames.py LOG ...          (a run of gc-filter-t.l, -bt.l)
```

- gc-bench: ivm.sim built with the flags, each GC test run (sim65 -c),
  logs TMP/gc/TEST.NAME.H.log
- gc-cmp.py: one row a run: majors and minors (n, ms avg +- sd), GC s,
  run s, GC %, run % against the first, pages, the last output word
- gc-raw.py: GC_TRACE's lines one by one with the quotients (freed,
  f/ms, c/mk), or per kind (-s)
- gc-pred.py: the rate prediction (GC_POL_RATE) replayed on a log
- gc-frames.py: the time between a program's clock prints, the GC in
  each frame, a strip of them
- the flags: GC_STICKY, GC_POL_CNT (default) GC_POL_RATE GC_POL_VETO
  GC_POL_LAZY, GC_CNTMIN GC_CNTUP GC_CNTHI, GC_OSLACK, GC_OREUSE,
  GC_TRACE (GCTRACE(statement) in the code), GC_HEADROOM K

GC_TRACE's line, a collection: `{R kind why c pg b ms mk old free cons
grow on of ol}` (ivm-gc.c's header).

## The platforms (2026-12-30)

One algorithm (ivm-gc.c), four memories: what bounds the cells' pages
and the objects (closures' blocks, vectors) differs.

```
where        memory              pages bound    objects bound
cc65 ./ivm   malloc's, shared    HEADROOM (H3)  malloc fails
6502 JIT     the lib's, malloc   HEADROOM (opt) malloc fails
host ./pc    soft heap, 32 KB    GC_K budget    meet the pages
arm JIT      256 MB mmap region  GC_K budget    the bump limit
```

- cc65 ./ivm (ivm-gc.c): sticky marks, the credit, H3 (the
  decision above). The objects are malloc's; the dead reused
  (GC_OREUSE, same len); a failed malloc: a major (gc_ocollect)
- the 6502 JIT's images (ivm-lib.asm): majors only, or sticky with
  `GC_HEADROOM=3 GC_STICKY=1` (below). gcobj: malloc's, no room: a
  collection, once
- the host (SOFT_HEAP: ./pc ./lc's VM): simulates the 6502. GC_K:
  the budget grows GC_GROW (2) times when the program made fewer
  than GC_K (4) conses a word the mark looked at. The objects bump
  up, the pages down, in one 32 KB heap: their meeting bounds both
- arm (ivm-lib-arm.asm): GC_K as the host, majors only. The
  region is 256 MB, so the objects had no bound: they bumped into
  fresh memory while the cons budget grew (a page fault each 4 KB)

arm's bump limit (2026-12-30, arm only: the others have their
bound in their memory):

- _gcobj counts the bytes it bumps (GS_OBUMP); past the limit
  (GS_OLIM), a collection first, then the free list again
- _gcsweep sets the limit: 2^GC_OROOM (2) x the live objects'
  bytes, at least GC_OFLOOR (16 KB)
- the free list gets used before fresh memory; the sweep walks
  fewer objects

Before / after (ms, wall, the best of 30, the two runs alternated):

```
test                 row     HEAD    new  change  faults
big-man-or-boy       arm     64.4   54.9  -14.8%  3856 -> 790
big-man-or-boy       arm-Or  68.8   59.7  -13.2%  3865 -> 797
lisp-closure-churn   arm      6.3    6.1   -3.2%   290 -> 240
lisp-man-or-boy      arm      5.6    5.3   -5.4%      same
```

- man-or-boy: 31 collections (10 before), small ones; its sys
  time 12 -> 4 ms
- the tests without objects (the sieves, gc-filter-beat, gc-window,
  closure): the same collections, the time within the noise
- the bound tried (the floor, the factor): 256 K 8x -3.7%, 64 K
  2x -6.3%, 16 K 2x -8.9% (man-or-boy's live set is small)

## The asm GC: the JIT's images (2026-12-24)

The same in ivm-lib.asm (the JIT's 6502 images), an opt-in: a lib
built with `MKLIB_DEFINES="GC_HEADROOM=3 GC_STICKY=1" ./mklib`. A lib
without it is byte-identical to before; the JIT emits the barrier only
when the image's lib has `_opwb`.

- gccollect a major or a minor (gcmajor); gcunmark, gcounmark on a
  major only; a minor's roots + the old objects' words (gcrescano)
- _opcons: a dry minor (the old cells as many as the pages' cells) a
  page more under the cap (gccap), else a major; gcpolicy the credit
  counter (as gc_pol_cnt), the objects rule; gcmajend
- gcsweep keeps the marks; the line "[gcms..]" a minor; (gc 0) a minor
- the barrier: the JIT emits `bit _opwbone; beq; jsr _opwb, .byte
  zp` after a word store through (zp),Y: its ")" "!" rules (a static
  array's, absolute: none, a root) and slot-set# (rplaca rplacd)
- the inline test: A is the value's lo byte after the store, a
  number or nil (bit 0 clear) skips the call (7 cycles); a pending
  const number: no barrier at all
- _opwb: the word at (zp) + (Y & ~1); a pointer into a marked cell:
  gcwbmark marks it. A X kept (not Y P), 9 bytes a store

zsim (sim65), H3, the run against the asm GC without it:

| test          |    base |  sticky |    run | pages    |
| ------------- | ------: | ------: | -----: | -------- |
| gc-window     | 100.9 M |  74.8 M | -25.9% | 86 -> 92 |
| gc-filter     | 222.2 M | 211.5 M |  -4.8% | 42 -> 42 |
| gc-churn      | 114.1 M | 128.3 M | +12.4% | 17 -> 22 |
| gc-strings    | 138.0 M |  75.2 M | -45.5% | 37 -> 40 |
| gc-array      | 223.4 M | 109.6 M | -50.9% | 54 -> 41 |
| closure-churn |  31.1 M |  32.0 M |  +3.0% | 4 -> 4   |

The collections (ms avg, majors / minors), the same counts as the C
GC's st6i:

| test          | base M    | sticky M  | sticky m  |
| ------------- | --------- | --------- | --------- |
| gc-window     | 155 (437) | 26 (400)  | 580 (9)   |
| gc-filter     | 251 (289) | 138 (314) | 372 (36)  |
| gc-churn      | 495 (113) | 182 (126) | 634 (30)  |
| gc-strings    | 420 (244) | 158 (223) | 127 (68)  |
| gc-array      | 402 (453) | 158 (333) | 129 (171) |
| closure-churn | 18 (47)   | 3 (44)    | 23 (68)   |

- a collection ~8x cheaper than the C GC's; a minor 9 - 171 ms
- gc-churn: the GC 25% cheaper (55.8 -> 42.0 s), the rest of the run
  +28 M cycles: the barrier (~130 cycles a store, 105k stores) and
  more not pinned down (TODO.md NEXTGC)
- _opwb clears ptr1 ptr2 (lib scratch, roots): without it stale cell
  addresses there kept dead lists (gc-window 102 pages)
- repeat: the lib with the defines, then ./ivm-jit.x -z -tsim6502
  -oT.sim T.ivm, sim65 -c T.sim; ./mklib after (the default lib)

## The signals

What a collection can know about itself, and what they said
(gc-churn st6i H3, one round of 13 collections):

```
   #  k why  c  pg   ms mark  old free cons freed f/ms c/mk f/mk
 303  M  f  30  22  959  670  670  650    0   650 0.68  0.0  1.0
 304  m  c  16  22  370  226  896  424  650   424 1.15  2.9  1.9
 305  m  c  21  22  379  232 1146  174  424   192 0.51  1.8  0.8
 306  m  c  26  22  193   90 1320    0  174    84 0.44  1.9  0.9
 307  M  f  26  22  982  692  692  628    0   628 0.64  0.0  0.9
 308  m  c  14  22  491  317 1121  199  628   311 0.63  2.0  1.0
 309  m  c  19  22  341  199 1320    0  199     0 0.00  1.0  0.0
 310  M  f  19  22 1281  916  916  404    0   404 0.32  0.0  0.4
 311  m  c  10  22  393  240 1156  164  404   164 0.42  1.7  0.7
 312  m  c  15  22  170   69 1226   94  164    95 0.56  2.4  1.4
 313  m  c  20  22  182   78 1305   15   94    16 0.09  1.2  0.2
 314  m  c  25  22   94   11 1319    1   15     4 0.04  1.4  0.4
 315  m  c  30  22   82    1 1320    0    1     0 0.00  1.0  0.0
```

- freed: a minor's conses - marked; a major's old + conses - old after
- f/ms: cells gained a ms of pause. The first minor after a major beats
  the major (1.15 against 0.68); the tail (#313 - 315) is waste
- c/mk: conses / marked, the inverse of the young's survival. 1.0:
  everything young survived (#309, #315: dry, something being built);
  high: most died (gc-window's minors: ~51)
- a collection's ms ~ a + b x marked, for minors and majors alike: a
  the roots' floor, b ~1.3 ms a cell (1.13 - 1.31 in all tests)

Per kind (st6i H3):

| test          | M f/ms | m f/ms | m c/mk | c at m: avg | max |
| ------------- | -----: | -----: | -----: | ----------: | --: |
| gc-window     |   0.45 |   2.60 |   51.6 |         154 | 255 |
| gc-filter     |   0.19 |   0.28 |    1.3 |          16 |  56 |
| gc-churn      |   0.52 |   0.47 |    1.8 |          21 |  85 |
| gc-strings    |   0.34 |   0.18 |    1.1 |          13 |  51 |
| gc-array      |   0.21 |   0.06 |    1.1 |          13 |  51 |
| closure-churn |   0.41 |   0.37 |  150.5 |          31 |  55 |

The counter's c already separates where minors pay (gc-window: c
lives high) from where they don't (c 10 .. 30): the other signals
added nothing a policy could use better (below: st9, st10).

## Alternatives studied

Each variant on the one before unless said. The full table of
results: "All the policies, measured".

### The estimate: shadow bits (wrong)

Before measuring on the 6502: the host, a second ("shadow") bit a cell
saying what a sticky GC would have marked, the real GC running as
before. It said ~80% of a collection's live cells are old but the
floating garbage costs 1.4 - 2.7x the collections, the barrier about
the asm GC's whole time: "not worth it". Wrong where it mattered: it
counted on the host (where a full GC is cheap), not the 6502's ms, and
its policy (a major when free < 1/4) was the weak part.

### st - st4: a major when the free is low

- st: after a minor, a major next if free < 1/4 of the cells
- st2: the same after any collection
- st3: st2, and a major when the old objects doubled (closure-churn:
  without it the old blocks piled up, minors scanned them all, 5x)
- st4: a major when the old dead ate half the free after the last major
- the problem: HEADROOM keeps only K pages free over the live set, so
  free < 1/4 right after a major: nearly every collection a major. In a
  growth (gc-window's results growing) 32 majors in a row at 2 - 4 s,
  where a minor marks the 60 new cells in ~90 ms

### st5: lazy, a minor always

A minor always, a major only when a minor frees nothing. gc-window
-52% GC (H3), but churn: minors that free a few cells keep coming
(gc-churn +15%, gc-array +25%: its minors pay its 1.3 s root array)

### st6: the credit (Jonas) and its tuning

- st6: c >= 4 a minor; a minor +3; a major c/2 + 1 (under 4: +1)
- st6b: a failed minor (freed under a page) c = 0, a good one +5
- st6c: failed = freed nothing
- st6d: failed only as the first minor after a major (a run of good
  minors ending dry is the usual cycle: the floating garbage)
- st6e: +9 instead of +5: identical to st6d in every test (c is past
  the threshold either way)
- st6f, st6g: T = 7, 9: ±5% either way, no order (which collection a
  probe lands on shifts all after it)
- st6h: a minor that frees nothing may add a page, K pages a major:
  a ratchet, the heap grew 2 - 4.6x (gc-churn 17 -> 79 pages)
- st6i: the cap on the live set instead (live + 2K pages): the
  current policy. st6j: st6i with T = 7, within ±3%

### st7: a backoff

- st7: st5, and a minor that left under a page free: a major next
- st7b - e: after a failed minor wait 4, 8 .. 64 majors (st7e: 2 .. 32)
- the problem: stubborn. While data grows every minor "fails" (frees
  nothing: all live), the wait climbs to 32 and stays: gc-filter ran
  ~94 majors before minors took hold, against 44 with the credit. In
  churn it restarts its climb every few rounds

### st8, st9: the predicted rate

- the cost model: ms = a + b x marked (a the floor, learned from the
  minors; b from the majors, x 64). The next minor's conses = the free
  now (F), s = the last minor's marked / conses: it frees (1 - s) F in
  a + b s F ms
- the cycle's rate R = freed / ms since the last major, it included
  (the marginal value theorem: leave the patch when the next bite pays
  less than the average)
- st9: after a major a minor; after a minor one more while the
  predicted rate >= R. No counter
- replayed on the logs (gc-pred.py) it called well where survival is
  steady (gc-window: 175 right goes, 180 right stops of ~400) and badly
  at query boundaries (gc-filter H2: 132 wrong goes): the next query's
  survival jumps, nothing local sees it
- measured: gc-window -17% (st6i -33%): in a growth the free is about a
  page, the prediction small, majors. gc-strings, gc-array 1 - 3%
  better than st6i; gc-churn +11% (st6i +2%)

### st10: the credit with a rate veto

The credit decides; under c 50 (minors not clearly paying), after a
minor, the rate may veto one more. Not better: gc-churn H3 vetoed
minors that paid (182 -> 367 majors, GC back to the plain GC's, the
run +11%), gc-window -31% (st6i -33%), the rest within ±4%

### Closures: the objects' sweep

closure-churn's collection on the 6502 (base, H3, 571 ms):

| part                                     |  ms | share |
| ---------------------------------------- | --: | ----: |
| the sweep: free() of ~237 dead blocks    | 408 |   71% |
| static roots (mem[], data, bss)          |  61 |   11% |
| other roots (R, region_owner's 256, ...) |  52 |    9% |
| unmark, mark, the rest                   | ~50 |    9% |

- cc65's free() walks its list: ~1,700 cycles a block. GC_OREUSE keeps
  the dead blocks on a list, gc_obj reuses one of the same length:
  closure-churn's GC 8.9 -> 5.7 s (-35%), its majors 492 -> 318 ms
- under sticky marks a minor scans every old block's words (~11 ms a
  block, a frame region each): 398 ms a minor against 281 a major
- open (Jonas): closures as their own spaghetti stack, enumerable
  (frames, region_owner, R records, blocks): retraced every minor, a
  block pinned only when a cell (not its own closure's) holds it
- the objects' version (Jonas, 2026-12-24, GC-DESIGN.md "Objects: a
  16 byte header block"): every collection counts on, a store into an
  object writes the count into its header, a minor scans only the old
  objects written since the last collection. closure-churn's minors
  scan every old block today; its dead ones are never written again.
  Needs the new header (9 bytes, the block at p & ~15)

## All the policies, measured

Run time against baser (the plain GC, GC_OREUSE), the same HEADROOM:

| test          | H   |  st5 | st6i | st6j | st7e |  st9 | st10 |
| ------------- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| gc-window     | H3  | -17% | -33% | -32% | -18% | -17% | -31% |
|               | H2  | -26% | -38% | -37% | -26% | -26% | -36% |
| gc-filter     | H3  |  +0% |  -9% |  -9% |  -1% | -10% |  -9% |
|               | H2  |  +1% | -15% | -15% |  -0% | -15% | -15% |
| gc-churn      | H3  | +15% |  +2% |  +2% | +17% | +11% | +11% |
|               | H2  | +30% | +12% | +15% | +27% | +19% | +16% |
| gc-strings    | H3  |  +6% | -36% | -35% |  +3% | -38% | -36% |
|               | H2  |  +7% | -36% | -38% |  +3% | -38% | -35% |
| gc-array      | H3  | +25% | -23% | -24% |  +4% | -26% | -27% |
|               | H2  | +28% | -27% | -30% |  +4% | -27% | -27% |
| closure-churn | H3  | +25% |  +2% |  +2% |  +2% |  +2% |  +2% |
|               | H2  | +24% |  +2% |  +2% |  +2% |  +2% |  +2% |

- st5, st7e: no growth cap (a dry minor: a major). st6i, st6j, st9,
  st10: the cap
- st5's closure-churn: no object rule yet (its old blocks piled up)

## Problems found, open

- churn at H2: +8% (the cursor over more marked cells, the barrier's
  tests). H3: -2%
- closure-churn: region_set's call (TODO.md: the regression)
- the roots are a minor's floor (~35 ms to 1.3 s): gc-array's root
  array; the asm GC could push a run of words and pop them in one call
- the worst pause is a major's, unchanged: the C GC's ~1,300 cycles a
  cell (the asm's ~170: GC-DESIGN.md plan B)
- tenuring at the first survival: a query caught in flight is old till
  a major. A second survival (a second bit) was not wanted: memory
- closures: the spaghetti-stack retrace (above)
- objects: the version byte (above), with the 16 byte header block
- the asm GC (ivm-lib.asm): done as an opt-in ("The asm GC"); its
  open items: TODO.md NEXTGC
- (gc 0) at a beat needs the program's help; a REPL's prompt, a key
  wait could do it themselves

## The variants

| name | the next collection a major when ...       |
| ---- | ------------------------------------------ |
| st   | after a minor: free < 1/4 of the cells     |
| st2  | after any: free < 1/4                      |
| st3  | st2, or the old objects doubled (+8)       |
| st4  | free < half the free after the last major  |
| st5  | never (only a minor that freed nothing)    |
| st6  | c < 4; minor +3, major c/2+1               |
| st6b | st6, failed (< a page) c = 0, minor +5     |
| st6c | st6b, failed = freed nothing               |
| st6d | st6c, failed only first after a major      |
| st6e | st6d, minor +9                             |
| st6f | st6d, T = 7                                |
| st6g | st6d, T = 9                                |
| st6h | st6d, dry minor adds a page, K a major     |
| st6i | st6d, dry minor adds a page, cap live + 2K |
| st6j | st6i, T = 7                                |
| st7  | st5, or a minor left < a page free         |
| st7b | st7 + after a failure wait 4 .. 64 majors  |
| st7c | st7b, failed = freed nothing               |
| st7d | st7c, failed only first after a major      |
| st7e | st7d, wait 2 .. 32                         |
| st8  | (proposed: the rate, ms measured)          |
| st9  | after a minor: predicted rate < R          |
| st10 | st6i, under c 50 the rate may veto         |

From st5 on: GC_OREUSE and st3's object rule. In the code (ivm-gc.c
"the policies"): st6i GC_POL_CNT, st9 GC_POL_RATE, st10 GC_POL_VETO,
st5 GC_POL_LAZY.
