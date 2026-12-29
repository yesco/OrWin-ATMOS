# Where everything lives: the targets side by side (2026-12-25)

One design (ivm-gc.c the reference, then the 6502 lib, then arm):
each row a kind of thing, each target where it's allocated, how the
GC finds it (scanned: a root range; followed: from a pointer; by
name: C walks it, knowing its size), and if it's collected and
reused. "every byte": a word at every byte offset, conservative (a
free cell's stale pointers followed too). Deviations from ./ivm in
CAPS: they're to be removed (harmonize).

| what                       | ./ivm (cc65 C, ivm-gc.c)                   | ivm-asm (ivm-vm.asm, the lib's GC)         | ivm-fix          | zsim (6502 JIT, the lib)                  | arm (ivm-lib-arm.asm)                      |
| -------------------------- | ------------------------------------------ | ------------------------------------------ | ---------------- | ----------------------------------------- | ------------------------------------------ |
| cons cells                 | pages off malloc's ceiling; collected, the | pages off malloc's ceiling (gcvmpage);     | ivm.c's malloc'd | pages from the lib's heap, up; collected, | pages in an mmap'd region, up; collected,  |
|                            | cursor reuses them (no sweep)              | collected, reused (no sweep)               | blocks; NO GC    | reused                                    | reused                                     |
| closure blocks             | GC objects (gc_obj, malloc'd each); swept, | CALLOC'D, NEVER FREED (the object code     | calloc'd, no GC  | GC objects (gcobj, with malloc's, down);  | GC objects (_gcobj, the region's top       |
|                            | dead ones reused                           | left out)                                  |                  | swept, a free list by len                 | down); swept, a free list by len           |
| R records, closure records | ivm.c recurse_stack, malloc'd, freed on    | the same records; IN THE HEAP SCAN         | the same; no GC  | the 2 KB CLO_RSTACK block                 | on the stack                               |
|                            | return; by name (each record's words)      |                                            |                  |                                           |                                            |
| mem[] slots                | the Process (calloc'd); by slot            | the slices (slice_lo / hi); by slot        | -                | in the image; by slot                     | the RW segment: EVERY BYTE                 |
| ACC, registers             | zp.acc                                     | _ivm_acc, JT (the car), cc65's regbank     | -                | its zero page                             | pushed by _gccollect: EVERY BYTE           |
| stacks                     | not scanned                                | the 6502 stack LE, the C stack (sp ..)     | -                | the 6502 stack, LE and BE                 | sp .. its top: EVERY BYTE                  |
| the data: strings, consts  | the loaded image (malloc'd); its word      | IN THE HEAP SCAN                           | -                | in the image; its word arrays (from       | the RW segment: EVERY BYTE                 |
|                            | arrays (from dataw) by slot                |                                            |                  | dataw) by slot                            |                                            |
| static arrays (bss)        | calloc'd, page aligned; the word arrays    | IN THE HEAP SCAN                           | -                | after the image; the word arrays by slot  | the RW segment: EVERY BYTE                 |
| (defarray)                 | (bssw .. bsse) by slot                     |                                            |                  |                                           |                                            |
| interned symbols           | intern's malloc'd 1K blocks; the anchor    | the same blocks; IN THE HEAP SCAN          | -                | the lib's heap; the anchor chain          | brk'd chunks (_opmalloc); the anchor chain |
|                            | chain; never freed                         |                                            |                  |                                           |                                            |
| region owners              | region_owner[] (ivm.c); up to region_hi    | region_owner[] (cc65's BSS): NOT SCANNED   | -                | in the descriptors (the data)             | the owners table, in the RW segment        |
|                            |                                            | (its blocks no GC objects yet)             |                  |                                           |                                            |
| M (calloc op: C's; lisp    | malloc; not scanned, never freed           | malloc; IN THE HEAP SCAN                   | malloc           | the lib's heap; not scanned               | brk'd; not scanned, never freed            |
| never), csv's buffers      |                                            |                                            |                  |                                           |                                            |
| cc65's heap, whole         | not scanned                                | SCANNED, EVERY BYTE (all the rows above in | -                | not scanned                               | - (brk chunks: not scanned)                |
|                            |                                            | it)                                        |                  |                                           |                                            |

To do, to one design: ivm-asm's roots by name as ./ivm's, the objects
in (closure blocks), no heap scan (TODO.md "NEXT: ivm-asm's roots
outside the process", "closure blocks as GC objects"); arm's roots
by slot (mem[], the word arrays, the owners; the stack 8 byte words),
the one-loop mark on its stack, slot marks; ivm-fix: the lib's GC.

# today's Claude mess of uncommunicated assumptions, like bitmap crap

(2026-12-21) What the code does that the design below doesn't say, or
says differently: mechanisms added by Claude sessions without being
written down or agreed. Fact finding only: nothing here is changed yet.
Jonas decides what stays.

## The inventory

```
mechanism                     where                        since
objects' start bitmap         ivm-gc.c gc_ostart,          77675f0 12-16
                              ivm-lib.asm gcostart         08d69a1 12-20
object header: 5 B            ivm-gc.c:114 GC_OHDR         68aad81 12-10
  with a check byte           GC_MAGIC ('G' ^ 'C')         68aad81 12-10
type byte: $60 = an object    GC_OT_BITS                   68aad81 12-10
objects 4 aligned, not 8      gc_obj: (m + 3) & ~3         19e0073 12-20
symbol len at +4              parse.c, lisp_intern, lib    023b8df 12-09
atoms linked by the 1st intern _opintern, lisp_intern      023b8df 12-09
symbolp: (x & 3) == 1         l.bnf:220                    023b8df 12-09
prin1: a symbol if +4 < 128   ivm-lisp-safe.c lisp_prin1   023b8df 12-09
```

Against the design ("Heap objects", "One meta byte" below):

- the header: the design has 7 B (car, cdr, len a cell, type). The
  code has 5 B: one link, len one byte (255 words at most), a check
  byte, type
- the type byte: the design has bit 6 = an object. The code has $60
  (bits 6 and 5)
- alignment: the design says "any alignment is fine", the code 4
  aligned. `p & ~7` reaches a fixed place only if objects are 8
  aligned (below)
- the meta byte for symbols: OPEN in the design, not built. A
  symbol's len is at +4, an object's type at p - 1

## The start bitmap

What it's for: the scan is conservative (it doesn't know which words
are pointers). A word that looks like one (xx01) may point at an
object's start, into an object's body, or into another malloc block.
Only at a start is p - 1 a type and p - 3 a length; anywhere else
reading them marks garbage or walks a made up length. So an object is
marked only if its start bit is set (ivm-gc.c:563, "not an object's
start (a pointer into a body)").

- a bit per 4 bytes of the objects' range: 1/32 of it
- only gc_obj / gcobj set bits

```
build              range                       size
host (SOFT_HEAP)   the soft heap, 32 KB        1,024 B, static
cc65 ./ivm         malloc's heap               (top - base) / 32 + 1,
                                               calloc'd at gc_init
asm lib (JIT)      pages' end .. gcr3          (gcr3 - gcobase) / 32 + 1,
                                               malloc'd at the 1st object
```

sim65: ~1.8 KB and ~19 K cycles to zero it (TODO.md: closures off by
default drops it). The design's plan without it (size classes, "no
start bitmap"): not done.

## Object or symbol: how it's told today

Nothing in the memory pointed at says which. The GC (mark_word,
gcmark), for a candidate w not on a cons page:

1. w & 3 == 1 (xx01): both pass
2. w >= gc_obj_lo + GC_OHDR: a static atom fails (in the image's data)
3. w < GC_TOP
4. its start bit set: an interned atom fails (intern mallocs it, not
   gc_obj: no bit). A side effect, not a designed test

Atoms are never marked: their values by the chain (gcanchor).

The language doesn't tell them apart at all:

- symbolp, atom: (x & 3) == 1, an object (a closure's block) passes
- prin1: a symbol if the byte at +4 < 128. For an object +4 is body
  word 2's low byte: an object can print as a "symbol"

## The layouts, low 3 bits

Today's code, 5 B header, base 4 aligned: p is one of two

```
p = ...101            p = ...001
bits  code            bits  code
000   link lo  p&~7   100   link lo
001   link hi         101   link hi
010   len             110   len
011   check           111   check
100   type            000   type   p&~7
101   elem 0   p      001   elem 0 p
```

The design's 7 B header, p = ...001:

```
bits  design
010   car lo   p-7
011   car hi
100   cdr lo
101   cdr hi
110   len lo
111   len hi
000   type     p&~7
001   elem 0   p
```

A symbol today, p = ...x01:

```
+0   car lo   its value
+1   car hi
+2   cdr lo   the next one (a data offset till the 1st intern)
+3   cdr hi
+4   len      0..63 (this session: was 0..127)
+5   name     0 terminated
```

## The atoms' chain

The compiler links the static atoms by data offset in cdr; the first
intern makes them addresses and sets the GC's anchor (023b8df). A
program that never interns: offsets for the whole run, the chain never
walked. Their cars are set only through intern'd symbols (test-lisp-
safe-atoms.l), so the chain covers them when it matters.

TODO (Jonas, 2026-12-25): t as the chain's head, nil its end (as
before). Then intern's argument is 't, (oblist) t's cdr: no \`@, no
lisp_anchor's dummy "" symbol (a \`'t hack, as \fmain: "t" not
followed by a name char). Not now: t is a special value by its bit
pattern (parse.c: 1, no print name, recognized as nil is), and a car /
cdr on it would muddle nil's on the 6502.

## This session's own (committed with this write-up)

- the data split: word \: arrays after the rest, the header's dataw;
  the GC scans [dataw, data end) by slot, no byte scan (ivm-gen.c,
  parse.c, ivm-blob.c, ivm-image.c, ivm.c, ivm-lib.asm). Measured:
  test-lisp-gc-strings.l 37.9 -> 30.9 M cycles
- names 0..63: parse.c SYM_MAXLEN, lisp_intern, _opintern (6502,
  arm), ivm_lisplib; test-lisp-safe-atoms.l 63 / 64
- test-lisp-gc-strings.l, HACKING.md (ptest-badder), TODO.md items

Committed this session: ba4d536 (the bss packer: :char arrays first,
the header's bssw, -Ow).

# GC-DESIGN - the lisp heap: values, layouts, the collector

The design of the lisp (l.bnf SAFE) heap and its garbage collector, for
every backend: the 6502 first (the target), arm64, the host VM. The
code: ivm-gc.c (the host's, the reference), ivm-lib.asm (the 6502's),
ivm-lib-arm.asm (arm64's).

Keep it current: a change to the design, once agreed (committed), is
written here in the same commit. Open questions are marked OPEN, what
is decided DECIDED (with its date), what the code does today STATUS.

## SUMMARY (2026-12-20)

Where the GCs stand, and what was learned today (the sections below:
the details, the tables).

The 6502's asm GC (ivm-lib.asm: the JIT's images, zsim):
- the mark is one loop (Jonas's design): no calls but an object's, the
  cdr pushed on the CPU stack only when the car is a pointer, a page 0
  as the sentinel at the bottom. Full stack: gcover, gcrescan's rounds
  ("First one-loop", "Sentinel and slot marks")
- a cons page by range (gcfirst up to pagealloc's next: only cons
  takes its pages, csv's line buffer the exception, TODO.md); the tag
  shifted out while the slot comes; the marks the page's first 8
  bytes, by slot, the slots that are no cells always marked: no range
  test ("Cheaper page test", "Faster type check")
- the roots' scan tests a word for a number itself, a pointer enters
  gcmark past its test (gcmarkrol) ("gc-array")
- cycles a live cell, all in (the roots, the unmark, the line), with a
  budget (the same cells in every version):

```
                 old mark   today
gc-churn             297     174 (ftc: before the scan's test)
gc-array (SAFE)      396     229
```

- an object (a closure's block) still marked by gcmarko, its words by
  gcowords' nested gcmark

The budget (GC_BUDGET, "HEADROOM"):
- on for all builds now (the host simulates the 6502, the same policy)
- the asm GC has none unless built with GC_HEADROOM K (a page more
  when fewer than K pages' cells are free after a collection)
- measured: HEADROOM keeps the pages near the live set, but every
  extra collection costs a full mark and the roots' scan: gc-churn
  H8 1.6x the run of no budget, gc-array H2 8.4x. A tight heap pays
  in collections; the cheaper the mark and the scan, the less. No
  rule chosen yet (OPEN)

The cc65 interpreters (./ivm: ivm-gc.c's C):
- no region of the GC's own: the cons pages off malloc's ceiling
  (_heapend lowered a page at a time), objects malloc'd (cc65's
  aligned way), freed by the sweep; an R record's malloc failing
  collects and tries again
- a collection costs ~1 - 2 s on the 6502 (cc65's C: ~1,800 cycles a
  cell, the asm ~200): the asm GC for the VMs too is plan B

Pitfalls found measuring:
- the 6502's clock: ../cc65/bin/sim65 only (2.18's reads 0 ms)
- the scan is conservative: a lib a few bytes longer moves every
  address, the false hits change, the live cells differ between runs.
  Compare cycles a live cell, or runs that mark the same cells
- a layout shift moves loops across pages too: test-printf-asm,
  test-bench-lisp-cdr (TODO.md)

OPEN, next:
- the roots' scan: every byte offset (an atom's car at xxx01). A SAFE
  image's values are tagged words: even offsets only? (not checked)
- the mark bit's ~45 cycles (k & 7, k / 8, the table): gclive per
  page (TODO.md)
- an object's words onto the mark's stack (no nested gcmark): tried,
  backed out for now (Jonas: one thing at a time)
- GOL on the 6502 JIT: its R recursion overflows the CPU stack; the
  spill design (copy the last call out past 200 bytes, TODO.md)

## Speed log (a line a change)

The GC's and cons's speed, a change a row: its test, against the
run before it (arm-Or: user + sys, the best of 3; small tests 50
runs a sample, exec in it). The details: the section named.

```
date        commit    change                    test       speed
2026-12-19  41a19ea+  arm: the GC (cells reused) gc-churn     -4%
2026-12-23  (off)     6502: sticky marks        gc-window   -33%
2026-12-29  6274c9b   arm: cons inline (-Ci)    hs-sieve    -21%
2026-12-29  (next)    the default: hot inline   hs-sieve    -26%
```

2026-12-19, the arm GC:
- details: "CURRENT SITUATION", its STATUS table
- before it: brk, a bump, nothing freed

2026-12-23, sticky marks:
- details: GC-POLICY.md, -DGC_STICKY
- off: gc-churn +2 - 12%

2026-12-29, 6274c9b, cons inline (-Ci, opt-in):
- x27: a mark word's free cells (a 1 bit free)
- x28: that word's cell 0
- the cons: rbit / clz / stp, no call
- _opconsw refills x27 x28: 98.4% of the conses inline
- a refill: ~63 cells
- lisp-sieve -16%, gc-array -24%, gc-filter -21%
- gc-churn -16%, closure-churn -11%, gc-filter-beat -8%
- GOL -1%: its time is the output's syscalls (TODO.md)
- man-or-boy 0: its allocations are closures

2026-12-29, (next), the default (against -Co, the lib's _opcons):
- a site weighing 20 up (ARM_CONSW: a loop, recursion): inline
- other sites: bl _opconsi (the same 8 instructions, a call)
- x27 x28 the cons's only in a program with a c op
- the reference: ivm-gc.c GC_TAKEB (a mark byte; the host only)
- lisp-sieve -19%, gc-churn -20%, gc-array -13%
- gc-filter -13%, gc-filter-beat -10%
- man-or-boy, closure-churn: the same image (no c op)
- bytes: the lib +164 a consing image, a hot site +28

## CURRENT SITUATION (2026-12-19)

What the code does now. Only facts, checked in the code.

Which GC where:

| backend                       | conses                                 | closure cells / blocks | the GC's code, bytes      |
| ----------------------------- | -------------------------------------- | ---------------------- | ------------------------- |
| host VM (./pc ./lc), ivm-gc.c | GC                                     | GC objects             | (the same C as ./ivm)     |
| cc65's C VM ./ivm, ivm-gc.c   | GC                                     | GC objects             | 4,847 + 64 vars (cc65)    |
| 6502 JIT images (zsim, Oric)  | GC, ivm-lib.asm                        | a cons + a GC object   | 1,861 + 101 vars          |
| ./ivm-asm ./ivm-fix           | no GC (old block cons, ivm.c ivm_cons) | malloc'd               | -                         |
| arm (arm arm-Or rows)         | GC, ivm-lib-arm.asm                    | a cons + a GC object   | 1,944 (its state: mmap'd) |
| the host sim (jit zit rows)   | no GC                                  | no GC                  | -                         |

The GC's code (2026-12-20), measured from the assembled sizes, the
line's objects and c+1 parts in:
- ivm-gc.c: cc65 -Oirs (ivm.sim's flags), the gc_* mark_* functions,
  gw gsetw, ivm.c's gc_roots and ivm_cons: conses AND objects
  (gc_obj 608, gc_sweep 217), the statistics too (gc_stats gc_report:
  815). Its vars: the statics (gc_ostart's bits: malloc'd, the region)
- ivm-lib.asm: _opcons .. gcsweep, ca65 -t sim6502: conses and objects
  (the objects' part, gcobj .. gcsweep: 821; conses only it was 864).
  Its vars _ivmlib_gcpages .. _ivmlib_gcr3. Not counted: _opclock (the
  line's ms), _oppagenew, the printing it calls
- ivm-lib-arm.asm: _opgcinit .. _gcobj, clang: conses and objects
  (2026-12-20; conses only it was 1,264). Its state: 176 B in the
  region's first page
- the 6502's images (zsim), against before the objects: every one that
  conses +572 B (the objects' code comes with the GC's unit, closures
  or not: TODO.md), a closure test's +968 (test-lisp-closure.l)

The 6502 JIT image's memory (the image writer's map, churn):

| range       | sim65                                                                         | Oric                          |
| ----------- | ----------------------------------------------------------------------------- | ----------------------------- |
| zero page   | -z mem[] ($B4)                                                                | -z mem[] ($9C, below BASIC's) |
| $0100-$01FF | the 6502 stack: JSR returns, R's saves (pha), the mark's recursion (to S $40) | the same                      |
| the image   | $0200-$0DA5                                                                   | $0500-$1039                   |
| the heap    | $0E00-$F000 (57.8 KB)                                                         | $1100-$9800 (34.5 KB)         |

In the heap, two bumpers toward each other, no free:
- pages up from the bottom, 256 B (_oppagenew _oppagealloc): the cons
  pages, csv's line buffer
- malloc down from the top (_opmalloc): no header, no size, nothing
  kept per block, _opfree does nothing. What uses it:
  - a closure's block (its descriptor, a copy of the region): a GC
    object (gcobj, GC_K_CLO: a 5 B header, 2 + n bytes, its start bit),
    freed by the GC (2026-12-20). The closure itself: a cons (vector .
    block), on the cons pages, as the C VM's (it was a 4 B malloc)
  - the objects' start bitmap: one block at the first object, a bit
    per 4 bytes of the heap (sim65 ~1.8 KB, the Atmos ~1.1 KB)
  - a symbol (intern, x 38, SAFE only): one malloc each, len + 9 B
    (car, cdr, len, the name; xxx01). No design beyond its comment
  - the closure call records: one 2048 B block at the first closure
    call, a bump stack in it, records pushed / popped (7 B + copies,
    their size on top). Its bound is not checked
- they meet: cons and gcobj collect (the pages, the objects' free
  list); malloc returns 0

The 6502 GC (ivm-lib.asm): conses and objects (2026-12-20). No sweep
for the conses (cons walks the mark bits), the objects swept onto a
free list by len, as ivm-gc.c. Its roots: our zero page (sim65 $08-$0D
$FA-$FF, the Atmos $E2-$FF), the stack page twice (little and big
endian: R's pha'd words lie big endian), mem[] and the data (gcr1
gcr2), the static arrays (gcr3 .. gctop), the closures' call records,
intern's anchor chain. Not malloc's range whole (a dead block would be
a root). GC_STRESS=N (MKLIB_DEFINES) forces one every Nth cons.
(gc x): x 2. Pauses on zsim churn ~0.2 - 0.4 s.

Parked, not used: a roots' table for many VMs (ivm-gc-table-not-used.asm:
+100 B an image; instead a gc routine for the process structure).

## The ports against ivm-gc.c (checked 2026-12-20)

ivm-gc.c is the reference; ivm-lib.asm (6502) and ivm-lib-arm.asm
(arm) port it. Each part, what each does. "same": the reference's
algorithm; "profile": only a size or a constant differs; "target":
forced by the machine; "DIFFERS": a real divergence (below).

| part                      | ivm-gc.c                                       | 6502                                     | arm                                      | kind    |
| ------------------------- | ---------------------------------------------- | ---------------------------------------- | ---------------------------------------- | ------- |
| values, tags              | %0 number, %11 cons, %01 object                | same                                     | same                                     | same    |
| cons page                 | 256 B, 60 cells at $0F + 4k, marks, next       | same                                     | 4 KB, 252 cells of 16 B at $33 + 16k     | profile |
| page check byte ($FF)     | written (checked only with GC_XOR)             | not written                              | not written                              | DIFFERS |
| new page zeroed           | all of it                                      | its header only                          | none (fresh mmap: zero)                  | target  |
| pages: where              | from the region's top down                     | pagealloc, up                            | the region's bottom up                   | target  |
| "a cons page"             | range                                          | range (gcfirst .. pagealloc's next)      | range                                    | target  |
| chain                     | linked last                                    | same                                     | same                                     | same    |
| cons: gc_take             | a slot cursor on the mark bits, $FF skipped    | same, a rotating bit                     | same, a word at a time, phantoms 252-255 | same    |
| cons: a unit's free cells | GC_TAKEB (host): its mark byte's, gc_fm        | none (the cursor's walk)                 | a mark word's: x27 x28, inline / _opconsi | profile |
| no sweep of cells         | yes                                            | same                                     | same                                     | same    |
| budget (GC_START GC_K)    | host only (cc65: none)                         | none (as cc65)                           | the host's                               | same    |
| mark_word, a cons         | range, tag, slot not marked; one loop          | same                                     | same, + a cell's start (16 B cells)      | profile |
| the depth bound           | gc_stack, 96 words (cc65 64); objects GC_DEPTH | the stack pointer (S >= $40)             | a counter, 1000                          | target  |
| overflow -> rescan        | gc_nmarked count                               | a flag (gcnew)                           | the count                                | same    |
| objects: header           | link 2, len 1, check 1, type 1 (p = b + 5)     | same                                     | link 8, len 2, check, type (p = b + 13)  | profile |
| objects: where            | from the region's bottom up                    | with malloc's, down                      | the region's top down                    | target  |
| objects: start bitmap     | a bit per 4 B, the region, at init             | a bit per 4 B, at the first object       | a bit per 16 B, the region's end         | profile |
| gc_obj                    | free list by len, else new, collect once       | same                                     | same                                     | same    |
| gc_obj(0)                 | returns 0                                      | not checked (no caller passes 0)         | not checked                              | DIFFERS |
| mark / rescan / sweep obj | yes                                            | same                                     | same                                     | same    |
| closure                   | a cons (vector . block), block GC_K_CLO        | same                                     | same                                     | same    |
| roots: static ranges      | data every byte, mem[] bss by slot             | same, the static arrays by slot          | the RW segment, every byte               | same    |
| roots: registers, ACC     | zp.acc                                         | its zero page, the stack twice (LE, BE)  | the registers pushed, the stack          | target  |
| roots: call records       | recurse_stack (a linked list)                  | the 2 KB CLO_RSTACK block                | on the stack                             | DIFFERS |
| roots: region owners      | region_owner[]                                 | in the descriptors (the data)            | the owners table (RW)                    | same    |
| roots: atoms              | the anchor chain                               | same                                     | same                                     | same    |
| the line                  | [GCms27o3/120c+1/3@42]                         | same                                     | same                                     | same    |
| out of memory             | gc_report, exit 255                            | sim65: exit 255; the Atmos: a dummy cell | exit 255                                 | DIFFERS |
| GC_STRESS                 | none                                           | yes                                      | yes                                      | DIFFERS |

The divergences:
- the page check byte: the reference writes it, the ports don't. It's
  read only under GC_XOR (off): no effect. To match: 2 stores, or the
  reference drops it
- gc_obj(0): the reference returns 0, the ports don't check. No caller
  passes 0 (a closure block is 1 + n words)
- the call records: the reference's are a linked list (recurse_stack),
  the 6502's one fixed 2 KB block (f25df71): not the design (TODO.md
  NEXT). The list is required: many processes (VMs, different
  programs) each have their own chain, one shared bump block mixes
  their records. arm's are on the stack (the JIT's), a root as it is
- out of memory: no statistics printed by the ports (gc_report); the
  Atmos returns a dummy cell (no clean exit to BASIC yet)
- GC_STRESS: the ports' test build. The reference could have it too
  (one counter in gc_cons)
- the 6502 keeps 4 - 5 objects live where the reference keeps 3
  (test-lisp-closure-churn.l): more roots (its zero page, the stack
  twice), likely stale words (TODO.md: a final GC listing them)

## GC_STRESS: testing the GC

GC_STRESS=N is a test build of the lib: a collection every Nth cons,
memory short or not. N 1: a full collection before every cons.

How:
- only in a build made so, the normal lib has none of it (`.ifdef
  GC_STRESS`):
  - 6502: `MKLIB_DEFINES="GC_STRESS=1" ./mklib` (ca65 -D)
  - arm: `MKLIB_DEFINES="GC_STRESS=1" ./mklib arm` (clang
    `-Wa,--defsym,GC_STRESS=1`)
- _opcons counts its conses (6502: gcstress, arm: GS_STRESS); at N
  the count goes back to 0 and it calls the collection
  (gccollect, _gccollect)
- the collection clears all the mark bits, marks from the roots, puts
  cons's cursor at the first page: a cell the mark didn't reach is
  free from then on

Why it finds bugs:
- normally a collection comes only when the pages are used up: a test
  with a small heap may never collect, or collect at a lucky moment
- a root the GC misses (a register not pushed, a stack word not
  scanned, a malloc'd block skipped) leaves a live list unmarked; the
  next cons hands out its cell again and overwrites its car and cdr
- with a collection every cons that happens at once: wrong output,
  not a rare crash later
- the 6502's: it found the big endian words on the stack (R's saves,
  pha lo / pha hi) the roots' scan didn't see (2026-12-18)

What it proves: every value alive at a cons, wherever it is (a
register, the stack, mem[], a malloc'd block), survived a
collection there. Not tested: the budget, out of memory (the forced
collections keep the pages few).

Its cost: a full mark a cons. A test build only.

Results:
- 6502 (2026-12-18): 34 of the 49 lisp tests' zsim images right at
  N 1, the rest wrong or too slow with the normal lib too; churn right
  at N 16 (10,386 collections)
- arm (2026-12-19): all 36 lisp tests' arm and arm-Or images give the
  same output as without it (churn: 166,182 collections, gc1: 20,010)
- 6502, the objects (2026-12-20): the closure tests on zsim all right
  at N 1 (closure-churn: 4002 collections, safe-eval: 484, the anchor's
  chain; man-or-boy: 67, the call records). "NEXT" has the list

## NEXT: ivm-gc.c's objects (gc_obj) on the 6502 and arm

ivm-gc.c is the reference: the 6502's and arm's GC follow it, only the
constants differ. Its objects are the part not ported yet: both libs
collect conses only, closures' blocks and cells are malloc'd and never
freed. Port gc_obj as it is, on both:

- an object: a header before its body p (ivm-gc.c today: link p-5,
  len p-3, check p-2, type p-1; the layout in "Heap objects" is
  planned for ivm-gc.c first, then here), kinds free / vector / raw /
  closure (GC_K_CLO)
- all objects chained (gc_ohead), their starts in a bitmap
  (gc_ostart, a bit per 4 bytes): a pointer into a body marks nothing
- allocation (gc_obj): a free one of the same len off the free list,
  else a new one on top; no room: a collection, once
- marking (mark_word): an object's words by mark_child; gc_rescan
  walks the marked objects too
- after the mark the objects are swept (gc_sweep): the unmarked onto
  the free list. The conses stay unswept (the cursor on the bits)
- a closure is a cons, (vector . block) (ivm.c clo_make): the cell by
  _opcons, the block a GC_K_CLO object (clo_block). Today the 6502's
  and arm's closure is a malloc'd (vector, block) pair ending in %01,
  the host's a cons ending in %11: (consp f) differs. After it: the
  same on all three
- what stays malloc'd, roots: interned symbols (x 38), R's records
  (the host's recurse_stack, a linked list; the 6502's closure call records, one
  2048 B block, its bound to check: out of memory, not an overrun)

Where the objects go:
- ivm-gc.c: objects bump up from the heap's bottom, pages down from
  its top: "an object" and "a cons page" by range
- the 6502: pages bump up (pagealloc), malloc down from the top. The
  objects from malloc's end (down), the start bitmap's range theirs
- arm: the region (mmap) holds the pages; the objects a second part
  of it, or malloc's chunks with the bitmap over them

A different design (the old proposal's size classes: 256 B pages of
8 / 16 / 32 B objects, no start bitmap) goes into ivm-gc.c first,
tested on the host, then here. Not before.

Measure first: what closures make (count, sizes) on the tests there
are; after: bytes (an image that conses), cycles a collection.
test-big-man-or-boy.l then gets a zsim row (a 6502-sized one).

STATUS (2026-12-20): the 6502 done (08d69a1), arm done.

arm (ivm-lib-arm.asm), the same routines: _gcobj, _gcmarko _gcowords,
the rescan's object part, _gcsweep. The objects in the GC's region,
bumping down from its top (a start bitmap there, a bit per 16 bytes, 2
MB of address space), the pages up: never mixed, as ivm-gc.c. An
object: a base 16 aligned, p = base + 13 (%01), link 8 B, len 2 B (a
block can be 256 words), the check byte, the type at p - 1. Closures
(_opclomake): the block _gcobj(GC_K_CLO), the closure _opcons; the JIT
calls _opgcinit when a program has closures too. Roots: intern's
anchor chain, not malloc's chunks.
- test-lisp-closure-churn.l (+ 2 (gc 1) at the end): [GCms0o4/253..]
  .. [GCms0o4/2017c+0/3@8], at the end o3/2017: the reference's 3
- GC_STRESS=1: all lisp tests as without it, arm and arm-Or (34
  right, the 3 known 64-bit diffs; closure-churn 4002 collections)

The 6502:
- ivm-lib.asm: gcobj (gc_obj), gcobits (the start bitmap: malloc'd at
  the first object, a bit per 4 bytes from the pages' end to gcr3),
  gcmarko gcowords (mark_word's object half), gcrescano, gcsweep. The
  objects bump down with malloc's other blocks, as ivm-gc.c's with
  ivm_zalloc's
- the closures: _opclomake's block gcobj(GC_K_CLO), the closure
  _opcons (vector . block): as ivm.c clo_make. Not in the cc65 VMs
  (IVM_VM: their closures are ivm.c's)
- the roots by name (ivm.c gc_roots), no longer malloc's range whole:
  the static arrays (_ivmlib_gcr3 .. gctop: the image writer, ivm.c
  jit_gcroots), the closures' call records (clo_rbase .. clo_rsp),
  intern's anchor chain (gcanchor: each symbol's value)
- the proof, test-lisp-closure-churn.l (4000 closures made and
  dropped, ~80 KB of blocks, 57.8 KB of heap) on zsim:
    HEAD   Error: Illegal opcode $FF at $FFFF (malloc 0: a closure 0)
    now    4000 6 11, 3 collections [GCms195o5/1253c+0/3@21]
  ivm-gc.c on the same (./ivm): [GCms557o3/517c+0/3@9]: 3 live, the
  expected (a5's, a10's, mkadd's region owner). The 6502's 4 - 5: its
  roots are more (its zero page, the stack twice, every byte): likely
  conservative hits, not traced
- GC_STRESS=1 on zsim, all right: closure-churn (4002 collections),
  closure, lambda, labels, apply, apply-nested, funcall, funcall-self,
  nested-defun, man-or-boy (67), safe-eval (484: intern's anchor),
  safe-atoms, safe-quote, gc1 (20,010)
- a collection with 1253 objects and 3 live cells: ~195 ms. Where it
  goes (the sweep: 1253 objects; the roots' object checks) not
  measured yet (TODO.md)

## NEXT-2: minor collections, sticky mark bits

Jonas's "incremental" one: keep the mark bits over a collection, a
minor collection marks only what's new. Strictly it's generational
(Demers et al. 1990), not incremental (an incremental GC splits one
collection into small steps between the program's). The design, its
write barrier and costs: "Generational? Sticky mark bits" below, and
its notes. After NEXT: the objects' marks and sweep change with it.

### Measured: GC-POLICY.md (2026-12-23)

Built (`-DGC_STICKY`, off by default) and measured on the 6502 (cc65
./ivm): GC-POLICY.md, the decision, the policy (Jonas's credit
counter), the alternatives and all the numbers. In short: where big
data lives and temporaries die young, the majors nearly stop
(gc-window: the run -33%, its minors 84 ms against 2.5 s); where all
the data is replaced (gc-churn) the run +2 - 12%, mostly the barrier.

A first estimate on the host (a shadow bit a cell, 2026-12-22) said
"not worth it": it counted the host's cheap full collections, and its
policy (a major when free < 1/4) was the weak part. Its numbers:

- ~80% of a collection's live cells are old (the host, GC_K budget)
- the floating garbage 19 - 51% of the cells, 1.4 - 2.7x collections
- gc-churn's barrier: 105,259 stores, ~0.5% needing a mark

<!-- toc -->

- [The inventory](#the-inventory)
- [The start bitmap](#the-start-bitmap)
- [Object or symbol: how it's told today](#object-or-symbol-how-its-told-today)
- [The layouts, low 3 bits](#the-layouts-low-3-bits)
- [The atoms' chain](#the-atoms-chain)
- [This session's own (committed with this write-up)](#this-sessions-own-committed-with-this-write-up)
- [SUMMARY (2026-12-20)](#summary-2026-12-20)
- [CURRENT SITUATION (2026-12-19)](#current-situation-2026-12-19)
- [The ports against ivm-gc.c (checked 2026-12-20)](#the-ports-against-ivm-gcc-checked-2026-12-20)
- [GC_STRESS: testing the GC](#gc_stress-testing-the-gc)
- [NEXT: ivm-gc.c's objects (gc_obj) on the 6502 and arm](#next-ivm-gccs-objects-gc_obj-on-the-6502-and-arm)
- [NEXT-2: minor collections, sticky mark bits](#next-2-minor-collections-sticky-mark-bits)
  - [Measured: GC-POLICY.md (2026-12-23)](#measured-gc-policymd-2026-12-23)
- [Principles](#principles)
- [Values](#values)
- [Conses](#conses)
  - [6502: pages](#6502-pages)
  - [arm64: aligned cells, the tag in the offset](#arm64-aligned-cells-the-tag-in-the-offset)
- [Symbols](#symbols)
- [New atoms (DESIGN, Jonas, 2026-12-22)](#new-atoms-design-jonas-2026-12-22)
  - [The cell](#the-cell)
  - [The forms](#the-forms)
  - [TODO: string literals interned (Jonas, 2026-12-24)](#todo-string-literals-interned-jonas-2026-12-24)
  - [The compare (intern, eq of a name)](#the-compare-intern-eq-of-a-name)
  - [Tags](#tags)
  - [Images](#images)
- [Objects: a 16 byte header block (DESIGN, Jonas, 2026-12-24)](#objects-a-16-byte-header-block-design-jonas-2026-12-24)
  - [arm: the same tags, a 32 byte block (2026-12-24)](#arm-the-same-tags-a-32-byte-block-2026-12-24)
- [Heap objects](#heap-objects)
  - [Layout](#layout)
  - [Does it work out: the arithmetic](#does-it-work-out-the-arithmetic)
  - [One meta byte for everything xx01](#one-meta-byte-for-everything-xx01)
  - [OPEN: a cell shaped header, 8 aligned (Jonas, 2026-12-21)](#open-a-cell-shaped-header-8-aligned-jonas-2026-12-21)
- [The access costs](#the-access-costs)
  - [6502](#6502)
  - [arm64, measured](#arm64-measured)
  - [arm64: 32-bit values? (OPEN)](#arm64-32-bit-values-open)
- [The collector](#the-collector)
- [The 6502 JIT's GC (step 1, 2026-12-16)](#the-6502-jits-gc-step-1-2026-12-16)
- [No sweep: cons from the mark bits (2026-12-18)](#no-sweep-cons-from-the-mark-bits-2026-12-18)
  - [Generational? Sticky mark bits (OPEN, after the above)](#generational-sticky-mark-bits-open-after-the-above)
- [arm64's GC (2026-12-19)](#arm64s-gc-2026-12-19)
- [B: one GC for the JIT's images and the asm VMs (PLAN, 2026-12-18)](#b-one-gc-for-the-jits-images-and-the-asm-vms-plan-2026-12-18)
- [NEXT: ivm-asm's roots, the zero page and the heap scan (2026-12-24)](#next-ivm-asms-roots-the-zero-page-and-the-heap-scan-2026-12-24)
- [The cc65 VMs' GC (PLAN, from TODO.md 2026-12-10)](#the-cc65-vms-gc-plan-from-todomd-2026-12-10)
- [Closures: their allocations, sbcl's way (from TODO.md 2026-12-10)](#closures-their-allocations-sbcls-way-from-todomd-2026-12-10)
- [Out of memory](#out-of-memory)
- [STATUS: the code today](#status-the-code-today)
- [OPEN](#open)
- [HEADROOM: the budget's growth (MEASURING, 2026-12-20)](#headroom-the-budgets-growth-measuring-2026-12-20)
  - [The host (the simulation: 32 KB soft heap, 127 pages at most)](#the-host-the-simulation-32-kb-soft-heap-127-pages-at-most)
  - [The 6502 (cc65 ./ivm, ivm-gc.c's C; ../cc65/bin/sim65 -c)](#the-6502-cc65-ivm-ivm-gccs-c-cc65binsim65--c)
  - [The 6502's asm GC (ivm-lib.asm, the JIT's zsim image)](#the-6502s-asm-gc-ivm-libasm-the-jits-zsim-image)
  - [What the data says (the choice: Jonas)](#what-the-data-says-the-choice-jonas)
- [NEXT: the mark as one loop (Jonas, 2026-12-20)](#next-the-mark-as-one-loop-jonas-2026-12-20)
- [First one-loop (2026-12-20)](#first-one-loop-2026-12-20)
- [Cheaper page test (2026-12-20)](#cheaper-page-test-2026-12-20)
- [Sentinel and slot marks (2026-12-20)](#sentinel-and-slot-marks-2026-12-20)
- [Faster type check (2026-12-20)](#faster-type-check-2026-12-20)
- [gc-array: the roots' scan, SAFE (2026-12-20)](#gc-array-the-roots-scan-safe-2026-12-20)
- [Slot scan (2026-12-20)](#slot-scan-2026-12-20)
- [Backported to ivm-gc.c (2026-12-20)](#backported-to-ivm-gcc-2026-12-20)
  - [The budgets, x-factors (cc65 ./ivm, 2026-12-20)](#the-budgets-x-factors-cc65-ivm-2026-12-20)
  - [The C against the asm: gc-churn (2026-12-20)](#the-c-against-the-asm-gc-churn-2026-12-20)
- [The packer: the bss's :char arrays skipped (2026-12-20)](#the-packer-the-bsss-char-arrays-skipped-2026-12-20)
- [Possible future considerations](#possible-future-considerations)
  - [The cc65 interpreters' objects: how they are allocated (2026-12-20)](#the-cc65-interpreters-objects-how-they-are-allocated-2026-12-20)
- [Decisions](#decisions)
- [arm64 32-bit values: what changes](#arm64-32-bit-values-what-changes)
- [Kept: gc_release (not used, 2026-12-20)](#kept-gc_release-not-used-2026-12-20)

<!-- /toc -->

## Principles

- A pointer points to THE THING: no offset to add or subtract in the
  generated code for the common access (car, cdr, element i, a
  symbol's value).
- The 6502 decides. Its (zp),Y has only positive offsets 0..255, and
  an index from a register / memory goes in Y as it is: element 0
  must be at the pointer.
- Non-moving: pointers live in untyped words (registers, frames,
  generated code), so nothing can move. Conservative roots.
- Meta-data (types, lengths, mark bits) is for the GC and the
  checks, rarely the program: it may cost a few cycles to reach.

## Values

A word, tagged in its low bits (l.bnf SAFE):

| bits       | what                                   |
| ---------- | -------------------------------------- |
| `xxxxxxx0` | a number, n << 1 (never a pointer)     |
| `xxxxx011` | a cons: its address                    |
| `xxxxx001` | a symbol or a heap object: its address |
| `0`        | nil (its car and cdr: the 0s at 0..3)  |
| `1`        | t                                      |

Every pointer ends in 1 (`xx1`). DECIDED (2026-12-10).

## Conses

### 6502: pages

256 byte pages of cells, a cell 4 bytes (car, cdr), its address
`...11`: the pointer is the cell, car `ldy #0`, cdr `ldy #2`. Mark bits
per page, in a page header (a cell has no room for one).

One page layout (DECIDED 2026-12-16): ivm-gc.c's, ivm-lib.asm's too.
60 cells at $0F + 4k; a header $00-$0E: next, free, bump, marks
(ivm-gc.c's $FF check byte: the host only, GC_XOR).

### arm64: aligned cells, the tag in the offset

Today arm's cells are like the 6502's: at `16k + 3`, car `ldr [p]`, cdr
`ldr [p, #8]`, unaligned loads. Measured (below): a list walk in the
cache ~1.9x slower than with the cell aligned at `16k` and the tag in the
load's offset: car `ldur [p, #-3]`, cdr `ldur [p, #5]`.

The offsets are byte offsets, not shifts. `ldur` (load, unscaled)
takes any byte offset -256..255; `ldr [p, #imm]` only multiples of 8,
0 and up. A car / cdr site knows the tag (SAFE tests it first), so the
offset is a constant: no instruction more.

OPEN: move arm's conses to aligned cells (ivm-lib-arm.asm _opcons,
its page layout, its lisp lib). Not a GC change, an arm speed one.

## Symbols

Unchanged by the GC (DECIDED 2026-12-10), the pointer at its value:

| 6502 | arm64 | what                              |
| ---: | ----: | --------------------------------- |
|   +0 |    +0 | car: its value                    |
|   +2 |    +8 | cdr: the next symbol (the oblist) |
|   +4 |   +16 | len of its name                   |
|   +5 |   +17 | the name, 0 terminated            |

The static ones (the image's: parse.c LISP ATOMS) are below the heap:
never freed, never marked, their values are roots. Interned at run
time (x 38): in the heap.

OPEN: the name length. Today 0..127, and the anchor's 128 means
"linked" (lisp_intern). The plan was 0..63 with bit 7 the GC mark and
bit 6 "a heap object". With the meta byte at p-1 for both (below) the
length byte needs no bits for the GC: 0..63 is then only a choice, and
the anchor's 128 no clash.

## New atoms (DESIGN, Jonas, 2026-12-22)

A symbol (and a string) as a fixed 8 byte cell: car, cdr, a 4 byte
key. Short names inline in the key, long ones a hash and a pointer.

TODO: consider a mark bit for strings (they die, symbols don't).

### The cell

| 6502 | arm64 | what                                     |
| ---: | ----: | ---------------------------------------- |
|   +0 |    +0 | car: its value                           |
|   +2 |    +8 | cdr: the next symbol (the oblist)        |
|   +4 |   +16 | w2: the key's first 2 bytes, or the hash |
|   +6 |   +18 | w3: the key's last 2 bytes, or the name  |

On arm (in memory, run time) the key stays 4 bytes: a 24 byte cell,
still 1 mod 8. The .ivm has the 6502's 8 byte cell (Images, below).

### The forms

Bit 7 of the byte at +4 picks the form, bit 7 at +5 the inline kind:

| +4 bit 7 | +5 bit 7 | form         | the key                                     |
| -------: | -------: | ------------ | ------------------------------------------- |
|        1 |        0 | inline 5 bit | 6 chars x 5 bits (30 bits), 0 = the end     |
|        1 |        1 | inline ascii | 4 chars, 7 bit: c0+$80 c1+$80 c2 c3, 0 ends |
|        0 |          | long         | w2 the hash (15 bits), w3 the name's ptr    |

- The 5 bit alphabet: end a-z - _ ? 1 2 (32 codes). Literal lower
  case: no case folding, escapes (|a b|) are the reader's matter
- ascii: the names a-z can't spell, <= -> 1+ *x* (4 chars at most)
- long: the name elsewhere (the image: its data; the heap: a raw
  object). The pointer: from the cell (self relative), so the image
  needs no relocation in its data and it is the same in the heap
- a string: the long form, one more bit (the hash 14 bits). Its car
  is itself (eval: self evaluating), its cdr free (its length?)
- OPEN: a static string's car = itself is a word in the image's data,
  which isn't relocated: the first intern's walk sets it, or eval
  returns a string by its string bit (the car then unused)
- expanding a packed name: into the number buffer (NUMBUF, $0100),
  zeroed first; NUMBUFN 6 -> 7 (6 chars and the 0)


### Hash (6 bit: 2x3 ordered, 8 bit pure hash)

Frequency-Optimal Bucket Boundaries (0..7)

Blending standard English initial-letter frequencies with
proper-name/database identifier distributions gives ~20% probability
mass per uppercase bucket (1–5) and ~50% per lowercase/high-byte
bucket (6–7):

```
bucket   ASCII range   share of char 0          what lands here
------   -----------   ----------------------   --------------------------------
0 000    0x00 .. '@'   -                        \0 (the end), space, punct, digits
1 001    'A' .. 'C'    20.5% of capitals        Alice, Bob, Charlie, AIR, CANADA
2 010    'D' .. 'H'    18.5% of capitals        David, Emma, Frank, George, Hannah
3 011    'I' .. 'N'    20.8% of capitals        Ian, John, Kate, Liam, Michael, Nick
4 100    'O' .. 'S'    21.4% of capitals        Oliver, Paul, Peter, Rachel, SHIP
5 101    'T' .. '`'    18.8% of capitals        Tom, William, Zoe, TRUCK, [ \ ] ^ _ `
6 110    'a' .. 'l'    51.7% of lowercase       lowercase, first half
7 111    'm' .. 0xFF   48.3% of lowercase       lowercase, second half, { | } ~
```

1. Frequency-Optimal Bucket Boundaries (0..7): the table above

2. Simulation Results: Symmetric vs. Dual-Nibble LUT

Testing your 5-capital / 2-lowercase layout on the 62-item dataset
reveals an interesting behavior when "Peter", "Paul", "Oliver", and
"Rachel" are compared:

• Symmetric (Same 8 buckets for Char 0 and Char 1):

	• Pairwise Filter Rate: 96.5% of unequal string pairs get
          distinct 6-bit codes before even checking the 8-bit hash.

	• Bucket Utilization: 27 / 64 distinct codes hit (max cluster
          size: 6).

	• The Bottleneck on Proper Names: Because Char 0 is uppercase
          ('O'..'S' → 4) and Char 1 in Title Case is almost always
          lowercase ('l', 'a', 'e', 'c' all sit in 'a'..'l' → 6),
          "Oliver", "Paul", "Peter", and "Rachel" all collide on code
          38 (4, 6).

• Asymmetric Dual-Nibble LUT (Still 1 × 256-byte table, 0..7):

If you keep your exact 1..5 capital split for Char 0, but shift Char 1
to give lowercase 5 buckets (1..2 = 'A'..'Z', 3 = 'a'..'d', 4 =
'e'..'h', 5 = 'i'..'n', 6 = 'o'..'t', 7 = 'u'..0xFF), both nibbles
pack into a single 256-byte lookup table ([c0_bucket:3 |
c1_bucket:3]):

	• Pairwise Filter Rate: Jumps to 97.5% (33 / 64 distinct codes
          used; max cluster drops to 5).

	• Name Separation:
		• "PETER" → 33 (4, 1)
		• "Paul" / "Rachel" → 35 (4, 3)
		• "Peter" → 36 (4, 4)
		• "Oliver" → 37 (4, 5)
		• "peter" → 60 (7, 4)

3. Critical Filter Rule for Range Queries (< / >)

One subtle math property of any multi-character bucket encoding (where
c0 groups multiple letters like 'A'..'C' into one bucket):

• Because "AIR" (1, 3 = 11) and "CANADA" (1, 1 = 9) share Bucket 1 on
  c0, "AIR" < "CANADA" in ASCII even though code("AIR") >
  code("CANADA").

• What this means for SQL/UI filtering:

	• Equality (col == 'Peter'): Safe to prune whenever key14(row)
          != key14('Peter') (zero false negatives).

	• Range (col >= 'Peter'): To guarantee zero false negatives,
          mask out c1 (comparing only the top 3 bits c0 >= 4, or
          setting c1 = 0 for the lower bound and c1 = 7 for the upper
          bound: min_code = (c0 << 3) | 0, max_code = (c0 << 3) | 7).



### The 6 bit key on the 6502: a threshold loop (2026-12-28)

Made once, when a string is made (with its 8 bit hash): size counts,
speed hardly. No 256 B LUT: two threshold tables and one loop.

- a bucket = how many of its table's thresholds are <= the char.
  The thresholds ascending: a bucket is an interval, c0's 3 bits are
  monotone (the < guard), c1's masked for < (the rule above)
- two tables, c0 and c1 (the asymmetric split stays), 8 B each: a 0
  first (the sentinel: c >= 0 always stops), then the 7 bucket
  starts. Data only: set from our data later, the code stays

```
; bucket: A = the char, X = 7 (c0's table) or 15 (c1's)
; out: X = the bucket (c1's: 8 + it). C clear in the loop: bcc
; always taken; thr+0 and thr+8 are 0, the sentinel stops it
bucket: cmp thr,x
        bcs @done               ; c >= thr[x]: this bucket
        dex
        bcc bucket
@done:  rts                     ; 9 B

; key6: A = c0, Y = c1 -> A = c0 bucket << 3 | c1 bucket
key6:   ldx #7
        jsr bucket
        txa
        asl
        asl
        asl
        sta tmp                 ; a zp temp
        tya
        ldx #15
        jsr bucket
        txa
        and #7
        ora tmp
        rts                     ; 23 B

thr:    .byte 0, 'A', 'D', 'I', 'O', 'T', 'a', 'm'     ; c0: the table above
        .byte 0, 'A', 'N', 'a', 'e', 'i', 'o', 'u'     ; c1: the dual nibble
```

- 48 B in all (9 + 23 + 16), vs 256 B for the LUT
- at most 7 turns a char (~12 c a turn): ~100 c for both, under the
  hash's own cost
- c1's table: the dual nibble split above (1..2 = 'A'..'Z', 3 =
  'a'..'d', .. 7 = 'u'..); its 2 capital buckets cut at 'N' here (a
  guess, to set from data)

Atoms don't need the order: they're interned, eq is a pointer
compare, the hash only finds the intern bucket. An atom's 14 bits:
a pure hash (the best spread). A database string's: 6 ordered + 8
hash. Same word, same compare code; only the making differs.

TODO: the thresholds from our data (the CMC columns, TPC-H's
strings, a names list), not English initials: the buckets' spread on
the distinct values, the = guard's false positives vs a pure 14 bit
hash.

### String literals shared (2026-12-25)

Done without the hash or a new format: the compiler compares a new
literal's text with the earlier ones' (ivm-gen.c add_string, host
only: the 6502's compiler keeps each copy). The consts' kinds
(ivm-gen.c CK_..):
- CK_LIT a literal: shared (C's "fish", sql's 'file.csv', Pascal's)
- CK_MUT mutable, its own: a char array's "text" (char s[] = "abc"),
  an atom (by its offset, one per symbol), a literal with a 0 inside

Left for the new atoms: a string at run time interned by its hash.

### The compare (intern, eq of a name)

The reader makes the name's key once: packed if it fits, else the
hash. A packed key's w2 has bit 7 set, a hash's clear: they never
match each other. Per oblist entry:

1. w2 (2 bytes): almost every entry fails here
2. a match: w3, by the form
   - packed: compare w3
   - long, string: strcmp through the pointer

Measured (2026-12-22, paip-lisp alexandria cl-ppcre quicklisp-client
sbcl, scratchpad symstat.py): of the distinct names 7-32% fit 5 bit,
2-8% more ascii, the rest long (CL names are long, with -). Of the
uses (each occurrence) 42-65% fit 5 bit: the short names are the
frequent ones. Two other extra chars than 1 2: at most +1%.

### Tags

Superseded by "Objects: a 16 byte header block" below (2026-12-24):
the atom cell's and the object's patterns swapped, the object's one
bit longer. Kept here as it was:

| low bits | what                                |
| -------: | ----------------------------------- |
|    xxxx0 | a number                            |
|     xx11 | a cons                              |
|     x001 | a symbol or a string (an atom cell) |
|     x101 | another heap object (mutable)       |

- an atom cell at 1 mod 8: atom pages of 8 byte cells, as the cons
  pages (no object header: the 5 bytes of a run time interned one
  gone today)
- an object at 5 mod 8: p = base + 5, its base 8 aligned (0..4 bytes
  of padding)
- the GC tells them apart by the tag, no more by the byte at +4 (an
  atom's len 0..127 against an object's type bits)

### Images

One .ivm for all targets: the compact 16 bit cell in its data (as
today's LISP ATOMS: the cdrs data offsets, linked by the first
intern). No arm variant of the .ivm.

arm widens it in memory when loading (ivm-image.c arm_host_image), as
it does today's symbols: car cdr 8 bytes each, the key copied, a long
name's offset recomputed. The 24 byte cell is arm's run time form,
not a file format.

## Objects: a 16 byte header block (DESIGN, Jonas, 2026-12-24)

Today's object (5 byte header, base 4 aligned) has no room for what
minor collections want (GC-POLICY.md): a version a write leaves, the
mark and the kind beside an 8 bit type. And a symbol looks like an
object (both xx01). So the low bits tell all four apart, and an object
gets a header of 9 bytes, its block 16 aligned.

The tags:

```
xxxxxxx0   a number
xxxxxx11   a cons            a 4 byte cell, 4k + 3 (as today)
xxxxx101   a symbol, string  an 8 byte atom cell, 8k + 5
xxxx1001   an object         16k + 9: its header block at p & ~15
xxxx0001   free (later)
```

An object, p = ...1001: the header block at p & ~15 (the 6502's one
and: the old design's p & ~7), the elements from p. Its 16 bytes, by
the address's low 4 bits:

```
bits  what
0000  link lo      p & ~15: the next older object (all chained)
0001  link hi
0010  len lo       the words (16 bit)
0011  len hi
0100  car lo       a class / descriptor: an OO method table, an
0101  car hi       hs.bnf data type (0: none)
0110  version      the collection count at its last write
0111  flags        bit 7 the mark, the kind (free vector raw
                   closure), bits spare
1000  type         8 bits: 256 types
1001  elem 0       p
1010  elem 0 hi
1011  elem 1 ...   (the block goes on: 16 + 16n bytes in all)
```

A symbol or string, p = ...101: an 8 byte atom cell (the New atoms
design: car, cdr, the 4 byte key), no header; atom pages as the cons
pages, the marks in the page's header:

```
bits  what
101   car lo      p: its value
110   car hi
111   cdr lo      the next symbol
000   cdr hi
001   key         w2: 2 chars packed, or the hash
010
011   key         w3: the rest packed, or the long name's pointer
100
```

The version (Jonas's): every collection, minor or major, counts on (8
bits, wrapping). A store into an object writes the count into its
version byte. A minor scans the old objects whose version is the
count now (written since the last collection), not every old one:
one unwritten since has only marked children. A wrap makes one written
256 collections ago look written: one scan more, no harm.

- the stores that write it: where the code knows the base, ")"
  (aref, a slot) and slot-set#; and slice_io (a closure's frames into
  its block), the one store with no barrier today
- "!" stores through any pointer: an element's address has no way to
  its header. For an object the codegen emits ")" instead (it knows),
  else the object is taken as written (always scanned)
- the GC's object test: (w & 15) == 9, then its start bit: a bit per
  16 bytes (today a bit per 4: 4x the bitmap)
- arm: below ("arm: the same tags, a 32 byte block")
- sizes: an object 16 + 16n bytes. A one word closure block 16 (today
  12), a 4 word one 32 (16): small ones cost, big ones ~9 bytes more
- changes: gc_obj, gc_sweep, mark_word's object part (ivm-gc.c);
  gcobj, gcmarko, gcsweep, the bitmap (ivm-lib.asm, -arm.asm);
  clo_make, prin1's symbol test; the atom cells: New atoms
- OPEN (Jonas): the header's order; len 16 bit or 8; the spare flag
  bits (a dirty bit instead of the version: no count, the sweep
  clears it)
- it follows "OPEN: a cell shaped header, 8 aligned (2026-12-21)"
  (above): that one's object ...101, symbol ...001, header at p & ~7;
  here the patterns swapped, the object a bit longer, p & ~15

### arm: the same tags, a 32 byte block (2026-12-24)

The tags are low bits only: they carry over to 64 bit words as they
are. A number ...0; a cons ...11 (arm's cells at 16k + 3 already); a
symbol ...101 (24 byte atom cells: 24 a multiple of 8, so 8k + 5
stays 5 mod 8); an object ...1001.

What doesn't carry over: 9 bytes of header before p, the block at
p & ~15. With 8 byte words a link and a car are 16 bytes alone.

So arm's block is 32 aligned, p = 32k + 25. 25 is 11001: its low 4
bits are 1001, the same tag, and the header is at p & ~31 (the same
one AND, a bigger mask). Its 25 bytes, by the address's low 5 bits:

```
bits         what
00000-00111  link     the next older object (8)
01000-01111  car      a class / descriptor (8)
10000-10011  len      the words (4)
10100-10101  spare
10110        version  the collection count at its last write
10111        flags    the mark, the kind
11000        type     8 bits: the byte before p
11001        elem 0   p (32k + 25), the elements 8 apart
```

- the elements at 32k + 25 + 8i: unaligned by 1, as today's arm
  objects already (accepted: free on the A75, ~33% slower streaming
  on the A55, "arm64, measured")
- an object 32 + 32n bytes rounded: 25 + 8n up to 32
- the 6502's and arm's: the same tags, the same p & ~mask, the
  same field order (link, car, len, version, flags, type, elem 0);
  only the widths and the mask differ (15 / 31)

## Heap objects

Vectors, closure blocks, raw blocks: anything with n slots.

### Layout

The pointer points to the data: element 0 at p, element i at p + 2i
(arm: p + 8i). A header before it:

| 6502 | arm64 | what                                                               |
| ---: | ----: | ------------------------------------------------------------------ |
|   -7 |   -25 | car: a cell (OPEN: what reads it)                                  |
|   -5 |   -17 | cdr: a cell                                                        |
|   -3 |    -9 | len: the slots, a cell                                             |
|   -1 |    -1 | type: bit 7 GC mark, bit 6 1 (an object), bits 5..0 the type 0..63 |
|    0 |     0 | element 0                                                          |

7 bytes of header on the 6502, 25 on arm64.

### Does it work out: the arithmetic

The proposal was car, cdr, type, len (the type byte third). The
pointer must end in 01, and the meta-data be at `p & ~3` (the low
byte only):

- 6502: p = 4k + 1, the header from p - 7 = 4k - 6 (any alignment is
  fine). `p & ~3` = p - 1: that's len's high byte, not the type.
- So the type goes last, at p - 1: then `p & ~3` is the type, len
  below it. The order above is that one.
- p - 1 and `p & ~3` are the same thing here, and both cheap: p's low
  byte is 4k + 1, never 0, so p - 1 never borrows from the high byte.
  The 6502's `lda p / and #$FC` or a `dec` of a copy, the same.
- arm64: the header at base = 16k, p = 16k + 25 = 16(k+1) + 9: ends in
  01. car at base, cdr +8, len +16: aligned 8 byte loads. The type at
  p - 1 = `p & ~3` = `p & ~7`. `ldurb [p, #-1]`, `ldur [p, #-25]`: in
  ldur's range.
- The elements on arm are then at 16k + 9 + 8i: unaligned by 1. Free
  on the A75, ~33% slower streaming on the A55 (measured, below). The
  price of element 0 at the pointer: accepted, as the 6502 needs it.
- Sizes: 6502 7 + 2n, rounded up to 4 (the next p 4k + 1 again); arm
  25 + 8n, rounded up to 16.

### One meta byte for everything xx01

A symbol (meta at +4) and an object (meta at -1) both end in 01: the
GC, given a candidate, must know which to read. The proposal: a
symbol interned at run time gets a type byte at p - 1 too (bit 6 0: a
symbol). It costs nothing: lisp_intern pads the symbol to 1 mod 4
already (1 or 3 bytes, from an even address). Then:

- every xx01 pointer: its meta byte at p - 1 (`p & ~3`)
- bit 7 the mark, bit 6 object / symbol, bits 5..0 the type
- the symbol's own bytes unchanged

The static symbols don't need one (never marked).

OPEN: agree on this (vs. symbols and objects in separate ranges).

### OPEN: a cell shaped header, 8 aligned (Jonas, 2026-12-21)

Not built, not decided: an option. Today's header is one link
(2 B), len (1 B), check (1 B), type (1 B), 4 aligned ("today's
Claude mess" above). The idea: the header a cell, car and cdr,
the block 8 aligned, so `p & ~7` is the header's start.

An object, p = ...101 (xx01):

```
bits  object
000   car lo   len      <- p & ~7: the header
001   car hi   check    (p hi ^ 'G'^'C')
010   cdr lo   link     the next older object
011   cdr hi
100   type     mark | $40 (not a symbol) | kind   <- p - 1
101   elem 0            <- p
```

- 5 bytes, as today: the same fields, in a cell's shape
- the object list a cdr chain: the sweep walks it as a list
- the header by `p & ~7` (an AND on the low byte), the type at
  p - 1, the elements at p + 2i
- len one byte (bodies up to 255 words) beside the check byte.
  Without the check: len 2 bytes (car)

A symbol, 8 aligned too, p = ...001 (xx01):

```
bits  symbol (8 B)
000   meta     len 0..63 (bits 7, 6 clear)  <- p & ~7 = p - 1
001   car lo   its value                   <- p
010   car hi
011   cdr lo   the next symbol
100   cdr hi
101   name     2 chars
110            ...
111   0        the end
```

- 8 bytes: names of 1 - 2 chars; 16 bytes: up to 10 chars; 24:
  up to 18. Objects in 16 or more (typically bigger)
- the meta byte at p - 1 = `p & ~7`, the same place as an
  object's type: one byte says symbol or object (bit 6)
- a symbol's p ends 001, an object's 101: the low 3 bits tell
  them apart too, before any byte is read

OPEN:
- 8 alignment on cc65's malloc: up to 7 bytes lost a block
- the start bitmap: still needed for a pointer into a body?
  (the check byte, the alignment, the low bits narrow it)
- arm64: the same shape in 8 byte cells (16 aligned today)

## The access costs

### 6502

| access                      | code                                                    | cost                    |
| --------------------------- | ------------------------------------------------------- | ----------------------- |
| car, cdr, a symbol's value  | `ldy #0` / `ldy #2`, `lda (p),y`                        | none more               |
| element i (i in a register) | Y = 2i, `lda (p),y`                                     | none more               |
| a symbol's len              | `ldy #4`                                                | none more               |
| an object's type (p - 1)    | a copy of p, low byte `and #$FC`                        | ~10 cycles, the GC only |
| an object's car / cdr / len | a copy of p, high byte - 1, Y = 256 - 7 (249), 251, 253 | ~12 cycles              |

Negative offsets on the 6502: copy p with its high byte decremented,
then Y = 256 - k reads p - k. No carry to handle.

### arm64, measured

On this machine (a Termux tablet: 6 Cortex-A55 + 2 Cortex-A75,
RAM in the CPU package), clang -O2, scratch programs (not in git),
pinned to a core (taskset), the variants interleaved, best of 3:

- a list walk: each load waits for the one before (a cdr chain), the
  same code (`ldr [p]`, `[p,#8]`) for all, only where the cells sit
  changes
- a vector sum: streaming, independent loads (`ldr [p], #8`)

A list walk in the L1 cache (400 cells), ns a cell:

| cells at                           |  A55 |  A75 |
| ---------------------------------- | ---: | ---: |
| 16k + 0: aligned                   | 2.22 | 2.08 |
| 16k + 8: each load 8 aligned       | 2.22 | 2.08 |
| 16k + 3: as arm's conses now       | 3.88 | 4.13 |
| 64k + 0: aligned, 64 apart         | 2.22 | 2.17 |
| 64k + 3: unaligned, never a line   | 3.88 | 4.24 |
| 64k + 59: unaligned, across a line | 3.88 | 4.83 |

- every unaligned load costs (an 8 byte load across an 8 byte
  boundary): +3 cycles (A55), +4.5 (A75) of latency, ~1.9x a step
- crossing a 64 byte line adds little (A75), nothing (A55): it's
  every cons, not every 4th
- in a chase the latency is all there is: the next address is the
  cdr being loaded

The same from RAM (1M cells, 16 apart): A75 175 (aligned) vs 187 ns
(16k + 3), A55 187 vs 233: the memory's latency dominates.

A vector sum, ns a word:

|     words | where | A55 aligned | A55 p = 64k+1, +9 | A75 aligned | A75 p = 64k+1, +9 |
| --------: | ----- | ----------: | ----------------: | ----------: | ----------------: |
|      8192 | cache |        1.78 |              2.36 |       1.028 |             1.029 |
| 8,388,608 | RAM   |        2.00 |              2.62 |       1.056 |             1.057 |

- A75 (out of order, 2 load pipes): unaligned streaming is free,
  cache or RAM; the prefetcher keeps up
- A55 (in order, 1 load pipe): a split load takes two slots, ~33%
  slower, cache or RAM alike: a throughput cost, not the memory's
- an early unpinned run showed 28% (RAM) and 3x (chase): likely the
  little core and clock changes; the table above replaces it

### arm64: 32-bit values? (OPEN)

ivmvar 32 bits on arm (as v8's pointer compression, HotSpot's
compressed oops; JSC, SpiderMonkey, LuaJIT, SBCL: 64). Measured as
above, in the L1 cache, ns an element / a step:

| what                           | A55 aligned | A55 odd | A75 aligned | A75 odd |
| ------------------------------ | ----------: | ------: | ----------: | ------: |
| stream, 64-bit, p + 1          |        1.67 |    2.22 |        1.04 |    1.04 |
| stream, 32-bit, p + 1          |        1.66 |    1.94 |        1.03 |    1.03 |
| chase, 16 B cell (64-bit), + 3 |        2.23 |    3.88 |        2.08 |    4.13 |
| chase, 8 B cell (32-bit), + 3  |        2.23 |    2.79 |        2.08 |    4.13 |

- streaming: the A55's cost halves (33% -> 17%): only the elements
  across an 8 byte boundary split, half of them
- a chase: the A75 still 2x: in an 8 B cell at 8k + 3 the cdr (7..10)
  crosses, and it's the load the next step waits for. Aligned cells,
  the tag in the offset (`ldur w, [p, #-3]` `[p, #1]`), still wanted
- the gain is the memory: a cons 8 bytes, not 16 (out of the cache,
  the latency dominates: twice the cells a line)
- the cheap way: the heap below 4 GB (mmap with an address hint, not
  brk): a 32-bit value is the address, a `w` load zero extends, no
  base register (v8 needs one: it can't choose its heap's place)
- the cost: the arm backend's words, 8 bytes now (the compiler's 2,
  x 4: _opmalloc), become 4; every heap load / store a `w` one

## The collector

ivm-gc.c, the host's: the reference the 6502 and arm versions follow
(only the constants differ).

- Mark-sweep, non-moving.
- Roots, conservative: the static part of the soft heap (the image,
  mem[], bss) at every byte offset, ACC, R's records
  (recurse_stack), the regions' owners, the oblist's values, a
  cons's two arguments in flight.
- Marking: one entry, mark_word(w), for roots and children alike.
  Checks first, cheap and selective (range, tag, header), memory
  reads last. The car by recursion, the cdr a loop; the recursion
  bounded (GC_DEPTH, the 6502's stack): too deep, the child is left
  and marked cells are rescanned until nothing new comes.
- No sweep (2026-12-18, below): a collection clears the pages' mark
  bits, then marks; cons's cursor walks the bits, a 0 bit a free
  cell. Objects: swept, the unmarked to a free list by size.
- When: a cons or an object with no room, once; still none: out of
  memory. The cons pages have a budget (GC_START 1 page): used up, a
  collection, then it doubles when the program made fewer than GC_K
  (4) conses for each word the mark looked at (roots, R records, 2 a
  live cell): Go's GOGC with the roots counted (a floor). The host:
  the GC 3 - 4% of the time (MeteoriC-man.md "GC").
- An object candidate xx01: a real object's start by a bitmap
  (gc_ostart, a bit per 4 bytes: 1K for the host's 32K, 256 bytes for
  8K), set when an object is made. Exact: a mark never lands in a body.
- Not a SAFE image (untagged values): it collects too, conservatively.
  A number that hits a cell or an object keeps it (garbage kept, never
  a live one freed). A cell's car GC_FREE is "free" only when SAFE (a
  number can be 5): a free cell a number hits is kept till the next
  collection.

## The 6502 JIT's GC (step 1, 2026-12-16)

ivm-lib.asm, for the JIT's images (zsim, ztap, the Atmos) and the
6502's own JIT. In the lib's cut 4 with _opcons: an image that conses
gets it (mklib: _opcons calls it), one that doesn't never sees it.
`(gc x)` is `x 2` (ivm.c XY_GC, 2026-12-18; was `:` 0 12, the C VM's
only): a collection now, x its kind (0 minor: none yet, a major one;
else major), its value the live cons cells. Here _opgc; the asm VMs,
the host sim and arm: 0 (no GC there). E.g. a REPL after printing its
prompt: the pause while the user types.

Step 1: conses only. Closure blocks, R records (CLO_RSTACK), interned
symbols stay malloc'd (from the top down): roots, never freed.

The roots, conservative, every byte offset (a word at any address):

| what               | where                                         |
| ------------------ | --------------------------------------------- |
| the zero page      | $00-$FF: ACC, JT, mem[] (-z), the lib's tmps  |
| the stack page     | SP+1 .. $1FF: pha'd values, frames' saves     |
| the image's mem[]  | frames, globals, consts, the atoms' values    |
| malloc's blocks    | _ivmlib_heapend .. the top: closures, records |
| the cons in flight | JT (car), AX (cdr)                            |

The pages: the cons pages are among pagealloc's (csv's buffers are
pages too): a bit per page says which (32 bytes, 256 pages).

Marking: as ivm-gc.c. The car by recursion, bounded by the stack
(tsx, cpx), the cdr a loop; too deep: marked cells rescanned till
nothing new.

Sweep (step 1; gone 2026-12-18, "No sweep" below): per page, its free
list from its unmarked cells, its marks cleared. _opcons took from the
page's free list first, then its bump.

When: _oppagenew fails (the pages meet malloc's blocks): a
collection, then the next page with a free cell; none: out of memory
(exit 255, the Atmos: the dummy cell). Later the budget (GC_K).

The page layout: ivm-gc.c's (DECIDED 2026-12-16): a header $00-$0E,
60 cells. One layout for the host and the 6502.

The roots' ranges: lib vars the image writer sets (ivm-image.c; ivm.c
jit_gcroots for the 6502's own JIT): _ivmlib_gcr1 (mem[], not -z),
_ivmlib_gcr2 (the data), _ivmlib_gctop (malloc's first top).

STATUS (2026-12-16), measured on sim65 (zsim):
- test-gc1.l, test-lisp-gc-churn.l: right (out of memory before)
- the size: _opcons 126 B (was 61), gcnewpage 64, the GC 563, its
  vars 67: ~820 B in an image that conses (gc1: 656 -> 1416 B)
- churn: ~820K cycles a round without collections, ~1.03M with them:
  the GC ~20% (the host: 3 - 4%). A collection ~800K cycles, mostly
  the sweep (130 pages x 60 cells, each cell's bit computed anew)
- test-lisp-cons-many.l (no collection): 183K -> 220K cycles: cons
  is slower (its free list, its bump, the page's header)
- not in the cc65 VMs (IVM_VM: their cons is ivm.c's); not in the
  host simulator (ivm-jit.c SIM_opcons: jit / zit rows)
- the 6502's own JIT run in place: its static arrays (calloc'd) are no
  roots

The costs (ivm-lib.asm's COSTS, counted from the code):
- cons: 135 cycles (the bump), 131 (a free list), +340 a new page;
  the old one 80 (self-modified, no GC)
- a collection: T = 80 R + 260 L + 165 P + 55 B + 50 F cycles (R root
  bytes, L live cells, P pages, B handed out cells, F freed below a
  live one). ~3500 a page of garbage: the pause grows with the pages
- churn on sim65: ~800K a collection, 0.8 s at 1 MHz: too long to be
  interactive. The goal: a pause under ~50 ms

NEXT:
- the pause: a lazy sweep (a page when cons gets to it: the pause is
  the mark, 80 R + 260 L), a budget of pages (GC_K)
- see it: a count of collections and their cycles (sim65: no clock;
  the Atmos: the VIA's timer), printed as the host's [GC] lines
- the sweep: a mark byte at a time, a rotating bit (fewer cycles and
  bytes); skip a page with no marks fast
- cons: its fast path as before (the bump cell self-modified), the
  header only when a page is used up
- the budget (GC_K) as the host's: the pages share the RAM with
  malloc (closures' records)
- step 2: closure blocks as GC objects (the layout above, a free list
  by size), the R records' stack scanned exactly (not all of malloc)
- the cc65 VMs (ivm.sim, ivm-asm, ivm-fix): call ivm-lib's _opcons (its
  GC under it) instead of ivm.c's ivm_cons; then no IVM_VM gate. A
  .sim of its own for .l files (SAFE ones too)?
- cons: the bump first (self-modified, as the old one: fast); the free
  lists only after a collection; none left: a collection. Maybe: a cell
  on its cdr's page (locality)
- cons: its cdr on the stack (pha), not the consd var: the stack is a
  root already, no RAM
- each asm routine's sections: the C lines of ivm-gc.c it does, as
  comments
- IVMLIB_GCPAGES (36: gcfirst gclast gccur, the 32 byte map, gcnpg) is a
  number in ivm.c: from the lib instead (a symbol at its end)
- cons is in three places: ivm.c / ivm-gc.c, ivm-lib.asm, ivm-jit.c's
  SIM_opcons (the host simulator: jit, zit). SIM_opcons could call
  ivm-gc.c on cpu_mem: the reference then checks itself
- closures for other languages (js?): sql.bnf's nested functions use
  no closures (\`( \`), no \`v \`w \`r)

## No sweep: cons from the mark bits (2026-12-18)

The pause was the sweep. Churn on zsim: 226 pages (all made before the
first collection: no budget on the 6502), ~650 live cells, ~12,900
freed each time; 12 collections of 1.1 - 1.3 s, 14.2M of the run's
63.0M cycles (22.5%). By the COSTS model ~85% of it the sweep
(55 B + 50 F: every handed out cell looked at, every freed one
written onto a list), growing with the heap, not with what's live.

The design:
- A collection: all the pages' mark bits cleared (8 bytes a page),
  then the mark. No sweep: the bits are the allocation map, a 0 bit a
  free cell (dead, or never handed out)
- cons: a cursor (a page, its cell k) walks the bits: a set bit is
  skipped, a $FF byte skips 8 cells; a 0 bit: that cell, k + 1. It
  doesn't set the bit: the cursor never comes back to it before the
  next collection, and that one marks it if it's live. A page used up:
  the next one (the chain's order, first made first); past the last:
  a new page (the budget's), none: a collection, the cursor back at
  the first page
- Safe: after a full mark an unmarked cell is unreachable (every
  root, the conservative ones too, was followed); handing it out
  before the next collection is fine. A conservative pointer into a
  dead cell marks it and follows its stale car / cdr: garbage kept,
  nothing broken (nothing moves, those words are cells or numbers)
- Gone: the free lists, the bump ($02 $03 spare), GC_FREE (and
  mark_word's car == GC_FREE check; k < 60 instead of k < bump)
- Objects: as before (their marks cleared by walking the objects)
- The line: [GC27ms4711@42]: its ms, 4711 live cells, in 42 pages
  (60 cells each: free ones, a %, from these). A % printed needed mul
  and div: +132 B in every image that conses. (2026-12-20: now
  [GCms27o3/120c+1/3@42], "The line" in "CURRENT SITUATION")

Measured before (zsim, churn, the mark's ms printed apart): the mark
155 - 387 ms (~250), the sweep ~915 ms each time (~4000 cycles a page,
226 pages). Expected after: a collection ~ the mark, ~0.25 s.

Measured after (2026-12-18):
- zsim churn: 12 collections of 0.18 - 0.42 s (was 12 of 1.1 - 1.3 s),
  the GC 3.4M of 57.0M cycles: 5.9% (was 14.2M of 63.0M, 22.5%)
- "live" 475 - 1358 cells a collection (the old sweep's count ~650):
  it moves with the image's layout (one with a % printed, mul and div
  in it: ~1200, 0.26 - 0.5 s). A dead cell keeps its stale car and cdr
  now (the sweep's free list links cut them): a false root hit
  (gcscan: a word at every byte offset) keeps a whole dead list
- cc65's ./ivm (ivm-gc.c in C): gc1 135 ms (was 2709), churn 1.0 -
  1.8 s: the C mark, ~1.6 ms a live cell
- the host: churn's GC 1.98 -> 1.02 ms, man-or-boy 21.5 -> 16.9 ms
- the lib's GC: 764 B (was 834): gcsweep 133 gone, gcunmark 26, cons
  +22
- the roots' zero page (2026-12-18): only ours, the lib's scratch and
  the JIT's ($FA-$FF; the Atmos $E2-$FF), not all 256 bytes; -z images
  give their mem[] as gcr1 (on the Atmos it's below $E2). zsim churn
  236 -> 217 ms a collection (gc1 64 -> 46 ms). The Oric: 400 - 570
  -> 340 - 520 ms, "live" 1052 - 1589 -> 911 - 1486: BASIC's zero page
  was not the main reason the Oric marks ~2x sim65's. Likely real: 132
  pages, 23 collections (sim65: 226, 12) at other points of the sort,
  more of its lists alive. ~0.36 ms a live cell on both
- cons's cursor (ivm-lib.asm, 2026-12-18): kept as the cell's low
  byte, its mark byte's offset, a rotating bit (no k / 8 and bit table
  a cons), the cells 60 - 63 marked always (no end test a cell). cons
  ~137 cycles (the first cursor ~155, the bump 135). zsim against the
  bump: test-lisp-cons-many (no collection) +2%, gc1 -12%, churn -15% cons: about as now (~15 - 25 cycles finding a 0
bit, no list to unlink). The heap's size nearly stops mattering to
the pause (8 bytes a page): a big heap, few collections, each a mark.

What's left is the mark, growing with the live data. Its ~260 cycles
a live cell look heavy for asm (~0.1 s possible).

### Generational? Sticky mark bits (OPEN, after the above)

Keep the bits over a collection (marked = old, unmarked = young or
free): a minor collection traces from the roots and stops at what's
marked already, the survivors become old. A major one clears the bits
first (the collection above). Demers et al. 1990's sticky mark bits:
fits a non-moving conservative GC.

Its costs, what's missing:
- A write barrier: a young pointer stored into an old cell (rplaca,
  rplacd, setf car) would be missed and the young cell reused while
  reachable. "On the spot": a store into a marked cell marks the
  value. In every store path: the C VM, the asm VMs, the 6502 JIT's
  inline car / cdr stores, each a test and a call. One missed: a
  heap corrupted, in some programs only
- Objects rescanned each minor one: the closures' frames are written
  into their blocks all the time (slice_io); their words as roots
- gc_rescan (after an overflow) walks every marked cell: all of the
  old in a minor one. Needs an explicit mark stack instead
- Tenured after one survival: what dies later is kept till a major
  one. When: free after a minor one (cells - marked: counted) under
  ~1/4: a major; still under: a page more (or out of memory)
- Conservative: a number that hits the old keeps it till a major one
- The gain: a minor one = roots + objects + the young survivors, maybe
  50 - 100 ms for churn, against ~0.2 s for the above. The big step
  (1.2 s to 0.2 s) is the above's; this one adds the barrier
  everywhere. Measure first, then decide.

Notes (2026-12-18, the discussion):
- rplaca / rplacd: mostly the interpreter, and building a list at its
  tail (churn's copy). "On the spot" is the price of the nasty thing:
  no new x id, the barrier is in the store paths (a test of the
  target's mark bit, a call to mark the value; the JIT: a jsr instead
  of the inline stores)
- word arrays (objects): the same, a store into a marked object marks
  the value (it traces what hangs off it). The value it replaces: only
  found by a major one (floating garbage)
- closures: marked when the frames are copied back into the block
  (slice_io out); in between the frames are in mem[], a root. Static
  closures: their regions in mem[], roots already
- a "changed" bit an object (card marking): the write op sets it, the
  same store as marking on the spot; on the spot is simpler
- a mark stack of N entries: full, the child left and the overflow
  flag set, as gc_rescan today: it takes longer, never gives up. It
  frees marking from the 6502's stack (256 B of RAM: 128 entries,
  against ~45 levels of jsr now). Only bushy trees need it (a list's
  cdr is a loop); an object needs no entries, a scan pointer and its
  count (nothing points into a body: gc_ostart)
- the mark stack needs no RAM of its own: the gap between the pages
  (bumping down) and the objects / malloc's blocks (up) is free during
  a collection, usually a page at least. Its size: the gap; none (the
  heap full): the overflow and the rescan, as today
- the line: a major collection prints [GCms27o3/120c+1/3@42], a minor
  one [gcms27o3/120c+1/3@42]

## arm64's GC (2026-12-19)

ivm-lib-arm.asm: ivm-gc.c's design in arm64 asm, as the 6502's
(ivm-lib.asm): the same routines (gc_take, mark_word, gc_rescan,
gc_unmark, gc_roots), its C lines in the comments, no sweep (cons walks
the mark bits). Only the constants differ. Conses and objects
(2026-12-20, "NEXT"): closure blocks are GC objects, a closure a cons.

Was: arm_cons[] (ivm-jit.c, 24 words emitted into every image that
conses): 2048 B brk'd blocks, 126 cells each, no GC.

The JIT calls the lib now:
- `c`: bl _opcons (x1 car, x0 cdr -> x0 the cell)
- `(gc x)` (x 2): bl _opgc, x0 the live cells (no cons: 0, no call)
- _start: x0 = the RW segment's bytes, bl _opgcinit (only when it
  conses), before the registers' start values
- x20: the GC's state (was cons's next cell). W's ACC save went from
  x20 to the stack

The page (DECIDED 2026-12-19): 4096 bytes, 252 cells of 16 B at +$33 +
16k (16j + 3: car `[p]`, cdr `[p, #8]`, the JIT's inline car / cdr
unchanged):

|  offset | what                                                  |
| ------: | ----------------------------------------------------- |
|      +0 | the next page (0: none)                               |
| +16-+47 | mark bits, 4 words: cell k in word k / 64, bit k % 64 |
|     +51 | cell 0                                                |

- cells 252 - 255 (none: the last would cross the page) always marked
  (GC_PHANTOM, as the 6502's): cons's cursor needs no end test
- cons finds a 0 bit a word at a time (bics from the cursor, rbit /
  clz); unmark is 2 stp a page
- a pointer must be a cell's start: %11 is also at +4 +8 +12 of a
  16 B cell (the 6502's 4 B cell has it only at +0)

The pages (DECIDED 2026-12-19): one mmap'd region, 256 MB of address
space (NORESERVE: a page costs when used), at a hint of 3 GB (below 4
GB: 32-bit values some day). Its first page the state (x20), the cons
pages bump up after it. "A cons page" is the range, as the host's.
malloc's brk chunks are apart. The hint was 1 GB first: arm64
randomizes brk's start by 0 - 1 GB above the data (0x10000000), so 1
run in 4 the region sat in brk's way and malloc failed (closures:
test-lisp-lambda.l closure.l safe-eval.l crashed now and then).

The roots, every byte offset (an atom's car is at xxx01):
- the registers: _gccollect pushes them (x0-x7, x13-x17, x21-x29:
  the JIT's slots, the lib's arguments, the cons in flight)
- the stack: sp .. its top (_opgcinit's sp, before main): R's saves,
  closure records
- the RW segment: mem[], the data (the atoms), bss, the owners
  (aj_rwsz, ivm-image.c)
- intern's anchor chain: each symbol's value (2026-12-20, as ivm.c
  gc_roots). Malloc's chunks are no longer scanned (they were, as
  roots: the closures' blocks were there; first brk's start .. brk now,
  ~3 ms a collection of zeros, then the chunk's used part)

The budget (DECIDED 2026-12-19): the host's (GC_BUDGET: GC_START 1
page, x GC_GROW 2 while the program made fewer than GC_K 4 conses for
each word the mark looked at). arm's memory has no natural end. All
live after a collection: one page over the budget; the region full:
out of memory, exit 255.

The mark's recursion: GC_DEPTH 1000 levels (16 B each), deeper: the
rescan, as ivm-gc.c.

The line: "[GCms0o0/0c+252/252@1]" each collection, as the 6502's
(no objects yet: o0/0; ptest cuts it out).

GC_STRESS (above, "GC_STRESS: testing the GC"): at N 1 all 36 lisp
tests right as without it. Three differ from their .out as before
(apply-recurse char safe: 64-bit numbers on arm).

STATUS (2026-12-19), measured against HEAD (41a19ea, built in a
worktree):

- ptest-host: 206 tests, no break, nothing slower, none lost. 25
  arm-Or images bigger: the lisp ones that cons, +1,080 .. +1,320 B
  (the GC; arm_cons[] was 96 B). The 6502 and VM rows: no change
- arm, arm-Or right on gc1, gc-churn, cons-many (HEAD: right too, it
  never collected, brk grew)
- GC_STRESS=1 ("GC_STRESS: testing the GC"): all 36 lisp tests as
  without it, arm and arm-Or
- the budget settles: gc-churn 64 pages (256 KB), gc1 8; collections
  0 ms

A run's wall time (exec ~5 ms of it), the mean of 20, noisy; bytes the
image's:

| test                        | row    | HEAD us | new us | change | HEAD B | new B |
| --------------------------- | ------ | ------: | -----: | -----: | -----: | ----: |
| test-gc1.l                  | arm    |    5567 |   5627 |    +1% |   1057 |  2233 |
| test-gc1.l                  | arm-Or |   10869 |   5329 |   -50% |   1009 |  2185 |
| test-lisp-gc-churn.l        | arm    |   10457 |   9708 |    -7% |   2681 |  3857 |
| test-lisp-gc-churn.l        | arm-Or |    9527 |   9130 |    -4% |   2625 |  3809 |
| test-lisp-cons-many.l       | arm    |    5270 |   5292 |    +0% |   1361 |  2537 |
| test-lisp-cons-many.l       | arm-Or |    4917 |   4927 |    +0% |   1305 |  2473 |
| test-lisp-safe-eval.l       | arm    |    5918 |   5209 |   -11% |   9958 | 11046 |
| test-lisp-safe-eval.l       | arm-Or |    5073 |   4903 |    -3% |   9406 | 10494 |
| test-lisp-closure.l         | arm    |    5157 |   4879 |    -5% |   5537 |  6713 |
| test-lisp-closure.l         | arm-Or |    5500 |   4968 |    -9% |   5537 |  6713 |
| test-lisp-cxr.l             | arm    |    5530 |   5505 |    +0% |   3177 |  4353 |
| test-lisp-cxr.l             | arm-Or |    6042 |   5521 |    -8% |   2985 |  4161 |
| test-lisp-GOL-sparse-R-pm.l | arm    |   24708 |  24468 |    +0% |   4441 |  5529 |
| test-lisp-GOL-sparse-R-pm.l | arm-Or |   23865 |  23376 |    -2% |   4177 |  5265 |

(gc1 arm-Or -50%: noise, HEAD's runs were slow.)

Found on the way:
- the region's hint at 1 GB: in brk's way 1 run in 4 (above, "The
  pages"); at 3 GB 0 of 40 runs fail (lambda, closure, safe-eval)
- a closure whose malloc fails (0) is called anyway: a jump through
  vector 0 (TODO.md; not this change's)

## B: one GC for the JIT's images and the asm VMs (PLAN, 2026-12-18)

The asm VMs (./ivm-asm: meant to run many VMs at once, cooperatively;
./ivm-fix: its overhead, maybe a code packer) cons with ivm.c's old
block allocator: no GC, out of memory. The plan: the lib's asm GC
(_opcons, gccollect) for them too, the .ifndef IVM_VM gone. One GC
for the JIT's images and both VMs; the asm mark ~0.36 ms a live cell
(the C one in cc65 ~1.6).

What differs in a VM, and how:

1. The slots are split: slice_lo[] slice_hi[] (ivm-vm.asm through
   _ivm_memlo / _ivm_memhi, a process's own; ivm-fix fixed). A word
   at every byte offset never sees a pointer there. A second scan
   kind: gcscan2, lo[i] with hi[i] (~30 B)
2. Many VMs: the roots are not one mem[] but each VM's: its slices,
   its saved zp block (ACC, PAR, ..; the running one's in the zero
   page). A roots table instead of gcr1 / gcr2: up to N entries
   (addr, bytes, kind: words / lo-hi pairs), the VM runner adds and
   removes a VM's. The JIT's images: the same table, 2 entries (mem[],
   the data) as today
3. The zero page: cc65's in a VM (its ptr1 .., the VM's ZEROPAGE
   block: _ivm_acc _ivm_par ..). Scanned: the VM's zp block (its
   address and size from the linker: __ZEROPAGE_RUN__) and JT
4. The C stack: op_c pushes the car there (pushax) before the call;
   x calls push their args. op_c instead: JT = the car, AX = the cdr,
   jsr _opcons (as the JIT does): nothing in flight on the C stack.
   cc65's C stack scanned anyway (sp .. its top: a C function between
   a cons and its use, as clo_op)
5. The heap: the lib's pages from _ivmlib_heap up, its malloc down
   from _ivmlib_heapend (intern's blocks). In a VM today: a 1K malloc'd
   block for intern. Then: one big region from cc65's malloc for both
   (gc_init's way, GC_RESERVE kept for C's own)
6. ivm.c's other roots: R records (recurse_stack, C malloc),
   region_owner[] (256 words), the atoms (intern's blocks). As ranges
   in the table (region_owner: words), the records: walked by C
   before a collection? No callback from asm: they are in C malloc's
   blocks, so: a "C heap" entry, cc65's heap start .. its top, words
   (conservative, as the JIT's malloc range today)

Step 2, before or with it: closure blocks as GC objects in the lib
(ivm-gc.c's gc_obj: a free list by size, the start bitmap, objects
swept). The JIT's closures (_opclomake) and the VMs' (clo_op's
clo_block) from it. Without it B leaks closures as the JIT does now
(test-big-man-or-boy: no 6502 row). Then man-or-boy gets a zsim row
(a 6502-sized one: fewer rounds).

Proof: GC_STRESS (--asm-define): a collection every Nth cons (N 1 ..
64). A missed root shows as wrong output fast; ptest's lisp tests on
zsim and the VMs with it.

Order:
1. GC_STRESS, on the JIT's images first (prove today's roots). DONE
   2026-12-18: MKLIB_DEFINES="GC_STRESS=N" ./mklib. With N 1 (a
   collection every cons), the 49 lisp tests' zsim images: it found a
   missed root. The JIT pushes a word low byte first (R's saves, AX's
   pha txa pha): on the stack, growing down, it lies big endian; the
   roots' scan (little endian words) never saw it. test-lisp-cxr's
   tree lost its left subtree across the right one's conses, safe-eval
   too. Now the stack is scanned twice (LE, BE). Then: 34 of 49 right
   at N 1, the rest wrong or too slow with the normal lib too (big
   ones, timeouts); churn right at N 16 (10,386 collections)
2. the roots table (gcr1 / gcr2 into it), gcscan2
3. the VMs: op_c -> _opcons, their roots registered, the heap region;
   ivm.c's ivm_cons out of their build. ivm-asm DONE 2026-12-24
   (IVM_LIBGC), not as planned here:
   - no roots table: gcroots (IVM_VM) scans by place, one VM's: in
     the zero page only _ivm_acc, JT (the car in flight) and cc65's
     regbank; the stack page (LE: the BE scan is the JIT's), the C stack, the slices
     (_ivm_memlo[i] with _ivm_memhi[i]), cc65's whole heap (every
     byte offset: the R records, intern's symbols, the image)
   - not in a VM: the objects (gcobj .. gcsweep, gcmarko), _opgc,
     gcslots, the gcr vars (-528 B). The JIT's lib: the same bytes
   - no region: the pages off cc65 malloc's ceiling (gcvmpage), as
     ivm-gc.c; intern keeps its 1K malloc'd blocks
   - the car in JT, nothing on the C stack (op_c); C's conses
     (clo_op) through _ivm_cons
   - ivm-fix: not yet (the old block cons)
   test-lisp-gc-churn.l, right on ./ivm-asm now (2026-12-24, cycles
   a run; ivm and zsim from ptest.result):

     backend     cycles   its GC
     asm           236M   ivm-lib.asm's, in the VM (was: out of
                          conses at 12.7M, no GC)
     ivm           869M   ivm-gc.c (cc65 C)
     zsim           52M   ivm-lib.asm's (the JIT's image)

   Its collections, the roots tried (one build's layout):

     roots                  GCs  ms each    live
     zp: acc JT regbank,     27  336 - 385  ~1,680
       the stack LE only
     the stack LE, BE        29  354 - 415  ~1,970
     zp: all of $06 - $FF    29  446 - 450  ~2,160
     no heap scan (a test)   26  256 - 282  ~1,410

   The whole heap scan: ~100 ms a collection, and ~560 dead cells
   kept by its false hits (how many: where things land, it moved
   with the lib's size). Not safe to drop (R records, closure
   blocks, symbols): by name, from the process (TODO.md "NEXT:
   ivm-asm's roots outside the process")
4. step 2: objects (closures) in the lib
5. man-or-boy's zsim row

## NEXT: ivm-asm's roots, the zero page and the heap scan (2026-12-24)

ivm-asm's gcroots (ivm-lib.asm, IVM_VM) is conservative, by place.
Measured on test-lisp-gc-churn.l (one build's layout, its output
right in all three):

    roots                  GCs  ms each    live
    zp: acc JT regbank,     27  336 - 385  ~1,680
      the stack LE only
    the stack LE, BE        29  354 - 415  ~1,970
    zp: all of $06 - $FF    29  446 - 450  ~2,160
    no heap scan (a test)   26  256 - 282  ~1,410

The stack page (DONE): little endian only. The BE scan is the JIT's
(its R saves, pha lo pha hi); the VM's R records are malloc's, its
stack C's return addresses. Read BE, a code page byte ($13 $17 ..)
is a cell's low byte: a false root keeping a whole list.
test-lisp-gc-array.l and -gc-bytes.l ran out of conses with it (all
6,720 cells live by the third collection), right without (57
collections, 158M cycles; 790 - 1015 ms, ~4,720 live: the heap
scan's, below)

The JIT's stack scan in one pass (TODO): today two, LE then BE, each
every byte offset. A cell's low byte is $0F + 4k (odd): one pass, at
each byte that is one, try LE (the byte above it the high) and BE
(the byte below it). Nearly no hits: ~1/3 of the work. The JIT's lib
only (the VM scans LE)

The VM's BE scan again when it has objects (TODO): lisp has none yet
(defarray is static: the bss, the image; closures malloc's blocks;
the VM leaves out gcobj .. gcsweep). Dynamic vectors as GC objects,
one staged pha lo / pha hi on the 6502 stack: LE alone misses it.
Then the one pass above, its test an object's low byte too (the 16
byte header block) as well as a cell's. The by-name roots skip
:char arrays (the bss's words only), the heap scan reads them today

The zero page (DONE): only three roots there, not all of $06 - $FF:
- _ivm_acc (ACC)
- JT (the car in flight: op_c, _ivm_cons)
- cc65's regbank (6 B: a C function's register variables across a
  cons, clo_op)

Not the rest: PAR, the VM's tmp_lo .., cc65's ptr1 .. are scratch
within an op or a call, never live across a cons. The whole page cost
~70 ms a collection and ~190 more cells kept.

The heap scan (TODO): cc65's whole heap, __heaporg .. __heapptr, a
word at every byte offset. It holds the image (the static atoms, the
data), the bss, intern's symbols (the atoms' values), the R records,
the closure blocks. It costs:
- ~100 ms of a ~380 ms collection (grows with the heap)
- ~560 dead cells kept by its false hits (code bytes, stale freed
  blocks). How many: where things land; it moved with the lib's size
  (the first build: ~1,400 live, 26 collections)

Not safe to drop as it is. By name instead, from the process
(TODO.md "NEXT: ivm-asm's roots outside the process"):
- the image's data: its word arrays by slot (gcslots, as the JIT's
  gcr2), the static atoms by their chain
- the bss: its word arrays only (bssw .. the end), by slot
- intern's symbols: the chain from the anchor (gcanchor, the JIT's
  way), not the block
- the R records: the chain from recurse_stack, each its words
- the closure blocks: through region_owner[] and the records (or as
  GC objects, the lib's gcobj)

Then the no heap scan row is the target: ~260 ms, ~1,400 live.

## The cc65 VMs' GC (PLAN, from TODO.md 2026-12-10)

The target is ivm.sim, ivm-asm, ivm-fix (cc65), not the host: the
host's soft heap is for debugging. Today ivm-gc.c builds only with
SOFT_HEAP, so the 6502 VMs have no GC and no statistics: an out of
memory there is just "[IVM] out of memory: what", exit 255.

The port (GC-DESIGN.md has the design):
- ivm-gc.c by cc65 too, gated on IVM_LISP + IVM_GC (on by default,
  -DIVM_NO_GC off), not SOFT_HEAP. Its byte access is IVM_MEM[a]
  (0 on cc65): GB / gw are real memory already
- its region: one block from cc65's heap at load (the largest,
  256 aligned): pages down from its top, objects up from its
  bottom, as the soft heap. soft_top / soft_pg / SOFT_HEAP_MAX
  become gc_lo / gc_hi variables
- roots, by name: mem[] (frames, registers, globals, consts), the
  image's data (the static symbols' values), ACC (zp.acc; the asm
  VMs' ivm_acc), R's records, region_owner
- R records: malloc today, they compete with the GC's block (leave
  room, or take them from the GC as raw objects)
- measure: cc65 CODE size (ptest's sizes), ~1.5-2 KB guessed; if
  too much, the statistics (mark + count) first, the sweep after
- compare: test-big-man-or-boy.l, not SAFE, -O: its report on the
  host (2026-12-10) to match on the 6502:
    conses 1080 in 18 pages, 375 live, 658 garbage
    objects 697 (11849 words), 282 live, 415 garbage
    out of memory: a closure block
Then: ivm-gc.c's objects to the new layout (GC-DESIGN.md: element
0 at p, the type at p - 1, fixes the odd soft_top), the 6502 JIT's
_opcons pages (ivm-lib.asm) to the same page layout.

## Closures: their allocations, sbcl's way (from TODO.md 2026-12-10)

A real GC, a generic cons and a symbol / heap array object. Then a
closure's two allocations (its block, its cell) are its objects:
no leak (man or boy k = 10 needs 722 blocks: no room in a 6502
without it), no brk.

test-big-man-or-boy.l (man or boy, k = 0 .. 10, 200 times, 290,000
calls of a), us of the work (arm: a whole run, ~1 ms its start):
  sbcl           47 ms   native, generational GC
  node           50 ms   v8 (+ 0.4 s to start)
  arm (ours)     54 ms   (291 ms before malloc's chunks)
  guile 3.0.11   62-91 ms its JIT (lightening: machine code per
                 bytecode op, as a template), its VM 175 ms
  ecl           480 ms   via C (boxed arithmetic, ~0.2 s start)

How sbcl does it: a set captured variable (k) is a value cell (2
words), a closure the function and its cells (~4 words), both a
bump into the nursery inline (a few instructions, no call); funcall
loads the closure's function and jumps. Frames on the stack:
nothing is copied on a call.

Ours: the swaps. A call of a copies ~115 words (a region of 15: out
and in, the callee's frame kept), ~34M words in all (~270 MB):
about half our time (estimated: no perf here). Ideas:
- copy only a region's live part (its frames so far)
- a fresh call (y 43) when the region isn't running: no save
- sbcl's way: value cells for a captured variable that's set (which
  ones: compile time), a closure its vector + its cells, no swap

## Out of memory

A cons with no room after a collection: the program stops, exit 255
(DECIDED 2026-12-10). No going on with nil or a dummy cell.

Before it stops, where there's a GC (ivm-gc.c, the host): the heap's
statistics (gc_report): a mark, the counts, the marks cleared, nothing
freed, after its collection. Not a SAFE image: "live" is at most (a
number can look like a pointer). E.g. test-gc1.l, not SAFE, before
the GC collected there (2026-12-16):

    [GC] not SAFE: the GC off, live at most, 0 collections
    [GC] conses:  7620 in 127 pages: 7620 handed out, 0 never
    [GC]          handed out: 21 live, 7599 garbage, 0 free
    [GC] objects: 0 (0 words): 0 live, 0 garbage, 0 free
    [GC] heap:    32768 bytes: static 60, objects 0, pages 32512, between 196

    [IVM] out of conses

- handed out: the cells given (a page's bump), never: not yet
- free: on a page's free list (walked: in a not SAFE image a car can
  be the free marker's number)
- garbage: handed out, not live, not free: what a collection frees

| where                               | what it does                                      |
| ----------------------------------- | ------------------------------------------------- |
| ivm.c ivm_cons (host)               | the statistics, `[IVM] out of conses`, exit(255)  |
| ivm.c ivm_cons (fix VM: cc65)       | `[IVM] out of conses`, exit(255) (no GC there)    |
| ivm-lib.asm _opcons (ivm-asm: cc65) | exit 255, after a collection                      |
| ivm-lib.asm _opcons (sim65)         | exit 255                                          |
| ivm-lib.asm _opcons (Atmos)         | the dummy cell $0103 (no clean exit to BASIC yet) |
| ivm-lib-arm.asm _opcons             | exit 255 (its region full, or mmap failed)        |

A test of it: test-gc1.l (20,000 conses, a 32K heap): the right
answer only with the GC; without it every VM stops (FAILED in
ptest). A test needs its .out: without one ptest takes the majority
as right, and two VMs out of memory outvoted the right one.

## STATUS: the code today

- ivm-gc.c: cons pages + mark-sweep, on the host VM: it collects and
  reuses there. SAFE images (BLOB_SAFE) exactly, the others
  conservatively (2026-12-16: test-gc1.l, test-big-man-or-boy.l run
  to the end, not SAFE). -DGC_TRACE (parse.c's
  build) prints each collection:
  - test-gc1.l: 2 collections, ~7,600 cells freed each, 20000 right
  - test-big-man-or-boy.l: 299 collections (closure blocks and
    conses), its .out matched (it ran out of room before)
- The 6502 JIT's images (ivm-lib.asm, conses only): above. Not yet:
  the cc65 VMs (ivm, asm, fix), the host simulator (jit, zit), arm.
- ivm-gc.c's objects still have the OLD header (link at p-5, len
  p-3, check p-2, type p-1): to rework to the layout above.
- Its objects leave soft_top odd: ivm_zalloc after one returns an odd
  address (a bug; goes away with the layout above, sizes in 4s).
- Closures: a block (gc_obj, type closure) and a cons (vector .
  block), in clo_make (the C VM) and clo_op (the asm VMs), the same
  helper clo_block.

## OPEN

- the header's car and cdr: what reads them (a closure's function and
  d? the GC's free list?) and does `car` of an object mean them
- the slot count: a cell (as above), or 1 byte on the 6502
- the symbol's name length: 0..127 or 0..63
- one meta byte at p - 1 for symbols too (above)
- arm's conses aligned (B above)
- arm's values 32 bits (above)

## HEADROOM: the budget's growth (MEASURING, 2026-12-20)

The budget (GC_BUDGET) is on for all builds now: the host simulates
the 6502, the same policy (its cons count a saturated word). The
question is how it grows.

- GC_K (the old rule): after a collection, the budget doubles when
  the program made fewer than GC_K (4) conses for each word the mark
  looked at (gc_nwork: the roots, R records too, 2 a marked cell).
  On a limited memory it takes all the pages: the churn's garbage
  fills them, malloc (R records, the other VMs) gets nothing
- HEADROOM K (Jonas): after a collection, fewer than K pages' cells
  free (the cells and objects marked: live), the budget one page
  more. The pages stay a little above the live set. `-DGC_HEADROOM=K`
  (ivm-gc.c gc_cons), off: GC_K

The columns: colls the number of collections; GC ms, total ms, GC %
the collections' share of the CPU time; max ms the longest collection;
pages the most held; use avg / use min the live share of the pages'
cells after a collection (avg over the collections, the lowest).

### The host (the simulation: 32 KB soft heap, 127 pages at most)

test-lisp-GOL-sparse-R-pm.l (200 generations), up to gen 100 (all
reach it; gens: where each one ran out of memory):

```
rule          gens  colls   GC ms   total ms   GC %   max ms   pages   use avg   use min
GC_K (old)     103    236    20.5     1675.6   1.22%   0.190     127       55%        6%
HEADROOM 2     110   1452    77.8     1733.7   4.49%   0.137      88       81%       28%
HEADROOM 4     109   1129    62.5     1696.9   3.68%   0.165      89       77%       28%
HEADROOM 8     109    854    47.2     1668.6   2.83%   0.149      99       72%       23%
HEADROOM 16    105    534    28.8     1654.2   1.74%   0.133     111       62%       26%
HEADROOM 32    103    372    20.0     1641.2   1.22%   0.132     116       53%       20%
```

test-lisp-gc-churn.l (the whole run, all right):

```
rule          colls   GC ms   total ms    GC %   max ms   pages   use avg   use min
GC_K (old)       30     0.5       32.9   1.39%    0.024     127       23%        8%
HEADROOM 2      510     6.8       38.4  17.79%    0.017      17       68%       40%
HEADROOM 4      377     4.9       36.4  13.50%    0.018      19       61%       37%
HEADROOM 8      259     3.3       34.2   9.69%    0.019      23       52%       34%
HEADROOM 16     161     2.1       32.7   6.38%    0.021      31       43%       25%
HEADROOM 32     105     1.3       31.3   4.30%    0.018      48       38%       16%
```

The host's R records are C's malloc, not the soft heap: the pages
HEADROOM saves buy nothing there (GOL runs out at ~103 - 110 either
way). The gain is on the 6502, where R records share the heap.

### The 6502 (cc65 ./ivm, ivm-gc.c's C; ../cc65/bin/sim65 -c)

ms: the 6502's at 1 MHz (total: cycles / 1000; GC: the [GCms..]
lines, sim65's clock). pages: of 91 at most (malloc's heap, $9B58 -
$F700, 23.5 KB).

test-lisp-gc-churn.l (all right):

```
rule          colls     GC ms    total ms     GC %   max ms   pages   use avg   use min
GC_K (old)       41    50,192   1,035,247     4.8%    1,955      89       24%        9%
HEADROOM 2      440   537,420   1,577,756    34.1%    1,778      18       65%       44%
HEADROOM 4      317   385,730   1,405,874    27.4%    2,067      21       58%       37%
HEADROOM 8      258   292,029   1,307,172    22.3%    1,744      22       51%       32%
HEADROOM 16     169   205,067   1,206,195    17.0%    1,647      30       44%       34%
HEADROOM 32     106   124,248   1,117,433    11.1%    2,040      47       38%       19%
```

test-lisp-GOL-sparse-R-pm.l (each one right up to where it stops:
out of memory, an R record; gens: where):

```
rule          gens  colls       GC ms     total ms    GC %   max ms   pages   use avg   use min
GC_K (old)      10      8       5,068    1,315,138    0.4%      998      85       45%        8%
HEADROOM 2      50    497   1,180,064   16,061,645    7.3%    5,247      46       76%       28%
HEADROOM 4      50    360     885,921   15,718,737    5.6%   32,876      48       70%       25%
HEADROOM 8      49    236     526,339   14,701,482    3.6%    4,815      42       60%       27%
HEADROOM 16     24     71     113,001    5,143,267    2.2%    4,266      45       50%       22%
HEADROOM 32     22     52     102,876    4,349,549    2.4%   32,730      51       45%       26%
```

Its R records are deep: merge-lists recurses a list deep (~8 x the
population). At gen 49 (HEADROOM 4): 373 records, 12,320 B, next to
38 pages (9.7 KB). With GC_K the pages took the heap at gen 10.

### The 6502's asm GC (ivm-lib.asm, the JIT's zsim image)

HEADROOM K in ivm-lib.asm (`.ifdef GC_HEADROOM`, MKLIB_DEFINES=
"GC_HEADROOM=K" ./mklib): a page budget in _opcons (gcbudget against
gcnpg), gcgrow after a collection, one page over the budget when all
is live (ivm-gc.c gc_cons). +104 B in an image; without it the lib is
as before (no budget: pages till there's no room).

test-lisp-gc-churn.l (all right; pages of 223 at most):

```
rule          colls    GC ms   total ms    GC %   max ms   pages   use avg   use min
no budget        13    3,526     53,505    6.6%      344     223        6%        4%
HEADROOM 2      423   83,739    141,520   59.2%      326      20       64%       40%
HEADROOM 4      336   66,497    123,052   54.0%      308      21       59%       37%
HEADROOM 8      259   51,789    106,347   48.7%      288      23       53%       37%
HEADROOM 16     162   31,746     84,610   37.5%      271      31       43%       28%
HEADROOM 32     106   20,547     72,269   28.4%      295      48       38%       16%
```

A collection costs ~200 - 340 ms whatever the pages (20 or 223): the
mark (~260 cycles a live cell, ~770 live) and the roots, not the
pages' count. test-lisp-GOL-sparse-R-pm.l: no numbers, zsim stops at
gen 1 with any rule (the 6502 stack: merge-lists' recursion, its
header).

### What the data says (the choice: Jonas)

- a collection on the 6502 (ivm-gc.c's C, cc65) costs ~1 - 2 s,
  whatever the rule (gc-churn: max 1.6 - 2.1 s): the C GC's own cost
  (the roots' byte scan, the marks), not the budget's. On the host
  the same collections take 0.02 ms: the host's GC % doesn't carry
  over (gc-churn: 1.4 - 17.8% host, 4.8 - 34.1% 6502)
- HEADROOM keeps the pages near the live set (gc-churn: 18 - 47 pages
  against 89, use 38 - 65% against 24%), and pays it in collections:
  on the 6502 gc-churn's GC share 11 - 34% against 4.8%
- GOL: HEADROOM 2 - 8 gets 5x as far (gen 49 - 50 against 10): the
  pages leave the heap to the R records. Its GC share 3.6 - 7.3%.
  K 16 - 32 stop at gen 22 - 24 with about as many pages (45, 51):
  why, not looked at yet
- the longest collections (5 - 33 s) are on GOL at its deepest: the
  R records are roots, every word of them scanned
- the asm GC: ~5x cheaper a collection than the C GC, but its
  collection doesn't shrink with the pages (the live cells set it):
  HEADROOM's extra collections cost gc-churn 28 - 59% of its time,
  against 6.6% with no budget. A tight heap pays in collections at
  ~260 cycles a live cell: the mark loop (above, "NEXT") is what makes
  any budget cheaper

## NEXT: the mark as one loop (Jonas, 2026-12-20)

Measured (gc-churn, 6502): the C GC (ivm-gc.c by cc65, ./ivm) ~1,800
cycles a marked cell, the asm GC (ivm-lib.asm, the JIT's) ~330 all
in. cc65's mark_word: every local on its software stack (ldy / lda
(sp),y), 4 calls a cell (gw twice, mark_child, mark_word), helpers
for shifts; an empty mark_word(0) ~350 cycles (the 256 region_owner
slots: ~90 K cycles a collection).

The design: one loop, no function calls, an explicit stack:

- take a cons; look at its car
- the car not a cons: mark the cell, step to its cdr, loop
- the car a cons: push the cdr, go on with the car
- at nil (or a cell marked already): pop a value, fall into the loop;
  the stack empty: done

The reference (ivm-gc.c) first, then the asm GCs. Open: the explicit
stack's size, what happens when it's full (today: gc_rescan).

## First one-loop (2026-12-20)

ivm-lib.asm gcmark as one loop (Jonas's, "NEXT: the mark as one
loop" above): no calls but an object's (gcmarko), the cdr pushed on
the CPU stack only when the car is a cons and the cdr a cons too, a
list's spine pushes nothing. gcs0: the stack's level at the entry
(nested through gcmarko: kept on the stack). Full (S < GC_SPMIN): the
cdr left, gcover (gcrescan). +84 B an image (3,713 against 3,629).

test-lisp-gc-churn.l on zsim (the asm GC), old mark against the new,
all right:

```
gc-churn, zsim (asm GC)    colls     GC ms   total ms    GC %   max ms   pages   cycles a live cell
no budget     old mark        13     3,526     53,505    6.6%      344     223   326
              new mark        13     3,155     53,138    5.9%      316     223   270
HEADROOM 2    old mark       423    83,739    141,520   59.2%      326      20   296
              new mark       423    68,976    126,793   54.4%      269      20   244
HEADROOM 4    old mark       336    66,497    123,052   54.0%      308      21   297
              new mark       336    54,708    111,310   49.1%      254      21   244
HEADROOM 8    old mark       259    51,789    106,347   48.7%      288      23   297
              new mark       259    42,631     97,220   43.9%      237      23   245
HEADROOM 16   old mark       162    31,746     84,610   37.5%      271      31   299
              new mark       162    26,129     79,028   33.1%      224      31   246
HEADROOM 32   old mark       106    20,547     72,269   28.4%      295      48   301
              new mark       106    16,961     68,713   24.7%      243      48   248
```

The same, pivoted (the budgets in focus):

```
gc-churn zsim  none/old none/new  H2/old  H2/new  H4/old  H4/new  H8/old  H8/new
colls                13       13     423     423     336     336     259     259
total ms         53,505   53,138 141,520 126,793 123,052 111,310 106,347  97,220
GC %                6.6      5.9    59.2    54.4    54.0    49.1    48.7    43.9
max ms              344      316     326     269     308     254     288     237
pages               223      223      20      20      21      21      23      23
cyc/live cell       326      270     296     244     297     244     297     245
```

- the GC's time 11 - 18% less, the run's 9 - 10% under H2 - H8; the
  same collections and pages
- a collection ~160 - 250 ms whatever the pages (20 or 223): the loop
  ~150 cycles a live cell, the rest the roots' byte scan (the stack
  twice, the zero page, mem[], the data), the unmark (8 B a page) and
  the [GCms..] line

## Cheaper page test (2026-12-20)

gcmark's "on a cons page": by range, gcfirst (the first cons page:
pages bump up, only cons takes them) up to pagealloc's next
(_ivmlib_heap+1): `cpx gcfirst / bcc / cpx _ivmlib_heap+1 / bcs`, ~11
cycles a cell against gcpmap's bit lookup's ~35. gcpmap (32 B) gone:
_ivmlib_gcpages 48 -> 16 B (ivm.c IVMLIB_GCPAGES). No cons page yet
(gcfirst 0: GC_STRESS, gcobj before the first cons): gccollect marks
and sweeps nothing. The exception: csvopen's line buffer (pagealloc,
sql), TODO.md. Image 3,653 B (old mark 3,629, first one-loop 3,713).

test-lisp-gc-churn.l on zsim, all right. old: the recursive mark,
loop: the first one-loop, range: this:

```
gc-churn zsim  none/old none/loop none/rng  H2/old H2/loop  H2/rng  H4/old H4/loop  H4/rng  H8/old H8/loop  H8/rng
colls                13        13       13     423     423     423     336     336     336     259     259     259
total ms         53,505    53,138   52,713 141,520 126,793 118,079 123,052 111,310 104,359 106,347  97,220  91,789
GC ms             3,526     3,155    2,745  83,739  68,976  60,294  66,497  54,708  47,809  51,789  42,631  37,221
GC %                6.6       5.9      5.2    59.2    54.4    51.1    54.0    49.1    45.8    48.7    43.9    40.6
max ms              344       316      236     326     269     234     308     254     222     288     237     207
pages               223       223      223      20      20      20      21      21      21      23      23      23
cyc/live cell       326       270      240     296     244     213     297     244     213     297     245     214
```

x-factor against no budget, the old mark (1.00x):

```
x none/old     none/old none/loop none/rng  H2/old H2/loop  H2/rng  H4/old H4/loop  H4/rng  H8/old H8/loop  H8/rng
total             1.00x     0.99x    0.99x   2.64x   2.37x   2.21x   2.30x   2.08x   1.95x   1.99x   1.82x   1.72x
GC time           1.00x     0.89x    0.78x  23.75x  19.56x  17.10x  18.86x  15.52x  13.56x  14.69x  12.09x  10.56x
max pause         1.00x     0.92x    0.69x   0.95x   0.78x   0.68x   0.90x   0.74x   0.65x   0.84x   0.69x   0.60x
cyc/cell          1.00x     0.83x    0.74x   0.91x   0.75x   0.65x   0.91x   0.75x   0.65x   0.91x   0.75x   0.66x
```

- the range test: the GC's time 11 - 13% less again than the first
  one-loop (22 - 29% less than the old mark), the longest collection
  31 - 35% shorter than the old
- a budget still costs: H8 1.72x the run (GC 10.6x), H2 2.21x

## Sentinel and slot marks (2026-12-20)

gcmark (ivm-lib.asm), after the range test:
- a sentinel instead of S's level: a page 0 pushed at the entry; a
  cdr pushed lo then page, popped page first (0: done). No gcs0, no
  tsx / cpx a pop; a pointer in page 0 is never pushed
- the mark bits by slot, j = lo / 4 (cell k: slot k + 3); the slots
  that are no cells (the header's 0 - 2, 63) always marked (GC_PH0
  GC_PH7): no range test of the low byte. _opcons's cursor starts at
  slot 3; gcnewpage, gcunmark, gcrescan by slot. ivm-gc.c too since
  "Backported to ivm-gc.c"; arm still by k
- a car that is a pointer (a cons, an object) goes the same way (the
  cdr pushed, the car next); an object to gcmarko by a jump (a
  trampoline above gcmark), back at gcmpop
- image 3,585 B (old mark 3,629)

test-lisp-gc-churn.l on zsim, all right:

```
gc-churn, sent   colls   GC ms   total ms   max ms   pages   cyc/live cell
none                13   2,701     52,440      255     223   217
H2                 423  55,049    112,175      214      20   195
H4                 336  43,653     99,660      202      21   195
H8                 259  34,022     88,113      189      23   195
```

x-factor against no budget, the old mark (old: the recursive mark,
loop: the first one-loop, rng: the range page test, sent: this);
cyc/cell abs: the GC's cycles a live cell (its time over the live
cells of all the collections):

```
gc-churn x none/old      old   loop    rng   sent
none     total         1.00x  0.99x  0.99x  0.98x
         GC time       1.00x  0.89x  0.78x  0.77x
         max pause     1.00x  0.92x  0.69x  0.74x
         cyc/cell      1.00x  0.83x  0.74x  0.67x
         cyc/cell abs    326    270    240    217

H2       total         2.64x  2.37x  2.21x  2.10x
         GC time      23.75x 19.56x 17.10x 15.61x
         max pause     0.95x  0.78x  0.68x  0.62x
         cyc/cell      0.91x  0.75x  0.65x  0.60x
         cyc/cell abs    296    244    213    195

H4       total         2.30x  2.08x  1.95x  1.86x
         GC time      18.86x 15.52x 13.56x 12.38x
         max pause     0.90x  0.74x  0.65x  0.59x
         cyc/cell      0.91x  0.75x  0.65x  0.60x
         cyc/cell abs    297    244    213    195

H8       total         1.99x  1.82x  1.72x  1.65x
         GC time      14.69x 12.09x 10.56x  9.65x
         max pause     0.84x  0.69x  0.60x  0.55x
         cyc/cell      0.91x  0.75x  0.66x  0.60x
         cyc/cell abs    297    245    214    195
```

- the loop's part of a collection is small now: the GC's time hardly
  moved this round (none: 2,745 -> 2,701 ms). The rest: the roots'
  byte scan (the stack twice, the zero page, mem[], the data), the
  unmark (8 B a page), the [GCms..] line

## Faster type check (2026-12-20)

gcmark (ivm-lib.asm), after the sentinel and slot marks (Jonas):
- the cons page first, by range; then the tag shifted out while the
  slot comes: lsr / bcc (a number), lsr / bcc (..01: no object on a
  cons page), A the slot j. Off the cons pages: an object (..01) to
  gcmarko by the trampoline, else the pop
- the marks first in the page ($00-$07, the next page's link at $08):
  the byte j / 8, no + GC_BITS. The mark tested and set in memory
  (lda gcbit,x / and (zp04),y; ora / sta), no gcm
- gcmpop: pla / beq gcmrts (the entry's rts)
- @car: the stack's room first; the cdr's lo back by rol, not read
  again; a page 0 cdr drops the lo it pushed
- image 3,569 B (sentinel 3,585, the old mark 3,629)

test-lisp-gc-churn.l on zsim, all right; GC_STRESS=1: the 9
collecting lisp tests right:

```
gc-churn, ftc    colls   GC ms   total ms   max ms   pages   cyc/live cell
none                13   2,173     51,902      213     223   203
H2                 423  49,149    106,269      190      20   174
H4                 336  38,965     94,967      180      21   174
H8                 259  30,361     84,468      169      23   174
```

x-factor against no budget, the old mark (ftc: this):

```
gc-churn x none/old      old   loop    rng   sent    ftc
none     total         1.00x  0.99x  0.99x  0.98x  0.97x
         GC time       1.00x  0.89x  0.78x  0.77x  0.62x
         max pause     1.00x  0.92x  0.69x  0.74x  0.62x
         cyc/cell      1.00x  0.83x  0.74x  0.67x  0.62x
         cyc/cell abs    326    270    240    217    203

H2       total         2.64x  2.37x  2.21x  2.10x  1.99x
         GC time      23.75x 19.56x 17.10x 15.61x 13.94x
         max pause     0.95x  0.78x  0.68x  0.62x  0.55x
         cyc/cell      0.91x  0.75x  0.65x  0.60x  0.53x
         cyc/cell abs    296    244    213    195    174

H4       total         2.30x  2.08x  1.95x  1.86x  1.77x
         GC time      18.86x 15.52x 13.56x 12.38x 11.05x
         max pause     0.90x  0.74x  0.65x  0.59x  0.52x
         cyc/cell      0.91x  0.75x  0.65x  0.60x  0.53x
         cyc/cell abs    297    244    213    195    174

H8       total         1.99x  1.82x  1.72x  1.65x  1.58x
         GC time      14.69x 12.09x 10.56x  9.65x  8.61x
         max pause     0.84x  0.69x  0.60x  0.55x  0.49x
         cyc/cell      0.91x  0.75x  0.66x  0.60x  0.53x
         cyc/cell abs    297    245    214    195    174
```

- no budget: the GC's time 20% less than the sentinel's (2,701 ->
  2,173 ms), more than the cell's cost (217 -> 203): the page test
  first rejects most root words too (two cpx)

## gc-array: the roots' scan, SAFE (2026-12-20)

test-lisp-gc-array.l (SAFE): a 2000 word static array (4000 bytes, a
root, scanned whole at each collection), numbers in it and every
100th a list, while 60 rounds cons 120,000 cells. gc-churn's roots are
tiny (42 slots, 70 B of mem[]): the mark's cost alone; here the roots'
scan.

inl (the working tree after ftc): gcscan tests a word's lo itself
(lsr / bcc: a number, no call) and enters gcmark past its test,
gcmarkrol (its rol: the lo back). gcowords the same. SAFE: a number
ends in 0, every stored number rejected there.

All right on zsim. old 19e0073, rng the range page test (before the
sentinel), sent a799148, ftc 607f7be, inl this; loop not kept:

```
gc-array x none/old      old    rng   sent    ftc    inl
none     total         1.00x  0.97x  0.83x  0.82x  0.81x
         GC time       1.00x  0.89x  0.52x  0.49x  0.46x
         max pause     1.00x  0.69x  0.50x  0.46x  0.44x
         cyc/cell      1.00x  0.66x  0.76x  0.71x  0.67x
         cyc/cell abs    387    257    294    274    259

H2       total        13.88x 10.45x  9.35x  8.82x  8.42x
         GC time      38.78x 28.40x 25.26x 23.66x 22.44x
         max pause     0.72x  0.52x  0.46x  0.43x  0.41x
         cyc/cell      1.02x  0.75x  0.67x  0.63x  0.59x
         cyc/cell abs    396    290    258    242    229

H4       total         7.58x  5.83x  5.26x  4.99x  4.77x
         GC time      20.30x 15.03x 13.38x 12.56x 11.89x
         max pause     0.72x  0.52x  0.46x  0.43x  0.41x
         cyc/cell      1.05x  0.78x  0.69x  0.65x  0.61x
         cyc/cell abs    407    301    268    252    238

H8       total         4.54x  3.58x  3.26x  3.15x  3.05x
         GC time      11.38x  8.49x  7.57x  7.22x  6.93x
         max pause     0.85x  0.60x  0.53x  0.51x  0.48x
         cyc/cell      1.07x  0.80x  0.71x  0.66x  0.63x
         cyc/cell abs    416    310    276    257    243
```

- none: the live cells differ by version (old 38,190, rng 51,315,
  sent ftc inl 26,280): the layout's conservative false hits. rng's
  cyc/cell low there for it (more cells to spread the roots' scan
  over). With a budget the same cells everywhere (H2: 1,445,108): inl
  the best, 229 - 243 cycles a cell against the old mark's 396 - 416
- inl against ftc: the GC 5.3% less (no budget, the same 26,280 cells)
- a budget costs gc-array much: H2 8.4x the run (inl), each of its 521
  collections scans the 4000 B array

## Slot scan (2026-12-20)

gcslots (ivm-lib.asm): mem[] and the static arrays scanned by slot,
every 2 bytes from the range's start (little endian), not every byte
offset: a value there is a whole word at an even offset (ivm-gen.c
add_bss_array: each array at an even offset, the bss page aligned),
the odd offsets' words straddle two slots. Every image, SAFE or not.
The data, the stack, the closure records, the zero page: every byte
offset as before. +60 B an image. TODO.md: the next step (what holds
no values skipped: :char arrays, strings; the static atoms by the
chain).

Both tests on zsim, all right (old: the recursive mark, loop: the
first one-loop, rng: the range page test, sent: the sentinel and slot
marks, ftc: faster type check, inl: the inline test in gcscan, slots:
this; colls: where they differ, the columns don't compare directly):

```
gc-churn x none/old      old   loop    rng   sent    ftc    inl slots* packer
none     total         1.00x  0.99x  0.99x  0.98x  0.97x  0.97x  0.97x  0.97x
         GC time       1.00x  0.89x  0.78x  0.77x  0.62x  0.61x  0.59x  0.59x
         max pause     1.00x  0.92x  0.69x  0.74x  0.62x  0.62x  0.65x  0.65x
         cyc/cell      1.00x  0.83x  0.74x  0.67x  0.62x  0.62x  0.62x  0.62x
         cyc/cell abs    326    270    240    217    203    202    202    202
         colls            13     13     13     13     13     13     13     13

H2       total         2.64x  2.37x  2.21x  2.10x  1.99x  1.98x  2.14x  2.14x
         GC time      23.75x 19.56x 17.10x 15.61x 13.94x 13.84x 15.88x 15.88x
         max pause     0.95x  0.78x  0.68x  0.62x  0.55x  0.55x  0.46x  0.46x
         cyc/cell      0.91x  0.75x  0.65x  0.60x  0.53x  0.53x  0.52x  0.52x
         cyc/cell abs    296    244    213    195    174    173    169    169
         colls           423    423    423    423    423    423    496    496

H4       total         2.30x  2.08x  1.95x  1.86x  1.77x  1.77x  1.87x  1.87x
         GC time      18.86x 15.52x 13.56x 12.38x 11.05x 10.97x 12.11x 12.11x
         max pause     0.90x  0.74x  0.65x  0.59x  0.52x  0.52x  0.46x  0.46x
         cyc/cell      0.91x  0.75x  0.65x  0.60x  0.53x  0.53x  0.52x  0.52x
         cyc/cell abs    297    244    213    195    174    173    169    169
         colls           336    336    336    336    336    336    377    377

H8       total         1.99x  1.82x  1.72x  1.65x  1.58x  1.57x  1.53x  1.53x
         GC time      14.69x 12.09x 10.56x  9.65x  8.61x  8.55x  7.78x  7.78x
         max pause     0.84x  0.69x  0.60x  0.55x  0.49x  0.49x  0.48x  0.48x
         cyc/cell      0.91x  0.75x  0.66x  0.60x  0.53x  0.53x  0.52x  0.52x
         cyc/cell abs    297    245    214    195    174    173    171    171
         colls           259    259    259    259    259    259    258    258
```

```
gc-array x none/old      old    rng   sent    ftc    inl slots* packer
none     total         1.00x  0.97x  0.83x  0.82x  0.81x  0.81x  0.81x
         GC time       1.00x  0.89x  0.52x  0.49x  0.46x  0.43x  0.43x
         max pause     1.00x  0.69x  0.50x  0.46x  0.44x  0.37x  0.37x
         cyc/cell      1.00x  0.66x  0.76x  0.71x  0.67x  0.43x  0.43x
         cyc/cell abs    387    257    294    274    259    166    166
         colls            12     13     11     11     11     12     12

H2       total        13.88x 10.45x  9.35x  8.82x  8.42x  6.37x  6.37x
         GC time      38.78x 28.40x 25.26x 23.66x 22.44x 16.23x 16.23x
         max pause     0.72x  0.52x  0.46x  0.43x  0.41x  0.30x  0.30x
         cyc/cell      1.02x  0.75x  0.67x  0.63x  0.59x  0.43x  0.43x
         cyc/cell abs    396    290    258    242    229    166    166
         colls           521    521    521    521    521    521    521

H4       total         7.58x  5.83x  5.26x  4.99x  4.77x  3.64x  3.64x
         GC time      20.30x 15.03x 13.38x 12.56x 11.89x  8.47x  8.47x
         max pause     0.72x  0.52x  0.46x  0.43x  0.41x  0.30x  0.30x
         cyc/cell      1.05x  0.78x  0.69x  0.65x  0.61x  0.44x  0.44x
         cyc/cell abs    407    301    268    252    238    170    170
         colls           287    287    287    287    287    287    287

H8       total         4.54x  3.58x  3.26x  3.15x  3.05x  3.01x  3.01x
         GC time      11.38x  8.49x  7.57x  7.22x  6.93x  6.70x  6.70x
         max pause     0.85x  0.60x  0.53x  0.51x  0.48x  0.30x  0.30x
         cyc/cell      1.07x  0.80x  0.71x  0.66x  0.63x  0.44x  0.44x
         cyc/cell abs    416    310    276    257    243    170    170
         colls           167    167    167    168    170    227    227
```

\* slots, more collections (gc-churn H2 496, H4 377; gc-array H8
227): the runs are the same, collection for collection, page for
page, till one parts (gc-churn H2: collection 191). From there inl
marks 13 - 24 cells more a collection: false hits, mem[]'s words at
odd offsets (the hi of one slot, the lo of the next) that point at a
cell, kept with what it reaches. slots doesn't read them. The budget
as implemented (ivm-lib.asm gcgrow, ivm-gc.c GC_HEADROOM): a page more
when after a collection fewer than K pages' cells are free, budget x
60 < live + K x 60. Fewer live cells: the budget grows less (gc-churn
H2: 17 pages, inl 20), the heap fills sooner, more collections. Where
the collections are the same (gc-churn none H8, gc-array H2 H4) the
scan's own gain: gc-array H2 H4 the GC 0.71x - 0.72x of inl's.

test-lisp-gc-bytes.l (SAFE): what the next step (TODO.md: the roots,
what holds no values skipped) is for. A 4000 byte :char array (no
values) scanned whole at each collection, a small word array keeps 10
lists, the same churn as gc-array. With slots, on zsim:

```
gc-bytes                             colls   GC ms   a coll   max ms   live a coll   run cycles
flags 4000 bytes (scanned today)        11   5,099      463      528         2,235   34,475,288
flags 2 bytes (as if skipped)           10   2,865      286      330         1,993   29,115,347
```

The bytes: ~177 K cycles a collection (2000 slots, ~88 cycles a
slot), 38% of it; the run 16% longer for them.

OPEN (Jonas): HEADROOM meant to grow on the increase (did it grow?),
not on the live count; that ~15 - 24 cells make 20% more GC says the
rule as implemented reacts too much. To compare with it.

## Backported to ivm-gc.c (2026-12-20)

The asm GC's simplifications, in the reference's C (ivm-gc.c, ivm.c
gc_roots): the host and cc65's ./ivm. The pages still grow down there
(malloc's ceiling lowered, the soft heap's top): the range test is
GC_PG .. GC_HI, the asm's gcfirst .. pagealloc's next mirrored.

- the page header as the asm's: the marks $00-$07 by slot (j = lo /
  4), the next page at $08; the phantom slots (0 - 2, 63) always
  marked (gc_marks0): no low byte range test in mark_word, none in
  gc_take
- mark_word one loop: the range first, then the tag; a car that is a
  pointer: the cdr pushed (a pointer only) on gc_stack, the car next;
  a list's spine pushes nothing. Its bottom: the call's gc_sp (the
  asm: a page 0 sentinel). Full: gc_overflow, gc_rescan. mark_child
  gone; an object's words a nested mark_word each (GC_DEPTH)
- the roots: a number skipped before the call (the asm's gcscan); the
  data every byte, mem[] and bss by slot (gc_static's step). cc65's
  bss range: from the page aligned arrays, not calloc's start

Checked: every test-lisp*.l the same output on the host, normal and
with GC_STACK=2 GC_DEPTH=1 (the rescan path; the same live cells a
collection). The new mark alone: the host's live cells the same in
every collection.

cc65 ./ivm (sim65), HEAD against this:

```
test            ver  colls   GC ms    live  cyc/live   run cycles
gc-churn        HEAD    41  49,007  26,784     1,829  886,926,532
                new     41  39,804  27,564     1,444  871,066,501
gc-array        HEAD    64 394,113 144,261     2,731  811,187,948
                new     53 167,691  91,460     1,833  575,531,877
gc-bytes        HEAD    50 263,120  81,130     3,243  700,647,467
                new     50 161,626  78,610     2,056  592,847,058
closure-churn   HEAD    10   7,959      33   241,181  252,131,087
                new     10   7,449      30   248,300  244,623,033
cxr             HEAD     4   1,789     875     2,044   94,970,813
                new      4   1,365     875     1,560   94,516,418
```

- cycles a live cell 21 - 37% fewer (closure-churn: 3 live cells,
  the roots' scan is all of it)
- gc-array, gc-bytes: fewer false hits (mem[]'s and the arrays' odd
  offsets not read): the host's live cells 78,202 -> 43,200 and
  1,392,502 -> 43,170, its collections 35 -> 30 and 232 -> 30
- ivm.sim +106 B (37,495 -> 37,601): gc_roots +72 (the step, the
  number tests), Nevm +52 (gc_static's third argument: cc65 pushes it,
  ~12 B a call), mark_word +94 against mark_child's -80

### The budgets, x-factors (cc65 ./ivm, 2026-12-20)

As the asm GC's tables above ("Faster type check", "Slot scan"): the
C GC on the 6502, no budget (here GC_K, the default) and HEADROOM 2 4
8 (-DGC_HEADROOM=K). old: HEAD before the backport (cc9b018), slots:
the backport (the one-loop mark, the slot marks, the roots by slot).
The same .ivm images, sim65 -c; right: the output against the test's
.out.

```
gc-churn, C      colls     GC ms    total ms  max ms  pages  cyc/live cell right
none  old           41    50,219     888,496   1,698     89           1822   yes
      slots         41    37,277     868,506   1,092     88           1457   yes
H2    old          496   597,405   1,493,087   1,678     17           1806   yes
      slots        496   463,796   1,341,677   1,311     17           1402   yes
H4    old          306   363,885   1,233,888   1,745     21           1809   yes
      slots        377   353,766   1,232,366   1,311     19           1402   yes
H8    old          257   312,176   1,176,546   1,669     23           1806   yes
      slots        258   226,872   1,084,529   1,363     22           1414   yes
```

x-factor against no budget, the old (old: 1.00x); cyc/cell abs: the
GC's cycles a live cell (its time over the live cells of all the
collections):

```
gc-churn x none/old       old  slots
none     total          1.00x  0.98x
         GC time        1.00x  0.74x
         max pause      1.00x  0.64x
         cyc/cell       1.00x  0.80x
         cyc/cell abs    1822   1457
         colls             41     41

H2       total          1.68x  1.51x
         GC time       11.90x  9.24x
         max pause      0.99x  0.77x
         cyc/cell       0.99x  0.77x
         cyc/cell abs    1806   1402
         colls            496    496

H4       total          1.39x  1.39x
         GC time        7.25x  7.04x
         max pause      1.03x  0.77x
         cyc/cell       0.99x  0.77x
         cyc/cell abs    1809   1402
         colls            306    377

H8       total          1.32x  1.22x
         GC time        6.22x  4.52x
         max pause      0.98x  0.80x
         cyc/cell       0.99x  0.78x
         cyc/cell abs    1806   1414
         colls            257    258
```

- the mark's part: cyc/cell 0.77 - 0.80x. gc-churn's roots are tiny
  (42 slots), the slot scan hardly matters here
- H4 differs in collections (306 against 377), likely (not checked)
  as the asm's "slots*": a false hit of old's (an odd offset of
  mem[]) keeps a list, the live set a little bigger, the budget grows
  more

```
gc-array, C      colls     GC ms    total ms  max ms  pages  cyc/live cell right
none  old           64   389,316     806,133   6,610     73           2765   yes
      slots         53   164,703     572,505   3,543     72           1854   yes
H2    old          453 2,527,169   2,989,229   5,874     37           3003   yes
      slots        453 1,493,859   1,933,316   3,526     37           1775   yes
H4    old          273 1,475,586   1,914,909   5,874     39           3110   yes
      slots        273   863,622   1,288,235   3,527     39           1820   yes
H8    old          157   790,944   1,215,831   5,875     43           3393   yes
      slots        157   452,087     867,442   3,529     43           1939   yes
```

```
gc-array x none/old       old  slots
none     total          1.00x  0.71x
         GC time        1.00x  0.42x
         max pause      1.00x  0.54x
         cyc/cell       1.00x  0.67x
         cyc/cell abs    2765   1854
         colls             64     53

H2       total          3.71x  2.40x
         GC time        6.49x  3.84x
         max pause      0.89x  0.53x
         cyc/cell       1.09x  0.64x
         cyc/cell abs    3003   1775
         colls            453    453

H4       total          2.38x  1.60x
         GC time        3.79x  2.22x
         max pause      0.89x  0.53x
         cyc/cell       1.12x  0.66x
         cyc/cell abs    3110   1820
         colls            273    273

H8       total          1.51x  1.08x
         GC time        2.03x  1.16x
         max pause      0.89x  0.53x
         cyc/cell       1.23x  0.70x
         cyc/cell abs    3393   1939
         colls            157    157
```

- the roots' scan by slot: the GC 0.42x (no budget), 0.57 - 0.59x of
  old's with a budget; the run with H2 2.40x against old's 3.71x
- no budget: 53 collections against 64 (old's false hits, the 4000 B
  array's odd offsets, kept lists: more live, the heap full sooner)
- a live cell 1,400 - 1,940 cycles: still ~8 - 11x the asm GC's (166 -
  171, "Slot scan"): cc65's C (locals on its stack, gw a call a word)

### The C against the asm: gc-churn (2026-12-20)

The C GC's overhead: ivm-gc.c (cc65 ./ivm) against ivm-lib.asm's
(zsim), both against the asm's old mark with no budget (1.00x: GC
3,526 ms, max 344 ms, 326 cycles a live cell). The asm's columns are
"Slot scan"'s; C old, C slots: the table above.

- no total row: the C's run is the interpreter's, the asm's the
  JIT's: not the GC's
- none is no budget for the asm (223 pages), GC_K for the C (89
  pages, more collections): its GC time doesn't compare. cyc/cell
  does, and H2 - H8 (the same rule, the same ~collections)

```
gc-churn x asm none/old    old   loop    rng   sent    ftc    inl  slots   C old  C slots
none     GC time         1.00x  0.89x  0.78x  0.77x  0.62x  0.61x  0.59x  14.24x   10.57x
         max pause       1.00x  0.92x  0.69x  0.74x  0.62x  0.62x  0.65x   4.94x    3.17x
         cyc/cell        1.00x  0.83x  0.74x  0.67x  0.62x  0.62x  0.62x   5.59x    4.47x
         cyc/cell abs      326    270    240    217    203    202    202    1822     1457
         colls              13     13     13     13     13     13     13      41       41

H2       GC time        23.75x 19.56x 17.10x 15.61x 13.94x 13.84x 15.88x  169.4x   131.5x
         max pause       0.95x  0.78x  0.68x  0.62x  0.55x  0.55x  0.46x   4.88x    3.81x
         cyc/cell        0.91x  0.75x  0.65x  0.60x  0.53x  0.53x  0.52x   5.54x    4.30x
         cyc/cell abs      296    244    213    195    174    173    169    1806     1402
         colls             423    423    423    423    423    423    496     496      496

H4       GC time        18.86x 15.52x 13.56x 12.38x 11.05x 10.97x 12.11x  103.2x   100.3x
         max pause       0.90x  0.74x  0.65x  0.59x  0.52x  0.52x  0.46x   5.07x    3.81x
         cyc/cell        0.91x  0.75x  0.65x  0.60x  0.53x  0.53x  0.52x   5.55x    4.30x
         cyc/cell abs      297    244    213    195    174    173    169    1809     1402
         colls             336    336    336    336    336    336    377     306      377

H8       GC time        14.69x 12.09x 10.56x  9.65x  8.61x  8.55x  7.78x  88.54x   64.34x
         max pause       0.84x  0.69x  0.60x  0.55x  0.49x  0.49x  0.48x   4.85x    3.96x
         cyc/cell        0.91x  0.75x  0.66x  0.60x  0.53x  0.53x  0.52x   5.54x    4.34x
         cyc/cell abs      297    245    214    195    174    173    171    1806     1414
         colls             259    259    259    259    259    259    258     257      258
```

The C's cycles a live cell over the asm's, the same stage (old: each
one's recursive mark; slots: the same algorithm now):

```
gc-churn, C over asm      cyc/cell: C old / asm old   C slots / asm slots
none                           5.6x (1822 / 326)          7.2x (1457 / 202)
H2                             6.1x (1806 / 296)          8.3x (1402 / 169)
H4                             6.1x (1809 / 297)          8.3x (1402 / 169)
H8                             6.1x (1806 / 297)          8.3x (1414 / 171)
```

- the C GC ~6x the asm's before the backport, ~8x after: the
  algorithm took the asm to 0.52x, the C only to 0.77x. What's left
  in the C is its fixed cost, not the algorithm's. Where it likely
  goes (from the code, not measured one by one):
  - cc65's locals on its software stack (ldy / lda (sp),y), mark_word
    a frame to set up per call (each root word that's a pointer, each
    object word)
  - gw() a call for every word read: 2 a cell, 1 a root word
  - region_owner's 256 slots each collection (the asm: in the
    descriptors, not a table)
  - 16-bit counters (gc_nmarked, gc_nlive: two), gc_overflow and the
    stack index in memory, not in registers
- max pause 3.2 - 4.0x the asm's old (C slots), against 4.9 - 5.1x
  (C old)

## The packer: the bss's :char arrays skipped (2026-12-20)

The bss in two areas (-O, ivm-gen.c add_bss_array):

    :char arrays    first, from the bss's start (no values)
    word arrays     after, from an even address (structs too)

The header's bssw (ivm-blob.c, a relocated offset past len, as the
array consts): where the word arrays start. The GCs scan only from it:

- the asm (ivm-lib.asm): gcr3 = bssw's address, to gctop, by slot (the
  lib unchanged; ivm-image.c, ivm.c jit_gcroots set it)
- the C (ivm-gc.c, cc65 ./ivm and the host): its static range for the
  bss from bssw (ivm.c Nevm)

Without -O (./parse on cc65): one area, bssw the bss's start, all
scanned as before. Arrays at even offsets; -Ow (oscar64's -Ox) page
aligns those of 256 bytes or more, by default no more (the .ivm
small, a loader may align). Every .ivm +2 B (the header), no other
size change.

The asm GC (zsim), the same images as "Slot scan" (slots: HEAD, this
step's base):
- gc-churn, gc-array: the same cycles to the last one, every budget
  (the packer column above: the same collections, the same live
  cells). gc-array's array is words: scanned either way
- gc-bytes: its 4000 byte :char array no longer scanned. The same
  collections, the same live cells, a collection 0.56 - 0.66x

```
gc-bytes x none/slots   slots packer
none     total          1.00x  0.95x
         GC time        1.00x  0.66x
         max pause      1.00x  0.70x
         cyc/cell       1.00x  0.66x
         cyc/cell abs     207    136
         colls             11     11

H2       total          5.95x  4.01x
         GC time       32.63x 19.51x
         max pause      0.79x  0.49x
         cyc/cell       1.03x  0.62x
         cyc/cell abs     213    128
         colls            425    425

H4       total          4.02x  2.78x
         GC time       20.28x 11.88x
         max pause      0.79x  0.49x
         cyc/cell       1.06x  0.62x
         cyc/cell abs     219    128
         colls            272    272

H8       total          2.57x  1.85x
         GC time       11.04x  6.16x
         max pause      0.84x  0.54x
         cyc/cell       1.12x  0.63x
         cyc/cell abs     232    130
         colls            158    158
```

```
gc-bytes, asm   colls   GC ms   a coll   max ms   run cycles
none  slots        11   5,099      463      528   34,475,288
      packer       11   3,346      304      368   32,721,442
H2    slots       425 166,376      391      418  205,103,611
      packer      425  99,463      234      260  138,183,653
H4    slots       272 103,424      380      418  138,532,449
      packer      272  60,588      222      261   95,693,855
H8    slots       158  56,311      356      444   88,672,368
      packer      158  31,417      198      286   63,787,898
```

- "Slot scan"'s target (the array cut to 2 bytes: 286 ms a
  collection, the run 29.1 M): a collection 304 ms here. The run's
  rest is the program's own work on 4000 bytes, not the GC's (the cut
  test did less of it)
- with a budget the GC is most of the run: the run 0.67 - 0.72x

The C GC (cc65 ./ivm, ptest's ivm row, no budget; 50ab923 against
this):

```
test        HEAD cycles    new cycles   change
gc-bytes    592,677,615   537,302,648   -9.3%
gc-array    575,353,071   572,519,159   -0.5%
gc-churn    870,961,887   868,886,167   -0.2%
```

- gc-array, gc-churn: no :char array. The +2 B header moves every
  address: the conservative scan's false hits differ (HACKING.md)

Not the GC's: test-array.c (no GC) zsim 55,910 -> 51,173 cycles
(-8.5%): its arrays elsewhere (no page alignment, the char arrays
first), its loops' page crossings differ.

Measured: TMP/gcm (a script: mklib with GC_HEADROOM=K, parse.x -O,
ivm-jit.x -z -tsim6502, ../cc65/bin/sim65 -c, the [GCms..] lines
summed), HEAD (dcc7017) and this, each budget.

## Possible future considerations

### The cc65 interpreters' objects: how they are allocated (2026-12-20)

The interpreters (cc65 `./ivm`, later ivm-asm ivm-fix) share malloc's
heap with the OS, the window system and the other VMs: no region of
the GC's own. A GC object needs its header 4 aligned (the pointer
`...01`) and a way back to free() it. The choices:

- a. cc65's way (`posix_memalign`, libsrc/common/pmemalign.c): free(u)
  finds the block by the word at u - 2 (its usedblock's start). The
  object in a malloc'd block, 2 - 5 bytes up (or at malloc's own
  pointer), that word copied below it. Up to 5 bytes more an object,
  malloc's 4 of admin. CHOSEN (2026-12-20), ivm-gc.c gc_obj gc_ofree1
- b. our own allocator instead of cc65's malloc / free for the
  interpreters' heap
- c. our own chunks, malloc'd, the objects handed out from inside them
  (the start bitmap then covers only the chunks)

The host (SOFT_HEAP) simulates the 6502: its ivm_zalloc only bumps,
ivm_free does nothing (ivm.c). To run the same algorithm it needs a
malloc / free like cc65's (OPEN).

## Decisions

- 2026-12-10 every pointer ends in 1: cons 11, symbol / object 01
- 2026-12-10 a pointer points to the thing: element 0 at p; the
  header before it (car, cdr, len, type), the type at p - 1
- 2026-12-10 symbols unchanged (their layout, their allocation)
- 2026-12-10 out of conses: exit 255
- 2026-12-16 one cons page layout: ivm-gc.c's (60 cells, a header)

## arm64 32-bit values: what changes

The size of the change (counted 2026-12-10), if ivmvar goes 32 bits
on arm (OPEN, above). No code hardcodes 8: a constant (`ARM_W` 8 / 4,
`ARM_WSH` 3 / 2), an `#ifdef` where a chunk of instructions differs.

The encodings: a load / store's size is bits 31..30 (`11` 8 bytes,
`10` 4), its immediate scaled by it. So for most it's one bit:

- `ldr xd, [x19, #s*8]` holds s, not the byte offset: with bit 30
  cleared (`F9` -> `B9`) the same `| s << 10` means `#s*4`
- `ldr d, [n, m, lsl #3]`: its shift bit means "by the size", so it
  becomes `lsl #2` by itself (`F8` -> `B8`)
- the arithmetic (`add` `and` `cmp`, bit 31 `sf`) may stay 64 bits:
  `ldr w` zero extends, a value in a register is the same
- the stack stays 64 bits: x29 / x30 saved, 64-bit registers spilled

| file                    | size        | hardcodes 8                                                                                 | the change                                                                         |
| ----------------------- | ----------- | ------------------------------------------------------------------------------------------- | ---------------------------------------------------------------------------------- |
| ivm-gen.c               | 2,502 lines | none (its 3 `sizeof(word)`: the bytecode's 2)                                               | none: target independent                                                           |
| ivm-jit.c, arm part     | ~1,670      | 14 of 91 encodings: a 64-bit load / store                                                   | the bit                                                                            |
|                         |             | 10 of 41 byte-string templates: a 64-bit load / store                                       | the bit, in the last byte                                                          |
|                         |             | ~11 byte offsets computed (`s*8`, `top*8`, `AR_MAXP7`, sp)                                  | the constant                                                                       |
| ivm-image.c, arm writer | ~160        | ~12: mem[] slots of 8, word arrays widened to 8, symbols +8 +16 +17, closure owners 256 x 8 | the constant                                                                       |
| ivm-lib-arm.asm         | 1,028       | 132 x loads / stores / pairs, ~60 `#8` `#16` `#17`, _opmalloc's x 4                         | `.equ W` / `WSH`, macros (the register's name changes: `x1` / `w1`): the most work |

Below 4 GB already: the arm images are ET_EXEC, the data at
`0x10000000` (ivm-jit.c ARM_DATA), brk's heap after it. Code addresses
(frames' return addresses) and heap pointers fit 32 bits: no mmap
hint, no base register. Only the stack is high: to check that no
stack address becomes a value.

In all: ~40 places (ivm-jit.c, ivm-image.c) a constant or the bit,
and a pass over ivm-lib-arm.asm.


## Kept: gc_release (not used, 2026-12-20)

Empty cons pages back to malloc (cc65), after a collection: not
required (a process's pages go back when it dies; a pool later).
Written while pages came off malloc's ceiling (`_heapend` lowered a
page at a time, ivm-gc.c gc_new_page). It compiled and ran on cc65's
./ivm: test-lisp-closure, closure-churn, man-or-boy right with it.
Its limit, seen on test-lisp-GOL-sparse-R-pm: only the lowest page
can go back, so a live cell in it pins all the pages above (88 pages,
436 live cells: none went back).

```c
#ifndef SOFT_HEAP
// gc_release: the empty pages at the bottom back to malloc (cc65), after
// a collection. The lowest page is the newest (gc_last, at malloc's
// ceiling): while it has no cell marked, out of the chain, the ceiling
// a page up. Cons goes on from the first page again
static void gc_release(void) {
  word p;
  uchar k, used;

  while (gc_last) {

    // a marked cell: it stays, and the ones above it
    for (used = 0, k = 0; k < GC_NCELL; k += 8) used |= GC_MARKS(gc_last, k);
    if (used) break;

    // out of the chain: the one before it its end (none: no pages)
    if (gc_first == gc_last) gc_first = gc_last = 0;
    else {
      for (p = gc_first; (word)(GB(p + GC_H_NEXT) << 8) != gc_last;
           p = GB(p + GC_H_NEXT) << 8) ;
      GB(p + GC_H_NEXT) = 0;
      gc_last = p;
    }

    // malloc's ceiling: up a page, one less of the budget's
    GC_PG += GC_PAGE;
    _heapend = (unsigned *)GC_PG;
    #ifdef GC_BUDGET
    gc_npage--;
    #endif
  }
  gc_cur = gc_first;
  gc_ck = 0;
}
#endif
```

Its callers were gc_obj (after its collection) and gc_malloc (after
its collection, before malloc again).
