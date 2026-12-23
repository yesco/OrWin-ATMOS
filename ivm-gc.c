// ivm-gc.c - cons pages and a mark-sweep GC (6502 profile)
//
// #included by ivm.c (IVM_LISP, 16-bit ivmvar), before ivm_cons: the host's
// soft heap (SOFT_HEAP), or cc65's ./ivm (the 6502's memory, a region of
// it taken at gc_init: see THE HEAP).
// The 6502 / arm64 versions (ivm-lib.asm, ivm-jit.c) follow THIS design;
// only the constants differ (see "THE PROFILE").
//
// DESIGN
// ------
// Non-moving mark-sweep. Pointers live in untyped words (registers, frames,
// generated code), so nothing can move. Values (l.bnf SAFE, tagged):
//
//   xxxxxxx0   a number (never a pointer)
//   xxxxx011   a cons: its address, car at +0, cdr at +2
//   xxxxx001   an atom: static (in the image, never freed), or an OBJECT
//              (closure block, vector: below). Atoms are global: never
//              followed in marking, their value (car) is a root
//
// Not a SAFE image: the values aren't tagged, a number can look like a
// pointer. It collects too, conservatively:
// - a number that hits a cell or an object keeps it (garbage kept)
// - a dead cell a number hits: marked, its stale car / cdr followed
// - an object only by its start (gc_ostart): a mark never lands in a body
//
// The heap has two ends. From the bottom: OBJECTS (GC_TOP; the host:
// bumping up above the image, strings, atoms, mem[], bss; the cc65
// interpreters: malloc'd). From the top: cons PAGES bumping down (GC_PG;
// cc65: malloc's ceiling lowered a page at a time). They are never
// mixed, so
//   - a cons candidate is "a page" by range alone (GC_XOR checks it, too)
//   - an object candidate is "an object" by range alone: gc_obj_lo ..
//     GC_TOP (the image's atoms are outside: ignored), then its start
//     bit (cc65: malloc's other blocks are in the range, never a start)
//
// A PAGE: 256 bytes, 256 aligned. 60 cells, car cdr, at $0F + 4k, k = 0..59
// (so every cell address is ...11, the last at $FB)
//   $00-$07    mark bits, by slot (below)
//   $08        next page's number (0: none)
//   $09-$0E    spare
//   $FF        hi XOR GC_MAGIC (checked with GC_XOR)
// A free cell: its mark bit 0. No list: cons finds them by the bits.
//
// The mark bits by SLOT, as ivm-lib.asm's: j = a word's low byte / 4,
// bit j & 7 of byte j / 8. Cell k is slot k + 3 (its low byte 4j + 3).
// The slots that are no cells always marked: 0 - 2 (the header's $03
// $07 $0B) and 63 ($FF). So:
//   - mark_word: no range test of the low byte, any ...11 is a slot
//   - gc_take: no k < 60 test, the phantoms are never free
//
// An OBJECT: p ...01, 4 aligned base, p = base + 5; the body at p (no offset
// needed to index it, as with a cons)
//   p-5  link: the next older object (0: none), all objects are chained
//   p-3  len: body words, 1..255
//   p-2  hi XOR GC_MAGIC
//   p-1  type: bit 7 mark, bits 6..4 = 110 (an object, not an atom: an atom
//        has its name length 0..127 here, at +4), bits 3..0 the kind
//        0 free (body[0]: the next free one), 1 vector (words, scanned),
//        2 raw (not scanned), 3 closure block (scanned)
// Freed objects stay in the chain (enumeration) and on the free list
// (reused by an allocation of the same len). Memory is never given back.
//
// MARKING mark_word(w): the one entry, roots and children alike. Checks,
// cheap and selective first, memory reads last:
//   cons:  the pages' range, then the tag (...11), [GC_XOR], not marked
//   object: off the pages, ...01, range, a start (gc_ostart), type
//           bits, not marked
// One loop, no calls (ivm-lib.asm's gcmark, GC-DESIGN.md "First
// one-loop"): a cell's car a pointer, its cdr pushed on gc_stack (a
// pointer only) and the car next; else the cdr next (a list's spine
// pushes nothing). Stack full: the cdr left, gc_overflow set; then
// marked cells' children are re-marked until no new cell comes
// (gc_rescan). An object's words: a nested mark_word each, bounded
// (GC_DEPTH).
//
// NO SWEEP (GC-DESIGN.md): a collection clears the pages' mark bits,
// then marks; the bits are then the allocation map. cons walks them with
// a cursor (gc_cur, gc_ck): a 0 bit is a free cell. It doesn't set the
// bit: the cursor doesn't come back before the next collection, which
// marks the cell if it's live. Objects are swept as before (few).
//
// ROOTS: gc_roots() in ivm.c (needs the VM's state), the static ranges
// (gc_static): the image's data a byte at a time (an atom's car is at
// xxx01), mem[] and the bss's word arrays by slot (a value there is a
// whole word at an even offset: ivm-lib.asm's gcslots). The bss's
// :char arrays not at all (no values).

#ifndef IVM_GC_C
#define IVM_GC_C

// THE PROFILE (6502: 2 byte words, 256 byte pages)
#define GC_PAGE    256
#define GC_NCELL   60
#define GC_CELL0   15
#define GC_H_BITS  0            // the marks: the page's first 8 bytes
#define GC_H_NEXT  8
#define GC_H_XOR   0xFF
#define GC_MAGIC   ('G' ^ 'C')

// the slots: cell 0's, past the last cell's (63: none), the phantoms'
// marks (byte 0: slots 0 - 2, byte 7: slot 63)
#define GC_SLOT0   3
#define GC_SLOTN   63
#define GC_PH0     0x07
#define GC_PH7     0x80

// a slot's mark bit: slot j of page pg, its byte and its bit; its cell
#define GC_MARKS(pg, j)  GB((pg) + GC_H_BITS + ((j) >> 3))
#define GC_KBIT(j)       (1 << ((j) & 7))
#define GC_CELL(pg, j)   ((pg) + 4 * (j) + 3)

// an object's header: bytes before its body p
#define GC_OHDR    5            // all of it
#define GC_O_LINK  5            // p-5: the next older object (a word)
#define GC_O_LEN   3            // p-3: body words
#define GC_O_TYPE  1            // p-1: mark, type bits, kind

// the type byte (p-1)
#define GC_OMARK   0x80         // marked
#define GC_OT_MASK 0x70
#define GC_OT_BITS 0x60         // an object, not an atom
#define GC_OKIND   0x0F         // the kind:
#define GC_K_FREE  0            //   free: body[0] the next free one
#define GC_K_VEC   1            //   words, scanned
#define GC_K_RAW   2            //   bytes, not scanned
#define GC_K_CLO   3            //   a closure block, scanned

// The GC itself needs only its core state (below). The rest is optional:
//
// GC_STATS: the counts (collections, live) and their printing, gc_stats
// gc_report (out of memory). Each collection prints a line,
// "[GCms27o3/120c+1/3@42]" (GC_VERBOSE: its statistics instead):
// - ms27     its time (ivm.c ivm_clock: cc65 sim65's cycles / 1000, the
//            Atmos 10 ms ticks)
// - o3/120   the objects: live / all (the rest: free, reused)
// - c+1/3    the cons cells: live now against the last collection's
//            (+1 more, -3 fewer) / live
// - @42      the cons pages (60 cells each)
// -DGC_NO_STATS: off
//
// GC_VERBOSE: each collection prints the counts and its time, the run's
// end the GC's share (gc_summary). Needs GC_STATS, the host's (clock,
// double: not cc65). -DGC_QUIET: off. gc_quiet (parse.x -q, ./mclisp
// but -v): at run time, none printed (out of memory's gc_report still)
//
// GC_BUDGET: the cons pages' budget (GC_START, GC_K, below). Off: the
// pages grow till they meet the objects (cc65: malloc's top). On for
// all (the host simulates the 6502): its count a cons a word, saturated
// (a 16-bit inc); the mark's a long, added a few times a collection.
// -DGC_NO_BUDGET: off
#if !defined(GC_NO_STATS)
  #define GC_STATS
#endif
#if defined(GC_STATS) && !defined(GC_QUIET) && !defined(__CC65__)
  #define GC_VERBOSE
  #include <time.h>
#endif
#if !defined(GC_NO_BUDGET)
  #define GC_BUDGET
#endif
#if defined(GC_TRACE) && !defined(GC_STATS)
  #error "GC_TRACE prints the counts: needs GC_STATS"
#endif

#ifdef GC_BUDGET
// GC_START: the cons pages' budget to start with (1), 0: none (they
// grow till they meet the objects, then a collection). A budget: a collection
// when it's used up, then it grows GC_GROW times when the program made
// fewer than GC_K conses for each word the mark looked at (gc_nwork):
// the roots (R records too), 2 a marked cell or object. The mark's
// words are the collection's cost that a bigger budget spreads out, the
// conses the program's work: the budget grows till the GC is a small
// part of it. Not the sweep: it grows with the budget, as the conses.
// Go's GOGC 100 is GC_K 1, counting only the live words (heap 2x live);
// counting the roots too gives a floor (a tiny live set, a cost still).
// No room for a page: a collection, out of memory after it
#ifndef GC_START
  #define GC_START 1
#endif
#ifndef GC_K
  #define GC_K 4                // the host: the GC 3 - 4% of the time
#endif
#define GC_MAXPAGE (GC_HI / GC_PAGE)  // the budget's top: the heap's pages
#ifndef GC_GROW
  #define GC_GROW 2
#endif
#endif // GC_BUDGET

// the mark's stack: the cdrs pushed, words. Full: gc_rescan does the
// rest. The asm's is the CPU stack, S down to $40: ~90 words
#ifndef GC_STACK
  #ifdef __CC65__
    #define GC_STACK 64
  #else
    #define GC_STACK 96
  #endif
#endif

// an object's words: a nested mark_word each, its recursion bound.
// cc65: its 256 byte CPU stack, a level is 2 calls (mark_word mark_obj:
// 4 bytes) and cc65's helpers' (~6), under run_ivm's: 20 levels, ~200
// bytes. Deeper: gc_rescan does the rest
#ifndef GC_DEPTH
  #ifdef __CC65__
    #define GC_DEPTH 20
  #else
    #define GC_DEPTH 100
  #endif
#endif

// 16-bit words (cc65's are: its sizeof isn't a constant expression here)
#ifndef __CC65__
typedef char gc_assert_word16[sizeof(ivmvar) == 2 ? 1 : -1];
#endif

// THE HEAP: addresses [0, GC_HI) of GC_MEM; objects [gc_obj_lo, GC_TOP),
// pages [GC_PG, GC_HI) (GC_HI: none yet).
// - the host (SOFT_HEAP): ivm.c's soft_heap, offsets. Objects from its
//   soft_top (M's ivm_zalloc bumps it too), pages from the top
// - cc65 (the interpreters, ./ivm): the 6502's memory, addresses. The
//   heap is malloc's, shared (the OS, other VMs, R records, intern's
//   blocks). No region of its own:
//   - the pages from malloc's ceiling (_heapend, 256 aligned: gc_hi),
//     down: each new one lowers it a page (gc_new_page)
//   - the objects malloc'd, the dead ones free()'d (gc_sweep)
//   - the object starts' bits (gc_ostart) malloc'd: malloc's bottom
//     (_heaporg) to the ceiling
#ifdef SOFT_HEAP
  #define GC_MEM    soft_heap
  #define GC_TOP    soft_top
  #define GC_PG     soft_pg
  #define GC_HI     SOFT_HEAP_MAX
  #define GC_OBASE  0
#else
  #define GC_MEM    ((uchar *)0)
  #define GC_TOP    gc_top
  #define GC_PG     gc_pg
  #define GC_HI     gc_hi
  #define GC_OBASE  gc_obase
  #include <_heap.h>
  static word gc_top, gc_pg, gc_hi;   // objects' range top, pages' bottom, top
  static word gc_obase;          // gc_ostart's first bit's address (32 aligned)
#endif

// No (uchar) / (word) casts on assignments, arguments, returns: C
// converts there anyway, the same code (cc65 too: the arithmetic is an
// int's either way, a cast doesn't make it 8-bit). Kept: a pointer to a
// word, printf's (unsigned) (varargs: no conversion)
#define GB(a) (GC_MEM[a])
static word gw(word a) { return GC_MEM[a] | GC_MEM[a + 1] << 8; }
static void gsetw(word a, word v) {
  GC_MEM[a] = v;
  GC_MEM[a + 1] = v >> 8;
}

// an object's start bit: a bit per 4 bytes, from GC_OBASE
#define GC_OSTART(w)  gc_ostart[((w) - GC_OBASE) >> 5]
#define GC_OBIT(w)    (1 << (((w) >> 2) & 7))

// the core state (gc_init). GC_PG, the lowest page's address (GC_HI:
// none): above
// gc_last could go: gc_new_page could link the new page in first
// (next = gc_first; gc_first = pg). + 2 bytes and a store less, and
// the chain then runs low to high addresses; - gc_cons, from gc_first
// after a collection, would try the newest (emptiest, least swept-into)
// page first instead of the oldest, so the old pages' holes refill later
static word gc_first, gc_last, gc_cur;   // pages: addresses, 0 none
static uchar gc_ck;              // cons's cursor: slot gc_ck of page gc_cur
static word gc_obj_lo;           // objects start here
static word gc_ohead, gc_ofree;  // newest object, a free one
#ifdef SOFT_HEAP
static uchar gc_ostart[SOFT_HEAP_MAX / 32];  // objects' starts: a bit per 4 bytes
#else
static uchar *gc_ostart;         // ... the region's bottom (gc_init)
#endif
#define GC_NSTATIC 4
static word gc_slo[GC_NSTATIC], gc_shi[GC_NSTATIC];  // roots: [lo, hi) ranges
static uchar gc_sstep[GC_NSTATIC];  //   their step: 1 every byte, 2 by slot
static uchar gc_nstatic;         //   how many (gc_static)
static word gc_anchor;           // the atoms' anchor (x 38 intern), 0: none
// gc_nmarked could go without GC_BUDGET: the rescan only asks "was a
// cell marked?", a flag does that (ivm-lib.asm's gcnew, as a byte count
// would wrap). + a byte, no 16-bit increment per mark (~10 cycles on
// 6502); - GC_BUDGET's cost (gc_nwork += 2 * gc_nmarked) needs the count
static word gc_depth, gc_nmarked;  // marking: objects' depth, cells marked
static uchar gc_overflow;        //   too deep: a cdr left (gc_rescan)
static word gc_stack[GC_STACK];  //   the cdrs pushed
static uchar gc_sp;              //   its top
static uchar gc_safe;            // a SAFE image: tagged values

#ifdef GC_BUDGET
static word gc_npage, gc_budget; // pages made, may make (0: any)
static word gc_nalloc;           // conses since the last collection (to $FFFF)
static unsigned long gc_nwork;   // words the last mark looked at
#endif
#ifdef GC_STATS
static word gc_ncollect;         // collections
static word gc_nlive;            // cells the last collection marked
static word gc_olive, gc_onum;   // objects it kept, all of them (gc_sweep)
static word gc_plive;            // the collection before's gc_nlive (the line)
#endif
#ifdef GC_TRACE
static unsigned gc_trace = 1;
#endif
#ifdef GC_VERBOSE
static clock_t gc_t0;            // gc_init's (the run's start)
static clock_t gc_tgc;           // the collections' (mark, sweep)
static clock_t gc_tprint;        // the printing's: not counted
static clock_t gc_tmax;          // the longest collection
static uchar gc_quiet;           // 1: no [GC] lines (parse.x -q)
#endif

static void gc_roots(void);      // ivm.c

// gc_static: [lo, hi) is a root range. Up to GC_NSTATIC, the rest
// dropped
//   step  GC_BYTES: a word at every byte offset (the data: an atom's
//         car is at xxx01)
//         GC_SLOTS: a word every 2 bytes from lo (mem[], bss: a value
//         there is a whole word at an even offset)
#define GC_BYTES 1
#define GC_SLOTS 2
static void gc_static(word lo, word hi, uchar step) {
  if (lo >= hi || gc_nstatic >= GC_NSTATIC) return;
  gc_slo[gc_nstatic] = lo;
  gc_sstep[gc_nstatic] = step;
  gc_shi[gc_nstatic++] = hi;
}

#ifndef SOFT_HEAP
// gc_ofree1: object p back to malloc (cc65): its start bit cleared,
// free() of its header (gc_obj: the word below it points to malloc's
// block, as posix_memalign's)
static void gc_ofree1(word p) {
  GC_OSTART(p) &= ~GC_OBIT(p);
  free((void *)(p - GC_OHDR));
}
#endif

// gc_init: an empty heap. The host: the objects from soft_top. cc65:
// the pages' ceiling, the start bits. The root ranges: ivm.c's
// (gc_static). 0: no memory for it
//   safe  a SAFE image (tagged values)
static uchar gc_init(uchar safe) {
  #ifndef SOFT_HEAP
  word p, olen;

  // a gc_init again (a new run): the last one's objects, bits back
  for (p = gc_ohead; p; p = gw(p - GC_O_LINK)) gc_ofree1(p);
  if (gc_ostart) free(gc_ostart);
  gc_ostart = 0;
  #endif

  // nothing yet: no pages, no objects, no roots
  gc_first = gc_last = gc_cur = 0;
  gc_ck = GC_SLOT0;
  gc_ohead = gc_ofree = 0;
  gc_nstatic = 0;
  gc_anchor = 0;
  gc_safe = safe;

  // the host: the soft heap. Its pages from the top down, the objects
  // from soft_top up
  #ifdef SOFT_HEAP
    soft_pg = SOFT_HEAP_MAX;
    gc_obj_lo = soft_top;
    memset(gc_ostart, 0, sizeof(gc_ostart));

  // cc65: malloc's heap. The pages' ceiling: its _heapend, 256 aligned,
  // the first time; the bytes above it back to malloc (_heapadd: its
  // free list, a block of 6 or more). A new run: the ceiling as then
  // (its pages back)
  #else
    if (!gc_hi) {
      gc_top = (word)_heapend;
      gc_hi = gc_top & ~(GC_PAGE - 1);
      if (gc_top - gc_hi >= sizeof(struct freeblock))
        _heapadd((void *)gc_hi, gc_top - gc_hi);
    }
    _heapend = (unsigned *)gc_hi;
    gc_pg = gc_hi;

    // the objects' range: malloc's bottom to its first ceiling (gc_top:
    // the bytes above gc_hi are malloc's too), a start bit per 4 bytes
    // (malloc'd, in the range: never a start)
    gc_obj_lo = gc_obase = (word)_heaporg & ~31u;
    olen = ((gc_top - gc_obase) >> 5) + 1;
    if (!(gc_ostart = (uchar *)calloc(1, olen))) return 0;

    // too small for 2 pages: no GC
    if (gc_hi - (word)_heapptr < 2 * GC_PAGE) return 0;
  #endif

  // the optional parts' counts
  #ifdef GC_TRACE
  fprintf(stderr, "[GC init: safe=%u obj_lo=%u]\n", (unsigned)safe, (unsigned)GC_TOP);
  #endif
  #ifdef GC_STATS
  gc_ncollect = 0;
  #endif
  #ifdef GC_BUDGET
  gc_npage = 0;
  gc_nalloc = 0;
  gc_budget = GC_START;
  #endif
  #ifdef GC_VERBOSE
  gc_tgc = gc_tprint = gc_tmax = 0;
  gc_t0 = clock();
  #endif
  return 1;
}

// a page's marks with all its cells free: only the phantom slots (the
// header's, 63) marked
static const uchar gc_marks0[8] = { GC_PH0, 0, 0, 0, 0, 0, 0, GC_PH7 };

// the next page (a new one): its address, 0: no room
static word gc_new_page(void) {
  word pg;

  // the budget used up (0: none): no page, gc_cons collects
  #ifdef GC_BUDGET
  if (gc_budget && gc_npage >= gc_budget) return 0;
  #endif

  // no room: the page would go below 0, or down into the objects
  // (cc65: into malloc's blocks, its _heapptr)
  #ifdef SOFT_HEAP
  if (GC_PG < GC_PAGE || GC_PG - GC_PAGE < GC_TOP) return 0;
  #else
  if (GC_PG - GC_PAGE < (word)_heapptr) return 0;
  #endif
  #ifdef GC_BUDGET
  gc_npage++;
  #endif

  // the page below the lowest one: zeroed, its marks, its check byte
  pg = GC_PG - GC_PAGE;
  GC_PG = pg;
  #ifndef SOFT_HEAP
  _heapend = (unsigned *)pg;          // malloc's ceiling: below it
  #endif
  memset(GC_MEM + pg, 0, GC_PAGE);
  memcpy(GC_MEM + pg + GC_H_BITS, gc_marks0, 8);
  GB(pg + GC_H_XOR) = (pg >> 8) ^ GC_MAGIC;

  // linked in last (the first page: it starts the chain)
  if (gc_last) GB(gc_last + GC_H_NEXT) = pg >> 8;
  else gc_first = pg;
  gc_last = pg;
  return pg;
}

// gc_take: a free cell's address, 0: none. The cursor (gc_cur, gc_ck)
// walks the mark bits: a 0 bit is a free cell (dead at the last
// collection, or never handed out). Not marked when handed out: the
// cursor only goes forward till the next collection.
//
// The cursor is a slot: the phantoms (63, the header's) are marked,
// never free, so no cell range test. ivm-lib.asm keeps it as what a
// cell needs (its low byte, its mark byte's offset, a rotating bit): no
// j / 8 a cons
static word gc_take(void) {
  word pg;
  uchar j, m;

  for (;;) {

    // past the last page (or none yet): a new one, none: no room
    if (!(pg = gc_cur)) {
      if (!(pg = gc_new_page())) return 0;
      gc_cur = pg;
      gc_ck = GC_SLOT0;
    }

    // its slots from the cursor on
    for (j = gc_ck; j < GC_SLOTN; j++) {
      m = GC_MARKS(pg, j);

      // 8 marked (a byte $FF): to the next byte's first
      if (m == 0xFF) { j |= 7; continue; }

      // a 0 bit: this one, the cursor past it
      if (!(m & GC_KBIT(j))) {
        gc_ck = j + 1;
        return GC_CELL(pg, j);
      }
    }

    // used up: the next page (0: past the last)
    gc_cur = GB(pg + GC_H_NEXT) << 8;
    gc_ck = GC_SLOT0;
  }
}

// ---- marking --------------------------------------------------------------

// mark_word: w, if it's a cell or an object, marked, and all it
// reaches: one loop (ivm-lib.asm's gcmark). A cell's car a pointer: its
// cdr pushed (a pointer only), the car next; else the cdr next.
// Nothing to go on with: a pushed one popped, down to this call's
// bottom (the asm: a page 0 sentinel). An object's words: a nested
// mark_word each, one level deeper, unless that's too deep (GC_DEPTH)
//
// The checks: cheap ones first, memory reads last. Any "no": it's not
// ours (a number, an atom, a pointer elsewhere), or marked already
static void mark_word(word w) {
  uchar base = gc_sp, j, bit, t, len;
  word pg, car, cdr;

  for (;;) {

    // ---- a cons page: by range (only cons takes them) ----
    if (w >= GC_PG && w < GC_HI) {
      pg = w & ~0xFF;

      // a number (...0), or ...01 (no object on a cons page)
      if ((w & 3) != 3) goto pop;

      // not a page after all: its check byte (GC_XOR: off by default,
      // the range is enough as pages and objects never mix)
      #ifdef GC_XOR
        if (GB(pg + GC_H_XOR) != ((w >> 8) ^ GC_MAGIC)) goto pop;
      #endif

      // its slot: marked already (a shared tail, a cycle, a phantom:
      // the header's, 63), done
      j = (uchar)w >> 2;
      bit = GC_KBIT(j);
      if (GC_MARKS(pg, j) & bit) goto pop;

      // marked. (A dead cell a conservative pointer hits: marked too,
      // its stale car and cdr followed. Garbage kept, nothing broken:
      // nothing moves)
      GC_MARKS(pg, j) |= bit;
      gc_nmarked++;
      #ifdef GC_STATS
      gc_nlive++;
      #endif

      // its car a number: the cdr next (a list's spine: no push)
      car = gw(w);
      if (!(car & 1)) {
        w = gw(w + 2);
        continue;
      }

      // the car next, the cdr pushed if it's a pointer. Full: left,
      // gc_rescan finds it
      cdr = gw(w + 2);
      if (cdr & 1) {
        if (gc_sp < GC_STACK) gc_stack[gc_sp++] = cdr;
        else gc_overflow = 1;
      }
      w = car;
      continue;
    }

    // ---- off the pages: an object (...01), else nothing ----
    // (an atom is ...01 too: static, below gc_obj_lo, so ignored)

    // not ...01, not in the objects' range (its header must fit above
    // gc_obj_lo), not an object's start (a pointer into a body)
    if ((w & 3) != 1 || w < gc_obj_lo + GC_OHDR || w >= GC_TOP) goto pop;
    if (!(GC_OSTART(w) & GC_OBIT(w))) goto pop;

    // a free one (kind 0), or marked already
    t = GB(w - GC_O_TYPE);
    if (!(t & GC_OKIND) || (t & GC_OMARK)) goto pop;

    // marked; its words (not a raw one's: bytes, no pointers). Too
    // deep: left, gc_rescan walks the marked objects again
    GB(w - GC_O_TYPE) = t | GC_OMARK;
    gc_nmarked++;
    if ((t & GC_OKIND) != GC_K_RAW) {
      if (gc_depth >= GC_DEPTH) gc_overflow = 1;
      else {
        gc_depth++;
        for (len = GB(w - GC_O_LEN); len; len--, w += 2) mark_word(gw(w));
        gc_depth--;
      }
    }

    // a pushed one; none left (this call's bottom): done
  pop:
    if (gc_sp == base) return;
    w = gc_stack[--gc_sp];
  }
}

// gc_rescan: the children of everything marked, again. After an
// overflow (the stack full, an object too deep) a marked cell or object
// may have a child left unmarked: this finds it. gc_mark repeats it
// till no new mark comes
static void gc_rescan(void) {
  word pg, p, i;
  uchar j;

  // each page's marked cells (by slot): their car and cdr
  for (pg = gc_first; pg; pg = GB(pg + GC_H_NEXT) << 8)
    for (j = GC_SLOT0; j < GC_SLOTN; j++)
      if (GC_MARKS(pg, j) & GC_KBIT(j)) {
        word c = GC_CELL(pg, j);
        mark_word(gw(c));
        mark_word(gw(c + 2));
      }

  // each marked object's words (not a raw one's, not a free one's)
  for (p = gc_ohead; p; p = gw(p - GC_O_LINK)) {
    uchar t = GB(p - GC_O_TYPE);

    if ((t & GC_OMARK) && (t & GC_OKIND) != GC_K_RAW && (t & GC_OKIND))
      for (i = 0; i < GB(p - GC_O_LEN); i++) mark_word(gw(p + 2 * i));
  }
}

// ---- the bits, the objects' sweep -----------------------------------------

// gc_unmark: the pages' mark bits cleared, before a mark (8 bytes a page:
// what a sweep was, ~4000 cycles a page on the 6502, is gone). After
// it, till the mark's end, the bits mean nothing to cons
static void gc_unmark(void) {
  word pg;

  for (pg = gc_first; pg; pg = GB(pg + GC_H_NEXT) << 8)
    memcpy(GC_MEM + pg + GC_H_BITS, gc_marks0, 8);
}

// gc_sweep: after the mark, the objects only (the cells need none: their
// bits are cons's map). A marked one stays (its mark cleared); an
// unmarked one, not free already (kind 0), goes on the free list as
// kind 0
static void gc_sweep(void) {
  word p, prev = 0, next;

  #ifdef GC_STATS
  gc_olive = gc_onum = 0;
  #endif
  for (p = gc_ohead; p; p = next) {
    uchar t = GB(p - GC_O_TYPE);

    next = gw(p - GC_O_LINK);
    #ifdef GC_STATS
    gc_onum++;
    if (t & GC_OMARK) gc_olive++;
    #endif

    // live: unmarked, kept
    if (t & GC_OMARK) {
      GB(p - GC_O_TYPE) = t & ~GC_OMARK;
      prev = p;
      continue;
    }

    // dead. The host: onto the free list (gc_obj reuses it), kept in
    // the chain. cc65: out of the chain, back to malloc
    #ifdef SOFT_HEAP
    if (t & GC_OKIND) {
      GB(p - GC_O_TYPE) = GC_OT_BITS;
      gsetw(p, gc_ofree);
      gc_ofree = p;
    }
    prev = p;
    #else
    if (prev) gsetw(prev - GC_O_LINK, next);
    else gc_ohead = next;
    gc_ofree1(p);
    #endif
  }
}

// gc_mark: all that's reachable marked, the pages' bits cleared first.
//   a, d  the values in flight (a cons's arguments), roots too
static void gc_mark(word a, word d) {
  word before;

  #ifdef GC_BUDGET
  gc_nwork = 0;
  #endif
  gc_depth = 0;
  gc_sp = 0;
  gc_overflow = 0;
  gc_nmarked = 0;
  #ifdef GC_STATS
  gc_nlive = 0;
  #endif
  gc_unmark();

  // the values in flight, then the roots (ivm.c)
  mark_word(a);
  mark_word(d);
  gc_roots();

  // too deep somewhere: rescan till a round marks nothing new (a round
  // can overflow again, deeper down)
  while (gc_overflow) {
    before = gc_nmarked;
    gc_overflow = 0;
    gc_rescan();
    if (gc_nmarked == before) break;
  }

  // the collection's cost: each marked cell or object 2 words
  #ifdef GC_BUDGET
  gc_nwork += 2ul * gc_nmarked;
  #endif
}

#ifdef GC_STATS
// gc_stats: the heap's statistics, printed. After a mark (gc_mark),
// before the sweep: the marks stay.
//   title  the first line's: a collection's, or the out of memory's
//
// Not a SAFE image (conservative): the values aren't tagged, a number can
// look like a pointer, "live" is at most that many.
//
// Each line starts a new one ("[GC] ..."): ptest cuts the block out of
// a run's output, the line it split joined again
static void gc_stats(const char *title) {
  word pg, p, npg = 0;
  unsigned long live = 0;
  unsigned long nobj = 0, olive = 0, ofree = 0, owords = 0;
  uchar j;

  // the pages: their cells live (marked), the rest free
  for (pg = gc_first; pg; pg = GB(pg + GC_H_NEXT) << 8) {
    npg++;
    for (j = GC_SLOT0; j < GC_SLOTN; j++)
      if (GC_MARKS(pg, j) & GC_KBIT(j)) live++;
  }

  // the objects: live (marked), free (on the free list), the rest garbage
  for (p = gc_ohead; p; p = gw(p - GC_O_LINK)) {
    uchar t = GB(p - GC_O_TYPE);

    nobj++;
    owords += GB(p - GC_O_LEN);
    if (t & GC_OMARK) olive++;
    else if (!(t & GC_OKIND)) ofree++;
  }

  printf("[GC] %s, %s\n", title,
    gc_safe ? "SAFE" : "not SAFE: conservative, live at most");
  printf("[GC] conses:  %lu in %u pages: %lu live, %lu free\n",
    (unsigned long)npg * GC_NCELL, (unsigned)npg, live,
    (unsigned long)npg * GC_NCELL - live);
  printf("[GC] objects: %lu (%lu words): %lu live, %lu garbage, %lu free\n",
    nobj, owords, olive, nobj - olive - ofree, ofree);
  printf("[GC] heap:    to %u: objects from %u, %u bytes, pages %u, between %u\n",
    (unsigned)GC_HI, (unsigned)gc_obj_lo,
    (unsigned)(GC_TOP - gc_obj_lo), (unsigned)(GC_HI - GC_PG),
    (unsigned)(GC_PG - GC_TOP));
}

#endif // GC_STATS

#ifdef GC_VERBOSE
#define GC_MS(t) ((double)(t) * 1000.0 / CLOCKS_PER_SEC)

// gc_times: the GC's cpu time so far, of the run's (printing not counted)
//   what  the line's start: "time: 0.123 ms," (a collection's) or "total: ..."
static void gc_times(const char *what) {
  clock_t run = clock() - gc_t0 - gc_tprint;

  printf("[GC] %s GC %.3f ms of %.3f ms cpu: %.2f%%\n", what,
    GC_MS(gc_tgc), GC_MS(run), run ? 100.0 * gc_tgc / run : 0.0);
}

// gc_summary: the run's end, its collections' share (none: nothing)
static void gc_summary(void) {
  char what[48];

  if (!gc_ncollect || gc_quiet) return;
  sprintf(what, "total:   %u collections,", (unsigned)gc_ncollect);
  printf("\n");
  gc_times(what);
  printf("[GC] pause:   %.3f ms the longest\n", GC_MS(gc_tmax));
  #ifdef GC_BUDGET
  printf("[GC] pages:   %u, budget %u\n", (unsigned)gc_npage, (unsigned)gc_budget);
  #endif
}
#endif

// gc_collect: a collection, a mark and a sweep, and its line printed
//   a, d  the values in flight, as gc_mark
static void gc_collect(word a, word d) {
  #ifdef GC_VERBOSE
  clock_t t = clock(), p, one;
  char title[32];
  #endif
  #if defined(GC_STATS) && !defined(GC_VERBOSE)
  word t0 = ivm_clock(CLOCK_MS);          // its ms (ivm.c, wraps: a difference)
  #endif

  // the mark
  gc_mark(a, d);

  // the statistics (their time not counted)
  #ifdef GC_VERBOSE
    p = clock();
    one = p - t;
    if (!gc_quiet) {
      sprintf(title, "collection %u", (unsigned)(gc_ncollect + 1));
      gc_stats(title);
    }
    t = clock();
    gc_tprint += t - p;
  #endif

  // the objects' sweep; cons from the first page's first cell again
  gc_sweep();
  gc_cur = gc_first;
  gc_ck = GC_SLOT0;
  #ifdef GC_STATS
  gc_ncollect++;
  #endif

  // a line a collection: "[GCms27o3/120c+1/3@42]" its ms, the objects
  // live / all, the cons cells live against the last collection's /
  // live, the pages (60 cells each: the free ones, a %, from these).
  // The time: before the printing
  #if defined(GC_STATS) && !defined(GC_VERBOSE)
    printf("[GCms%uo%u/%uc%c%u/%u@%u]", (unsigned)(word)(ivm_clock(CLOCK_MS) - t0),
      (unsigned)gc_olive, (unsigned)gc_onum,
      gc_nlive >= gc_plive ? '+' : '-',
      (unsigned)(gc_nlive >= gc_plive ? gc_nlive - gc_plive : gc_plive - gc_nlive),
      (unsigned)gc_nlive, (unsigned)((GC_HI - GC_PG) / GC_PAGE));
  #endif
  #ifdef GC_STATS
  gc_plive = gc_nlive;
  #endif

  // this one's time, the GC's so far
  #ifdef GC_VERBOSE
    p = clock();
    one += p - t;
    gc_tgc += one;
    if (one > gc_tmax) gc_tmax = one;
    if (!gc_quiet) {
      sprintf(title, "time:    %.3f ms,", GC_MS(one));
      gc_times(title);
    }
    gc_tprint += clock() - p;
  #endif

  #ifdef GC_TRACE
  if (gc_trace)
    fprintf(stderr, "[GC %u: %u live, pages %u, objects to %u]\n",
      (unsigned)gc_ncollect, (unsigned)gc_nlive,
      (unsigned)((GC_HI - GC_PG) / GC_PAGE), (unsigned)GC_TOP);
  #endif
}

#ifdef GC_STATS
// gc_report: the heap's statistics, printed (out of memory). A mark, the
// counts; nothing freed.
//   a, d   the values in flight, as gc_mark
static void gc_report(word a, word d) {
  word p;
  char title[32];

  gc_mark(a, d);
  sprintf(title, "out of memory, %u collections", (unsigned)gc_ncollect);
  gc_stats(title);

  // the pages' bits: a full mark's, cons's map as after a collection
  // (the cursor back to the first page). The objects' marks cleared
  gc_cur = gc_first;
  gc_ck = GC_SLOT0;
  for (p = gc_ohead; p; p = gw(p - GC_O_LINK))
    GB(p - GC_O_TYPE) &= ~GC_OMARK;
}

#endif // GC_STATS

// ---- allocation -----------------------------------------------------------

// gc_cons (ivm_cons): (car . cdr), its cell; 0: no room (out of
// memory). No cell free: a collection, then again
static ivmvar gc_cons(ivmvar a, ivmvar d) {
  word cell;

  // GC_STRESS N: a test build, a collection every Nth cons (as
  // ivm-lib.asm's, GC-DESIGN.md "GC_STRESS")
  #ifdef GC_STRESS
  static word gc_stress;
  if (++gc_stress >= GC_STRESS) {
    gc_stress = 0;
    gc_collect(a, d);
  }
  #endif

  cell = gc_take();

  if (!cell) {
    gc_collect(a, d);

    // the budget doubles when the program made too few conses for what
    // the collection cost (not past all the heap's pages)
    // GC_HEADROOM K (Jonas, 2026-12-20, measuring): fewer than K pages'
    // cells free after it (marked: the live cells and objects), the
    // budget a page more: the pages stay a little above the live set
    #if defined(GC_BUDGET) && defined(GC_HEADROOM)
    if (gc_budget &&
        (unsigned long)gc_budget * GC_NCELL < gc_nmarked + GC_HEADROOM * GC_NCELL &&
        gc_budget < GC_MAXPAGE)
      gc_budget++;
    gc_nalloc = 0;
    #elif defined(GC_BUDGET)
    if (gc_budget && gc_nalloc < (unsigned long)GC_K * gc_nwork &&
        gc_budget <= GC_MAXPAGE / GC_GROW)
      gc_budget *= GC_GROW;
    gc_nalloc = 0;
    #endif

    cell = gc_take();

    // still none, all live: one page over the budget (budget 0: any),
    // the budget then what there is. No room for it: out of memory
    #ifdef GC_BUDGET
    if (!cell && gc_budget) {
      gc_budget = 0;
      cell = gc_take();
      gc_budget = gc_npage;
    }
    #endif
  }
  if (!cell) return 0;

  // the cell: car, cdr
  #ifdef GC_BUDGET
  if (gc_nalloc != 0xFFFF) gc_nalloc++;
  #endif
  gsetw(cell, a);
  gsetw(cell + 2, d);
  return cell;
}

// gc_obj: an object of len words (1..255), zeroed: its p; 0: no room.
//   kind  GC_K_VEC GC_K_RAW GC_K_CLO
static ivmvar gc_obj(uchar len, uchar kind) {
  word p, base;
  int again;
  #ifdef SOFT_HEAP
  word prev;
  #else
  word m;
  #endif

  if (!len) return 0;

  // twice: the second time after a collection
  for (again = 0; again < 2; again++) {

    // cc65: malloc's, its header 4 aligned (p is ...01), cc65's way
    // (posix_memalign): free(u) finds the block by the word at u - 2
    // (its usedblock's start). base is malloc's own m (that word is
    // there), else 2 - 5 bytes up, the word copied below it: free(base)
    // works (gc_ofree1)
    #ifndef SOFT_HEAP
    base = 0;
    if ((m = (word)malloc(5 + GC_OHDR + 2u * len)) != 0) {
      base = (m + 3) & ~3;
      if (base != m && base - m < 2) base += 4;
      if (base != m) gsetw(base - 2, gw(m - 2));
    }
    if (base) {
    #else

    // a free one of the same len: off the free list (prev: the one
    // before it, 0: it's the head), its kind, zeroed
    for (prev = 0, p = gc_ofree; p; prev = p, p = gw(p)) {
      if (GB(p - GC_O_LEN) != len) continue;
      if (prev) gsetw(prev, gw(p)); else gc_ofree = gw(p);
      GB(p - GC_O_TYPE) = GC_OT_BITS | kind;
      memset(GC_MEM + p, 0, 2u * len);
      return p;
    }

    // else a new one on top of the objects (4 aligned), if it stays
    // below the pages
    base = (GC_TOP + 3) & ~3;
    if ((unsigned long)base + GC_OHDR + 2u * len <= GC_PG) {
    #endif
      p = base + GC_OHDR;
      memset(GC_MEM + base, 0, GC_OHDR + 2u * len);

      // its header: link (the chain's newest), len, check byte, type
      gsetw(base, gc_ohead);
      GB(base + 2) = len;
      GB(base + 3) = (p >> 8) ^ GC_MAGIC;
      GB(base + 4) = GC_OT_BITS | kind;
      gc_ohead = p;

      // its start bit (mark_word: a pointer here is an object), the
      // host's top
      GC_OSTART(p) |= GC_OBIT(p);
      #ifdef SOFT_HEAP
      GC_TOP = p + 2 * len;
      #endif
      return p;
    }

    // no room: collect once, look again
    if (again) break;
    gc_collect(0, 0);
  }
  return 0;
}

// gc_malloc: n bytes of malloc's (the cc65 interpreters: R records).
// None: a collection (the dead objects back to malloc), again. 0: none.
//   a, d  values in flight (roots, as gc_collect's)
#ifdef SOFT_HEAP
  #define gc_malloc(n, a, d) malloc(n)
#else
static void *gc_malloc(word n, word a, word d) {
  void *b = malloc(n);

  if (!b) {
    gc_collect(a, d);
    b = malloc(n);
  }
  return b;
}
#endif

#endif // IVM_GC_C
