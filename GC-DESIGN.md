# GC-DESIGN - the lisp heap: values, layouts, the collector

The design of the lisp (l.bnf SAFE) heap and its garbage collector, for
every backend: the 6502 first (the target), arm64, the host VM. The
code: ivm-gc.c (the host's, the reference), later ivm-lib.asm and
ivm-jit.c (arm).

Keep it current: a change to the design, once agreed (committed), is
written here in the same commit. Open questions are marked OPEN, what
is decided DECIDED (with its date), what the code does today STATUS.

<!-- toc -->

- [Principles](#principles)
- [Values](#values)
- [Conses](#conses)
  - [6502: pages](#6502-pages)
  - [arm64: aligned cells, the tag in the offset](#arm64-aligned-cells-the-tag-in-the-offset)
- [Symbols](#symbols)
- [Heap objects](#heap-objects)
  - [Layout](#layout)
  - [Does it work out: the arithmetic](#does-it-work-out-the-arithmetic)
  - [One meta byte for everything xx01](#one-meta-byte-for-everything-xx01)
- [The access costs](#the-access-costs)
  - [6502](#6502)
  - [arm64, measured](#arm64-measured)
  - [arm64: 32-bit values? (OPEN)](#arm64-32-bit-values-open)
- [The collector](#the-collector)
- [Out of memory](#out-of-memory)
- [STATUS: the code today](#status-the-code-today)
- [OPEN](#open)
- [Decisions](#decisions)
- [arm64 32-bit values: what changes](#arm64-32-bit-values-what-changes)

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

OPEN: two page layouts exist, they must become one:

| who             | cells               | header                                  |
| --------------- | ------------------- | --------------------------------------- |
| ivm-gc.c (host) | 60, $0F + 4k        | $00-$0E: next, free, bump, marks, check |
| ivm-lib.asm     | 63, $FB down to $03 | none (no GC yet)                        |

### arm64: aligned cells, the tag in the offset

Today arm's cells are like the 6502's: at `16k + 3`, car `ldr [p]`, cdr
`ldr [p, #8]`, unaligned loads. Measured (below): a list walk in the
cache ~1.9x slower than with the cell aligned at `16k` and the tag in the
load's offset: car `ldur [p, #-3]`, cdr `ldur [p, #5]`.

The offsets are byte offsets, not shifts. `ldur` (load, unscaled)
takes any byte offset -256..255; `ldr [p, #imm]` only multiples of 8,
0 and up. A car / cdr site knows the tag (SAFE tests it first), so the
offset is a constant: no instruction more.

OPEN: move arm's conses to aligned cells (ivm-jit.c arm_cons,
ivm-lib-arm.asm's lisp lib). Not a GC change, an arm speed one.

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
- Sweep: a page's free list rebuilt from its unmarked cells, its bump
  lowered to its last live one. Objects: the unmarked to a free list
  by size.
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
| ivm.c ivm_cons (asm, fix VMs: cc65) | `[IVM] out of conses`, exit(255) (no GC there)    |
| ivm-lib.asm _opcons (sim65)         | exit 255                                          |
| ivm-lib.asm _opcons (Atmos)         | the dummy cell $0103 (no clean exit to BASIC yet) |
| ivm-jit.c arm_cons                  | exit(255) when brk fails                          |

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
- Reused nowhere else: the asm / fix VMs, the 6502 JIT, arm.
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
- the cons page layout, one for ivm-gc.c and ivm-lib.asm
- arm's conses aligned (B above)
- arm's values 32 bits (above)

## Decisions

- 2026-12-10 every pointer ends in 1: cons 11, symbol / object 01
- 2026-12-10 a pointer points to the thing: element 0 at p; the
  header before it (car, cdr, len, type), the type at p - 1
- 2026-12-10 symbols unchanged (their layout, their allocation)
- 2026-12-10 out of conses: exit 255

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
|                         |             | arm_cons (24 words: `#8`, `#16`)                                                            | an `#ifdef` chunk                                                                  |
| ivm-image.c, arm writer | ~160        | ~12: mem[] slots of 8, word arrays widened to 8, symbols +8 +16 +17, closure owners 256 x 8 | the constant                                                                       |
| ivm-lib-arm.asm         | 1,028       | 132 x loads / stores / pairs, ~60 `#8` `#16` `#17`, _opmalloc's x 4                         | `.equ W` / `WSH`, macros (the register's name changes: `x1` / `w1`): the most work |

Below 4 GB already: the arm images are ET_EXEC, the data at
`0x10000000` (ivm-jit.c ARM_DATA), brk's heap after it. Code addresses
(frames' return addresses) and heap pointers fit 32 bits: no mmap
hint, no base register. Only the stack is high: to check that no
stack address becomes a value.

In all: ~40 places (ivm-jit.c, ivm-image.c) a constant or the bit,
and a pass over ivm-lib-arm.asm.
