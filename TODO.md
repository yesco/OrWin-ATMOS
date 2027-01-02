# OrWIN-ATMOS & MC

--- 

## STANDING: the nightly run's report, read at a session's start

./ptest-nightly runs the full ptest at 5 am (cron: 0 5 * * *, or
nohup ./ptest-nightly -at 5), into TMP/nightly/DATE (this clone's
TMP). A TMP/nightly/*/UNREAD there: before anything else
- read its status.txt (the code it ran, its time), analyze.txt
  (./ptest-analyze vs ptest.result)
- report it: the regressions first (breaks, diffs, bigger, slower),
  each with its cause (which commit), what got better
- ptest.out -> ptest.result at the next LGTM commit (its stamp must
  match the code: the run's tree had no edits, status.txt), never
  committed by itself
- rm the UNREAD

## NEXT: arm images small again (2026-12-30)

The output buffer (_opputchar, _opflush) cost every image bytes,
printing or not. ptest-host, arm-Or (hello -Oz: 345 B):

    test        before  buffer  2seg  now  cc65  oscar  clang.s
    test-empty     220     328   220  164   191    137      272
    test-hello     449     617   545  489   433    216      396

Done (now):
- exit's flush: _opexit (flush, exit), the JIT's exit only when the
  image has _opflush (ARM_EXIT); the startup's exit as before
- the buffer at the RW bss's end; one RWX PT_LOAD (-56 B)
- one write for all output (_opout), every print ends in _opputn
  (x1, x2); the print routines lose x1-x4 x8-x11 as the lib's other
  routines; putnum's digits backward on the stack
- -Oz: ivm-lib-arm-z.bin (OUT_DIRECT: a write each, 220 B of
  output code, was 356) and no cons inline; -Ob: the buffer (364 B,
  was 408), the default

Ideas:
- a ptest row arm-Oz (the sizes), a 6502 "fit" (jit -Oz) some day
- _gcoom exits through _opexit: a consing image always has _opflush
- puts-only images +8..+32 B (the buffered _opputn + _opputc, was
  _puts_loop + _opputchar)
- the headers: 120 B. The tiny-ELF overlaps aren't valid (the phdr
  at 56: p_flags in e_shnum, 0 without sections)

## NEXT: sql.bnf, the resumable query for real (2026-12-30)

SQL.md PLAN "The loops resume", prototyped by hand in
test-sql-prototype-block.c. One step at a time; each: ./ptest 'sql*'
'big-sql*' (25 tests, all backends + DuckDB), the outputs the same,
sizes / cycles vs the baseline run before step 1.

1. Every select its own function, called once from main: the exists'
   pattern (\`( \`m \f: \{ \r .. \} \z \`c \`) [\v]). The cost: a
   call and a frame. DONE (2026-12-30): the outputs the same (25
   tests, all backends); ivm +2..+53 B, arm-Or -24..+392 B; the
   JITs +20..+210 c (in, exists, timer, heavy-small: fewer: a
   prepare / a select returns 0 now, Q: ACC dead at the loop's exit,
   ? G -> zj, X had kept it). Found:
   - parse.c: an alt that failed after \`( \f: left the nesting
     open (nest_enter undid only a retry at the same place): main's
     Q went into the dangling function, -O dropped it, main fell into
     the entry stub: an endless loop. Fixed: state_rewind closes it
     (nest_save, per alt; nest_enter's retry loop gone).
     test-parse-nest.bug-pt (bug-pt.bnf; ptest: any EXT with an
     EXT.bnf runs as ./mc's)
   - the asm / fix VMs: +5..+35k c a test: not the calls (the VM's
     dispatch: +233 c for a call and its X), the startup: cc65's
     printf of the banner's counts (a digit more: ~1.1k, _ultoa),
     _blob_ready, _relocate a vector more
2. A mode arg: q(0) the inits (int's i = from, the csv's open), q(1)
   the loops; main calls q(0), then q(1). A loop's header only its
   test; the inner from's init after the outer step
3. The return word and a cap: return $01nn after cap rows, 0 at the
   end; main: while q(1) is not 0. Rows still printed in q. Verify
   the resume: a cap of 1 (every row a return, a call): all the tests
   the same. Then a real cap
4. The buffer action: the rows into a column chunk (a pointer table,
   a fixed width column each: SQL.md "Storage"), main prints them.
   Strings: copied in (the csv's line buffer is reused by the next
   read). OAQ rows (oaq.c) later: the first sort or stored table
5. Instances: a closure each (x 41 / y 42 / y 43, CALLS-DESIGN.md case
   8): first a Lisp test, two instances of one query apart
6. from (select ..): a virtual table, its leaf another instance
7. group by on sorted input: $80nn at a key change
## TODO: raxiss's samples (./ptest rax), what's left (2027-01-01)

DONE (2027-01-01): long (a word, a warning), void* as char*, a number
> 65535 (its low 16 bits, a warning), an initialized array in a
function (as static, a warning), a[i]++ -- += -= and *p++ = E
(statements), for steps op= and on another var, a term right of + -
(a + b * c: a temp), (int) casts on an operand, if .. break; else,
_modr16u _div16u (their compat.h's macros), *(char*)MEMPTR(a) read /
written; names starting with a type (interval: was int erval,
silently: a block tries a statement first); arm: a word array's
memset was a quarter (* 2 m: lsl #3). ptest: RAX_FIX 03 04 14, clang
links their _puts.c. 19 of 23
compile and run
Left:
- typedef struct [tag] { } name; (07): DONE plain typedef T name; (a
  var of an alias type: k x K X, I reads it as the type)
- prototypes (07 09): not yet (a call before the definition)
- 08: a comma in the for's test (I = i, (R = r) < 100)
- 00: prints sizeof(int) sizeof(long): theirs (gcc host) 4 8, ours 2
- 10 (pi): 32 bit long: right on arm (64), not on the 16 bit ones
- arm: the word size. DONE (2027-01-01): x 3 (XY_PTR), ACC += mem[a]
  words, each target its word (2; arm 8: add x0, x0, m, lsl #3): c.bnf's
  &p[i], p + i, p - i, p += E, p -= E, p-- on a word* (was << 1, E + E,
  J J: 2 bytes). 13 16 20 right on arm, and test-addr -incdec
  -fun-recurse-array (arm-Or diffs gone). p++ p += 1: H (arm 8 already).
  Left: a word memset, n * 2 then m: arm patched (* 2 m: lsl #3), as a
  user's memset(p, 0, n * 2) too (sizeof(int) 8 there: right). 6502:
  1-4% slower where p-- / p - E (0 - E then x 3)
- DONE (2027-01-02): (int) on a compare's side: the signed ops (\< \>,
  <= >= as > < ?), every target; a plain compare stays unsigned (our
  default word; a signed type i later: its compares the same). Not
  BLOB_SIGNED for all of C (Jonas: the 6502 and arm apart, explicit)
- int: for now an alias of the word (unsigned). Later perhaps signed
  (a type i), and a warning where int stays unsigned (the 6502)
- DONE: 6502 JIT w r @ ! with a const address (poke(k, v), MEMPTR(k)):
  absolute (RKA RKAH), was "JIT code reads a const from mem[]"

## LOW: a keyword as a name's start: intfoobar = 3 (2027-01-01)

A literal matches a prefix: int in interval = 5; was the declaration
int erval = 5 (silently: a new local, 0 printed); longest, words,
character the same. A block tries a declaration first (C=$V..$K), a
rule that returned isn't tried again. DONE: c.bnf's z, the end of a
word (\; for each letter, digit, _: nothing next can go on a name),
after each type name (I) and return. Left: the other keywords, where
a name could start with one and the rest still parse (struct if while
sizeof ...: mostly a ( or ; after them, so safe); a test of them

## TODO: ptest's interpreted rows, cached and cheaper (Jonas, 2026-12-30)

A full ptest runs mclisp sbcl-i ecl-i now: 1,266 -> 1,905 s (+50%).
mclisp 527 s of it (8 tests >= 30 s), sbcl-i 55, ecl-i 55.
- DONE (2026-12-30): PRECOMPUTED keyed by its inputs: its first line's
  "key", a sha1 of the test and cl-prelude.lisp (sbcl-i ecl-i) / repl.l
  read.l (mclisp). Another key: "stale" said, the test runs as any
  other (its limit) till --force again
- sbcl-i ecl-i cached in TMP while NAME.cl.lisp is the same (as sbcl
  ecl's TMP/*.ref, ref_key): not run again
- DONE (2026-12-30): PRECOMPUTED mclisp, all right: big-byte-sieve
  176 s, -typed 195 s, GOL-sparse-R-pm 44 s, big-lisp-cxr 18.6 s,
  big-lisp-sieve-strict 12.4 s (a full run: their 30 s limits gone)
- DONE (2026-12-30): cron (cronie, termux-services: sv-enable crond,
  sv status crond: a service since 2027-01-02): crontab -l,
  0 5 * * * ptest-nightly (PATH set: $PREFIX/bin). Android may sleep
  the phone: termux-wake-lock keeps it running
- DONE (2026-12-30): mclisp's CPU, the least of its output run's and
  more runs': 3 more under 2 s, 1 under 20 s, none above (527 s ->
  ~229 s in the full run's data). Measured (5 runs, a ptest beside):
  big-lisp-cxr 21 s +1.8%, big-lisp-sieve-strict 14 s +13.6%,
  gc-filter 0.19 s +24%, closure-churn 6 ms +109%

## TODO: mclisp's missing forms (2026-12-30)

Left:
- princ of a :char array (test-lisp.l: (princ buf) prints its index,
  20, not hi): its value is a number, as any. putz prints it (a
  string expected). A list of the char arrays (as strs) would print
  a number equal to one's index as text: small numbers, often
- test-lisp.l's (- (- 7) 1): -8 on arm (64 bits; arm arm-Or too)
- test-lisp-char.l: DONE (2027-01-01): the let's :char stored by s
  (44); a :char parameter not cut, by choice (advisory types): its
  .out 300 there

DONE (2026-12-30), test-lisp-colon -cons-many -cxr -labels
-nested-defun pass on mclisp (test-lisp.l: the two above left):
- pop; defarray with a list ('(2 3 5 7 11): its length, its values);
  nthcdr; strlen (a :char array's); flet (labels without itself in
  scope)
- the c*r of 3 and 4 letters: two setcodes groups, a = 0 d = 1, one
  prim clause each (cxr: the bits right to left), not 24
- a defun in a defun: its closure made in the a around it (sees and
  sets the outer's variables), not nil
- sbcl-i ecl-i: warnings at run time muffled (test-lisp-nested-defun:
  "WARNING: redefining ML::INNER1")
- test-lisp-safe-print.l test-lisp-safe-types.l: ";; ptest: no cl"

## TODO: the write barrier's cheap fixes (6502, 2026-12-30)

_opwb costs 132 cycles a number stored (the cycle table: below,
"the open GC items", B); ~44 of them its tests. Cheap first:

Done (2026-12-30): 1 and 2. zsim, the sticky lib, H3, against
HEAD's:

```
test               HEAD M   now M    run
gc-churn          128.21   126.61  -1.2%
gc-array          109.64   109.36  -0.3%
gc-strings         75.19    75.12  -0.1%
gc-filter         211.48   211.48     0
closure-churn      32.07    32.07     0
gc-window          78.33    79.77  +1.8%  (noise, below)
```

- the GC's trace (each collection's cells) the same as HEAD's on
  all but gc-window: the saving is the barrier's alone
- a number or nil: 132 -> 7 cycles (bit _opwbone; beq). A pending
  const number: no barrier at all
- a pointer: -14 cycles (php plp, ldy, _opwb's own pointer test
  gone; + the inline test's 6)
- the GC tests store pointers mostly: gc-churn's 105k stores, -1.6 M
  cycles: 14 a store
- no zero page byte holds a 1: _opwbone is absolute (4 cycles, 3
  bytes). 9 bytes a store site now (was 4): gc-churn +17 B
- gc-window: its schedule (minors / majors) moves with any layout
  change, the conservative roots (the stack's words, the code's
  addresses there) mark a cell or two more or less. Fix 2 alone
  (no inline test) gave 74.36 M (-5.1%), with it 79.77 M: the same
  barrier work, a different schedule. A test only for big changes
- later (Jonas): A X not even kept when ACC is dead after the
  store: a look ahead (the next op sets ACC without reading it: a
  load, a const), as r_live asks for slots
- found on the way (4. below): not scanning ptr1 .. tmp4 as roots
  (an experiment, not kept) gave gc-strings 75.12 -> 66.26 M (-12%),
  the same output; gc-window unchanged. Stale words there keep
  lists alive

3. the zp byte inline (.byte zp after the jsr): ~31 cycles to
   fetch through the return address
   - an entry per zp: only for fixed ones (tmp1: slot-set#'s
     third path); a slot's zp is any byte
   - or the JIT copies the pointer to tmp1 first (+6 a store)
4. the ptr clear: _opwb zeroes ptr1 ptr2 (the lib's scratch
   pointers) at its end, 14 cycles
   - why: the GC scans them as roots; a stale cell address left
     there by other lib code kept a dead list alive (gc-window
     102 -> 92 pages)
   - fix the cause: find the code that leaves them; or don't
     scan the lib's scratch where no routine keeps a value
     across a cons. Then no clear

The two barriers' worst cases (Jonas: eager marking spreads the
tracing out in time, but may mark what dies before the minor):
- eager's worst: test-lisp-gc-barrier-fresh.l. An old list of 300
  cells; each car set 4 times over to a fresh list of 6 that dies
  at the next store
- the logged one's worst: test-lisp-gc-barrier-spread.l. One fresh
  list stored into 1,000 distinct old cells a round, then garbage
- both: sbcl's output the same as the .out

Measured (2026-12-30), cc65 ./ivm (./gc-bench, H3, GC_OREUSE):

```
test     GC         maj  min  GC s  run s
fresh    plain      479    0  1240   1651
fresh    sticky     239  114   639   1162
spread   plain       79    0   118    284
spread   sticky      15   79    35    266
```

- fresh, sticky: a minor finds every cell old (GC_TRACE: 2,460 of
  2,460 marked, each fresh list promoted at its store), frees
  nothing, a major follows. Still -30% against the plain GC: the
  majors are as costly, half as many
- spread, sticky: cheap, as expected (the first store marks the
  list, the rest find it marked)
- zsim (the JIT, the sticky lib, HEAD): fresh 126.4 M cycles,
  spread 36.5 M
- next: the logged barrier, a C prototype in ivm-gc.c first
  (gc_store's GC_STICKY path), then compare on both tests. Its log
  size, overflow rule: Jonas's design

## TODO: ivm-asm's closure blocks, never freed (2026-12-30)

ivm-asm (the asm VM) has no GC objects: a closure block is
calloc'd (ivm.c clo_block, no GC_ON), never freed.

- reused only within one activation (one call of the function):
  the closures it makes share one block (region_owner), a copy
  of its frame
- the next call: a new block; XY_CLOCOPY: a new one always
- it leaks: a block a call that makes closures, never reused
- reuse needs to know a block is dead (a closure may hold it):
  that's the GC's job, so reuse = free here
- Jonas: the shared block is an ordinary GC object, special only
  in being shared: each closure is (vector . block), so marking
  the closures marks their block; none reaches it: dead, reused
- the next call can't know the old block is free: only the
  mark can (./ivm, zsim, arm do this already)
- so a program making closures in a loop grows without end:
  test-lisp-closure-churn.l runs out of memory (HEAD too)
- the plan: "NEXT: ivm-asm's closure blocks as GC objects"
  (below): the lib's objects (gcobj, kind CLO) in the VM too

## NEXTGC: the open GC items, A - E (2026-12-30)

All the GC's open work in one place (was "NEXTGC: sticky marks
beyond the C GC", Jonas 2026-12-23, and its "Smaller" list).

Done: the asm GC's sticky marks, an opt-in (2026-12-24):
- MKLIB_DEFINES="GC_HEADROOM=3 GC_STICKY=1" ./mklib
- the JIT's barrier (_opwb) only with such a lib
- details: GC-POLICY.md "The asm GC"
- zsim: gc-array -51%, gc-strings -46%, gc-window -26%
- zsim: gc-filter -5%, gc-churn +12%, closure-churn +3%

Done: arm's cons inline (34e0e4b): GC-DESIGN.md "Speed log".

The GC's share on arm now (-G, wall time, the best of 3), and
the competition (ptest.result; ghc for .hs, sbcl for .l):

```
test                    run ms  GC ms  share  ghc ms  sbcl ms
big-hs-sieve-strict      242.7  22.54   9.3%    83.2       -
big-lisp-sieve-strict    261.0  26.21  10.0%       -   503.1
big-man-or-boy            51.5   6.39  12.4%       -    46.5
lisp-gc-filter-beat        6.6   3.23  48.9%       -    20.3
lisp-gc-window             2.1   0.40  19.4%       -    20.5
lisp-gc-churn              3.3   0.25   7.6%       -    27.8
```

- ghc: 2.9x faster than us on the sieve
- sbcl's small tests: its ~20 ms start in them

Closure blocks, reused or not (GC-DESIGN.md's targets table):
- ./ivm (cc65): GC objects, swept, dead ones reused (OREUSE)
- host, zsim, arm: GC objects, swept, a free list (by len)
- ivm-asm: calloc'd, never freed ("ivm-asm's closure blocks as
  GC objects", below)
- ivm-fix: calloc'd, no GC; jit / zit (the sim): no GC

### A. closures in a minor collection (C GC, 6502 lib)

- today a minor scans every old closure block's words
- closure-churn (6502): minors 398 ms, majors 281: minors cost
  more than majors
- the plan (Jonas): closures get their own spaghetti stack,
  enumerable (frames, region_owner, R records, the blocks)
- it's retraced every minor
- a block pinned only when a cell holds it (not its own closure)
- needs: a written design, reviewed before building

### B. sticky marks on arm (NEXTGC's step 3)

- arm has majors only; the 6502's numbers above are the hope
- needs a barrier in the arm JIT (setcar, setcdr, slot-set#)
- the barrier's cost is the open question (the 6502's, below)

The 6502's _opwb before the cheap fixes (now: 7 a number, a
pointer -14), a number stored:

```
cycles  what                                  step
     6  jsr _opwb (the JIT's), .byte zp
    15  php; sta wbsa; stx wbsx; sty wbsy     save A X Y P
    12  tsx; inc $0102,x; bne                 skip the zp byte
    19  ldy/lda the return addr; lda (zp04),y read the zp byte
    20  (Y & ~1) + the zp pointer: lo, page   the word's addr
    24  cmp gcfirst, heap; lda (zp04),y; lsr  a cons page? ptr?
    14  sta ptr1 ptr1+1 ptr2 ptr2+1 (0)       clear lib roots
    22  lda wbsa; ldx; ldy; plp; rts          restore, return
   132  a number stored
  +43   a pointer into a young cell (its mark bit read): ~175
```

- the barrier's own tests: ~44 of the 132
- overhead: registers ~37, the inline byte ~31, the ptr clear 14,
  jsr / rts 12
- cheaper: "TODO: the write barrier's cheap fixes" (the top)
- Jonas: a store into an old cell only logs the cell (a small
  buffer, no tracing); the next minor takes the logged cells' car
  and cdr as roots; the buffer full: a major (or trace then)
- with the log: a value dead before the minor is never marked;
  the store costs a test and an index

### C. man-or-boy's GC on arm (12.4%)

- its allocations are closures: GC objects
- the object path: gc_obj, the sweep, the free list
- the free list: one list, a linear walk for the same len (no
  buckets): ivm-gc.c gc_obj, ivm-lib.asm gcobj, arm _gcobj
- ideas for later (Jonas, 2026-12-30), not now:
  - two links a free block: the next of its size, the next size
    (only the same size searched; taking from a chain's middle
    then relinks the other link)
  - simpler: sizes rounded up to classes (16 B multiples): more
    blocks fit a request, more reuse
  - arm: objects are 16 aligned already (a start bit per 16 B):
    classes nearly free
  - Jonas: 16 B blocks are fine for closures, the 6502's too
- mcprof (2026-12-30): the allocation, not the mark. 10 runs,
  -u 50, 7,691 samples, the pcs mapped to the lib's labels:

```
share  where
29.5%  the program's code
23.1%  _gcobj (the objects' allocation)
15.0%  _opcloout (closures, no GC)
10.1%  _oprcin (closures, no GC)
 7.2%  _gcsweep
 4.3%  _gctake (cons's)
 3.0%  _opcloin
 2.5%  _opclomake
 2.2%  _gcscan
 1.3%  _consput _gcmark _gcmarko _gcowords
```

- _gcobj's 23%: 12% one store, the bump path's first write into
  fresh memory: page faults (3,650 minor faults a run, 14.6 MB;
  print 42: 9)
- 6%: the free list's first block's header read (a cache miss).
  One closure size only (b's): the walk stops at the first block,
  so buckets wouldn't help here
- why fresh memory: the objects aren't in the budget. It doubles
  each collection (pages 1 .. 512), the objects with it: -G's
  o585/77870, 585 live of 77,870 (the free list reused, then the
  bump goes on)
- the sweep: all 77,870 objects for 585 live
- for A's design: the objects grow with the cons budget, nothing
  else bounds them; the sweep walks every object, dead or not
- Jonas: the cons budget's growth probably shouldn't grow the
  objects. The objects' own count (or bytes) as a trigger: the
  dead reused before a bump (no fresh pages, a warm free list), a
  smaller sweep. A minor matters little here (the mark ~3%, 585
  live: a major is cheap too); it does where the live set is big
  (A, closure-churn)
- the 12% page faults: bound the bump (Jonas: 8 - 16x, or 1 MB
  then 100 K steps; a suggestion). Claude's numbers: a collection
  when the bytes bumped since the last one pass max(8 x the live
  objects' bytes, 256 K: ~a phone's L2, the free list stays warm).
  man-or-boy: ~585 live, a few thousand objects a sweep, not 77k
- done (2026-12-30), arm only (Jonas: ivm-gc.c's memories bound it
  already): the bump limit, max(2 x the live bytes, 16 K).
  man-or-boy -13 - 15%, faults 3,856 -> 790. GC-POLICY.md "The
  platforms"

### D. gc-filter-beat's GC on arm (48.9%)

- 104 collections in 6.6 ms
- first: are they the program's own (gc x) beats? Then that's
  the test's point, not a cost to cut

### E. the 6502 sticky marks' leftovers

- gc-churn +12%: the GC 25% cheaper, the run +28 M cycles
- of those: half the barrier (~130 cycles a store, 105k stores)
- the other half not pinned down (cons over more marked cells?)
- _opwb clears ptr1 ptr2 (lib scratch, scanned as roots): stale
  cell addresses there kept dead lists (gc-window 102 -> 92
  pages). Find what leaves them; or don't scan the lib's scratch
  where no routine keeps a value across a cons
- the JIT on the 6502 (ivm-jit.sim, cc65): no barrier yet (only
  the host's image writer emits it): a sticky lib only for host
  images
- the asm VMs (ivm-asm): still ivm.c's old block cons, no GC
- the roots: push a run of words (16), one call pops and marks
  them, not a call a word
- REGRESSION closure-churn: region_hi (region_owner scanned only
  up to its highest slot) takes ~44 ms off every collection, but
  the run grows: base H3 232,636,489 -> 234,471,777 cycles (+1.8
  M, +0.8%) while its GC 5,731 -> 4,948 ms
- likely region_set's call (a function since region_hi), now on
  every region switch of the closure path (clo_call, slice_back:
  6 sites)
- try: region_set as a macro (an inline compare), or bump
  region_hi only where a region is entered first
- reproduce: ./gc-bench rh "-DGC_OREUSE" 3 -- closure-churn, then
  grep cycles TMP/gc/closure-churn.rh.3.log, against the same at
  40d2de0 (before region_hi; a worktree in TMP/)
- (gc 0) by itself at a beat: readline (a line typed: a major can
  wait), a key wait (a minor: a major takes seconds)
- an object's type could say "no words to scan" beyond GC_K_RAW
  (buffers, byte arrays by type)
- GC_STICKY on by default for the cc65 VMs (Jonas): after the
  barrier and roots fixes are measured

## TODO: arm output buffered, a line at a time (2026-12-29)

Every print on arm is a write syscall (ivm-lib-arm.asm _opputchar,
_opputs ...). GOL (test-lisp-GOL-sparse-R-pm.l) prints 981,336
chars, 12,462 lines: user 0.34 s, sys 1.46 s (to a file). mcprof:
69 - 85% of its samples right after the write's svc. clang, sbcl
buffer theirs: our print-heavy arm rows measure the kernel.

- arm: a hardcoded line buffer, 256 chars, in the lib's RW (or
  x20's state): flushed at a newline, when full, at fflush,
  before a read (getchar, readline: a prompt shows), at exit
  (_ivmlib_exit and the error exits: _gcoom's 255, a signal's?)
- not configurable yet. Later: the x y z ops call one slot with
  different counts of arguments (an "overloaded" function,
  defaults): setvbuf / an fopen'd file's mode could ride on that
- 6502: not the same question (a conio putchar, no syscall); its
  own variant later
- check: GOL's arm row sys ~0, the outputs as before (ptest-host)

## TODO: profiling per bytecode offset, source lines (2026-12-25)

Where a program's ops go, for any language (they all compile to
IVM): the host VM counts, a listing shows them.

1. ivm-count per offset: COUNT() (ivm.c) sees each op, count its
   offset too. The report: the .ivm listing (ivm-print) with a count
   on each op, the total per function (the vectors, .sym names), per
   source line (2.)
2. source lines in the .sym: each op gets the line being parsed
   when it was emitted (parse.x writes them). The optimizer's moves
   carry them: gen_pack and the peephole remap offsets already (the
   jumps), a line table rides along; merged ops (L + S into U) take
   the first's line; moved code (code marks, a for's step after its
   body) keeps the line it was parsed at
3. (later) real cost: the 6502 cycles per address (cpu6502.c,
   drv.c) summed per bytecode op (the JIT's map); arm: a sampling
   profiler (jit-arm -P, setitimer + SIGPROF in the lib, the pc
   mapped back). For now mcprof.x PROG: ptrace samples the pc
   (simpleperf needs adb's perf_harden), llvm-objdump shows it
   - its pcs are bare addresses: read by hand in llvm-objdump
   - next: jit-arm writes PROG.x.sym (Jonas): each function's
     address range, its name (the .sym's), the bytecode offset
     an address came from; the lib's routines by name
   - then mcprof names them: a function's share, a lib routine's

Why: the byte-sieve .hs is 1.6 x the .l on arm and only 14% of it
was the call per element (HASKELL.md STUArray); the list sieve's
GC is 5% (jit-arm -G), the rest is not located.

Progress (2026-12-26): the list sieve's asm read by hand instead:
big-hs-sieve-strict arm-Or 352,855 -> 310,070 us (-12.1%), what's
left: HASKELL.md "arm: the drops loop".

## DONE: grammar message constants, %x=text (Jonas, 2026-12-26)

A message once in the .bnf (a line %x=text), said by \"E:%x" (W I):
c.bnf's 16 SIGNED compare, 13 precedence, 10 struct pointer uses are
%s %p %a now, c.bnf.bin 12,598 -> 11,338 B. The kind stays at the use:
parse.sim (no lookup, no texts in its .bin) still counts the error,
prints "error: %p". parse.x looks it up (BNF_MSG, the .bnf's text).
bnf2bin.x / parse.x stop on a %x used, not defined. PARSE.INSTRUCTIONS.

## TODO: hs.bnf's messages as %x= (2026-12-26)

hs.bnf has 4 \", two texts each twice (lines 152-155, rule F's `div`
`mod`): %d and %m lines, the uses \"W:%d" \"W:%m":

```
%d=div: truncates (quot), Haskell's floors (negative operands differ)
%m=mod: as rem, Haskell's takes the divisor's sign (negative operands differ)
```

hs.bnf is host only (no .bin): its text, not bytes. The other
grammars (l p b sql tpi panda) have no \" yet; c.bnf's once-used ones
stay as they are

## TODO: a leaf's parameters alias the caller's slots (2026-12-26)

A call down to a leaf (it calls nothing) copies each argument
into the callee's parameter slot, then the callee often copies it
again. test-byte-sieve-prime.hs, foldM's body calling step (its
.ivm, ivm-print.x):

```
006e  L27 S04 L26 S05 L2a S06 L2b $7f (01)  sieve -> step
0003  <03> :21 S08 [0408 S07                step: copies again
```

On arm -Or, both sides' slots are registers: a mov each, every
element (8190 x 10). Inlining step by hand (-inlined.hs) gave
arm-Or -12%, zsim -14%: what it removed is these copies and the
call.

The idea: static frames already give each function its own slots;
give a leaf's parameter the caller's slot (the same register
on arm, the same zero page byte on the 6502) when
- the leaf never writes that parameter (flags, n: read only), and
- each call site passes it from the same slot (one caller: easy;
  more callers: only if they all agree)
Then the L x S p pair goes away, in the bytecode (gen_pack's slot
assignment), so every backend gets it, not only arm's registers.
A parameter the leaf writes (a counter) still copies.

## TODO: Lisp's list sieve 12% slower than Haskell's (2026-12-26)

test-big-lisp-sieve-strict.l is big-hs-sieve-strict.hs function
for function: arm-Or 350,833 us against 310,070 (3,066 B /
3,378 B, 149 / 189 BC: Lisp's code smaller, slower). Likely:
l.bnf has no #typed (car / cdr keep the SAFE number / t tests),
and `null` may not get the ? zj -> cbnz fusion (hs's case: S t
??G). Diff the two drops loops on arm (jit-arm, the .s) and the
bytecode, see which fits Lisp: SAFE tests only where a type can
be wrong (a cdr of a cons just tested non-nil can't be).

Also there: sbcl-i FAILED: "TIMEOUT after 30 s" (ptest's limit;
ecl-i took 24.5 s, mclisp 13.6 s). Run once by hand (2026-12-26):
1,599.7 s, right (1899): 118 x mclisp, sb-eval is that slow. Kept
as test-big-lisp-sieve-strict.l.PRECOMPUTED.sbcl-i.out: ptest reads
it, --force=sbcl-i reruns it (ptest's header). Left: ecl-i (24.5 s)
close to the 30 s limit (a .maxtime, or precompute it too);
--target=VARIANT (run only those): to do.

## TODO: long jumps, goto etc (2026-12-26)

The jumps are one byte (B back, G _ forward, a break / continue):
a loop body, an if's branch, a function over 255 bytes doesn't
compile ("jump too far"). Needs a long form: a 2 byte offset (an
op or a variant: which letter, Jonas), or a chain (a B onto a B),
and the JITs' rules for it. A goto (C, BCPL) is one of them.

Needs it: test-big-sql-TPC-h-lineitem-aggr.sql (16 cols: their
reads alone make the row loop too long; after it: | , the header,
decimals). The TPC-H q1 q6 q15 tests too, then.

## TODO: sql.bnf DECIMAL(x,y) as a scaled int (2026-12-26)

Consider DECIMAL(x,y) a scaled int: the value times 10^y (TPC-H's
decimal(15,2): cents), so 17.00 is 1700, + - compares as ints.
- csv_read: a number's digits after its . read as y of them (pad /
  cut), the . dropped
- * and /: the scale fixed (a * b / 10^y, a * 10^y / b)
- print: the . put back y digits from the right
- avg: sum // count on the scaled value, truncated to y digits
  (25.53, not 25); ptest's DuckDB avg the same, then Q1's .out
- the limits, sign included (DuckDB stores width <= 4 in int16, <= 9
  int32, <= 18 int64, <= 38 int128):
    arm, 64 bit      18 digits: 10^18 < 2^62 (also with a tag bit);
                     TPC-H's (15,2) is 50 bits
    6502, 16 bit     4 digits, "small" decimals: (4,2) 99.99, (4,1)
                     999.9; signed 15 bits (+-16383 if doubled)
    more             an error at the csv's read (or a 32 bit later)
Now: decimal is a type name only (sql.bnf ignores it, ptest gives
DuckDB DECIMAL(15,2)); test-big-sql-TPC-h-lineitem-q1 DIFFERS on
DuckDB's avg columns till then.

## NEXT: parse.sim doesn't fit, 228 B over (2026-12-25)

The 6502's compiler (make parse.sim, cl65 -t sim6502) fails: "Segment
'BSS' overflows memory area 'MAIN' by 228 bytes". make mc stops there
(ptest-host still passes: it uses the host's parse.x).
- 140 B at 94eed99 (\`- \`=: let, let*), built at 17225aa; the
  commits between: 94eed99 045ada5 454e563 78aa325
- +24 B 401c942 (gen_pool_rewind: a call, not inline)
- +64 B e4ca03f (CK_MUT's plumbing: ia_char; the dedup itself is
  host only, BIN_BYTES)

To do: win the bytes back, then keep it built (ptest-host could build
parse.sim, a size line: a regression seen at once). Measure per
function: cl65 -l parse.lst, the .proc .. .endproc offsets

## NEXT: ivm-asm's heap scan out, its roots by name (2026-12-25)

ivm-asm's gcroots scans cc65's whole heap (__heaporg .. __heapptr), a
word at every byte offset: a garbage collector that keeps garbage. A
free cell's stale car / cdr hit there is marked and followed, its
dead list kept: gc-array ~3,600 dead cells, gc-churn ~560; ~100 ms of
a ~380 ms collection, growing with the heap. No reason but a shortcut
(78aa325): the reference (./ivm, ivm.c gc_roots) never scans malloc's
heap, it names its roots:

- gc_static's ranges, by slot: the data's word arrays (from dataw),
  mem[] (ivm-asm: the slices, by slot already), the bss's word arrays
  (gc_bssw .. gc_bsse)
- ACC (ivm-asm: _ivm_acc, JT, regbank: done)
- the R records: recurse_stack, each record's words, its owner
- region_owner[], up to region_hi
- intern's anchor chain (the atoms' values)

ivm.c has them only under GC_ON: under IVM_LIBGC too, the lib's
gcroots calls them (or reads gc_static's table), the heap scan goes.
GC-DESIGN.md "Where everything lives" (the CAPS in ivm-asm's column),
"NEXT: ivm-asm's roots outside the process" below. With the closure
blocks as GC objects ("closure blocks as GC objects" below).

## NEXT: sql.bnf, the where's tests in passes (2026-12-23)

In: rule A (each and-group) parses its tests 5 times (\`> \`<), a
pass emits its kind, \`_ (state_rewind(REWIND_GEN)) drops the rest:
- G the = of numbers (col = const, math =), H col = 'str', I T's
  > < >= <=, K the <> (2026-12-23), J the rest (not, ( ), exists,
  in). test-sql-where-order

test-big-sql-heavy, arm-Or, the where in the worst order: 238 ms,
now 145; the best order 141.

K: test-big-sql-ne, two <> written before a > and a < (16M rows,
arm-Or): 207 ms -> 74 ms, the best order (test-big-sql-ne-best) 74.
Tiny tests lose a few ops (test-sql ivm +5, zsim +45 cyc; test-sql-
ops ivm +7, zsim +31): on their few rows the <> is the selective one.
The pass more leaked the pool more: test-sql-backslash +14 B data, +6
consts; test-sql-expr +2 B, +1. Fixed by:

The pool (2026-12-24): a failed alt, \`_, give back the data and the
consts they added (parse.c pool_rewind; alt_mark saves data_len,
nconst). Kept: all if the bss's end marker is among them, the atoms'
chain cut. ptest-host: 387 images smaller, none bigger, outputs the
same: most -2 B (a failed alt's pad), test-sql-where-order -321 B,
backslash -82 (below the 4 passes' 329 B: 274), test-pascal.p -68,
test-string -54, test-pointers.p -38, test-byte-sieve-prime.p -29.
ivm-gen.c data_words_at: the words at 0 only behind a pad word (0
ends the reloc walk; test-compare-signed's -O arrays had lived on a
failed alt's pad), no words: not past the data's end (the asm GC's
gcr2n wrapped: 64K of roots)

Next:
- test-sql-fixme-temps: q's pass 1 temps stay; gen_pack keeps slots
  no code reads (squeeze the unread temps). Do it BEFORE the asm GC:
  frame sizes change everywhere, the GC's roots (2026-12-23)
- the or's groups: the likely true and cheap first (not done)

## TODO: the 6502 GC's stats line behind a switch (2026-12-22)

ivm-lib.asm's gccollect always prints "[GCms27o3/120c+1/3@42]": every
image that conses links _opclock and the print block (a few hundred
bytes). In ivm-gc.c it is GC_STATS. The same switch for the asm (an
image without it: no _opclock, no print). To decide: when it's on
(ptest cuts the [GC] lines out of the outputs, the GC tests read them).

## TODO: the lib's hot loops off page crossings by order, not padding (2026-12-23)

A loop branch that crosses a page costs +1 c per turn. Today it moves
with whatever grew in front: _opclocku put ivm-fixed's _opmul loop
across a page (+1 c per turn), and took ivm-asm's _opdiv byte loop
off one. Padding fixes one build and costs bytes; the order of the
routines inside a cut mostly doesn't matter, so it's a packing
problem:

- the hot loops: print num, print string, memcpy, memset, mul, div
- per build (ivm.sim, ivm-asm, ivm-fixed, the images): pick an order
  where no hot loop's branch crosses a page
- what binds the order: fall-throughs into the next routine, the
  cuts (a unit stays inside its cut), short branches' reach
- ld65 already warns (the page-crossing check): the tool can try
  orders until the warnings are gone, or a few bytes of slack go
  between cold routines, never inside a hot one

## NEXT: the GC's roots are the processes' structs (Jonas, 2026-12-20)

ivm.c and ivm-asm are VMs for many processes; a process's persistent
data lie in its struct: those are the GC's roots.

Today:
- Process (ivm.c): ProcessHead (hdr ipc fp mem acc) and its mem[].
  run_ivm copies the head to the global zp while it runs, back after;
  ivm-asm keeps them in the zero page (_ivm_ipc _ivm_fp _ivm_acc)
- per process, but in globals: recurse_stack (the R records),
  region_owner[] (the closures' blocks), the atoms' anchor
- ivm-asm: ivm-lib.asm's GC (IVM_LIBGC, 2026-12-24): op_c calls
  _opcons, C's conses (clo_op) _ivm_cons; the pages off cc65 malloc's
  ceiling (gcvmpage, as ivm-gc.c's). Its roots one VM's, conservative
  (gcroots: acc JT regbank, both stacks, the slices, cc65's whole
  heap). See
  "NEXT: ivm-asm's roots outside the process" below
- ivm-fix: still the old block cons (no GC): gc-churn DIFFERS there

The plan:
1. a list of the live processes: Nevm adds one, freeing it removes it
2. all of a process's persistent data in its struct: the R records'
   head (the call records' TODO: "a switch swaps its head"),
   region_owner[]. The atoms' anchor: the loaded image's (shared by
   its processes), one an image
3. the roots, the structs: at a collection the running process's
   registers written back first (as run_ivm's end); then each
   process: its struct by slot (the head's words, mem[]), its R chain
   from its head, its regions' owners. No more gc_static(mem), no
   separate ACC root
4. ivm-gc.c / ivm.c first (the reference: cc65 ./ivm, the host), then
   ivm-asm with ivm-lib.asm's GC: the struct's offsets for the asm
   (an .inc), op_c calls _opcons, the GC section built for IVM_VM
   (the last two done 2026-12-24, its roots by place: below)

Decided for ivm-asm (Jonas, 2026-12-24):
- the pages: off cc65 malloc's ceiling, as ivm-gc.c (done: gcvmpage)
- one VM for now, but not assumed. Maybe each process its own pages
- the collection atomic for now. Later piecemeal: a cons that finds
  no cell sets a flag, the VM yields; when it runs again a slice of
  GC (max 4 ms), then it yields again. Needs a restartable cons (op_c
  again after the yield); a cons deep in C (clo_op) can't yield

## NEXT: ivm-asm's roots outside the process (2026-12-24)

ivm-asm's GC (gcroots, IVM_VM) finds its roots by place, not by the
process: what's not in the struct today, the plumbing missing for
many VMs (or a GC of one process's pages):

- the registers: the zero page (_ivm_ipc _ivm_acc _ivm_par ..), the
  running VM's only. ProcessHead has hdr ipc fp mem acc, written back
  only at run_ivm's end (gcroots: _ivm_acc, JT, cc65's regbank)
- the slots: slice_lo[] slice_hi[], one pair of globals (pivot copies
  mem[] in, unpivot back): the running VM's. Each VM its own planes,
  or a switch swaps them
- the R records: recurse_stack, a global head (C malloc'd records)
- region_owner[]: a global, 256 words (the closures' blocks). No root
  today (its blocks are malloc's), one once blocks are GC objects
- intern's symbols: the lib's malloc block (_ivmlib_heap heapend,
  globals; ivm_lisplib a new 1K block when full), shared. The atoms'
  anchor: the image's (gcanchor unused in a VM: the heap scan)
- everything malloc'd: cc65's heap, every byte offset (the image, the
  bss, the records, the closure blocks, the symbols). Right for any
  number of VMs, but every byte a root: false hits, and its cost grows
  with the heap. gc-churn: ~100 ms of a ~380 ms collection, ~560 dead
  cells kept (GC-DESIGN.md "B"). By name instead, from each
  process's struct

The C stack and the stack page: a cooperative switch is between ops,
nothing of the other VMs there.

## NEXT: ivm-asm's closure blocks as GC objects (2026-12-24)

A closure is a cons (vector . block), the block a copy of the outer
function's frame (ivm.c clo_block). ./ivm (GC_ON): an ivm-gc.c object
(GC_K_CLO), collected. ./ivm-asm: calloc'd, never freed. A region
reuses its current block (region_owner), XY_CLOCOPY always a new one:
test-lisp-closure-churn.l out of memory (HEAD too). The lib GC marks
the cons, its cdr no cons page: the block's slots are kept only by
the heap scan. GC-DESIGN.md "B" step 2. The others' blocks are GC
objects already: ./ivm (gc_obj), zsim (_opclomake: gcobj), arm
(_gcobj); ivm-asm leaves the object code out.

- the blocks the lib's objects (gcobj, kind CLO; its slots words): the
  object code back in the VM (.ifndef IVM_VM today: gcobj .. gcsweep,
  _opgc, gcslots, -528 B)
- region_owner[] and the R records' owner a root then (by name)
- the VM's stack BE scan back if one is staged pha lo / pha hi
  (GC-DESIGN.md "NEXT: ivm-asm's roots, the zero page and the heap
  scan")

## NEXT: the GC after the backport (2026-12-20, 8b5495b)

ivm-gc.c has the asm GC's algorithm now (GC-DESIGN.md "Backported to
ivm-gc.c"), but a live cell still costs ~8x the asm's on the 6502
(gc-churn: C 1,402 - 1,457 cycles, asm 169 - 202; "The C against the
asm"). In order, best first:

1. the C's overhead, one change at a time, each measured on gc-churn
   (cyc/cell, ivm.sim's bytes). The doc's list of where it goes is
   from the code, not measured:
   - gw() inline in mark_word (a read, no call)
   - region_owner's 256 slots: only up to the highest one in use
   - one counter, not two (gc_nlive, gc_nmarked: both 16-bit)
   - gc_sp and the word in cc65's register space
2. the roots: fewer bytes scanned (the asm's and the C's alike)
   - the static atoms by their chain, not the data's every byte
   - :char arrays skipped (no values in them)
   - gc-bytes: the byte array is 38% of a collection
3. ivm-lib.asm's GC for the cc65 VMs (GC-DESIGN.md "B", plan B):
   ~8x on a collection, much bigger work. 1 first: how much of the gap
   C closes alone
4. arm (ivm-lib-arm.asm): its marks still by k, the only port off the
   reference there. The slot marks, the phantoms (252 - 255 already)
5. small ones:
   - ptest-host.result: test-lisp-gc-bytes.l pc-O0 FIXED (the slot
     scan), refresh it
   - GC-DESIGN.md's ports table: "GC_STRESS: none" for ivm-gc.c is
     stale (gc_cons has it). A GC_STRESS=1 host run over the lisp
     tests: an extra check of the new mark
6. HEADROOM's growth rule (Jonas, OPEN): meant to grow on the
   increase of the live cells, not on their count

## NEXT: call_check skips the function's own params (2026-12-19)

call_check (parse.c) is the straddle guard: a store into another
function i's param slots (its base + 4 on), not followed by a call of
i, means args staged for i while something else runs (f(x, g(y)): x
in f's frame while g runs). Then i gets fexcl: its own cells, -O
doesn't share them.

It skips i == v (the callee being called now), not i == last_func_vec
(the function being compiled). A function storing its own params
looks like args staged for itself, a call that never comes:

- repl.l's prim: (decf j) on its own first param, 40 times. prim
  becomes exclusive, its band above everything: slots 62..75, not
  11..24 (shared over shr shl, what it calls)
- ev: the same ((setq e ..) in its tail loop), no cost: exclusive
  already (the tail proxy is in its frame)
- ./mclisp: 158 -> 145 of 254 slots (LISP.md)

The fix (tried in a copy, test-repl.in the same output; not in):

    if (i == v || i == last_func_vec || i == recurse_vec || fexcl[i]) continue;

A self call staging its own args is R's (call_save, call_unstage),
not call_check's. TODO:
- the fix, and a test: a function writing its own param, then
  calling another: -v frame line not exclusive, the slots fewer
- ptest the straddle tests (test-fun-straddle*, test-lisp-msort.l)
  and the Lisp ones: nothing worse

## NEXT: a grammar's flags in its .bin (2026-12-24)

A grammar's flags are read from its text only (bnf2bin.c
load_bnf_text, under BNF_TEXT: the host's parse.x). X.bnf.bin, what
the 6502's parse.sim loads, doesn't carry them:

- `#tagged` (l.bnf SAFE): numbers n << 1, the atoms' anchor,
  BLOB_SAFE
- `#signed` (l.bnf, sql.bnf): BLOB_SIGNED
- `#arity` (hs.bnf): calls by the callee's parameter count
  (HASKELL.md "parse.c: #arity")

What the .bin has: the comment styles (b[7], from BNF_HDR) and
id_chars (`#i=`, b + 8). Its block's first 6 bytes are unused (the
header's comment says so): room for a flags byte.

So today Lisp (SAFE) and Haskell compile on the host only; only
c.bnf.bin is built and loaded on the 6502. The parse.c code that
reads the flags is under `#ifdef BNF_TEXT` (cc65 doesn't see it).

To do:
1. bnf2bin.c: write the flags into the header (one byte, a bit
   each), bnf_use reads them back
2. parse.c: the flag uses out of `#ifdef BNF_TEXT` (their bytes on
   cc65: measure)
3. `#if NAME` is decided when the .bin is built: a SAFE l.bnf is
   its own .bin (l-safe.bnf.bin?), as -DSAFE picks it today
4. then l.bnf.bin, hs.bnf.bin on parse.sim, a test each


## HANDOVER (2026-12-19): where it stands, what's next

Done (1f1add1, 915e983): parse.c call_unstage (a self R in a plain
call's args: test-fun-straddle-recurse.c .l, test-lisp-msort.l); l.bnf
#signed (arm Lisp signed, 64 bits); ./mclisp -O, -tarm (default on
arm) -thost -tsim6502 -tatmos, FOO.l's main is FOO-main ((main) too,
one file); ./mclc (compile -DSAFE -O, run, diff / save the .out);
ptest test-NAME.EXT.out; test-lisp-GOL-sparse-R-pm.l (main 10
generations, run 200); test-lisp-funcall-mutual.l (known bug).

Open, seen at the end:
- ./ptest lisp-GOL-sparse-R-pm.l seems to wait (input?). Its mclisp
  row (the arm REPL, interpreted) is 0.4 s and gets (main); look at
  which backend hangs: ./ptest -v -v, TMP/ptest.log. zsim: the 6502
  stack (merge-lists ~41 deep). A test-NAME.maxtime may be needed
- "(main) doesn't work" in ./mclisp test-lisp-GOL-sparse-R-pm.l (the
  user's), (run) does: not reproduced (echo '(main)' | ./mclisp
  test-lisp-GOL-sparse-R-pm.l: 11 generations). FOO-main: mclisp's
  sed + the main binding (TMP/mclisp-bind.l)
- ./mclisp -e '(main)': forms from the command line (no stdin, no
  prompt): runnable the same on every -t, by scripts and ptest
- %mclisp: "collect-next: 5 args": compiled in, only not callable
  from the REPL (callc passes 4)

## NEXT: dynamic calls save the callee's frame

funcall / apply / a function in a variable (e f, y 42) can re-enter a
running function: its one static frame, nothing saves it (R does, for
a direct self call only). test-lisp-funcall-mutual.l (mutual recursion
via #'od: hangs, tail calls too), test-lisp-apply-recurse.l. Fix: the
dynamic call saves the callee's frame and its return puts it back, as
R vec nn fsz / R vec|0x80 (the callee known at run time: its fp and
frame size from the blob's tables). Static calls (by name) stay as
they are. See "Lisp: APPLY (e f) needs what R does" below.

## DONE: ptest calls the tools, not the scripts (2026-12-20)

ptest's rows ran ./pc ./lc ./tc ./mc ./sql and ./ivm ./ivm-asm
./ivm-fix (the scripts: ~0.3 s a call, their ./wcode LOC counts, ls).
Now, after the one make mc: ptest's compile_cmd() runs parse.x
(parse-sql.x) itself, the 6502 VMs are sim65 -c ivm.sim (ivm-asm.sim,
ivm-fixed.sim) TMP/test-NAME.ivm. What the scripts did, compile_cmd
does: -O0 no -O, the ";; parse.x" line's flags, test-big-*.l
-DIVM_SIGNED, EXT-pre.awk into .pp (.b), parse-sql.x for .sql.

Same rows as before (counts, sizes, outputs), only faster. 6 tests (.c
.p .b .panda .sql, a big .l): -host 6.3 s -> 2.2 s; empty pascal.p
lisp-safe-car-num.l full: 6.9 s -> 3.1 s. The repro lines still say
./pc (the hand command). Left: ./mclisp (a script, its own make).

## NEXT: the cc65 VM (ivm row) got slower since 2026-12-12

./ptest-analyze a550eaf's ptest.result vs the one before (5891081,
2026-12-12): ivm slower on 128 tests, median +11%. Bisected in a
worktree (each commit's own parse.x and ivm.sim, the same two tests):

    commit    bench-striped-struct  man-or-boy.l
    5891081         29,097,938       2,869,042
    41ae4e5         29,104,595       2,869,938
    47b9d8f         46,557,568       2,964,117    <- 1
    bfc8ed2         46,571,096       3,017,175
    19e0073         46,571,096       4,203,131    <- 2
    607f7be         46,611,551       4,203,131

The worst rows (ivm cycles; heap-asm: the lib row):

    test                    old (12-12)        now     cause
    gc1.l                    30,943,985  112,384,509   2 (14 GCs)
    lisp-cons-many.l          3,382,832    7,108,074   1, 2 (4 GCs)
    bench-striped-struct.c   29,097,941   46,572,411   1
    lisp-man-or-boy.l         2,869,097    4,205,339   1, 2 (1 GC)
    loop-down.c              10,723,254   14,658,540   1
    lisp-lib.l                9,761,222   13,371,633   1, 2 (4 GCs)
    heap-asm (lib)               57,821      139,464   not bisected

1. 47b9d8f (the \ ops' signed } / %): run_ivm got the \ x block,
   int16_t a b and a switch of 10 cases (/ % * signed). Every op is
   slower: bench-striped-struct +60%, loop-down +37%. It's plain C:
   no GC, no SAFE, and it never runs a \ op.

   - cc65 compiles all of run_ivm worse once it has that block.
     op_add: pushax, lda (ptr1,x), jsr tosaddax, where it was an
     inline add with Y known 0
   - it's not the switch: an if-chain of the same cases is as slow
   - it's not the locals: static a b is as slow
   - FIXED (2026-12-20): the block is its own function, ivm.c's
     op_bsl_ab(), and run_ivm calls it (ptest, ivm row):

    test                    a550eaf        fixed
    bench-striped-struct   46,572,411   29,112,899   -37.5%
    loop-down              14,658,540   10,738,252   -26.7%
    lisp-cons-many.l        7,108,074    6,207,396   -12.7%
    lisp-man-or-boy.l       4,205,339    4,111,532    -2.2%

   Rule for run_ivm: a rare op's big code goes out into a function.
   cc65 then keeps the hot ops' code good.

2. 19e0073 (the cc65 interpreters' heap from malloc, HEADROOM): a
   smaller budget, so these Lisp tests now collect.

   - man-or-boy.l is not SAFE (no ";; parse.x -DSAFE"): the GC
     collects it conservatively (77675f0)
   - its one collection: [GCms1042o29/49c+36/36@1], ~1.2 M cycles,
     +39%. Before 19e0073 it never collected
   - gc1.l (14), cons-many.l (4), lisp-lib.l (4): collections they
     didn't do before
   - to look at: the budget (does HEADROOM leave too little?), and
     the cc65 C mark's cost per collection (~1 s each)

After 1's fix, all 134 ivm rows vs 12-12 (fixed ivm.sim, a550eaf's
.ivm): 44 within 1% (every big C one: bubble qsort sieves dispatch
loops rax sorts strlen), 1 faster. Still slower, not bisected:

3. ~15k cycles more at the start, every run: test-empty 114,301 ->
   129,190. Big only on tiny tests (empty +13%, hello +12%, ~60 of
   them). The heap / GC setup? (19e0073, the GC commits before it)

4. recursion ~6%, plain C too (not the GC): fun-recurse.c .l +6%,
   lisp-recurse-deep.l +6%, lisp.l +6%, lisp-labels.l +6%,
   lisp-cxr.l +3%. The call / frame changes since 12-12? (e8a8299:
   calls past 63)

ptest.result (a550eaf) has the slow numbers of all. 1 fixed: its
next full run, then a new ptest.result. Seen while testing, not new
(HEAD the same): ./ptest NAME's own rows, cons-many.l safe DIFFERS
2/10, mclisp DIFFERS cons-many.l 308/310, man-or-boy.l 11/14.

## NEXT-2: ./mclisp's callc dispatch

repl.l calls a compiled function by its code (30200 + i) through
callc, a cond (zerop (decf j)) per function: linear. arm, 2M calls:
the loop 0.10 s, (f1 i) 0.20, (f10 i) 0.27, (f20 i) 0.30 (20
functions). Instead: the symbol's value the function (#'f, a vector),
ev calls it (funcall), every one as f1, any arg count (not callc's 4).
Needs NEXT (a dynamic call) first; #'f makes it fn_taken (no vector
compaction).

---

## IVM: ev blows up 7x on the 6502 (2026-12-19)

repl.l's ev (./mclisp, -O): 1817 B of bytecode, 13238 B of 6502 (the
JIT's map, ivm-jit.x -tsim6502). The rest of the REPL: about 3x.

    ev         1817 BC   13238 B 6502   64% of all code (20616 B)
    prim        757 BC    2489 B        3.3x
    the reader  825 BC    3273 B        4.0x (read.l: rd rdatom ...)

Why 7.3x, not 3x? Guesses, not measured:
- ev recurses and holds the tail proxy (exclusive, R saves): each call
  of ev copies its 35 cell frame, the copy inline at each call site?
- its 12 locals: slots past 0..31, not the 1 byte loads
- the T (tail) gotos copying args into the proxy, a copy each

TODO:
- the JIT's -v listing of ev: which ops make the bytes (count per op)
- then: a save / restore as a lib call, not inline (R: a JSR and a
  count), if that is it
- see LISP.md (sizes, slots, the -O layout)

## Lisp: a small native reader, linked only if used (2026-12-19)

read.l's reader (more peekc skipws skipwsl delim rdstr rdatom rd): 825
B of bytecode, 3273 B of 6502, and its frames are the stack under
main (slots 4..56 at -O, LISP.md). Native already: readline (x 40,
112 B), intern (x 38, 227 B), prin1 (x 39, 148 B).

TODO:
- rd as an x call in ivm-lib.asm (and ivm-lib-arm.asm, ivm.c's): the
  next form from line / pos, the value tagged (SAFE). Numbers,
  "strings" with \ escapes (kept in strs), |sym| \x, 'x, 'c', ( ...),
  ; comments, nil t; a list not closed: readline more
- its own lib unit: the image links it only if the code calls it (as
  intern prin1 readline: Lib units, below). A program not reading
  pays nothing
- estimate 400-600 B of 6502 (not measured)
- read.l stays: the interpreted / C VM path, and the test of the
  native one (test-repl.in: both the same output)
- frees the reader's frames: main's base drops, the stack about 50
  slots lower

## IVM: oscar folds the call tree, now we do too (2026-12-18, -19)

./ptest fun-many-vectors (200 functions in a call tree, main calls it
for 3 constant args; that version is test-peval-tree.c now):

    oscar      5,341 cyc   500 B
    zit       33,000 cyc  7358 B
    zsim      38,205 cyc  7635 B
    cc65     132,329 cyc  8324 B

oscar's main has no call to f0 (TMP/test-fun-many-vectors.oscar.s): it
ran the pure call tree at compile time, main prints 3 constants. Ours
could too (peval, fold_call), but it is refused: "not folded: the
slots don't fit in a byte image", 3 times. fold_map renumbers every
slot of the program into a byte image: 1000+ before gen_pack. Only the
slots the fold reaches won't do here: f0 reaches all 200 functions.

Done (fold_map_reach, parse.c): when fold_map's whole program won't
fit, map only what the fold runs:
- the functions the expression calls, and theirs (a walk of the call
  ops from its code)
- their frames shared as gen_pack would: each at fneed over the
  globals, callees below (a 200 function tree 8 deep: 8 frames)
- fexcl frames, the proxies (an R or T seen), the consts: own cells
- then the expression's temps. A slot of code not run: unmapped, 0
  in the image (fold_code)
- not handled (no fold, as before): a nested function, a proxy
  inside a frame

./ptest peval-tree peval fun-many-vectors fun-many-slots (2026-12-19):
test-peval as ptest.result; test-peval-tree folds: main prints 3
constants, the 200 functions dropped. 350 B 4,440 cyc on zsim, oscar
500 B 5,341 cyc (was 7635 B 38,205 cyc). pc-O0: FAIL, as the headers
say (-O0: no peval, no pack).

Not folded (test-fun-many-vectors: the args from globals), we're
3.7x bigger, 3.3x slower:

    oscar     11,706 cyc  2039 B
    zit       33,006 cyc  7358 B
    zsim      38,285 cyc  7640 B

oscar inlines: each fi is called from one place, all 200 go into one
f0 (the whole program: 16 JSRs). No calls, no frames. It also saw
"a1 = 1;" before the call: LDA #$01 for the arg.

NEXT (peval-tree, the rest of oscar's lead):
- a global stored just before a call: its value known (value
  numbering across the store). test-fun-many-vectors' a1 = 1; f0(a1)
  then folds as test-peval-tree does: oscar's LDA #$01, and more
- inline a function called from one place (the bytecode: its frame's
  cells become the caller's, X / ; a jump to the end). gen_pack then
  has fewer frames too: the unfolded tree (test-fun-many-vectors) as
  oscar's one f0, 2039 B
- fold_map_reach's NOFIT cases: a nested function (fouter), a proxy
  in a frame (a recursive fold). Lisp folds hit them first
- fold_map first, fold_map_reach only past 256: maybe always the
  reach one (smaller images, faster folds); measure test-peval

## IVM: The GC: where it is (2026-12-18, c394bf6)

./ptest test-gc1.l test-lisp-gc-churn.l, by row:
- collect, pass: pc-O0, safe (the host, ivm-gc.c), ivm (cc65's C VM,
  ivm-gc.c), zsim (the JIT's sim65 image, ivm-lib.asm); ztap (Atmos)
  matches with ./jit (oric), ptest: norun. lib: test-heap-asm passes
- asm, fix: out of memory. Their op_c calls ivm.c's ivm_cons (jsr
  _ivm_cons, ivm-vm.asm ivm-fixed.asm), the old block cons, no GC.
  TODO: op_c calls ivm-lib.asm's _opcons, its roots the VM's (_ivm_acc,
  mem[], the stack); the lib's .ifndef IVM_VM goes
- jit, zit: wrong output (churn: 200 6 0 60 1 20 20). ivm-jit.c's
  SIM_opcons (the host simulator) has no GC. TODO: it calls ivm-gc.c
- mclisp: "not a function: push", not the GC's
- arm: no GC

THE PAUSE, cc65's ./ivm (ivm-gc.c), measured (a second mark + sweep a
collection, the cycles' difference):
- test-gc1: 4 collections, ~240K cycles each (0.24 s at 1 MHz)
- churn: 45 collections, ~2.4M cycles each: 2.4 s. The target < 50 ms
Likely (not yet measured apart): cc65's C marking (calls, its stack),
gc_rescan over all pages whenever the marking passes GC_DEPTH 20, the
roots: every byte of data, mem[], bss and region_owner's 256 words
each collection. The JIT's asm GC: ~800K cycles a collection (0.8 s,
ivm-lib.asm COSTS). TODO: profile, then a lazy sweep, the mark in asm
(the lib's) for ./ivm too, an explicit mark stack not rescans.

Each collection's ms now ([GC27ms4711@42], x 1 clock, 2026-12-18):
the pause above can be read off a run (../cc65's sim65).

No sweep (2026-12-18, GC-DESIGN.md): cons walks the mark bits.
- zsim churn: 0.18 - 0.42 s a collection (was 1.1 - 1.3), the GC 5.9%
  of the run (was 22.5%)
- cc65's ./ivm: gc1 135 ms (was 2709), churn 1.0 - 1.8 s: its C mark
  (~1.6 ms a live cell). TODO: the mark in asm for ./ivm too
- the roots' zero page: only ours now (2026-12-18): sim65 -20 ms a
  collection; the Oric -10%, its "live" still ~2x sim65's (a smaller
  heap, collections elsewhere in the sort: likely real)
- "live" 475 - 1358, moving with the image's layout: a dead cell keeps
  its stale car / cdr, a false root hit (every byte offset) keeps its
  dead list. TODO: the roots' scan at even offsets where it can (mem[],
  the data: word aligned?), what it saves
- cons's cursor: a rotating bit mask, the byte kept, no end test
  (2026-12-18): no-GC programs +1 - 2% against the old bump (was
  +2 - 8%), churn -15%, gc1 -12%
- NEXT: ivm-gc.c's objects (gc_obj, closures a cons + a GC_K_CLO
  block) on the 6502 and arm, as the reference (GC-DESIGN.md "NEXT")
  - arm (2026-12-20): ported (ivm-lib-arm.asm _gcobj _gcmarko
    _gcowords _gcsweep): the objects in the GC's region from its top
    down. closure-churn: [GCms0o4/2017c+0/3@8], at the end o3/2017 (the
    reference's 3). GC_STRESS=1: all lisp tests as without it
  - 6502 (2026-12-20): ported (ivm-lib.asm gcobj gcmarko gcowords
    gcrescano gcsweep). test-lisp-closure-churn.l: 4000 closures, HEAD
    out of memory (a jump to $FFFF), now right: [GCms194o4/1253c..]
  - the line (2026-12-20): "[GCms27o3/120c+1/3@42]": ms, objects live /
    all, cons cells live against the last collection's (+1 / -3) /
    live, the pages. ivm-gc.c, ivm-lib.asm, ivm-lib-arm.asm (o0/0)
  - size (with the new line): every image that conses +640 B (the
    objects' code comes with the GC unit), closures' images +1036; one
    with closures but no cons of its own +2064 (test-lisp-man-or-boy.l:
    its closures are conses now, the whole GC comes). Idea: the object
    code only with gcobj (a vector gcmark / gccollect call, set by gcobj)
- NEXT (Jonas: "I never liked the 2KB allocation and limit"; his
  design was always a linked list of records): the call records a
  linked list, each record its own allocation, its prev link, as
  ivm.c's recurse_stack (rf->prev). A requirement, not a choice: many
  processes (VMs running different programs, ivm-asm's cooperative
  multitasking) each have their own chain, a switch swaps its head. One
  shared bump block interleaves their records, a return pops another
  process's. The 6502 port (f25df71, 2026-12-09) made it one fixed
  block instead:
  - ivm-lib.asm CLO_RSTACK: 2048 B at the first closure call, a bump
    stack of records in it, its bound never checked (a deep closure
    recursion overruns it silently). To go: a record malloc'd /
    allocated per call, linked, freed at its return
  - ivm.c (cc65 ./ivm): the list is right, but its records come from
    C's malloc, outside the GC's region: only GC_RESERVE (3072 B) is
    left them. test-big-man-or-boy.l: "[IVM] out of memory: an R
    record" at 0 collections, 16.8 KB free in the region (2026-12-20)
  Then: a record from the GC's region (a GC object, a scanned kind:
  it holds values), freed at its return, so the limit is the heap.
  ivm-gc.c first (gc_obj has no "free this one now"), then the asm
  - the 6502 JIT (Jonas, 2026-12-20): R keeps pushing the frame on the
    hardware stack (cheaper). At the call, after the pushes: above 200
    bytes used, copy the last call out (its frame and return address)
    into a malloc'd record, linked (prev), back at its return. The
    plain case stays straight code
  - the JIT's free (_opfree: none yet): a free list, per size? The
    same as the objects' list: under SAFE, malloc becomes the object
    allocator (its size recorded, x01 pointers)
- NEXT (Jonas, 2026-12-20): stale frames keep garbage. A returned
  function's static frame (in mem[], a root) still points at its last
  lists until it runs again. test-lisp-GOL-sparse-R-pm.l on arm, live
  conses after a full collection at each generation's start:
      gen   pop   live
        0     5      5    (the board: a cons a cell)
        1     6    178
      100   121  4,236
      150   214  7,722    (the host's 32 KB: 7,620 cells: mclc's 200
      200   120  4,762     gens run out at ~106)
  The board needs ~a cons a cell; the rest is kept by stale slots
  (and, no sweep, a dead cell's old car / cdr keeps its list).
  The design (Jonas): a frame with nothing to return to isn't active.
  Not in the frame's own slots: packed frames (-O) aren't aligned, a
  function's FR_RET slot is another's local while it isn't active
  (Jonas). So a count a function, outside mem[]:
  - a byte a vector (up to 240): +1 at its entry, -1 at its return or
    a tail call to another function (a self tail call: none). A count,
    not a flag: a recursive function is entered again while active (its
    earlier frames' copies are in R's records: roots already)
  - the GC scans mem[]'s globals, consts, and the frames (each
    function's fp and size, from the image) of the functions counted
    above 0
  - 2 stores a call (6502: inc / dec abs,X or abs), the VM and the
    JITs alike
  - not: mapping each return address on the stack to its function (a
    binary search a word, at each collection)
  - under an #ifdef first (GC_ACTIVE_FRAMES?) to see its cost: the
    stores a call, against the GC's kept garbage and its pauses
  - ivm-gc.c / ivm.c first (gc_roots), then the 6502 and arm
  - measured (2026-12-20, host 32 KB, 200 gens): only the frames from
    the current one up (its callers, one deeper: its callees' staged
    args) scanned: 104 gens, HEAD 102. The GC runs in the leaves
    (split rev: fp 0), all frames above them: the stale siblings too
  - the active callers' slots hold the old values (run-life's cells,
    msort's lst saved in each R record): live by the roots, dead by
    the program. Only last use frees them
- NEXT (Jonas, 2026-12-20): last use, as Rust's move. The compiler
  finds each variable's last load, that load clears its slot (a "Z
  slot": returns the old value, stores 0)
  - the analysis: a count a variable, from the function's end
    backwards, 0 at the start and at every return x / return f(x).
    A load met at 0 is the last one
  - loops: a backward jump counts its range's loads first (one inside
    a loop isn't last if it goes around again)
  - GOL: msort's lst, last at (split lst ..): the R saves before
    (msort (car halves)) copy a nil, not the unsorted list
  - where: -O, next to gen_deadload (ivm-gen.c). An op letter: ask
  - others: HotSpot's interpreter (its oop maps: bytecode liveness at
    a GC, no clearing), SML/NJ's "safe for space" (closures and frames
    hold only live variables), Swift (a value released at its last
    use), Rust (a move)
- TODO (Jonas): closures as an option of the build. Either
  - by use: the images get the objects' code (gcobj gcmarko gcsweep
    ..) only when the program makes closures (x 41 / x 44); the units
    do the rest (above: the vector)
  - or a flag: closures off by default (l.bnf: a nested function
    reading an outer name then an error, not a closure), on to enable
    them; the cons GC alone then
  The first needs no flag; the second also drops the start bitmap
  (1.8 KB on sim65) and the ~19 K cycles of its zeroing
  - a collection with 1253 objects, 3 live cells: ~194 ms. Where it
    goes (the sweep, 1253 objects; the roots' scan) not measured yet
  - 4 objects live where 3 are expected (a5's, a10's, mkadd's region
    owner): the 4th not traced (a conservative hit?)
- TODO (Jonas): a final GC (at the end, when nothing should be live)
  lists the addresses of the live objects and cells, and where the
  root that kept each was (the zero page, the stack, mem[], ...).
  Guess: stale stack slots, never cleaned, still found by the scan
  (the 6502's 4 - 5 live where ivm-gc.c has 3). A debug build, as
  GC_STRESS
- FUTURE (Jonas): count the conses since the last collection (the
  budget's gc_nalloc has it on the host). Few: the conses are under no
  pressure, a collection for the objects alone could skip their part
  (the unmark, the cursor's reset). But the objects are reached
  through conses (a closure is a cons): their live ones are traced
  anyway
- IDEA (Jonas): a closure its own type, an object with a header,
  chained as all objects: enumerable (all closures, their vectors).
  Today (ivm.c clo_make, the reference) it is a cons (vector . block),
  only its block is an object (GC_K_CLO, in the chain). A change:
  ivm-gc.c first (GC-DESIGN.md: the reference)
- TODO (Jonas, 2026-12-20): csvopen's line buffer from _opmalloc,
  not _oppagealloc (it needn't be page aligned). Then only cons takes
  pagealloc's pages, and the 6502 GC's page test (gcmark: gcfirst up
  to pagealloc's next) is exact; today a sql program that reads a CSV
  and conses has the buffer's page in that range
- TODO (Jonas, 2026-12-20): consider gclive per page (the 6502 GC's
  live count: today one word, a 16-bit inc a marked cell)
- TODO (2026-12-20): investigate test-printf-asm, lib +2.9% after
  the 6502 GC's "faster type check" (no GC in it):
      - =      45,189 cyc ( 6721 B) - lib     - test-printf-asm
      + =      46,481 cyc ( 6703 B) - lib     - test-printf-asm
  The lib 18 B smaller, all after the GC moved. mklib now warns
  "_opstrlen: its loop crosses a page (+1 c a turn)", HEAD's lib none.
  Likely: putf's %s (a width) measures with strlen, its loop now +1
  cycle a char. Images pad their loops off page ends (ivm-image.c);
  the lib backend (test-*-asm) links the lib as is. Not checked: which
  call in the test, the cycles it accounts for
  - the same kind (fa43896, +4 B in gcscan): test-bench-lisp-cdr zsim
    +2.2% (915,398 -> 935,382 cycles). It never collects (0 in both),
    no lib loop crosses a page (mklib: none). Likely the image's own
    code: it follows the lib units, 4 B later, a branch of its loop now
    across a page. Not checked. Idea: the JIT aligns its loops as the
    image writer does the lib's (ivm-image.c's nloop)
- NEXT (Jonas, 2026-12-20): the GC's roots, what holds no values
  skipped. Today (6502 asm): mem[] and the static arrays by slot
  (gcslots, step 1); the data every byte offset; the bss one range.
  - the bss: :char arrays (bytes, no values) first and skipped, the
    word arrays (and structs: c.bnf, a static array) after, from an
    even address: the image writer gives the GC only those (gcr3 at
    their start). ivm-gen.c add_bss_array places them
  - the data: strings first and skipped; initialized word arrays and
    structs (\: data) after, by slot; static atoms: by the atoms'
    chain alone, the anchor set at load (today the first intern sets
    gcanchor: before it only the data's scan reaches their values)
  - ivm-gen.c (order), ivm-image.c / ivm.c jit_gcroots (the bounds),
    ivm-gc.c the same (the host simulates the 6502)
  - DONE (2026-12-20, GC-DESIGN.md "The packer": the header's bssw,
    -Ow): the bss half first ("the packer", 2026-12-20):
    1. ivm-gen.c add_bss_array(n) places arrays in declaration order,
       knows only bytes: give it the kind (:char or words: the grammar
       knows, where it calls it: \@ in l.bnf, c.bnf). Two areas:
       bytes first, the words after from an even address. Their
       offsets are reloc consts (const_is_reloc 2): the words' move by
       the bytes' size when the blob is written
    2. the boundary into the image: a second end marker const (as
       bss_end_slot): where the word arrays start
    3. ivm-image.c: _ivmlib_gcr3 = that boundary (not the bss's
       start); ivm.c jit_gcroots the same. The lib: no change (gcr3 ..
       gctop by slot already)
    4. ivm-gc.c / ivm.c: their static range for the bss the same
  - the test: test-lisp-gc-bytes.l (SAFE): its 4000 byte :char array
    38% of each collection today. Target (the array cut to 2 bytes,
    zsim): 463 -> ~286 ms a collection, the run 34.5 -> ~29.1 M
    cycles. test-lisp-gc-array.l (words) must not change, stay right
  - then the data half: strings first and skipped, the atoms by the
    chain (the anchor at load)
- TODO (2026-12-21, low): cc65 ./ivm +~500 cycles a run since f1bb682
  (dataw, names 0..63), the same on every test (test-empty.c 130,493
  -> 131,005): a fixed cost, not per op. ivm.sim +39 B (ivm.c code
  +33, BSS +2, the lib's intern +6). Not pinned: likely load / startup
  (the header 2 B longer, Nevm's ranges, ivm_lisplib's strlen). Also
  asm fix +0.3 - 0.5% on test-byte-sieve-array.l (no GC used: likely
  layout, the VMs link ivm.c)
- TODO (2026-12-20): the static atoms by their chain, not by the
  data's scan. Today:
    - the compiler links them by data offset in cdr (parse.c "A
      symbol is an object at xxx01")
    - the first intern makes the offsets addresses and sets the GC's
      anchor (ivm-lib.asm _opintern, ivm-lisp-safe.c lisp_intern;
      gcanchor, ivm-gc.c gc_anchor)
    - intern runs only when the program calls it (l.bnf: intern). A
      program that never does: offsets for the whole run, gcanchor 0
  So a collection before (or without) an intern finds the atoms'
  values (their cars) only by the data's every-byte scan: the data's
  atoms can't be skipped yet. Idea: link at load (the image writer on
  the host; Nevm), the anchor set from the start, intern's link code
  gone. Then the data's scan: only the word \: arrays, by slot
- TODO (Jonas, 2026-12-20): const data apart from the rest. Today the
  data section is one area in source order:
    string literals     (read only)
    initialized arrays  (\: data, the program may write them)
    static atoms        (SAFE)
  Nothing in the .ivm says what is read only. Split: the const data
  (no values: the GC skips it; ROM-able), the writable data, the bss
  (zeroed). Goes with the data half above
- TODO (2026-12-20): jit / zit (ptest rows) have no GC. ./ivm-jit.x
  runs the JIT's code in the host's 6502 simulator, the lib calls
  trapped to C (ivm-jit.c "The third cons": a bump allocator, out of
  pages it returns $0103 every time). So test-lisp-gc-bytes.l prints
  1 for 1000 there, test-lisp-gc-churn.l jit a TIMEOUT. Either:
    ivm-gc.c on cpu_mem    (the reference, its TODO there)
    ivm-lib.asm's own GC   (run the lib's code in the sim, as zsim)
  Only zsim runs the lib's GC today
- NEXT-2: minor collections, sticky mark bits (GC-DESIGN.md "NEXT-2":
  its write barrier)


## IVM: the asm VMs' total size, all in (later)

What ./ivm-asm (ivm-vm.asm) and ./ivm-fix (ivm-fixed.asm) cost on the
6502, everything linked: the VM, ivm.c's C it still calls, cc65's
runtime and libc, ivm-lib.asm (IVM_VM). First measure it: the .map,
./psizes, ivm-noivm.sim (no VM) against ivm.sim.

Things to consider:
- GC: op_c onto ivm-lib.asm's _opcons and its GC, not ivm.c's old
  block cons (no GC: out of memory today). The lib's .ifndef IVM_VM
  goes, its roots the VM's (_ivm_acc, mem[], the stack). One GC for
  the asm VMs and the JIT's images; ivm-gc.c then the host's and the
  C VM's only
- CSV_READ: csv_read csv_open in C, only for the sql tests. Off by
  default on cc65 (2026-12-18: the host has it by default, ivm.c);
  or ivm-lib's _opcsvread _opcsvopen (asm) instead of the C
- the x 16.. C lib (lib_v: cc65's strcmp memcmp strcpy ..): ivm-lib's
  _opstrcmp .. instead, one copy for the VMs and the JIT
- printing: the lib's _opputnum _opputs _opputf*, not cc65's printf
  (big) where the VM prints
- clock (x 1): the lib's _opclock already
- ivm.c's C the asm VMs never run (cc65 compiles all it sees): under
  an #ifdef (measure: cc65 -S + ca65 -l)
- parse-sql.x is parse.x now (CSV_READ on the host by default): ./sql
  on parse.x, the Makefile's parse-sql.x gone


--- SICP: try out all scheme programs?
    http://web.archive.org/web/20100206161439/http://mitpress.mit.edu/SICP/code/index.html

---- sqrt x function


NEXT --- Reclaim vectors - done, allow temporary more vectors till compile

   TODO: I think we have it? test?
         add lisp/C dynamic vector? (vector) function?
	 
         base on my dynamic recursive array?


    What it frees: the slots are reclaimed in the output image, not during
    compilation. Calls are still encoded as 0xC0|vec in the bytecode
    buffer while compiling, so a source file still can't declare more than
    63 functions, even if most get dropped. Raising that limit would need
    a wider internal call encoding. I can look at that next if it's what
    you're hitting.

    How it works (in ivm-gen.c, only with -O, so nothing changes in the
    cc65 ./parse build):

    • It rewrites every place a vector number appears in the code:
      plain calls (0xC0|v), both R forms, and T. It also renumbers the
      per-function tables, the function symbols, main_vec and
      recurse_vec.

    • It runs in two steps in build_blob:

      ◦ First it only counts the survivors, because the call table has
        to be sized before the constants are written. The loader's
        relocation pass reads straight from the vectors into the
        strings.

      ◦ The actual renumbering happens after gen_pack, which still
        needs the dead functions' frames to pack correctly.

    • The tail proxy (recurse_vec) is always kept. It has no code, so
      gen_drop_unused never marks it live. Losing it broke
      test-call-nested and test-pascal in my first try.

    • Programs where a function number can sit inside a constant (#'f,
      apply, closures, i.e. the Lisp side) are left as they are today.

    • Smaller changes: frame_sz moved into ivm-gen.c so it gets
      renumbered along with the other tables, and parse-syms.c skips
      the dropped functions.

    NEXT? ---- char* array --- 
	FIX: char* a[]= {"ab","cd"} is now a compile error.
	(see further down!)

MANUAL UPDATE: ------------

    Those benchmark numbers are impressive—op R and full region-copied
    closures (test-big-man-or-boy.l) are running cleanly across zsim,
    jit, zit, arm, and arm-Or (even beating Guile by ~3.7x and
    matching compiled SBCL within ~3 ms on Man-or-Boy, while compiling
    in 13 ms vs SBCL's 1.28 s).  It is also worth noting two details
    visible right in that ptest output:

    1. MeteoriC-man.md can be updated: The manual still notes in
    Recursion and Recursion (op R) that "The 6502 JIT doesn't do R
    yet"—which is now completely resolved across zsim, jit, and zit.

    2. mclisp on test-big-man-or-boy.l (DIFFERS 2208/2211): In the
    interpreted REPL (mclisp), test-big-man-or-boy.l ran out of its 32
    KB heap early (4,418 us) because each interpreted closure call
    conses its environment bindings (whereas compiled arm-Or uses
    compact contiguous region copies).  With op R and closures now
    working across every native backend, the remaining low-hanging
    fruit narrows down to language ergonomics and silent traps:

    1. Eliminating Silent Traps

    • Preprocessor #if NAME in c.bnf: #if FOO silently evaluates to
      true even when #define FOO 0. Evaluating defined constants in
      #if prevents broken conditional compilation when porting C
      headers.

    • Truncating :char Locals/Params in l.bnf: Making (let ((:char c
      300)) c) wrap to 44 (matching C's char and :char arrays) removes
      a silent semantic mismatch between c.bnf and l.bnf.

    • Safe Indirect Re-entrancy (apply / funcall): Guarding indirect
      calls (op e/f) when the target function's static frame is
      already active avoids silent hangs on recursive indirect calls.

    2. High-Value Ergonomics (Tiny BNF Changes)

    • Mutual Recursion (Forward Declarations): Allowing a forward
      declaration (int f(int); in C; forward defun or forward labels
      visibility in Lisp) since call-vector slots are already assigned
      per function.

    • C Compound Assignments & Unary Ops: Adding *=, /=, &=, |=, ^=,
      <<=, >>=, array-element a[i]++ / a[i] += n, and unary -x / ~x in
      c.bnf.

    • True Signed 16-bit Type (signed / int16_t / :sword): Opt-in
      signed comparisons and division without affecting default
      unsigned code.

    • memset dotimes in -DSAFE (l.bnf): Reusing the existing m opcode
      pattern match under #if SAFE (untagging count and value) so
      -DSAFE gets the same fast array fills as default mode.




--- ./ptest-analyze Se don't care about BIGGER/SMALLER on 
    - sbcl
    - ecl

NEXT ---- C unsigned number "int" support?
    Plain ops (< > } / % * + - .): unsigned by default, every target.
    C uses only these (its signed int vs 0: the 0x7fff trick). Consts
    are 16 bit (arm loads them zero extended: no negative const there).

    The \ ops (ivm.c's tables), only where a grammar puts them:
      \< \> \} \/ \% \* vv   ALWAYS signed, every target
      \x \d \m \] vv        tagged (n << 1): * / % >> (\]: & ~1)
      \.                    print tagged: even a number, odd a string
      \a \-                 abs, negate (not folded at compile time)
    The tagged ones (and \.) are signed only in a BLOB_SIGNED image,
    else unsigned (as the old sequences: : 21 *, / : 31, : 2n #).

    BLOB_SIGNED (ivm-blob.c, the header's flags bit 2): set by a
    grammar's #signed line. sql.bnf: always. l.bnf: #if IVM_SIGNED
    (parse.x -DIVM_SIGNED; ./lc adds it for a test-big-*: arm only).
    In such an image:
      - the tagged \ ops and \. are signed (all targets)
      - arm only: the plain < > } / % are signed (as \< ..), . prints
        signed
    Who reads it: ivm.c (ivm_signed: op_bsl, opbsl for ivm-vm.asm
    ivm-fixed.asm), the 6502 JIT (lc_signed), arm (aj_signed).

    Tagged words (n << 1 even, pointers odd): sql.bnf, l.bnf SAFE.
    Signed tagged on 16 bit is -16384..16383 (unsigned 0..32767): the
    sql tests with ids to 30000 are test-big-* (arm, DuckDB).

    Who emits what:
      sql.bnf  #signed; \< \> compares (a string's strcmp too), \x \d
               \m, \. print, \- \a
      l.bnf    (- x) \-; SAFE * / >> \x \d \]; the rest plain ops
      c.bnf    plain ops only

    Measured (a SAFE loop of * / >> (- (- i)), 3000 rounds, unsigned):
    68 -> 60 bytecodes, the host VM 96015 -> 75015 ops, cc65 ivm -16%
    cycles; zsim (6502 JIT) +1.5%; ivm-asm ivm-fix +24 +31%: their \
    is a jsr to C (opbsl).

    TODO
    - ivm-vm.asm ivm-fixed.asm: \x \d \] in asm, not a jsr to C
    - the 6502 JIT: \] by a const unrolled (as : 2n), not a dey loop
    - the 6502 JIT honouring BLOB_SIGNED for the plain ops
    - arm, BLOB_SIGNED: the -O loop ops t u v still compare unsigned
    - \. of an unsigned image on arm: _opcsvprint is signed (no user)
    - consts: 16 bit, no negative one on arm (-3 is \- at run time)

TODO ---- Lisp: let*, names with - (2026-12-16) ---
    let*: each variable sees the ones before it. Not easy: each new
    variable is a new scope, as nested lets:

      (let* ((a 1) (b a)) ..)  =  (let ((a 1)) (let ((b a)) ..))

    Today (let* ...) is "undefined function": write let + setq.

    Symbol names: allow - in them, and the other chars CL's names use:

      copy-list sort-list    -
      *print-base*           *
      1+ 1-                  + - (1+ 1- are there already)
      string=? set!          = ? ! (scheme)
      <= >= /=               < > = /
      %internal &rest        % &

    A name with a - (sort-list) today doesn't parse as one name:
    "undefined function: sort", the error's offset far from it. A
    number (-1, 1+) must still be told from a name: a token is a
    number only if it's all digits (and a leading sign).


TODO ---- the Atmos: a csv file for sql (2026-12-16) ---

    ivm-lib.asm's _opcsvread / _opcsvopen: sim65 reads the file (its
    paravirt open / read), the Atmos has no files: EOF, no rows. A .sql
    that reads one (from 'x.csv') DIFFERS on oric.

    Pipe one in (or two: a join, lol):
    - in the .tap: -tatmos -o puts the file(s) the query names after
      the code, _opcsvopen finds one by its name, csvline reads from
      memory, not _read
    - from tape: CLOAD it as data (the ROM), before the query runs
    - from disk: Sedoric / Microdisc, later
    - stdin ("" or "-"): the keyboard, as getchar (a demo, typed rows)

    Two files at once (a join): csv_read has one state (csvfd csvpg
    csvp ..); a second needs its own, or a handle in x 24 / x 26's arg.

NEXT --- 6502 oric atmos native terminal replacment, optional vt100 
    add on. See orwin.c


NEXT ---- arm lib: _opputchar returns x1 with its top byte the char (2026-12-15) ---

    ivm-lib-arm.asm _opputchar / _opputc: stp x0, x1, [sp, #-32]!, then
    strb w0, [sp, #15]: the char lands on the saved x1's top byte, x1
    comes back wrong (its comment: "the other temps restored"). Found by
    _opcsvprint (a -, then its value in x1): it saves its own now. Fix:
    the char where nothing is saved (a 48 B frame, or x1 not used).

NEXT ---- parse.c: string consts are never shared, nor taken back (2026-12-15) ---

    A number const is shared (add_const_raw dedups by value) and one
    the code doesn't read is left out at the pack (CONST_USED). A
    string (\s, match_string) is not: each one appends its text to
    data_pool and adds a reloc const at that new offset, so

    - the same literal twice ('b' ... 'b') is two copies: 2 slots, the
      text twice in the data area
    - DONE (2026-12-24, pool_rewind): a failed alt's string stayed
      (alt_mark saved no data_len / nconst)
    - all reloc consts are packed, used or not

    Fix: dedup strings by text (memcmp in data_pool, as add_const_raw
    does by value), and roll back data_len / nconst in alt_mark /
    goto_alt (careful: a const made before the alt and shared since
    must stay; only the ones past the alt's nconst go).

NEXT --- Reclaim vectors - done, allow temporary more vectors till compile

    What it frees: the slots are reclaimed in the output image, not during
    compilation. Calls are still encoded as 0xC0|vec in the bytecode
    buffer while compiling, so a source file still can't declare more than
    63 functions, even if most get dropped. Raising that limit would need
    a wider internal call encoding. I can look at that next if it's what
    you're hitting.

    How it works (in ivm-gen.c, only with -O, so nothing changes in the
    cc65 ./parse build):

    • It rewrites every place a vector number appears in the code:
      plain calls (0xC0|v), both R forms, and T. It also renumbers the
      per-function tables, the function symbols, main_vec and
      recurse_vec.

    • It runs in two steps in build_blob:

      ◦ First it only counts the survivors, because the call table has
        to be sized before the constants are written. The loader's
        relocation pass reads straight from the vectors into the
        strings.

      ◦ The actual renumbering happens after gen_pack, which still
        needs the dead functions' frames to pack correctly.

    • The tail proxy (recurse_vec) is always kept. It has no code, so
      gen_drop_unused never marks it live. Losing it broke
      test-call-nested and test-pascal in my first try.

    • Programs where a function number can sit inside a constant (#'f,
      apply, closures, i.e. the Lisp side) are left as they are today.

    • Smaller changes: frame_sz moved into ivm-gen.c so it gets
      renumbered along with the other tables, and parse-syms.c skips
      the dropped functions.

    NEXT? ---- char* array --- 
	FIX: char* a[]= {"ab","cd"} is now a compile error.
	(see further down!)


NEXT ---- Lisp: static lexical functions (2026-12-08) ---
    A defun inside a defun (flet / labels, then lambda): static, no
    closures at first. Its free variables are the outer function's
    slots (a fixed frame, so they are just slots), its name only seen
    inside. Then lambda: an anonymous one, #'(lambda ..) a const
    vector as #'name is.
    - a leaf one needs no frame of its own (shared bottom cells, see
      the manual's Leaf functions)
    - the manual: MeteoriC-man.md Lisp, Functions
    Done (2026-12-09): nested defun, flet (one function): parse.c
    nest_enter nest_leave nest_flush (\`( \`)), test-lisp-nested-defun.l.
    Done (2026-12-09): the code moving as general directives: \`m code
    mark, \`c cut, \`i insert (parse.c code_mark code_cut code_insert).
    Done (2026-12-09): lambda, #'(lambda ..), a function's name alone as
    its value (l.bnf S; test-lisp-lambda.l, ";; cl" lines for sbcl/ecl).
    Done (2026-12-09): flet / labels with several functions (l.bnf F):
    each sees itself and the ones before it (test-lisp-labels.l).
    Done (2026-12-09): closures step 1: a lambda that reads an outer
    variable is a list (#'f v0 v1 ..), the values copied (test-lisp-
    closure.l). A lambda that sets one stays static.
    Done (2026-12-09): closures step 2 (replaces step 1's copies): a
    closure is its vector and a block, a heap copy of the outermost
    function's static frames (its region). y 42 calls one (the block
    swapped in, R's record), y 43 calls the outermost one fresh. The
    block is the master copy; the callee's own frame is kept per call.
    test-lisp-man-or-boy.l (and .js), C VM. Done (2026-12-10): arm
    (ivm-lib-arm.asm _opclomake _opcloin _oprcin _opcloout, the record
    on sp, the owners after the RW end). Done (2026-12-10): the 6502 JIT
    (ivm-lib.asm _opclomake .., a record stack of its own; the sim's
    traps in C). man or boy to k = 6 (the 6502 stack: k = 7 is 64
    calls deep), test-big-man-or-boy.l (k = 10, 200 times: a benchmark).
    Benchmark: test-big-man-or-boy.l (.js: ptest's node row). arm
    54 ms, sbcl 47 ms, node ~50 ms (+ 0.4 s to start). arm's malloc
    bumps in 1 MB chunks (it was 2 brk's a call: 291 ms), the swaps
    copy 32 bytes a step. Two allocations a closure (block, cell): the
    GC takes them (the host VM; GC-DESIGN.md).
    TODO (maybe): the 6502's stack deeper: at a call (push time), S too
    low: copy the stack's top part out (the heap), move it up, push a
    return address to a routine that copies it back when it's returned
    to. Unlimited depth, a cost only then (man or boy k = 10 on the
    6502 JIT, test-lisp-recurse-deep.l's s 200). Done (2026-12-10):
    the asm VMs (ivm-vm.asm, ivm-fixed.asm: clo_op in C, as R's
    recurse_op). A closure made two levels down gets its own copy (x 44:
    curry); one that sets an outermost variable changes only its copy.
    Next: a later one in labels (mutual recursion). It needs:
    - its name declared before the bodies (a forward declaration: the
      vector, the frame; its params, locals later)
    - R of a function not compiled yet: its frame size (R's fsz) isn't
      known, patch it at its \z
    - the 6502 JIT: a JSR to a later function (one pass now: "call vec
      before definition"), patch it when its entry is known
    - APPLY of a running function (above): e saves it as R does

---- Lisp: a non-last form is parsed twice ---
    B=)[Q]|$R)|$E\w\< tries every form as the tail one ($R), and when no
    ) follows, parses it again as $E: twice the work, and anything that
    isn't undone by backtracking is made twice (nested functions: their
    vectors, parse.c nest_retry takes them back). Knowing the form is
    the last one before parsing it (its context: the ) after it) would
    parse each form once. Then these go (about 35 lines of C):
    - code_mark's retry: a \`m again at the same source place drops
      the blocks the first try cut there and after (keyed by the alt's
      save_abs), and their vectors
    - nest_enter's retry of a nested function that failed inside (the
      nest stack's source place): its state back
    - vec_rewind: nvector, the proxies, fexcl fn_taken fun_pure back
    Related: code_cut moves the vectors in the cut code, but not an open
    function's (nest_open): an outer one with no code yet has its entry
    at the mark too (the $R try's X put it there). nvector kept at \`m
    (a State field) would make the cut general: only vectors made since.

NEXT ---- Lisp: SAFE, tagged values (2026-12-09) ---
    l.bnf #if SAFE (parse.x -DSAFE): numbers xxxx0 (n << 1, uint15),
    objects xxx1, symbols xxx01, conses xxx11. t = 1, a symbol: the
    compares' 1 is t, no code. Its car $01-$02 and cdr $03-$04 are 0s,
    so (car t) (cdr t) are nil, as for nil. Unsafe (today's words) stays
    the default, for speed.

    SORE POINT (2026-12-24): t is a symbol (xxx01), a symbol's car its
    value, but (car t) is nil, not t. if cond and or: no car, right.
    An eval by the car: t's value nil (repl.l tests (eq e t) first).
    Worse, its car is $01-$02, inside nil's: (setf (car t) 7) and
    (car nil) is 1792 ($0700, the host too); repl.l's (setq t 5) the
    same (store: (setf (car x) v)). CL: (car t) an error, t a
    constant (setq t: an error). The 6502: no zp layout gives car t t
    and car nil nil both ($01 in both): a test of t (ACC == 1) each
    step, or t elsewhere. Numbers' car / cdr: arm nil (tbz), the 6502
    unguarded (whatever is there), for now.
    The fix (Jonas, not yet): setcar / setcdr ignore a store to the
    zero page (its high byte 0), a cheap test; no other op. Today
    (setf (car ..)) rplaca rplacd are ) (l.bnf: the word store, aref's
    and C's p[i] too): their own op (or an x call) first

    Done (2026-12-09): blob flags (BLOB_SAFE); the host, the 6502 JIT
    (zsim) and arm (t's car / cdr: cmp #1, b.ls nil); the 6502's
    $00-$04 0s (zp04, CSP $06); the data at 0 mod 4 (6502 image, host
    SOFT_BASE 8); intern prin1 readline (x 38..40) in ivm.c
    (ivm-lisp-safe.c) and ivm-lib.asm.

    - arm: symbols done (2026-12-09): the image lays the static ones out
      for 8 byte cells (car +0 cdr +8 len +16 name +17), linked;
      _opintern the same; symbol-name (:15) +17. ./mclisp -arm.
    - arm: its words are 64 bit: no wrap at 15 bits ((+ 32767 1) is
      32768, test-lisp-safe.l).
    - the 6502 VMs: x 38..40 done (2026-12-10): ivm.c ivm_lisplib calls
      ivm-lib.asm's (_ivmlib_xlisp), linked into ./ivm ./ivm-asm
      ./ivm-fix (--asm-define IVM_VM: cc65's zero page). +3.6 KB each:
      the whole lib links (one module).
    - the Atmos: readline's echo (BS: back, space, back) not tried on
      the machine yet.
    - a quoted list in a quoted list: '(f 'a) is an error (D has no ').
    - type tests in an if / cond: a jump, not a value then ?G. consp
      has g (not a cons); : 00 oo numberpIF, : 01 oo symbolpIF (ivm_colon
      has the slots).
    - a defarray's size is tagged: twice the room (l.bnf SAFE notes).
    - quoted lists are consed at run time, each time: static conses
      need the data relocated (their car / cdr are addresses).
    - nil is 0, the number: (print nil) is 0, in a list too.

NEXT ---- Lisp: compile at run time, a code object (2026-12-09) ---
    (compile 'f): f compiled (arm), its symbol's value a code object; ev
    calls it, as it calls callc's now: transparent to the interpreter.
    - a code object: a heap object xxx01, its tag byte 129 (128+: not a
      symbol), car its entry, cdr its arity. Not a bare address: on arm
      code is 4 aligned, an even word is a number in SAFE
    - the values now: (closure params body env) walked; 30200 + i
      (./mclisp FOO.l, callc); a code object called
    Patching it into a running image: the compiler sees the whole
    program now.
    - slots: a frame is a fixed range of mem[], laid out for all of it,
      254 slots + consts. A new one needs mem[] room past memsz (the
      slot changelist first)
    - registers: -Or gives slots x21.. for all of it. New code: plain
      arm (2.7x slower than -Or, ~75x faster than ev) or a reserved set
    - names: the program's vectors, globals' slots (its .sym, loaded)
    - code memory: mmap PROT_EXEC, __builtin___clear_cache
    - the compiler in it: parse.c l.bnf ivm-gen + the JIT's arm half,
      ~200 KB of C: a C runtime with it, not the asm lib alone
    Steps:
    1. the code object (tag 129), ev calls it; callc's become them
    2. (compile 'f): f's source out, ./mclisp FOO.l again (~60 ms),
       exec it (the REPL's state lost)
    3. in the image: after the slot changelist, mem[] room, its
       registers, the compiler linked in

NEXT ---- slots past 254, the layout (2026-12-09) ---
    The compile summary (parse.x, at its end) shows where they go.
    - wide operands: the compiler 16 bit slots inside (the type in its
      own byte). In the image an operand 240..255 is wide: & 0xf the
      high part, the next byte the low: 4096 slots. A flag in the
      blob's flags (BLOB_WIDE): the 6502 VMs (ivm.c cc65, ivm-vm.asm,
      fix) refuse it. parse.x as a program: ~2650 slots at worst (no
      frame shared), under 1000 usually
    - jumps: one byte; wide inside makes the code bigger before the
      squeeze: emit the short form below 240, never grow on the pack
    - fp: a byte (zp.fp, the fp table). Only for small images: a wide
      one can have word fps
    - the layout: HOT (0..31: short L, arm -Or registers), the frames,
      the other globals, the consts (they fall away in the JIT: no
      memory wasted). HOT: REGISTER globals, then globals by their
      load count (loads ~5x stores)
    - per function / block consts (as Smalltalk did): the JIT's
      consts never need a slot
    - 1..8 (load local, frame relative): not used, also not in the
      IVM. Enable, measure (bytes, speed)
    - closures copy a frame's region: on arm -Or a slot in a register
      isn't in mem[]. test-lisp-closure.l man-or-boy pass on arm-Or
      now: a test of a closure over a hot (register) local, to be sure
    - packing and calls through a pointer (#'f, apply): one taken
      function and no frame shares (fexcl all, gen_pack). Instead: a
      function with an apply (e / f) calls every taken one: fneed over
      that graph after the parse (forward calls too), only a cycle's
      functions exclusive; a leaf (calls nothing) always shares. With
      the rule off (unsafe, to measure), slots:
        test-lisp-apply.l          76 -> 46
        test-lisp-apply-nested.l   44 -> 33
        test-lisp-apply-perf.l     38 -> 29
        test-lisp-man-or-boy.l     60 -> 52
        test-lisp-closure.l       107 -> 107
        repl.l                    176 -> 176 (its frames straddle)
    - mutual recursion: there are no forward calls (Lisp, C), only
      through apply: gen_fneed (call graph) makes a cycle's frames
      exclusive. But at run time a function re-entered through apply
      shares its one static frame: test-lisp-apply-recurse.l fails
      (VMs hang, zsim arm-Or 10 30 2042, not 10 60 2064; at -O0 too).
      Fix: an apply that can reach the caller saves its frame, as R
      does for a self call (NEXT)

NEXT ---- Lisp: repl.l (./mclisp), the interpreter (2026-12-09) ---
    read.l + repl.l, cat-ed (no load), -DSAFE, -O0. Runs
    test-byte-sieve-array.l (cat it, then (main)), test-repl.in.
    Limits it is at:
    - bytecode: 4068 of parse.c's 4096 (MAX_BIN_LEN; -DMAX_BIN_LEN=8192
      builds a bigger one). Anything more in repl.l needs it raised.
    - slots + consts: 254 for the whole program, consts 128. A number
      is a const (each, tagged), so is a symbol in a quote (each):
      codes come from a string, read. -O0 219 of 254, -O 176 (see
      NEXT: slots past 254)
    - jumps: forward 255 bytes, a loop's back 255: ev's tail is (ev ..)
      (T), not a while; setq's setting is store.
    - the 6502 JIT: 19K of code (JIT_OUT_MAX was 8192). Atmos: 22K +
      the heap, not run.
    - -O compiles it now (globals and frames one bump, gen_pack sorts
      them out): ./mclisp is -O (2026-12-19; -O0 had no room for
      test-lisp-GOL-sparse-R-pm.l: 237 of 254 at -O)
    Open:
    - GC: the host VM, cc65's ./ivm, the 6502 JIT images (zsim ztap)
      collect; not yet the others, arm (see "The GC: where it is").
    - strings: "text" is its address (a number); print princ know the
      ones read (strs), not in a list: (list "a") prints a number.
    - load: (load "read.l"), a real include in parse.c (file, line), so
      errors say read.l:12. Then test-lisp-safe-eval.l is no copy.
    - errors: car of a number stops the VM (host check); a REPL error
      should go back to the prompt.
    - test-repl.in: not in ptest (stdin). ./mclisp test-repl.in | diff.
    - ptest's mclisp row: 9 of 29 .l tests run in the REPL. Missing:
      cXXr past cadr cddr caar, intern symbol-name, push pop, funcall
      #' labels flet, (defarray v '(1 2 3)), word arrays (it's bytes),
      typed params (:char c), a test's names that are repl.l's.
    - ./mclisp FOO.l: callc 4 args at most; FOO.l's globals (defvar)
      not seen by the REPL; its names clash with read.l / repl.l's
      (prefix those?); the slots: 193 + 56 consts of 254 with fib fac.
    - callc is a cond, (zerop (decf j)) per function: linear. arm, 2M
      calls (2026-12-19): the loop 0.10 s, (f1 i) 0.20, (f10 i) 0.27,
      (f20 i) 0.30 (20 functions). Instead: the symbol's value the
      function itself (#'f, a vector), ev calls it (funcall: e / f),
      every one as f1. Then they're fn_taken (no vector compaction),
      and called dynamically: their frames need R's save (below)
    - dynamic calls (funcall apply, #'f in a variable) can re-enter a
      running function: its one static frame (test-lisp-apply-recurse.l
      fails, at -O0 too). Fix: the call saves the callee's frame and
      puts it back after, as R. Static calls (a defun's own calls by
      name) are known at compile time: R already does it there
    - signed: the 6502 (ivm-lib.asm pr_one) and the host VM
      (ivm-lisp-safe.c lisp_prin1) print unsigned, < > / % unsigned:
      SAFE 15 bits, 0..32767; the REPL's codes (30100...) need it.
      arm is signed (l.bnf #signed, _opprin1 asr). Signed there too:
      codes below 16384 (or untagged), then prin1 asr + a -
    - a top level (main) in a .l: an error ("trailing input", only
      defun defvar defconstant defarray there). Skip it in l.bnf:
      one file for ./mc, ./mclisp and SBCL (which needs it)
    - the 6502 JIT: recursion deeper than ~41 (merge-lists, 6 bytes a
      level) blows the hardware stack, no check (test-lisp-recurse-deep.l,
      test-lisp-GOL-sparse-R-pm.l on zsim). A check at the call, or R's
      saves in memory as the VMs

---- VM sizes - minimize (2026-12-10) ---
    The cc65 VMs link all of ivm-lib.asm for x 38..40 (intern prin1
    readline): +3.6 KB each (ld65 takes a module whole).

      ivm.sim        24,595 -> 28,317
      ivm-asm.sim    21,260 -> 24,844
      ivm-fixed.sim  21,004 -> 24,844

    They need only cut 4's intern prin1 (pr_one, malloc, memset), cut
    5's readline getchar, cut 1's putchar puts, putnum. Ideas:
    - IVM_VM: assemble only those (.ifndef IVM_VM around the rest)
    - ivm-lib as an ar65 library, a module per unit (mklib's units):
      ld65 takes only what is referenced
    - the VMs use the lib's mul div mod putnum too (now ivm.c's C)

---- Lisp SAFE: car / cdr of no pointer is nil (2026-12-09) ---
    A word with its low bit 0 (nil, a number) is no pointer: its car /
    cdr nil, t's too. test-lisp-safe-car-num.l.
    - host VM: LISP_NOPTR (ivm_safe: the blob's BLOB_SAFE), not the
      check's stop. arm: tbz x0 #0, cmp #1 b.eq (t), ldr: 4 words a step
    - 6502 JIT, 6502 VMs: not yet (its car reads at any address: an lsr
      bcc a step). The test fails there.
    - arm, t not 1 (Jonas): t any mapped symbol (its car cdr 0), then a
      step is tbz + ldr (2 words, no cmp). In SAFE an odd const 1 is
      only t (numbers are even). Where 1 is made: the const pool (the
      image: patch 1 to t's address), cset in < = > ? (csel x0, xT,
      xzr: the same 1 word with t in a register), _opprin1 (t: its
      address). if / when / while / cond test ?G: fused, no value.
      and / or: each part ?G, the value the last part's (a compare's:
      cset, so t).

---- Lisp: APPLY (e f) needs what R does for direct calls ---
    A direct call saves what a nested call would overwrite (R, the
    save at "f("); an apply doesn't yet:
    - an applied function that is running: e enters its static frame
      again, its return link is overwritten, it hangs. The callee is
      only known at run time: e checks if its frame is live, saves it
      as R does. Its test, test-lisp-apply-reenter.l (not in ptest
      yet: it hangs, a 30 s TIMEOUT a variant), when fixed:

        ; test-lisp-apply-reenter.l - an APPLY of a function that is running
        ;
        ; fr applies itself through app: e enters fr's static frame
        ; while fr is live.
        ;
        ; Expected output at each line.

        (defun app (g n) (g n))

        (defun fr (n)
          (if (= n 0) 0 (+ 1 (app #'fr (1- n)))))

        (defun main ()
          (print (fr 3)))                        ; 3
    Done (2026-12-09): an apply in another apply's arguments (or a call
    that applies): the args staged before it go to temps, copied to the
    proxy before the e (parse.c apply_unstage, test-lisp-apply-nested.l).
    Done (2026-12-08): (funcall #'f ..) of a defun is a direct call
    (l.bnf), so R / T inside f itself (test-lisp-funcall-self.l).

---- Lisp: a :char parameter keeps the word ---
    Done (2027-01-01): a :char let / let* binding stores by s (l.bnf V
    v; its byte, 00yy), as setq: 300 is 44. A :char parameter given 300
    stays 300, by choice (Jonas): types are advisory, parsed to share
    code, used where cheap (MeteoriC-man.md). Maybe later: a warning at
    a :char parameter that it isn't cut

---- C: struct pointer arithmetic ---
    Done (2026-12-08): it was silent, p++ p + n on a struct pt * stepped
    2 bytes, not the struct. Now struct pointers have their own type P
    (c.bnf T, an array of them stays W: ps[i]) and p++ p + n p -= n
    p[i] on one are errors (c.bnf rule b, man-struct-err.c,
    test-struct-err.c).
    TODO: do it right instead: a step of fields * a cell, the cell
    sizeof(ivmvar) (H's step), never a constant 2: 8 bytes on arm64. The
    same for sizeof(struct ..) and the other \#0002 in c.bnf: the
    6502's cell, wrong on arm64.

---- C: struct assignment a = b: a memcpy (op V) ---
    Now an error (a struct variable is its address). Make it a copy:
    V a b size (as memcpy(&a, &b, sizeof(a))), the size in bytes from
    the struct's fields (a cell each). Also *p = *q, p->f chains stay
    as they are.

---- Pascal: p.bnf next steps ---
    Done (2026-12-08): p.bnf, a new grammar on the $E engine (tpi.bnf:
    outdated, parses nothing). ./tc ./mc use it. The byte sieve: 74 B,
    the C one's ops, fewer cycles. The checklist: MeteoriC-man.md,
    Pascal (p.bnf). Next:
    - records (c.bnf's structs), var parameters, case
    - error recovery (\! stops at } only: Pascal's end)
    - self tail calls: f := f(..) as the last statement, T
    - plain exit in a function returns 0, not the result so far (fpc:
      f := 5; exit gives 5). Load f's result cell, then X: the cell is
      capture 1 of rule F, out of reach in a statement (K): a directive
      for "the current function's result", or exit as [Q] only in a
      procedure. exit(v) works (man-pascal-quirks.p)
    - typed constants (initialized arrays), string
    - ptest-stamp: p.bnf tc (and l.bnf lc, test-*.l .p) are not in it


-- To chain car and cdr traversals on the 6502 without temporary zero-page variables or stack spills, load the low byte into X (or Y), overwrite zp_ptr+1 directly from the high byte, and transfer X into zp_ptr.
Because your cons cells are stored directly at the ...11 address (car at offsets 0, 1 and cdr at offsets 2, 3), each link in a chain takes just 5 instructions (15–16 cycles) once Y is set.

1. Inline CAR and CDR Chaining Primitive

ca65
; Input:  zp_ptr points to cons cell (...11)
; Output: zp_ptr updated to (car zp_ptr) or (cdr zp_ptr)
; Clobbers: A, X, Y

; --- CAR (offsets 0, 1) ---
        LDY #$00
        LDA (zp_ptr),Y      ; A = low byte of car
        TAX                 ; stash low byte in X
        INY                 ; Y = 1
        LDA (zp_ptr),Y      ; A = high byte of car
        STA zp_ptr+1        ; overwrite high byte FIRST (safe: won't read zp_ptr again)
        STX zp_ptr          ; overwrite low byte

; --- CDR (offsets 2, 3) ---
        LDY #$02
        LDA (zp_ptr),Y      ; A = low byte of cdr
        TAX                 ; stash low byte in X
        INY                 ; Y = 3
        LDA (zp_ptr),Y      ; A = high byte of cdr
        STA zp_ptr+1        ; overwrite high byte first
        STX zp_ptr          ; overwrite low byte
Use code with caution.
Why the order matters: Writing STA zp_ptr+1 before STX zp_ptr avoids clobbering the pointer while you are still reading from it, eliminating any need for a second zero-page scratch pointer.

2. Multi-Step Chains (cadr, cddr, caddr)

When chaining car after cdr (or multiple cdrs in a list walk), you can fuse Y updates instead of reloading LDY #$00 every step:
ca65
; Example: (caddr x) -> cdr, then cdr, then car
        LDY #$02            ; step 1: cdr
        LDA (zp_ptr),Y
        TAX
        INY                 ; Y = 3
        LDA (zp_ptr),Y
        STA zp_ptr+1
        STX zp_ptr

        DEY                 ; Y = 2 (1 byte, 2 cycles vs LDY #$02's 2 bytes)
        LDA (zp_ptr),Y      ; step 2: cdr
        TAX
        INY                 ; Y = 3
        LDA (zp_ptr),Y
        STA zp_ptr+1
        STX zp_ptr

        LDY #$00            ; step 3: car
        LDA (zp_ptr),Y
        TAX
        INY                 ; Y = 1
        LDA (zp_ptr),Y
        STA zp_ptr+1
        STX zp_ptr
Use code with caution.

3. Tightest nthcdr / List-Walk Loop (18 cycles per hop)

If you are walking down a list of unknown length (nth, member, length, assoc), keep Y toggling between 2 and 3 without ever calling LDY #$02 inside the loop:
ca65
; Walk X steps down CDR chain (assumes X > 0)
        LDY #$02            ; initialize Y = 2 once before loop
walk_loop:
        LDA (zp_ptr),Y      ; Y = 2: fetch cdr low byte
        PHA                 ; stash low byte on hardware stack (frees X for counter!)
        INY                 ; Y = 3
        LDA (zp_ptr),Y      ; Y = 3: fetch cdr high byte
        STA zp_ptr+1        ; update high byte
        PLA
        STA zp_ptr          ; update low byte
        DEY                 ; reset Y = 2 for next iteration
        DEX
        BNE walk_loop
Use code with caution.
• Zero extra ZP variables: Uses only zp_ptr (2 bytes) and 1 byte of hardware stack depth.
• No page-crossing cycle penalty: Because every cons cell starts at ...11 ($xx03, $xx07, ..., $xxFB, $xxFF), wait—check $xxFF!

4. Subtle Edge Case: Cons Cell at $xxFF

Because cons cells live at ...11 (3 mod 4), one out of every 64 cells lands at $xxFF:
• Byte 0 (car lo) is at $xxFF
• Byte 1 (car hi) is at $(xx+1)00
• Byte 2 (cdr lo) is at $(xx+1)01
• Byte 3 (cdr hi) is at $(xx+1)02
The 6502's (zp_ptr),Y handles the page wrap automatically (just costing +1 cycle on Y = 1, 2, 3 when zp_ptr == $xxFF), except if a cons cell ever starts at $FFFF (which wraps to $0000 in zero page)—something your allocator naturally avoids as long as heap stays below $FFFB.
If you want to optimize the 6502 VM further, we can look at:
Fast cons allocation on 6502 maintaining the ...11 stride6502 tag-check dispatch (number vs cons vs symbol) in minimal cycles


-- 6502 JIT cdr in 10 B, as car (emit_car_ax): a zp pair P = {$02,
   page}, $02 written once at startup. Then cdr of AX:
     tay; stx P+1; iny; lda (P),y; tax; dey; lda (P),y
   (car: the same through ($03),y, $03 always 0, $04 the page.)
   Costs 2 zp bytes (Atmos: tight). Now 12 B / 22c a cdr step.

   The byte holding 2 is a mask too: BIT P (Z = !(A & 2)) tests a
   pointer's bit 1, xxxx1x: a cons (...11) or another tag. Look at
   the variants when adding the type tests (consp atom numberp ...,
   : 0# / g): BIT on a constant 1 / 2 / 3 byte, no AND #n; CMP #n.


-- optimize tail calls!
   test-byte-sieve-tail.l: test-byte-sieve-array.l with each
   loop a self tail call (T: a jump, no stack). Structural
   calls like these should be much cheaper. Or is it just
   the win of our looping operators (u n B)? Still nice.

   Both use the memset (l.bnf dotimes setf aref):

   | backend | array       | tail        | cost |
   |---------|------------:|------------:|-----:|
   | ivm     | 380,617,940 | 598,843,205 | +57% |
   | asm     | 131,007,579 | 184,245,295 | +41% |
   | fix     | 104,769,865 | 157,052,526 | +50% |
   | zsim    |  14,819,622 |  20,157,340 | +36% |
   | jit     |  16,932,047 |  23,884,993 | +41% |
   | zit     |  14,652,793 |  20,072,003 | +37% |
   | arm     |    1,992 us |    2,186 us | +10% |
   | arm-Or  |    1,067 us |    1,301 us | +22% |
   | sbcl    |   16,928 us |   21,046 us | +24% |

   | bytes | array | tail |
   |-------|------:|-----:|
   | ivm   |   170 |  195 |
   | zsim  |   612 |  739 |
   | jit   |   379 |  547 |

   Where it goes, strike's inner loop:
     while:  <06> +05 S06 B10
     tail:   <04> +03 S04 <03> T0100
   k is staged on the proxy, prime reloaded, and T copies both
   params every round, though prime never changes.

   Ideas:
   - T: skip a param passed as itself (strike's prime)
   - a self T whose args only step params: plain S into the
     params (no proxy) when no later arg reads an earlier one
   - then the JIT sees a loop like while's

-- loop function call opt
   A loop function: its only self calls are tail calls (T), it
   calls nothing else (a leaf). strike in test-byte-sieve-tail.l.
   It is a loop with its params as the loop vars.

   The call from scan today:
     <18> +19 S04 <19> (00)
   args into strike's static frame, then a call / return each
   prime.

   Ideas:
   - inline it at the call site: the args go to its params, its
     T becomes a jump back to the loop top, its return a jump
     out (ACC the value). No call, no return
   - only when small, or called once (else the bytes grow)
   - the params stay the callee's slots: a nested loop is two
     sets of slots, as dotimes / while
   - with the T opt above, strike becomes the same code as the
     while in test-byte-sieve-array.l
   - scan sieve aren't leaves (they call): first strike, later
     maybe loop functions calling loop functions (nested loops)

   But: inlining a leaf may be a bad choice. -O frame packing puts
   every leaf (fneed 0) at the bottom cells: all leaves share the
   same slot numbers. arm-Or gives registers per slot number,
   scored over the whole program, so those shared cells are the
   most likely to get one.
   - inlined, the loop's vars are the caller's own cells, higher
     up, competing alone. The caller isn't a leaf: it calls others
     and loses that place itself
   - so the leaf call may be the faster one. Measure (arm-Or, and
     the 6502 once it keeps slots in zp / registers) before doing it
   - maybe: inline only into a caller that becomes a leaf by it
     (strike into scan: scan's only call), then scan is the leaf
   - MeteoriC-man.md "Leaf functions": the advice for users

-- clang clang.s DIFFER on test-array test-arrayinit:
   sizeof of an int array assumes a 16-bit int, clang's
   is 32-bit (in ptest.result too, not a regression):
   - test-array:      sizeof(int w[10]) 20, clang 40
   - test-arrayinit:  sizeof(w) / 2 3, clang 6;
                      int z[4] sizeof 8, clang 16
   Portable: sizeof(w) / sizeof(w[0])? Or keep them,
   they check our 16-bit sizeof.

-- TODO: ` nn ii should be our operator that does CELLS!
   for pointer arith: p - x + 1;  === p += (0 - x + 1)<<n
   where n == 1 or 6502 or n == 3 for 64 bit etc. 

-- Also: we can make ,ivm extensible. 16 last slots not
   to be used by any image "small-target", platform.
   I.e., we're limited to 256-16.
   
   However, for larger targets, with larger platforms
   we allow for larger mem[] sizes (up to 4096 for arm).
   by encoding OAQ-28K slot numbers in bytecode!
   Furthermore, an image can have an extended pointer
   area, iff any constant >= 0xffff: it could trigger
   big model immediately, where n constants get's OAQ-28K
   encoded. Are we interested in making it the default?
   It's relatively small savings typically.
   
   Remaining issue is word-arrays. Do they imply imply
   small model and 2-byte words, can they be converted?
   Problem is we don't know if it's a const array!
   
   Also, the vectors are relocated, and then "constant
   DATA pointers", are currently limited to 64K.
   
   TODO: are the const vectors ordered in increasing order?
   If we packed them with OAK-28K we could handle it...

   One possibity is to start byte arrays on odd offsets.
   And word arrays on even.

   We could just have one flag byte (do we have any?).
   Alt, have a implied word size word: (bytes,shifts)
   Normal is (2,1), 64 bit is (8,3) and 32 bit is (4,2).
   it could run in 64 bit but it would then know it needs
   to convert the const values.

--- Opt flags

    -Or: (arm) do register assignment optimization
    -Oa: (arm) nop Alignemnt of loop starts
    
--- TODO: 
The -C (Check) Flag Cluster

    -C0: No checks, no dynamic type dispatch, know what you do and what is pointer!
    -Ca: All checks enabled (equivalent to -Cbsonpi, --pascal alias!)
    -C:  the same as -Ca ("Pascal mode": safe, checked)
    -Cb: Bounds checking (array indexing)
    -Cs: Stack overflow checking (crucial when the 6502 hardware stack is 256 bytes or cc65's software stack is tight)
    -Co: Overflow checking (integer wrap-around)
    -Cn: Null pointer dereference checking
         The cheap form first (2026-12-07): at exit, check that $00-$03
         (NULL, lisp's nil: car and cdr) are still all 0. If not,
         print a warning ("%Warning: NIL / NULL ($00-$03) overwritten: a write
         through NULL, or setcar / setcdr on nil"). Catches it late but
         costs nothing on the way: ~20 B in the exit part (lda $00, ora
         $01 / $02 / $03, beq ok, the message), only in a -C image. The
         JIT / lib's job (the exit startup part), so the JIT needs the
         flag too: its own -C, or a bit in the .ivm header.
    -Cp: Pointer alignment / valid RAM range checking (e.g., catching accidental writes to ROM or zero-page)
    -Ci: Initialized variable checking (compile-time warning/error)

    Not -p / -P: by convention -p is profiling (cc, prof) and -P is the
    preprocessor's "no #line markers" (cpp, gcc -E -P). -C is Free
    Pascal's family (-Cr range, -Co overflow, -Ct stack, -Ci I/O). Free
    here: parse.x has -v -O -S -i -B -c, ivm-jit.x -z -a -o -t (-C vs
    -c: say "checks" in the help).

    can be combined -Cbsonpi


# MeteoriC-65 (parse.c c.bnf): next, after the manual (MeteoriC-man.md)

## The VMs and memory: who gets what (2026-12-18)

Today each piece takes memory on its own, as if it ran alone:
- cc65 ./ivm (ivm-gc.c): gc_init takes all of malloc's heap but
  GC_RESERVE (3K): its region, cons pages from the top, objects from
  the bottom. Never given back (until the next run)
- malloc beside it: R records (each R save), intern's 1K blocks, bss,
  M (calloc), the image itself, mem[]
- the JIT images (ivm-lib.asm): pagealloc bumps up from the bottom
  (cons pages among them), malloc bumps down from the top; the GC's
  roots the zero page, the stack, mem[], data and malloc's blocks
- the host: one soft heap, 32K

The cooperative window system (README: a process is a window, up to
16, event driven) will run several VMs / programs side by side. They
must coexist:
- a program's memory its own, given back when it ends (or is killed)
- no "take all": a budget per program (ivm-gc.c's GC_BUDGET is one:
  pages as needed, a collection first), growing on demand, a floor
  kept for the system (the windows, the terminal)
- give back: whole empty cons pages after a sweep (none today), a
  shrinking region
- one page allocator for all (ivm-lib.asm's pagealloc?), pages
  owned by a process; malloc's blocks the same
- a collection is a pause for that program only: between events (a
  yield point), its time bounded (GC-DESIGN.md: < 50 ms, lazy sweep)
- roots: per process (its mem[], stack, data), not the zero page's all

Decide before the window system's processes: the allocator's API, the
budget, what "out of memory" does to one program (not the system).

## Lib units: packing ivm-lib into images (2026-12-07)

Done: a host -o image has the startup, then only the lib units its code
calls (and what they need), packed and relocated. mklib finds the units
(listing) and the relocations (an o65 link); ivm-image.c packs.

TODO:
- Done (2026-12-07, on by default; -DLIB_NOPAGEPAD: off): hot lib
  loops across a page, +1 c a turn. mklib writes the loops (each
  .assert >* = >@l) to the .bin; ivm-image.c pads in front of a unit
  whose loop would cross, says so (%Info: lib: PAD ...) and shows it in
  MEMMAP.
  Measured over ptest-host (2026-12-07): without it 22 tests 1-5%
  slower on zsim (_opputnum's digit loop across a page); with it 10 B
  an image and the cycles are back (addr 17,941 -> 17,061, incdec
  60,482 -> 57,757, string 29,622 -> 28,642). The table: ivm-image.c
  hl_layout. Jonas: on, as long as each pad is shown. Printing's own
  cost is bigger still, see the next item.
- Better: native printing, straight to screen memory (Atmos), not a
  ROM call / putchar a char.
- The 6502 build's own images (ivm.c): still cuts.
- Done (2026-12-08): arm lib units. mklib arm splits ivm-lib-arm.asm at
  its named labels (arm_units), the branches between units are its
  relocations (B imm26, C imm19, T imm14, A adr). arm_gen's lib calls
  mark their units (ARM_LIB: hl_at), the image packs those (hl_alayout:
  mod 16 only for a unit with a .p2align 4 loop) and patches them
  (hl_apack). memcmp strchr memchr end in _ret0 _ret _retcmp, their own
  units.
  - big-byte-sieve arm-Or 1033 -> 937 B, same output
  - strlen -656 B (no _opmove before it)
  - ptest-host: 102 arm-Or images smaller, none bigger
- Done (2026-12-19): cons in the lib, with its GC (ivm-lib-arm.asm
  _opcons _opgc _opgcinit; was arm_cons[] in the JIT, no GC):
  GC-DESIGN.md "arm64's GC". As units: only the images that cons.
- arm: a closure whose malloc fails (0) is called anyway: a jump
  through vector 0 (seen when the GC's region blocked brk). Check it:
  out of memory, exit 255.
- The NOP padding before _opputnum (0 B now): only for cut images.
- Lisp safety: cons never fails (no memory: a dummy cell $0103, see
  _opcons). But setcar / setcdr on nil would write $00-$03 and break
  NIL and NULL for everything after. Make them check (nil: do nothing),
  and keep internal code from bypassing that.
- JIT code placement: a program's cycles move ~1-2% with where its
  code lands (test-byte-sieve-prime: code at $0413 13.05 M, at $0463
  13.35 M). Branches across a page in the JIT's own loops.


Your swap method, in the JIT

  Arguments are pushed on the stack instead of staged into the callee's frame.
  At the call, R swaps the top nn stack entries with the callee's parameter
  slots, then calls, and on return pops and restores. Per parameter that's one
  push, one swap, one pop. With a slot in a register, the swap is ldr x9,[sp] /
  str reg,[sp] / mov reg,x9.

  It's faster, and it removes the whole class of bugs rather than patching it.
  The outer call's x sits on the stack, not in foo's frame, so neither foo(x,
  foo(y, z)) nor foo(x, g(y)) can overwrite it. No save at foo(, no proxy, no
  reaches() needed for this.

  For self-recursion, locals and temps that are live across the call still need
  saving. They get pushed at the call too (the fsz beyond the params).

  Can the 6502 JIT do it from today's bytecode?

  Mostly yes. The JIT can read today's bytecode as:
  - S proxy.k → push. Nothing but call_stage reads the proxy, and nesting order
    matches stack order.
  - R f nn fsz (save) → remember fsz, emit nothing.
  - R f|$80 → swap nn-1 params with the stack, ACC → last param, push the live
    locals, JSR, then restore.

  The exception is R g|$C0, the indirect case. There the outer foo(x, ...) was
  a plain call that stored x straight into foo's frame, so the JIT must still
  save foo's frame at the save point, as it does now.

  The clean fix is in the compiler: stage those calls' arguments the same way.
  That would remove |$C0 and the "two frames" error, and the VM and JITs would
  all agree.

  The 6502 stack

  It's 256 bytes, and every slot is 2 bytes. fib(15) (depth 15, about 6 slots
  plus the return address) uses about 200 bytes. ack or deeper sorts would
  overflow it. Options:
  - a software stack in memory (a zero-page pointer and (zp),y), slightly
    slower
  - or the hardware stack while there's room, then fall back to the heap

  Suggestion

  1. Implement the 6502 JIT's R with your swap method, reading today's bytecode
     as above.
  2. Then consider making the bytecode match: push-style argument staging for
     these calls instead of the proxy and the early save. The VMs get simpler
     too. It would likely need a push op, so a letter, which is your call.

  Should I start on 1 once the regression run is in and this is committed?




--- 
Here are both tests on the new code:

  ┌────────────────┬─────┬────────┬────────┬──────┬──────┬──────┬──────┐
  │                │ pc- │  ivm   │  asm   │ zpji │      │ cc65 │ osca │
  │      Test      │ O0  │  cyc   │  cyc   │  t   │ hjit │  cyc │  r   │
  │                │ ops │        │        │      │      │      │ cyc  │
  ├────────────────┼─────┼────────┼────────┼──────┼──────┼──────┼──────┤
  │ test-fun-recur │ 16, │ 242,81 │ 327,83 │ ok   │ ok   │ 515, │ 15,2 │
  │ se-const       │ 730 │      2 │      7 │      │      │  410 │   69 │
  ├────────────────┼─────┼────────┼────────┼──────┼──────┼──────┼──────┤
  │ test-fun-recur │ 16, │ 17,637 │ 18,737 │ DIFF │ DIFF │ 516, │ 583, │
  │ se             │ 759 │   ,739 │   ,332 │ ERS  │ ERS  │  121 │  032 │
  │                │     │        │        │ 2/4  │ 2/4  │      │      │
  └────────────────┴─────┴────────┴────────┴──────┴──────┴──────┴──────┘

  test-fun-recurse-const passes everywhere. With -O no R is left (134 BC), so
  the ivm and JIT columns only print constants. pc-O0 still runs the recursion.

  test-fun-recurse really recurses on every backend now:
  - ivm, asm, fix, arm: correct.
  - zpjit, hjit: DIFFERS 2/4. That's the missing R in the 6502 JITs, the same
    failure your unmodified run showed.
    

test-fun-recurse really recurses on every backend now:
  - ivm, asm, fix, arm: correct.
  - zpjit, hjit: DIFFERS 2/4. That's the missing R in the 6502 JITs, the same
    failure your unmodified run showed.

  Compared with your run of the same source on the old code:

  ┌────────────┬─────────────┬────────────┬────────┐
  │            │ old (yours) │    new     │ change │
  ├────────────┼─────────────┼────────────┼────────┤
  │ ivm cycles │  14,135,076 │ 17,637,739 │   +25% │
  ├────────────┼─────────────┼────────────┼────────┤
  │ ivm BC     │         169 │        175 │   +6 B │
  ├────────────┼─────────────┼────────────┼────────┤
  │ pc-O0 ops  │      14,543 │     16,759 │   +15% │
  └────────────┴─────────────┴────────────┴────────┘

  That's the cost of the split: two R dispatches per call instead of one, plus
  copying the proxy slot into the record. The +6 B is 2 B more at each of the 3
  call sites.

  The VM columns are about 35x slower than cc65 here. That isn't new: each
  recursion level does a malloc and a free through the VM.

  If the speed matters, there are two cheap options:
  - Skip the save when it isn't needed: a 1-parameter self-call has no staged
    arguments to protect. Moving the save back to the call itself would make
    those sites cost what they did before.
  - Allocate from an arena instead of malloc/free per level.

  The rax baseline is still running.


--- fib inline second call!


  fib (-Or 98 ms, clang.s 65 ms): most of the gap is that clang changed the
  algorithm.
  - What clang does: it keeps the first recursive call, fib(n-1), but turns the
    second, fib(n-2), into a loop with an accumulator:
  loop: sub  w0, w20, #1
        bl   fib              // fib(n-1): a real call
        add  w19, w8, w19     // acc += it
        sub  w0, w20, #2      // n -= 2
        ...
        b.hi loop             // fib(n-2): no call, the loop goes on
    So it makes about half the calls. This is "tail recursion modulo
    accumulator": return f(a) + f(b) keeps one call and loops on the other,
    accumulating the +.
  - What we do: two real calls per level, as written. Each R costs:
    - sub sp, str of n (and the temporary), mov x21, x0, bl, ldr back, add sp
    - the entry's stp x29, x30 / ldp

    That's about 9–10 instructions of overhead per call, against clang's ~4.
  - Options:
    a. In ./pc: generalize your T to the accumulator form: return f(x) + e /
       return e + f(x) with + (or *), compiled as "acc += e; loop with T". The
       VM and the 6502 JIT would gain too. That's the ~2× on fib.
    b. In the JIT: reserve R's save area once per function, at entry, instead
       of a sub sp/add sp around each call, and use stp/ldp pairs. That saves
       ~3–4 instructions per call, maybe 10–15%.
    c. A real calling convention, params in callee-saved registers rather than
       static frame copies. That fights the static frames R exists to save, so
       it's a much bigger design question.

--- tail
tail (-Or 59 ms, clang.s 41 ms): the loop is already tight; the gap is the
  arithmetic.
  - clang's loop (it inlined walk into main), 4 instructions:
  loop: madd w12, w19, w9, w10    // x * 75 + 74 in one instruction
        adds w11, w11, #1
        and  w19, w12, #0xffff
        b.lo loop
  - Ours, 7 instructions: mul, add #74, and, the counter sub, two movs, cmp/b.
  - Why it matters: as found above, the loop is bound by the chain through x.
    clang's chain is madd → and; ours is mul → add → and, one step longer, and
    our mul is 64-bit, which is slower than a 32-bit one on many cores. We
    can't use 32-bit, since a word is 8 bytes on arm.
  - The JIT fix: a rule fusing * v followed by + c or + slot into a madd. That
    takes one step out of the chain, perhaps 15–20% on tail, and it helps any a
    * b + c (matmul's index arithmetic too: i * 60 + k becomes one madd).

  My suggestion: the madd fusion next. It's small and fits the rule machinery,
  and it helps tail and matmul. Option 1 for fib is your compiler's side, and
  arguably the bigger win overall, since all the backends would benefit.

=======

--- 
  1a, nested calls, not included: checking while the arguments are
  staged also rejected foo(1, foo(2, foo(3, 4))), which compiles
  correctly today by folding. I'd also misread a stale .ivm there at
  first. A correct check would scan the code when the outer call is
  emitted, after any folding. Your push/swap design would fix it
  properly instead.

  A separate bug the tests turned up, in the 6502 JIT, already there
  before my change: a global changed inside a recursive function is
  lost.
  int n;
  void f(int k) { if (k == 0) return; n++; f(k - 1); f(k - 1); }
  With f(3), the VM and arm give n = 7; the 6502 JIT (zpjit, hjit)
  gives 1. The committed compiler gives the same, so it's not from
  this work. I kept it out of the new test, which now prints only r.



--- Ran 1 shell command


    ❯ 3 a R is a misunderstanding. I don't understand why it pushes the value on
      the stack on by one inside R. I'd just expect it to A) after it's been
      called and R's frame is filled, it allocates N bytes, size of frame of
      callee function. It then copies it's own frame params to callee, setting
      return to itself-copy back, then just "goto callee". callee returns, R
      copies the values back to callee and then it "returns" to caller. You seem
      to have added a stack there... Which is one stack function used by everyone?
      Or are you inlining it's functionality? Now, what I did on 6502 my assembly
      BNF parser variant compiler -  in this case "recursive call, or
      nested/straddled": Normally I'd use static frame slots to call functions,
      however in these cases callee frame need to be saved and we have a mixup
      problem. Since we're exclusive (assumption in compilation to asm and jit)
      instead parameters are pushed on the stack, the R function is hte called
      with nn = number of paramerters and function to be called (and it knows it's
      frame address). it then just SWAPS callee-frame with the stack elements
      (not pullig not popping). At exit it gets back to R that just pops and
      restores to callee. Simple and always correct and solves all the problems!


● About R on arm: it matches your description A. It isn't a shared stack
  routine; each R site has the sequence inline:
  sub  sp, sp, #N          // allocate N bytes: the callee's frame size (fsz)
  str  x21, [sp, #...]     // save the callee's frame (the live slots), one str
  each
  mov  x21, ...            // copy the args from the proxy into the callee's
  params
  bl   callee              // "goto callee"; its ret comes back here
  ldr  x21, [sp, #...]     // copy the saved values back into the callee's
  frame
  add  sp, sp, #N          // free the N bytes
  The "stack" is just the hardware stack, used as the N-byte save area for that
  one call, and nothing else uses it. There's no return-address slot in the
  frame because bl/ret handle that. One step per slot, because arm has no block
  copy; with -Or most slots are registers, so it's a str per register. My
  earlier "3a" only meant the sub sp/add sp could happen once per function
  instead of once per R; the structure stays the same.

  Your 6502 design (arguments pushed on the stack, R nn f swaps the callee's
  frame with those stack cells, and swaps back at exit) is better on the point
  that matters. Each call's arguments get their own stack cells, so nested and
  straddled calls can't overwrite each other, and the ack problem can't happen.
  In the bytecode, all callers share one proxy frame, and that's the root of
  1a. The swap also saves a copy: the frame's old values land where the
  arguments were.

  Porting that to the bytecode would mean the arguments of R/T (or every call)
  are pushed rather than staged in the proxy. That's a change in the bytecode
  convention, the VM and ivm-gen, so it's your design call, and it would take
  new or changed op letters. Until then, the detection makes it fail loudly
  instead of computing wrong numbers.
  


--- 

  2. Gaps in the C the compiler accepts, all found by the big tests:
  - s + t * b[kj] doesn't parse, while t * b[kj] alone does.
  - A for increment like i = i + 100 isn't accepted (i += 100 is).
  - A braceless for nested inside another for doesn't parse.
  - Constants are 16-bit: 100000 silently becomes 34464 with no error. You
    mentioned having an idea for large constants. At least an error message
    would help in the meantime.

  3. Small, cheap JIT wins, if you want more speed:
  - R's save area reserved once per function instead of a sub sp/add sp around
    each recursive call, with stp/ldp pairs. Maybe 10–15% on fib.
  - ptest's small tests: subtracting the startup time (an empty program's)
    would make their arm timings readable. They're mostly noise now.

  4. Parked earlier: pointer arithmetic on arm. The compiler scales by 2 for
  int*, where arm needs 8, which is why addr, pluseq, incdec and memset differ.

  My pick would be 1: it can make any program silently compute the wrong thing.
  Should I dig into how ./pc assigns the proxy frame, and come back with what
  I find before changing anything?


    ──────────────────────────────────────────────────────────────────────────────
    ❯ 1 b qsort sounds bad. I don't see how that BUG happened, must be wrong
      during packing? 1 a bug is known, I thought naively that R woudl fix this.
      R is basically APPLY? That was only true when I though of it s form: "R n
      fidx para parb parc..." I think. Hmmm.... Any ideas? For now I'd be happy
      with detecting it and give error w reason. qsort has straddled calls?  2. a
      we have a priority enforcement but requireing a train of ops. You can add
      paraentesis (). The idea if it compiles it's correct. Otherwise it won't
      accept it.  for should have a general form tha allows any epxressions
      staetemenbts? for inside for, ah, yes I though so. It's on a burner list
      (TODO) 2 b. Large constans overflow - fine. Do it. 3. describe R's win
      again.... 3. ptest subtract overhead (sure, maybe with a 4711+cyc note,
      like the * ?


-- clang fib recursion while loop inlined and recrusive call:

  3. "T can't be generalized; it would have to know about the +?" Agreed, and T
  should stay generic. I meant a transformation in ./pc, not a new op or
  anything in the VM. The compiler would rewrite
  return fib(n - 1) + fib(n - 2);   // base: n < 2 -> n
  into ordinary code, roughly:
  acc = 0;
  while (n >= 2) { acc += fib(n - 1); n = n - 2; }   // one call per turn: a
  normal R
  return acc + n;
  That's plain bytecode: a loop, one normal recursive call, +. It's what clang
  does, and it's specialized in the compiler, which knows + is associative, not
  in the VM. Whether it's worth adding to ./pc is your call: fib-style
  recursion gains ~2×, other code nothing.
  

---- madd

● The madd fusion and test-big-calls are committed and pushed as cb1d671.

  ARM_MADDV:
  - Off (default): the build produces exactly the binaries I measured.
  - On (-DARM_MADDV): matmul gets its three madds, ready to measure on another
    core.

  3. The accumulator transform: you already have the right shape for it in
  c.bnf. Self tail calls come from a syntax rule:
  |return \i($Z);[\vX]
  \v turns a call to the current function into T. So the fib case could be
  another alternative tried before it: return \i($Z) + \i($Z); when both are
  the current function. It would emit the loop form: accumulate the first call
  through a normal R, step the argument, loop. Where it doesn't match, it falls
  through to the normal rule. That keeps it a pattern, compilable on the 6502,
  and it only matters for doubly recursive functions like fib. Low priority
  unless such code turns up in real programs.


--------- register alocation

❯ I though of them as single bytecode instructions saving space and speed during in…
● I'd do it in the arm JIT, whole-program, with no bytecode change. Static frames
  make most of the mess you describe go away.

  The call-tree analysis is already done. Your frame packer gives two functions'
  locals the same slot numbers only when they're never live at the same time. So a
  slot number is already a call-tree-safe storage location. Map slot s to register
  xN, permanently and for the whole program, and the register inherits that safety
  for free: overlapping frames share the register exactly as they share the memory
  slot. No save or restore around calls, and no second allocator.

  "Other functions wouldn't know" doesn't arise in the JIT. It compiles the whole
  blob at once, so every op anywhere that names slot s gets compiled to use xN. That
  includes globals, params written by a call (str FR_ACC becomes mov x21, x0), and
  T/R argument staging. Since every reference goes through the same mapping, nothing
  has to be pushed back to memory.

  The only real exceptions are memory accesses through addresses:
  - Address-taken slots (` s, i.e. &x) can be read and written through a pointer, so
    they stay in memory. vnalias is exactly that case.
  - R copies its frame to sp. It must also save and restore the registers that hold
    that frame's slots, which the JIT knows.
  - Anything else that reaches mem[] by computed address. As far as I know, nothing
    besides ` does.

  Choosing which slots (a prescan, like the one for jump targets):
  - Loop variables are explicit: the t u v n operands, and the targets of I/J/U
    inside a loop body.
  - Pointer temps are the base operands of ( ) [ ] @ ! r w ' ,.
  - Weight each use by loop depth, then give the top ~16 free registers (x5–x7,
    x13–x17, x21–x28) to the highest scores, skipping address-taken slots.
  - Constants: a register-mapped constant is loaded once in _start, and its movz
    disappears from loops.

  A function-local "move to a register for the loop" scheme (load before the loop,
  store after) is where it gets messy, as you say. A callee or a pointer may touch
  the variable mid-loop, so every call and every store through a pointer forces a
  spill. With static frames you don't need it: the static mapping gets the same
  effect without spills.

  What it buys:
  - L i → mov x0, x21, or nothing at all when the next op can read x21 directly.
  - + t → add x0, x0, x22.
  - n loop → add x21, x21, #1; cmp x21, x22; b.ls body, with no memory access in the
    loop control.
  - ( p i ) → ldr x0, [x23, x21, lsl #3].

  I can start with only the address-taken exclusion, R save/restore, and loop/pointer
  weighting, then measure dispatch-loop, bubble, qsort and byte-sieve with the new
  timer. Should I go ahead?

  The only real exceptions are memory accesses through addresses:
  - Address-taken slots (` s, i.e. &x) can be read and written through a pointer, so
    they stay in memory. vnalias is exactly that case.
  - R copies its frame to sp. It must also save and restore the registers that hold
    that frame's slots, which the JIT knows.
  - Anything else that reaches mem[] by computed address. As far as I know, nothing
    besides ` does.

  How it works:
  - Scoring: every load and store of a slot, in any form, counts 20^loop depth × its
    function's weight. A function's weight sums its call sites the same way, starting
    from main. Loop depth comes from backward jumps, so a loop's variable, its
    limit, and everything in its body score as loop code. A call inside a double loop
    multiplies the callee by 400.
  - Allocation: the top 16 slots get x21–x28, x13–x17 and x5–x7 for the whole
    program. Slots that are number constants (already immediates) or address-taken
    (`) stay in memory. _start loads the registers' starting values.
  - Direct operands: a mapped slot is used in place, e.g. add x0, x0, x21, cmp x0,
    x22, ldr x0, [x23, x21, lsl #3]. I J H U add to the register itself. The n loop
    step is add x0, x21, #1; mov x21, x0; cmp, with no memory access.
  - R saves and restores its frame through the same helpers, so registers holding
    that frame come back after the call.

-- ./pc TMP/test-rax-06-sieve.c                    --- parse ---
    TMP/test-rax-06-sieve.c:18: error: cannot parse (function not defined: sizeof)                                                              TMP/test-rax-06-sieve.c:18:   for(j=0; j < sizeof(buf)/sizeof(char);) TMP/test-rax-06-sieve.c:18:                                         ^ TMP/test-rax-06-sieve.c:18: error: cannot parse (function not defined: sizeof)                                                              TMP/test-rax-06-sieve.c:18:   for(j=0; j < sizeof(buf)/sizeof(char);)
    TMP/test-rax-06-sieve.c:18:                                         ^
    TMP/test-rax-06-sieve.c:18: error: cannot parse                       TMP/test-rax-06-sieve.c:18:   for(j=0; j < sizeof(buf)/sizeof(char);) TMP/test-rax-06-sieve.c:18:                                         ^ TMP/test-rax-06-sieve.c:49: error: cannot parse                       TMP/test-rax-06-sieve.c:49:         else
    TMP/test-rax-06-sieve.c:49:             ^

    According to RAXIS: not sure how cc65 gets that!!!

    (size, bytes)
					      osdk     osdk
		     cc65  llvm-mos    vbcc  lcc65  ...-1.x  kickc             sdcc
    \BYTES             -O       -Oz  -O=991    -O3      -O2         --opt-code-size

    sieve            1108      1162     914   1160     9745      C            10012

    sieve            10,318407   6,786242    7,559299   14,943291   16,502355         C   20,788032

    Fastest: llvm-mos (6.79s) and vbcc (7.56s) are fastests
    cc65: can't replicate... It's at 22s! see below

    ./ptest 06-sieve
    === ./ptest rax-06-sieve                                              =          - FAILED                - pc    - test-rax-06-sieve        =            ./pc TMP/test-rax-06-sieve                               = 12,568,166 cycles ( 1509 bytes) - cc65  - test-rax-06-sieve
    =  4,130,355 cycles ( 1057 bytes) - oscar - test-rax-06-sieve
    ~/GIT/OrwinClaude_1 $

    ./ptest byte-sieve-array
    === ./ptest byte-sieve-array
    = 334,348,469 cycles (  131 bytes) - ivm   - byte-sieve-array
    = 104,314,344 cycles (  131 bytes) - asm   - byte-sieve-array
    =  81,481,026 cycles (  131 bytes) - fix   - byte-sieve-array
    =  11,584,333 cycles (  478 bytes) - zpjit - byte-sieve-array  3.65 B/BC
    =       norun cycles (  465 bytes) - ztap  - byte-sieve-array  3.55 B/BC
    =  12,814,781 cycles (  274 bytes) - hjit  - byte-sieve-array  2.09 B/BC
    =  25,385,189 cycles ( 1106 bytes) - cc65  - byte-sieve-array  8.44 B/BC
    (-Cl -Oirs)
    =  22,792,649 cycles ( 1110 bytes) - cc65  - byte-sieve-array  8.47 B/BC
    BEFORE (printf)
    =  12,639,850 cycles ( 4337 bytes) - oscar - byte-sieve-array  33.11 B/BC
    =  12,822,517 cycles (  660 bytes) - oscar - byte-sieve-array  5.04 B/BC

    ./ptest byte-sieve-prime
    === ./ptest byte-sieve-prime
    = 333,853,144 cycles (  130 bytes) - ivm   - byte-sieve-prime
    = 104,322,336 cycles (  130 bytes) - asm   - byte-sieve-prime
    =  81,489,119 cycles (  130 bytes) - fix   - byte-sieve-prime             
    =  13,052,144 cycles (  707 bytes) - zpjit - byte-sieve-prime  5.44 B/BC  
    =       norun cycles (  696 bytes) - ztap  - byte-sieve-prime  5.35 B/BC
    =  14,981,309 cycles (  299 bytes) - hjit  - byte-sieve-prime  2.30 B/BC  
    =  26,598,152 cycles ( 1916 bytes) - cc65  - byte-sieve-prime  14.74 B/BC 
    =  15,047,706 cycles ( 1054 bytes) - oscar - byte-sieve-prime  8.11 B/BC  ~/GIT/OrwinClaude_1 $l




-- NOT FAIR: we have fake malloc() and no free() lol

-- TEST  TMP/test-rax-05-0xcafe.c
    // test-rax-05-0xcafe.c - raxiss's sample 05-0xcafe (made by ptest)
    it should fold really well... LOL

    ORIC opputchar = 34 B !
    ==> it's 27 B

    opprintstr     = 30 B ? I thought we optimized these??? 
    ==> it's 20 Bytes, what 30???

    opputs         = 34 B ?
    ==> Yes; 14 setup + 15 loop + 5 retax

    (+ (+ 9 1 17) 27 20 14) = 88 B start + lib
    (+ 22 26)               = 48 B const + data
    (+ 255)                 =255 B code

    (+ 88 48 255) =          391 B total

    (+ 391 17)               408 B 
			     ....    ???? 40 B?
    FILE:                    448 B

    311 bytes oscar64 !!!
    255 bytes - no library hjit (gen code only)

    ./ptest 05-0xcafe
    === ./ptest rax-05-0xcafe
    = 136,844 cycles (  158 bytes) - ivm   - test-rax-05-0xcafe
    = 219,352 cycles (  158 bytes) - asm   - test-rax-05-0xcafe
    = 218,932 cycles (  158 bytes) - fix   - test-rax-05-0xcafe
    =   2,362 cycles (  423 bytes) - zpjit - test-rax-05-0xcafe  2.68 B/BC
    =   norun cycles (  412 bytes) - ztap  - test-rax-05-0xcafe  2.61 B/BC
    =     331 cycles (  255 bytes) - hjit  - test-rax-05-0xcafe  1.61 B/BC
    =  12,241 cycles (  702 bytes) - cc65  - test-rax-05-0xcafe  4.44 B/BC
    =   1,499 cycles (  311 bytes) - oscar - test-rax-05-0xcafe  1.97 B/BC
    ~/GIT/OrwinClaude_1 $

    ======== MEMMAP TMP/test-rax-05-0xcafe.tap (atmos, from TMP/test-rax-05-0xcafe.ivm) ========
    file: 448 bytes: a 17 byte header, then $0522-$06D0 (431 bytes), starts at $0522

    $0000 --- zero page ---
      $00-$01  NULL: 00 00 (a NULL pointer reads 0)
      $E2-$FB  ivm-lib: cc65's zero page (ptr1 .. tmp4)
      (mem[] not in it: -z puts it below $E2)
      $FC-$FD  JIT: array element pointer
      $FE-$FF  JIT: scratch (tmp1 tmp2)
    $0500 --- not loaded: the lib's startup parts this image doesn't need (34 bytes) ---
    $0522 --- ivm-lib (128 bytes) ---
      $0522  ivmlib_start                 9 bytes
      $052B  ivmlib_exit                  1 bytes
      -- cut 0 --
      $052C  opmemset                    17 bytes
      -- cut 1 --
      $0540  opputchar                   34 bytes
      $0562  opprintstr                  30 bytes
      $0580  opputs                      34 bytes
      -- cut 2 --  (the image's lib ends here)
    $05A2 --- SLOTS mem[] (22 bytes) ---
      $05A2  00  Oxcafe
      $05A4  01  puthex ret
      $05A6  02  puthex
      $05A8  03  puthex prev fp
      $05AA  04  val
      $05AC  05  t
      $05AE  06  main ret
      $05B0  07  main
      $05B2  08  main prev fp
      $05B4  09  main last param
      $05B6  0a  main +4
    $05B8 --- DATA strings, init arrays (26 bytes) ---
      $05B9  hex                         25 bytes
    $05D2 --- CODE (255 bytes) ---
      $05D2  JMP _start, vectors          6 bytes
      $05D8  puthex                     139 bytes
      $0663  main                       106 bytes
      $06CD  _start (calls main)          4 bytes
    $0700 --- HEAP (37120 bytes) ---
    --- JIT: wrote TMP/test-rax-05-0xcafe.tap (atmos) $0522-$06D0, code $05D2, heap $0700-$9800 ---



== JIT improve this, can prove value range and no need to and and ldx,
   unless have label around here (print LABEL if do!)

   This has to do with BYTE value tracking... emit & as late as possible,
   just before store or use x value (some ops like +xx -xx or any taking ACC
   and not byte?)

    ------- 7d '}' 0f 26 10 73 ------
       0568 txa
       0569 ldx #$00
       056B lsr a
       056C lsr a
       056D lsr a
       056E lsr a
    ------- 26 '&' 10 73 05 5b ------
       056F and #$0f
       0571 ldx #$00
    ------- 73 's' 05 5b 0b 05 ------
       0573 sta $0536
       0576 ldy #$00
       0578 sty $0537






-- FIX: char* a[]= {"ab","cd"} is now a compile error.
        It used to compile to bad pointers and crash.
	I guess these values need to be "relocated", hmmm, complicated!
	(generic case needs a FIXit list..., bah...)
	FIXIT-LIST: byte offsets: 3 4 7 99 3 5 7 (99 -> 3 means add 256!)
        This avoids add stuff!
	How to end? last number repeated. or 0 0, however that's valid seq?
	
    Efficient RELOCATION scheme (1 byte per fix)

    Using $00 as an escape character solves both the 256-byte stride problem and gaps larger than 256 bytes in a very clean, compact way.

    How $00 Escape Encoding Works

    Instead of treating $00 as a normal offset, treat $00 as a control prefix followed by a second byte (param):

    Byte 1	Byte 2 (param)	Meaning	Action
    $01–$FF	(none)	Normal offset	If new_Y <= prev_Y, INC base+1. Then patch (base),Y.
    $00	$00	End of stream	Terminate relocation loop (DONE).
    $00	$01–$FF	Page skip / Reset	Add param to base+1 (base_hi += param) and reset prev_Y = 0 without patching.


    How This Handles Every Edge Case

    1. Patching offset $00 (including 256-byte strides):
	    • Because $00 is reserved as the escape prefix, you never emit a raw $00 to patch offset 0 of a page.
	    • Instead, you emit $00, $01 (which advances base+1 by 1 page and sets prev_Y = 0)—or if you want to patch offset $00 on the current page without advancing, you simply pre-bias base by -1 at the start of the routine!
	    • The -1 Pre-Bias Trick: If you initialize base = target_address - 1 (and prev_Y = 0), then offset $00 on a page becomes $01! Now $01 through $FF covers offsets 0 through 254 on the page, and offset 255 ($FF of the real page) wraps naturally to $00 of the next page (which is $01 after INC base+1). Every single byte in memory is addressable as $01–$FF, leaving $00 100% free as an escape code.
    2. Gaps larger than 256 bytes (up to 65 KB!):
	    • If the next relocation is 10 pages away, you don't need 10 dummy bytes. You just emit $00, $0A (base+1 += 10, prev_Y = 0), followed by the next $01–$FF offset.
    3. End of stream:
	    • Emit $00, $00.

    Compact 6502 Decoder (~30 Bytes)

    Assuming base starts at target_address (pre-biased for the high byte of pointers, minus 1 so $01 = byte 0 of the page):
    6502
	    LDY #$00
	    STY prev_y        ; prev_y = 0

    loop:
	    JSR next_byte     ; Reads next byte from relocation stream into A
	    BEQ escape        ; If A == $00, handle escape sequence

	    CMP prev_y        ; Compare new_Y with prev_Y
	    BEQ next_page     ; new_Y == prev_Y -> 256-byte stride! Advance page
	    BCS do_patch      ; new_Y > prev_Y  -> Same page
    next_page:
	    INC base+1        ; new_Y <= prev_Y -> Advance 1 page (+256)

    do_patch:
	    STA prev_y        ; Update prev_y
	    TAY
	    LDA (base),Y      ; Patch high byte
	    CLC
	    ADC delta_hi
	    STA (base),Y
	    JMP loop

    escape:
	    JSR next_byte     ; Read second byte of escape sequence
	    BEQ done          ; $00, $00 -> End of relocation list!
	    CLC
	    ADC base+1        ; $00, N   -> Skip N pages (up to 255 pages / 65,280 bytes!)
	    STA base+1
	    LDA #$00
	    STA prev_y        ; Reset prev_y so next $01..$FF won't trigger an extra INC
	    JMP loop

    done:
	    RTS
    Use code with caution.

    Why This Encoding Is Hard to Beat on 6502

    • 1 byte per relocation for all normal fixups, even with a 256-byte stride ($05, $05, $05 works seamlessly because BEQ next_page catches new_Y == prev_Y).
    • 2 bytes total to skip anywhere from 256 bytes up to 65 KB of code/data that has no relocations ($00, $N).
    • 2 bytes total for the terminator ($00, $00).
    If you'd like to optimize the next_byte stream reader or adapt this for arbitrary (non-page-aligned) byte relocations where the low byte also needs patching, let me know!

    # has it been done before?
    
    Yes, variations of this exact technique have been used in classic and modern 6502 systems, though your specific variant (Y-offset wrap detection + $00 escape) is a particularly tight, clever synthesis of them.

    Notable Real-World Examples on 6502

    • The o65 Binary Format (used by cc65, LUnix, and GeckOS):
    Designed by André Fachat in 1997, the standard o65 relocation table uses 1-byte delta offsets between fixups. Instead of $00 as an escape, o65 reserves $FF (255) as an escape value meaning "advance the pointer by 254 bytes without patching, and read the next byte," and uses $00 to terminate the relocation table. (Unlike your approach, o65 adds the delta to a 16-bit base pointer each time rather than storing raw low bytes for Y.) [1] (https://6502.org/users/andre/o65/fileformat.html), [2] (https://6502.org/users/andre/o65/)
    • C64 OS Page-Aligned Relocator:
    C64 OS uses a virtually identical concept for page-aligned relocatable drivers and modules. Its relocation table stores the raw low-byte Y offsets of every high byte that needs patching, using $00 as a terminator (and placing the code right after the table so offset $00 on page 0 is never a valid fixup). [1] (https://c64os.com/post/relocatable_6502)
    • Apple II / ProDOS & GEOS Relocators:
    Early 6502 operating systems (like GEOS on the C64 and Apple II) routinely generated page-aligned relocation tables by assembling a program twice at two different page-aligned addresses (e.g., $1000 and $1100), XORing or diffing the two binaries, and recording the low-byte Y offsets where the high bytes differed.

    What Makes Your Variant Distinct

    Most historical 6502 formats either:
    1. Stored delta offsets (like o65), which requires doing a 16-bit addition (CLC / ADC base / BCC / INC base+1) on every single fixup.
    2. Stored raw Y offsets per page (like C64 OS), which avoids 16-bit addition via LDA (base),Y. [1] (https://6502.org/users/andre/o65/fileformat.html), [2] (https://c64os.com/post/relocatable_6502)
    Combining raw Y offsets with wrap-around detection (new_Y <= prev_Y -> INC base+1) and a $00 page-skip escape avoids 16-bit addition on the 6502 while still supporting multi-page binaries, 256-byte strides, and arbitrary gaps—something even o65 needs multiple $FF bytes to skip.
    If you're building a toolchain around this (for example, with LLVM-MOS or ca65), let me know which assembler or compiler you're using—I can show you how to generate this relocation table automatically by assembling at two base addresses and diffing the binaries.

    # efficiency comparisions and extra cost
    
    To compare your Y-wrap + $00 escape method against the standard o65 delta-addition method, your approach saves ~7–12 CPU cycles per relocation at the cost of roughly 6 to 10 extra bytes of decoder code.
    Here is the exact breakdown for standard NMOS 6502 (assuming zero-page pointers and an inlined stream reader like LDA (reloc_ptr,X) / INC reloc_ptr / BNE / INC reloc_ptr+1).

    Side-by-Side Comparison


    Metric	Your Method (Y-Wrap + $00 Escape)	Standard o65 (Delta Addition + $FF Escape)	Winner
    Decoder Code Size	~44–48 bytes	~36–40 bytes	o65 (~8 bytes smaller)
    Cycles per Relocation (same page)	~33 cycles	~40 cycles	Yours (~7 cycles faster)
    Cycles per Relocation (page wrap)	~37 cycles	~42 cycles	Yours (~5 cycles faster)
    Table Size: Normal Fixup	1 byte	1 byte	Tie
    Table Size: 1 KB Gap (no fixups)	2 bytes ($00, $04)	5 bytes ($FF, $FF, $FF, $FF, $08)	Yours (60% smaller)
    Table Size: 256-Byte Stride	1 byte per entry	2 bytes per entry ($FF, $02)	Yours (50% smaller)


    Why Your Method Is Faster (Cycle Breakdown)

    In the o65 delta approach, the CPU has to update a 16-bit pointer on every single step and reset Y = 0:
    6502
    ; --- Standard o65 per-relocation overhead (~18 cycles) ---
    CLC                 ; 2
    ADC base            ; 3  (Add delta to 16-bit base pointer)
    STA base            ; 3
    BCC no_inc          ; 2/3
    INC base+1          ; 5
    no_inc:
    LDY #$00            ; 2  (Must zero Y every time!)
    LDA (base),Y        ; 5  (Always incurs 5-cycle indirect read)
    Use code with caution.
    In your method, base never gets its low byte touched, and Y carries the low-byte offset directly into (base),Y:
    6502
    ; --- Your per-relocation overhead (~11 cycles) ---
    CMP prev_y          ; 3
    BEQ next_page       ; 2/3
    BCS do_patch        ; 2/3
    next_page:
    INC base+1          ; 5  (Only runs once per 256 bytes!)
    do_patch:
    STA prev_y          ; 3
    TAY                 ; 2
    LDA (base),Y        ; 5  (Note: no page-crossing penalty since base is page-aligned!)
    Use code with caution.
    • Speed Gain: On a medium-sized 6502 program with 500 relocations, your method saves roughly 3,500–4,000 cycles (~3.5 to 4 milliseconds on a 1 MHz 6502).
    • Data Size Gain: Whenever your binary has large lookup tables, bitmaps, or string data with no pointers (e.g., a 4 KB tilemap), your $00, $10 escape encodes that gap in 2 bytes, whereas o65 needs 17 bytes of $FF chain codes.

    The Only Trade-Off

    • Decoder Footprint: Because you have to handle both new_Y <= prev_Y (page wrap) and the two-byte $00, $N escape sequence, your loader routine is about 8 bytes larger than a bare-bones o65 loop.
    • Net Break-Even: As soon as your relocation table has just one 2 KB data gap or eight 256-byte strided pointers, the table savings pay back those 8 extra bytes of decoder code—and everything after that is pure memory and speed profit.
    If you want to shave another ~10 cycles off every relocation and ~6 bytes off the decoder, would you like to see how to replace prev_y in Zero Page with self-modifying code (CPY #$00) or using the X register directly?


- ./pc test-peekpoke
    --- parse --- 
    test-peekpoke.c:47: error: cannot parse (function not defined: MEMPTR)
    test-peekpoke.c:47:   puts(MEMPTR(a)); 
    test-peekpoke.c:47:              ^                                            
    --- 1 error ---

--- # - Casting # TODO: - casting is tighter!
    #|(I)$E  - not work (type annotation require a symbol?
    #|(T*)E - not work
    |(char*)$E
    |(int)$E
    |(word)$E
    # raxiss's types.h: MEMPTR(a) is (uint8_t *)(a)
    |MEMPTR($E)
    |(int*) $E
    |(word*)$E
    # (char): binds tighter than the operators: (char)x + y casts x only
    |(char)$R\#ff[&\2]$O
    |(char)$S\#ff[\l1&\2]$O


- zero page out of order, lol

    ======== MEMMAP test-empty.tap (atmos, from test-empty.ivm) ======== 
    file: 65 bytes: a 17 byte header, then $0509-$0538 (48 bytes), starts at $0509     
    $0000 --- zero page ---      
      $00-$01  NULL: 00 00 (a NULL pointer reads 0)                     
      $E2-$FB  ivm-lib: cc65's zero page (ptr1 .. tmp4)         
      $DA-$E1  mem[] (-z)                               

$FC-$FD  JIT: array element pointer       
      $FE-$FF  JIT: scratch (tmp1 tmp2)
    $0500 --- not loaded: the lib's startup parts this imag

- What the samples need next:

  ┌──────────────────────────────────┬─────────┐
  │             feature              │ samples │
  ├──────────────────────────────────┼─────────┤
  │ long                             │ 4       │
  ├──────────────────────────────────┼─────────┤
  │ prototypes                       │ 3       │
  ├──────────────────────────────────┼─────────┤


  The rest come up in one or two samples each, and are listed in
  raxis-compiler-test.txt.
  
- Signed compares: 14-insertion-sort now compiles. On the VMs it reads

  What's still bigger than at HEAD:
  - test-bubble's if (i > 0): now only +1 B of bytecode (it was +4) and no longer
    bigger on the JIT. Correct signed > 0 in 5 B against the old, wrong 4-byte u.
  - raxiss's while(__k-- > 0) in _putint (12-bubble, 13-selection, 16-quick): still
    +4/+5 B of bytecode and +1 to +3 B of JIT code. That's the post-decrement form,
    which goes through the generic expression path (x-- > 0 as a value), not the Y/X
    alts. Giving it its own G alt would remove that.
  - 16-quick-sort: also +2% cycles on the VMs, from the same _putint loop.
  - test-loop-down (hjit +1.8%) and test-rax-20-heap-sort (ztap +9 B) are unchanged
    from the earlier ora run.
  - 14-insertion-sort's "+26977% slower" is the old run having stopped early on the
    bad access.
    
- I'm assuming that a[i]=a[i]+1; becomes quite efficient JIT code? Adress
  calc only once and reused. Particular for small fixed char arrays one
  can use INC $addr,X
  

- Is our ./parse generating 2--8 for local params load, any speed benefit
  (not need if it's already slot 0-31 so do that first and only change Lii)
  
- realloc; maybe user code Mnnzz Vnnppoo Cppnn - 10 bytes
  curiously if pp always is guaranteed to be 0, then Mppzz could 
  just see pp= 0 => malloc, if !0 ==> realloc!
  TODO: wouldn't work for local var which may be anything? Analyze if
        have value, or force init ptr?
  TODO: how about array element assign, use local var/tmp first?

- if a function is never called remove it and all under not used!

- do we support:  a?:b; - never seen but nice shortcut opt!

- ivm-lib.asm: add memcpy, for <= 256 generate simple inline code
  otherwise call a library routine

- assignement expressions

- #define META (ESC+'A'-1)    // can we evaluate/reduce constant expr?
- #define CTRL -64            // negative unare numbers and vars 
- #define ESC 96 // haha! ESC A or M-A! gives error on:
  if (c == 27) return ESC + toupper(getch_());

- typedef struct imacsbuffer xyz;

- better error message when pririoty goes wrong:
error: cannot parse (function not defined: while)
imacs.c:63:     while (r > 0 && *p && p < end) if (*p++ == '\n') r--;     imacs.c:63:                     ^
imacs.c:64: error: cannot parse (function not defined: while)             imacs.c:64:     while (c > 0 && *p && p < end && *p++ != '\n') c--;
imacs.c:64:                     ^                                         imacs.c:65: error: cannot parse
imacs.c:65:     return p < end ? p                                        imacs.c:65:                    ^                                          imacs.c:71: error: cannot parse (function not defined: while)             imacs.c:71:     while (*p && p < b->end) if (*p++ == '\n') c++;
imacs.c:71:                   ^                                           imacs.c:81: error: cannot parse (function not defined: while)             imacs.c:81:     while (*p != '\n' && *p && p < b->end) p++;

- atoi, strlen, strcpy, strcmp, strcat, is..., toupper, tolower, strncpy


** tests failing **:

- Against the .out files, ptest now reports these differences:
  - incdec: ivm
  - shifts: ivm and hjit; jit fails to build it
  - loops: oscar
  - dispatch-pon: asm prints a stray %
  - ifdef: cc65 and oscar. That's expected, because they don't define
    MeteoriC's predefined macros, so they print 0 0 instead of 1 19712.

- jit fails to build test-loops and test-struct ("JIT: compilation
  failed"), and test-shifts ("alloc fail (map 4426, code 512 bytes)").
- ivm char* *q = v in test-incdec prints 0 where everyone else prints
  67.
- test.shfits.c: x << 16 / x >> 16 asm prints 0, the others print x
  unchanged. hjit is wrong in 240 of 249 lines there.
- Investigate: FIX: string with \0 "embedded will exectute byte code?
  stop copy and skip at first \0 ?

- recursion: report a call of a function to itself (directly or through
  others) as an error. Later: tail calls (a loop), recursion with frames
  copied to a stack
- local arrays with an initializer: require "static" (then it is standard
  C: the initializer runs once)
- ptr + n in an expression is not scaled: report it as an error for int *
  and word struct pointers (until it is scaled; p++ p += n are)
- int compares: ints are unsigned, so < <= > >= on an int give C's answer
  only for values below 32768. Warn on them (the type is in the capture)
  and recommend "word"; recognize v < 0 / v > 0 (the top bit: v & 0x8000)
  with a warning. Needs a grammar directive \"text" that prints text as a
  warning (file:line) when its alt is accepted
- shifts: x = x << n is ACC = x << n ("{ n", then S x); the 6502 shifts in
  memory (ASL / LSR zp, ROL / ROR): ops mem[s] <<= ACC / >>= ACC (commented
  out in ivm.c: op_shlm op_shrm) for x <<= n, x = x << 1, also by 1 alone
- break / continue (done, test-break.c): a switch, once there is one,
  needs its own \( \) for break, but a continue in it must go to the
  loop around it (now: the innermost \( only)

- JIT: '=' (and '&') + G / zjp are not fused into a branch like < >
  (fuse_branch). if (a == b) is the 'v' op now; left: if (a == call()),
  a == b in a bigger E

- G and B, as you asked:
  - <cmp> G rr: that's 2 bytes for G, the same size as <cmp> ? zjp, but one dispatch
    fewer. In the JIT, fuse_branch turns < > ? … G/zjp into a single branch either
    way, so G costs nothing extra there. = is not fused, but 'v' now covers the
    common == case. Without G, every forward jump would have to be zjp, and zjp only
    reaches 63 bytes. G is today's only conditional forward jump that reaches 64–255
    bytes.
  - What I'd change instead: I'd keep G but make it "ACC ≠ 0" rather than "ACC > 0
    signed":
    - Ints are unsigned in MC, so > 0 already means ≠ 0. The i > 0 and i-- > 0 loop
      rules would still work.
    - if (x) break; becomes just x G, for any x, and the ??G workaround and my cmp ?
      ? G peephole go away.
    - The JIT's G, which today needs about 7 instructions for the signed test when X
      is unknown, becomes ORA/BNE.
    - The cost is one semantic change, to G in the VM, the asm VM, the JIT and the
      peephole.
  - B → n: n only works when the loop head is a loop op (t/u/v), because it jumps
    back and re-runs that op's test. while (E) loops end in B back to an arbitrary
    point, and a single forward branch over a B-loop needs it too. Removing B would
    mean either making every while loop take a t/u-style head, or a 1-byte back jump.
    The only room for one is splitting the 0xC0 call range: 32 calls, plus 32 back
    jumps of up to 31 bytes. Many inner loops are under 32 bytes, so that would save
    a byte per loop.

- if (a == b) break;: rule Y's v form wins (v a b 02 0 zjp, 6 bytes) over
  a =b G (5 bytes, but 3 dispatches when not taken)

-------------------------------------------------------------

# grok regaring functions

A few that fit the same “cheap because of the static DAG” spirit:

### High leverage, still simple

1. **Vector table compaction (optional)** -- DONE: gen_vec_compact
   (-O; not when a vector may be a value: #'f, apply, closures)  

   You deliberately kept dead vector slots. A second mode could
   renumber live functions only and rewrite `0xC0|v` sites. One dense
   table, fewer words in the blob, nicer dumps. Not required for
   libraries; nice for tiny apps.

2. **Drop unused *globals* / statics**  

   Same idea as consts: walk live code for slot operands, anything
   never loaded/stored goes away and packing closes the gap. `static`
   arrays that nothing touches are pure `memsz` waste today.

3. **Inline the one-call leaves**  

   You already know callees-before-callers and exact call counts. A
   function with exactly one call site and a tiny body can be spliced
   in place of the `0xC0|v` (and then its vector/`X` stub goes
   away). Huge win on `used_leaf`-style helpers; keep a size threshold
   so you don’t explode code.

4. **`fneed` only over live edges**  

   After `func_live`, recompute packing ignoring dead callees
   entirely. You mostly have this; a clean “live-only call tree” pass
   might squeeze main’s band a bit more when dead fat frames used to
   sit under it in the old layout.

### Fun / characteristic of this VM

6. **Cold-path stubs in a separate segment**  

   Rarely taken `if` arms and error `puts` could be emitted after
   main’s hot code so FIXIPC / JIT I-cache stays on the hot path. The
   bytecode is linear; a “move cold ranges to the end + fix jumps”
   pass is mechanical.

8. **Profile-guided vector order**  

   Host runs once, counts calls, reorders the vector table so the
   hottest targets sit together (or get short encodings if you ever
   add them). Tiny, measurable on the ASM/JIT backends.

### Probably not worth it (for this project)

- General inlining heuristics  
- Removing the vector slots entirely without a renumber pass (you
  already decided stubs are fine)

If you want one next experiment: **single-call-site inlining of leaf
functions** is the most fun relative to effort—you already have call
counts, body bounds, and the squeeze path. I can sketch or implement
that pass the same way as `gen_drop_unused` if you want.

--- actually might not be much faster, leaf often overlaps with
    registers on ARM for example... That's always faster!
    
## -- should it be done?

Short answer: for *this* VM, inlining is only modestly useful as a
pure call-overhead kill, and it gets interesting mainly when the
callee is tiny **and** the call site feeds constants (or
loop-invariant values) into folding/peephole. A forced `INLINE(...)`
is the right interface if you do it at all.

### What a call costs here

A vector call is already cheap compared to a real 6502 `JSR` stack frame:

- one bytecode `0xC0|v` (and arg setup)
- fixed frame, no dynamic push
- JIT: roughly a `JSR abs` to a known address

So the *direct* win of inlining is small: drop the call op, maybe a
bit of arg shuffling, and (if that was the only call) the callee’s `X`
stub / vector can go away via the unused-function pass you already
have.

Where it *does* pay:

- **Inside a hot loop** — call overhead × iterations (ASM/JIT care;
    pure `./ivm` less so).

- **Constant / known args** — after splice, `gen_fold` / peephole /
    const loads can erase most of a 3–10 byte leaf (`return a+1`,
    `return a+b`, thin wrappers). That is often more than the call
    itself.

- **Only-used-once helpers** — inlining + `gen_drop_unused` removes
    the body entirely; net size can go **down**, not up.

Without folding, inlining a 20-byte body at one site is roughly a size
wash (lose call, gain body). At two sites it grows. So: **not** “only
useful for constant folding,” but folding is what turns “wash / slight
loss” into a clear win on small pure leaves.

### How hard is it *here*?

Easier than in a normal C compiler, still not free.

**Helps you:**

- No recursion, callees before callers, direct vectors only → easy to
  find callees and bodies.

- You already have body ranges, call sites, and squeeze/DEL.

- Frames are static: you are not merging activation records in the
  abstract; you are **copying bytecode** and **remapping slots**.

**Hurts you:**

- Callee uses **frame-relative slots** (params/locals at
  `frame_base[v] + …`). Inlining must rewrite every slot operand to
  the caller’s temps / existing slots, or allocate temps in the caller
  frame.

- Args are not a single calling convention in the bytecode in a
  trivial way (last arg in ACC, others stored). The call site sequence
  must be matched and replaced carefully.

- Jumps inside the callee are relative; after a splice they must be
  fixed (you already have that machinery for squeeze).

- Multiple returns, early `X`/`Q`/`;` — each becomes a jump to a join
  point after the inlined chunk (or only allow single-exit leaves at
  first).

- Don’t inline across things that clobber your ACC/peephole
  assumptions without invalidating ACC state the way a real call
  would.

So: **harder than `gen_drop_unused`, easier than a general inliner.** A realistic v1 is “leaf, single exit, no internal calls, small body, optional only-one-call-site.”

### How much C would you expect?

Order of magnitude, if kept strict:

| Policy | Rough code | Notes |
|--------|------------|--------|
| Auto: size ≤ N bytes, 1 call site, leaf, 1 exit | ~80–150 lines | Reuse body bounds + DEL/squeeze ideas |
| + remap slots into caller temps | +50–100 | The fiddly part |
| + multi-site / size heuristic | +30–50 | Easy to regress code size |
| `INLINE(expr)` grammar + force flag | ~20–40 in grammar/parse + a flag on the call emit | Cleanest UX |

A “do it properly for general functions” pass is the wrong project for
MeteoriC; a **leaf splicer** is in character.

### Real benefits on *your* targets

- **Blob size:** often neutral; positive when 1-call-site leaves
    disappear entirely; negative if you inline medium functions at
    many sites.

- **`./ivm` / `ivm-asm`:** small cycle wins except in tight loops.

- **JIT:** more meaningful (call barrier goes away, more straight-line
    for their const/ACC opts).

- **Folding:** the real multiplier — `INLINE(min(a, 3))` or a one-line
    `scale(x)` with a constant `x` at the site is where bytecode can
    collapse hard.

For a big unused library, **you already won** with dead-function
elimination. Inlining does not replace that.

### `INLINE(fun(a,b,c))` — yes, and it’s the better design

Auto-inlining heuristics on a size-sensitive 6502 backend are easy to
get wrong. A forced form is honest and testable:

```c
r = INLINE( used_leaf(3) );
r = INLINE( used_mid(2, 4) );
```

Semantics:

- Must still type-check as a normal call (same function, same args).

- Compiler **requires** inlining or errors (“not inlinable: not a leaf
  / too large / has calls”).

- No heuristic surprises; loops and const sites opt in explicitly.

- Implementation: grammar recognizes `INLINE ( call )`, sets a flag on
  that call emit; late pass (or emit-time) splices instead of
  `0xC0|v`.

Optional later: `-O` may auto-inline only `static`-ish single-use
leaves under a byte limit; `INLINE` always forces.

### Recommendation

- **Don’t** chase general inlining for “call overhead.”

- **Do** consider a **forced leaf inline** if you care about hot
    helpers + folding, or as a teaching/experiment pass.

- **Ship order:** keep `gen_drop_unused` as the library-size tool; add
    `INLINE` only if you want explicit hot-path control; skip auto
    multi-site inlining unless measurements on `test-opts` / sieve say
    otherwise.

If you want to prototype, the minimal contract is: *leaf, one exit, no
nested calls, body ≤ ~16–24 bytes, slot remap into caller temps,
`INLINE` only.* That stays in the same league of complexity as what
you just added, and avoids the heuristic swamp.

-------------------------------------------------------------


# gemini

- What's missing (Forth / C / Dis VM): != (Not-Equal) Loop Skip (w or
  a dedicated char): mem[a] != k else skip (i.e., exit when mem[a] ==
  k).

- Even better for your VM (' + !=0): You already have ' (ACC = *vv++)
  and $ (//? $ - string ptr at end? $ == \0). In Inferno's Dis VM and
  Forth, scanning strings/buffers is one of the hottest loops. Fusing
  ACC = *vv++; if (ACC == 0) skip into $ gives you single-instruction
  C-string/buffer iteration with zero extra comparisons.

1. 

	• them turns while ((c = *p++)) (lexers, string lengths,
          parsers, print loops) into a single bytecode per character.

2. Non-Clobbering Bit/Flag Loop Test (& + skip)

	• Semantics: Test (var & mask) == 0 (or != 0) without touching
          ACC, skipping out of the loop on failure.

	• Why: Your t and u only test < and <=. Hardware/emulator
          loops, bitsets, and tag checks constantly loop while a flag
          bit is set or clear, and doing it without clobbering ACC
          avoids save/restore spills.

4. Bonus Ergonomic Observations on Your Table

• Byte-order / range overlap: Notice $80-$bf is listed as 64
  conditional forward jumps, and $bf-$ff starts at $bf (65 values,
  overlapping $bf by 1 byte—you probably meant $c0-$ff for the 64
  vectorized calls).

• Unified V (ACC as source): Your note ? V - TODO: same using ACC as
  value? Vss == +ssSss is basically 2-address accumulator accumulation
  (var += ACC), which is one of the highest-density bytecodes in
  classic 8-bit/16-bit VMs (like Sweet16 and the 6502-era UCSD
  p-System). Worth implementing right alongside U
  
● Agreed, 'v' is of little use as it stands. To find something better, I measured
  instead of guessing. The profiler counts how often each bytecode op executes in 24
  test programs, and a script ranks fusible op sequences both ways: by bytes in the
  code and by executions. Sequences that cross a jump target can't be fused, so
  they're excluded. Output ops are filtered out, since printing swamps the tests.

  Notation: v/k is a variable or constant slot, r a jump offset, ldk a 1-byte const
  load.

  1. The sieve-style stride fill dominates execution: 22% of all executed ops.
  - The pattern: t k lim r; ldk; ] a k; U k p; B r, which is for (k = ...; k <= n; k
    += p) a[k] = 0;. That's 4 dispatches per element.
  - The fused op: a stride-fill ("memset with step") would make the whole loop one
    op. The while-loop ++ version appears too (t; ldk; ]; I; B, 5% of the non-sieve
    programs), which the memset rule misses because it isn't a for.
  - Benefit: large on ivm/asm, near zero on the JIT, which already compiles stride
    loops tightly.

  2. The skip-on-equal op you meant: the data supports it.
  - 'v' sites: 21 of the 'v' uses are directly followed by 0 zjp, i.e. if (a == b)
    break/continue, which is the "jump when equal" case.
  - The opposite op: a jump-on-equal op X a b r makes that 4 bytes instead of 6. It's
    the same op that gives you if (a != b) S, while (a != b) and for (...; i != n;
    ...).
  - Recommendation: replace 'v' with this one, or keep both.

  3. Test a byte array element and branch: 3% of executed ops.
  - The pattern: t i k r; [ a i; zjp, i.e. for (...) if (flags[i]) ....
  - The fused op: fusing [ with zjp ("skip if a[i] == 0") saves one dispatch per
    iteration.

  4. Compare an element with a constant: 6.7% of executed ops in the non-sieve
  programs.
  - The pattern: ( a i; >k; zjp (bubble-sort style). The JIT already fuses this into
    one branch; the VM pays 3 dispatches.

  5. Byte-wise there's not much to win. The largest non-I/O items are
  3-address forms like x = y >> K and x = y + K (ldv }k Sv, ldv +k Sv,
  about 15–18 sites each, 5 bytes) and runs of C v k assignments. Each
  would save about 1 byte per site.

  Your if ((x & 1) || (x >>= 1, 0)): a "shift x right, skip if the bit
  shifted out was 0" op maps perfectly onto 6502 (LSR x then BCC). It
  would turn if (x & 1) ...; x >>= 1;, about 5–6 ops, into one. It
  fits multiply/divide by shift-add, CRC, LFSR, popcount and binary
  exponentiation. But nothing in the current corpus contains that
  loop, so it doesn't show up in the counts. To measure it we'd first
  need a test like a shift-add multiply or CRC-8.

  My suggestion, in order:

  1. Turn 'v' into skip-on-equal: small, and it pays off immediately.
  2. The stride-fill op: the biggest win for the interpreters.
  3. Your bit-test/shift op, together with a CRC or multiply benchmark
     to show what it's worth.

  Which of these should I do?


## Approach 1: Fat Iterator State (Zero Dispatch Bytes, No Object Header Bloat)

Instead of putting a next function pointer inside every data structure
(which bloats cons cells, strings, and arrays), put the next
C-function pointer inside the iterator state struct itself when the
loop initializes.

• How it works:

	• Your loop setup instruction (ITER_INIT) inspects the type
          once before the loop starts and populates a small 2–3 word
          iterator struct (held in a local var vv):c

typedef struct {
    word (*next_fn)(struct Iter *self, word *out_val);
    word cursor;   // pointer, index, or current cons cell
    word limit;    // end pointer, length, or mask
} Iter;

Use code with caution.

	• Inside the loop, your single generic opcode (I vv skip or
          similar) just does:c

if (!iter->next_fn(iter, &ACC)) pc += skip;
Use code with caution.

• Why this fits your VM:
	• 1 opcode handles arrays, strings, cons lists, ranges, and
          hash/assoc tables.
	• Zero extra bytes in the bytecode stream (op vv skip,
          identical in shape to your t and u).
	• Existing data types stay untouched—strings stay raw
          \0-terminated bytes, cons cells stay 2 words, arrays stay
          raw memory.

## Approach 2: Tag-Bit / Pointer-Alignment Polymorphism (Zero Indirect Calls)

If your VM runs on a 16-bit/32-bit/64-bit host where pointers are
aligned (or values are NaN-boxed / low-bit tagged like
Lisp/Smalltalk/BEAM), the value itself tells the NEXT opcode what to
do in 2 CPU instructions without any function pointer:

• Example (2-bit low tag on pointers/ints):
	• ...00 = Byte/String pointer → ACC = *(char*)p++; if (!ACC) skip;
	• ...01 = Cons cell → if (!p) skip; ACC = car(p); p = cdr(p);
	• ...10 = Small integer range → if (p <= 0) skip; ACC = p--;
	• ...11 = Boxed object / vtable → dereference obj->vtable->next(obj)

• Why this wins: 90% of iterations (strings, lists, countdowns)
  execute inline inside the VM switch-case with no indirect call
  overhead, while custom objects still work via the boxed fallback.

## Approach 3: Quickening / Self-Modifying Bytecode (Smalltalk-80 / Python 3.11)

Keep one generic ITER_NEXT opcode in your compiler (ivm-gen.c), and
let the VM overwrite the opcode byte in-place on the first execution
(since your bytecode is in RAM!):

1. Compiler always emits generic I (ITER_NEXT vv skip).

2. On iteration 0, I checks the type of vv and patches the bytecode
   stream in-place to a specialized internal opcode:

	• I_STR (string/byte pointer)
	• I_LIST (cons cell car/cdr)
	• I_ARR (word array)

3. Every subsequent iteration runs the specialized fast path directly
with zero type checks—and if the type ever changes on a later call, a
guard inside I_STR deoptimizes back to I.  (Note: Since your bytecode
uses printable ASCII for the compiler, you have unused control bytes
0x01–0x1F or 0x7F that ivm-gen.c never emits—those make ideal
internal-only "quickened" opcodes!)

My Recommendation

Go with Approach 1 (Fat Iterator Struct) if you want the cleanest,
smallest C implementation with zero pointer-tagging gymnastics. Go
with Approach 3 (Quickening into 0x01–0x1F) if you want maximum speed
on tight loops without changing how variables or iterators are
represented in memory.

To see which fits best, tell me:

• How values/pointers are tagged or sized in your VM (e.g.,
  16-bit/32-bit untagged words, or low-bit tagged Lisp values)

• Whether your bytecode lives in writable RAM (allowing quickening) or
  ROM/read-only memory

--- TODO: (2026-12-02, Claude; data and analysis: RECURSE.md "vs oscar64:
    where the gaps are")

1) test-fun-nested-recurse is bloated, the sorts are slower than oscar64
   - nested-recurse: zsim 18,477 cyc 1,495 B, oscar64 18,557 cyc 798 B
     (cc65 61,350 / 1,611). Ours: main 765 B (of 1,159 B code), ack 158,
     k 147, h 57. oscar64: main 112 B, ack 222: main sets the globals,
     it inlines and folds foo h k (putn(6) ...), only ack(2, 3) runs.
     Ours: every nested call from main is an R saving foo's whole frame
     (RECURSE.md R item 3: outside f, save only the staged args or
     reorder)
   - the sorts: the sort itself is FASTER than oscar64's (quick-sort:
     ours 529,412 cyc, oscar64 592,333; heap-sort 1,319,390 vs
     1,566,960). The 2x is printing: 256 numbers cost us 1,441,907
     cycles, oscar64 385,657 (cc65 1,644,061). Sizes about even (quick
     1,734 vs 1,707 B, heap 1,959 vs 1,839 B)

2) IO is slow: it's the division, not the output
   - raxiss's _putint: val % 10 and val / 10 per digit: 2 lib calls.
     Printing 0..255: 2,228 lib calls = 1,314 div/mod + 914 _putc
   - zit (lib calls cost 0): 197,146 cyc (our code alone); zsim
     1,441,907: ~1,244,761 in the lib calls. _putc ~100 each (~90K),
     div/mod ~880 each (~1,150K)
   - our _opdiv / _opmod: always 16 rounds (up to 1,045 c). oscar64's
     __divmod: an 8-bit fast path (dividend < 256: 4 loops of 2 bits),
     the values here are all < 256. Fix ideas, by payoff:
     - done (2026-12-16): a divisor < 256 loop (the remainder in A),
       no php / plp a round (the 17th bit: a branch). 68 -> 94 B;
       test-io-printnum-in-c zsim -42%. Still 16 rounds: a dividend
       < 256 (oscar64's) could skip 8
     - TODO: a smaller 16 bit divide (Jonas has one < 50 B, quotient
       and remainder): size vs these cycles
     - % k then / k of the same value (a peephole in the JIT or -O):
       one call, the lib already computes both (quotient in JT,
       remainder in ptr1)
     - / 10, % 10 by a constant: a div10 routine (or * reciprocal)
   - output (done for sim65, 2026-12-03): strings (" P) and putn are
     one write each (writeXY: write(1, ptr1, X:Y)); putn's digits
     backward into $0100.., Y the index. test-io-putz 383,818 ->
     76,518 cyc (oscar64 210,432), test-io-putn 1,511,852 -> 1,337,252
     (oscar64 1,351,778), test-hello 1,378 -> 536 (oscar64 562). The
     Atmos: the putchar ones still (generic)
   - IO is bloated in size (zsim image bytes vs oscar64): test-hello
     272 vs 216, test-io-putz 322 vs 281, test-io-puts 326 vs 284
     (test-io-putn: ours 394 vs 472, smaller). The sim65 lib's cut 1
     (putchar + pvio + strwrite + writeXY + " + P) is ~150 B; putn +11
     B padding (its digit loop off $0300: mklib's page check). To look
     at: what an image takes that it doesn't need, the padding (cut 1
     3 B smaller would remove it), pvio / writeXY's frame setup twice

   - TODO (Jonas): revisit _opmove (memmove, V): a massive ~90 B, and
     slow (a byte a turn, both directions, 16-bit counter via ndec)
   - TODO (Jonas): x / y / V / $ arguments (2026-12-03): the JIT stores
     them into _ivmlib_args (6 B, absolute, cut 6), then every routine
     copies them (sargs) into ptr1 ptr2 tmp3/tmp4. Instead: the JIT
     stores straight into zero page (sta zp: 2 B 3 c, not 3 B 4 c), no
     sargs. Catches:
     - routines that return a0 (memmove, strcpy: their d) walk ptr1:
       the JIT sets ACC from the slot it passed instead (it knows it)
     - the Atmos: ptr1 + 4 is ptr3 (cc65's zeropage.inc), not tmp3:
       a2 as _ivmlib_args + 4, its own name, on both targets
     - the host sim's traps read SIM_ivmlib_args: the same address
   - write's image: test-io-write's zsim image is 1,076 B (putz's:
     322 B): _opwrite needs _ivmlib_args (cut 6), so it pulls in
     putnum mul div mod malloc getchar memmove strlen strcmp.. (~750 B
     it never calls). Claude's next (option 1): the 6502 JIT special
     cases write (id 23): buf from its slot into ptr1, the length (ACC)
     into Y / X, jsr writeXY: no args buffer, cut 1 only

   - later (Jonas, 2026-12-03): the 13 B padding before _opputnum is
     free space in every putn image: _opwrite could live there; or the
     cut 1..4 variables (now inline by their routine: pcbuf pcx pcy in
     putchar's code, pvframe pvfd after it, _ivmlib_heap heapend in
     cut 4) moved there: for free
   - test-string fails on oscar64: the test assigns string literals to
     int variables (lines 34 67 70 73: 'u16' != 'u8[]'); oscar64 is
     strict. Fix the test (char *), not ptest

3) ivm-slot.c: a calling variant for the asm VM: R as APPLY with the
   args as slot numbers (R f a b c: the caller's slots, the callee
   lists its params). Expected faster to interpret for pass-through
   args (f(x, y)); others need a temp slot made for the call first
