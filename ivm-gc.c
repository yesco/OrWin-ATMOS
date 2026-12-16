// ivm-gc.c - cons pages and a mark-sweep GC (6502 profile), host soft heap
//
// #included by ivm.c (IVM_LISP + SOFT_HEAP, 16-bit ivmvar), before ivm_cons.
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
// - a cell's car GC_FREE (5) can be a number: it's not "free" then
// - an object only by its start (gc_ostart): a mark never lands in a body
//
// The soft heap has two ends. From the bottom: the image (strings, atoms),
// mem[], bss, then OBJECTS bumping up (soft_top). From the top: cons PAGES
// bumping down (soft_pg). They are never mixed, so
//   - a cons candidate is "a page" by range alone (GC_XOR checks it, too)
//   - an object candidate is "an object" by range alone: soft_gc_obj_lo ..
//     soft_top (the image's atoms are below: ignored)
//
// A PAGE: 256 bytes, 256 aligned. 60 cells, car cdr, at $0F + 4k, k = 0..59
// (so every cell address is ...11, the last at $FB)
//   $00        spare
//   $01        next page's number (0: none)
//   $02        free list head: the low byte of the first free cell (0: none)
//   $03        bump: cells 0..bump-1 have been handed out; the rest are
//              untouched (no page init needed)
//   $04-$0B    mark bits, cell k: byte $04 + k / 8, bit k % 8
//   $0C-$0E    spare
//   $FF        hi XOR GC_MAGIC (checked with GC_XOR)
// A free cell: car GC_FREE, cdr the next free cell (an address), 0: last.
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
//   cons:  range, lo >= $0F, [GC_XOR], index < bump, not marked,
//          car != FREE (SAFE only)
//   object: range, a start (gc_ostart), type bits, not marked
// Recursion on the car, a loop on the cdr, bounded (GC_DEPTH): too deep ->
// the child is left, gc_overflow set; then marked cells' children are
// re-marked until no new cell comes (gc_rescan).
//
// SWEEP: each page: the free list is rebuilt from the unmarked cells below
// the last marked one, bump lowered to just above it, marks cleared.
//
// ROOTS: gc_roots() in ivm.c (needs the VM's state).

#ifndef IVM_GC_C
#define IVM_GC_C

// THE PROFILE (6502: 2 byte words, 256 byte pages)
#define GC_PAGE    256
#define GC_NCELL   60
#define GC_CELL0   15
#define GC_H_NEXT  1
#define GC_H_FREE  2
#define GC_H_BUMP  3
#define GC_H_BITS  4
#define GC_H_XOR   0xFF
#define GC_FREE    0x0005       // never a live car: an odd word in the nil/t area
#define GC_MAGIC   ('G' ^ 'C')

#define GC_OHDR    5            // object header bytes before p
#define GC_OT_MASK 0x70
#define GC_OT_BITS 0x60
#define GC_K_FREE  0
#define GC_K_VEC   1
#define GC_K_RAW   2
#define GC_K_CLO   3

// GC_VERBOSE: each collection prints the heap's statistics (gc_stats)
// and its time, the run's end the GC's share (gc_summary).
// On by default for now, to see the GC work; -DGC_QUIET: off
#ifndef GC_QUIET
  #define GC_VERBOSE
  #include <time.h>
#endif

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
#define GC_MAXPAGE (SOFT_HEAP_MAX / GC_PAGE)  // the budget's top: the heap's pages
#ifndef GC_GROW
  #define GC_GROW 2
#endif

#ifndef GC_DEPTH
  #define GC_DEPTH 100          // marking recursion bound (the 6502: tsx; cpx)
#endif

typedef char gc_assert_word16[sizeof(ivmvar) == 2 ? 1 : -1];

#define GB(a) (soft_heap[(word)(a)])
static word gw(word a) { return (word)(soft_heap[a] | soft_heap[(word)(a + 1)] << 8); }
static void gsetw(word a, word v) {
  soft_heap[a] = (uchar)v;
  soft_heap[(word)(a + 1)] = (uchar)(v >> 8);
}

// state (gc_init). soft_pg, the lowest page's address (SOFT_HEAP_MAX: none): ivm.c
static word gc_first, gc_last, gc_cur;   // pages: addresses, 0 none
static word gc_npage, gc_budget; // pages made, may make (0: any)
static unsigned long gc_nalloc;  // conses since the last collection
static unsigned long gc_nwork;   // words the last mark looked at
static word gc_obj_lo;           // objects start here
static word gc_ohead, gc_ofree;  // newest object, a free one
static uchar gc_safe;            // a SAFE image: tagged values
static uchar gc_ostart[SOFT_HEAP_MAX / 32];  // objects' starts: a bit per 4 bytes
static word gc_ncollect;         // stats
static word gc_nfreed;           // cells freed by the last collection
static word gc_nlive;            // ... live
static word gc_depth, gc_nmarked;
static uchar gc_overflow;
static word gc_static_hi;        // roots: soft_heap [SOFT_BASE, gc_static_hi)
static word gc_anchor;           // the atoms' anchor (x 38 intern), 0: none
#ifdef GC_TRACE
static unsigned gc_trace = 1;
#endif
#ifdef GC_VERBOSE
static clock_t gc_t0;            // gc_init's (the run's start)
static clock_t gc_tgc;           // the collections' (mark, sweep)
static clock_t gc_tprint;        // the printing's: not counted
static clock_t gc_tmax;          // the longest collection
#endif

static void gc_roots(void);      // ivm.c

// gc_init: an empty heap.
//   safe  a SAFE image (tagged values)
static void gc_init(uchar safe) {
  soft_pg = SOFT_HEAP_MAX;
  gc_first = gc_last = gc_cur = 0;
  gc_ohead = gc_ofree = 0;
  gc_obj_lo = soft_top;
  gc_static_hi = soft_top;
  gc_anchor = 0;
  gc_safe = safe;
  memset(gc_ostart, 0, sizeof(gc_ostart));
  #ifdef GC_TRACE
  fprintf(stderr, "[GC init: safe=%u obj_lo=%u]\n", (unsigned)safe, (unsigned)soft_top);
  #endif
  gc_ncollect = 0;
  gc_npage = 0;
  gc_nalloc = 0;
  gc_budget = GC_START;
  #ifdef GC_VERBOSE
  gc_tgc = gc_tprint = gc_tmax = 0;
  gc_t0 = clock();
  #endif
}

// the next page (a new one): its address, 0: no room
static word gc_new_page(void) {
  word pg;

  if (gc_budget && gc_npage >= gc_budget) return 0;
  if (soft_pg < GC_PAGE || (word)(soft_pg - GC_PAGE) < soft_top) return 0;
  gc_npage++;
  pg = (word)(soft_pg - GC_PAGE);
  soft_pg = pg;
  memset(soft_heap + pg, 0, GC_PAGE);
  GB(pg + GC_H_XOR) = (uchar)((pg >> 8) ^ GC_MAGIC);
  if (gc_last) GB(gc_last + GC_H_NEXT) = (uchar)(pg >> 8);
  else gc_first = pg;
  gc_last = pg;
  return pg;
}

// a free cell's address, 0: none (from gc_cur on; a new page at the end)
static word gc_take(void) {
  word pg, cell, next;
  uchar b;

  for (;;) {
    if (!(pg = gc_cur)) {
      if (!(pg = gc_new_page())) return 0;
      gc_cur = pg;
    }
    if (GB(pg + GC_H_FREE)) {
      cell = (word)(pg | GB(pg + GC_H_FREE));
      next = gw((word)(cell + 2));
      GB(pg + GC_H_FREE) = (uchar)next;      // same page: the low byte, 0: last
      return cell;
    }
    if ((b = GB(pg + GC_H_BUMP)) < GC_NCELL) {
      GB(pg + GC_H_BUMP) = (uchar)(b + 1);
      return (word)(pg + GC_CELL0 + 4 * b);
    }
    gc_cur = (word)(GB(pg + GC_H_NEXT) << 8);
  }
}

// ---- marking --------------------------------------------------------------

static void mark_word(word w);

static void mark_child(word w) {
  if (!(w & 1)) return;
  if (gc_depth >= GC_DEPTH) { gc_overflow = 1; return; }
  gc_depth++;
  mark_word(w);
  gc_depth--;
}

// the cdr loop, the car by mark_child
static void mark_word(word w) {
  for (;;) {
    if (!(w & 1)) return;

    // a cons
    if ((w & 3) == 3) {
      word pg = (word)(w & ~0xFF), car;
      uchar lo = (uchar)w, k, bit;

      if (w < soft_pg || w >= SOFT_HEAP_MAX || lo < GC_CELL0) return;
      #ifdef GC_XOR
        if (GB(pg + GC_H_XOR) != (uchar)((w >> 8) ^ GC_MAGIC)) return;
      #endif
      k = (uchar)((lo - GC_CELL0) >> 2);
      if (k >= GB(pg + GC_H_BUMP)) return;
      bit = (uchar)(1 << (k & 7));
      if (GB(pg + GC_H_BITS + (k >> 3)) & bit) return;
      car = gw(w);
      if (gc_safe && car == GC_FREE) return;
      GB(pg + GC_H_BITS + (k >> 3)) |= bit;
      gc_nmarked++;
      mark_child(car);
      w = gw((word)(w + 2));
      continue;
    }

    // an object (an atom, static: below gc_obj_lo, is ignored)
    {
      uchar t, len;
      word i;

      if (w < (word)(gc_obj_lo + GC_OHDR) || w >= soft_top) return;
      if (!(gc_ostart[w >> 5] & (1 << ((w >> 2) & 7)))) return;
      t = GB(w - 1);
      if (!(t & 0x0F) || (t & 0x80)) return;
      len = GB(w - 3);
      GB(w - 1) = (uchar)(t | 0x80);
      gc_nmarked++;
      if ((t & 0x0F) != GC_K_RAW)
        for (i = 0; i < len; i++) mark_child(gw((word)(w + 2 * i)));
      return;
    }
  }
}

// children of everything marked, again (after an overflow)
static void gc_rescan(void) {
  word pg, p, i;
  uchar k, n;

  for (pg = gc_first; pg; pg = (word)(GB(pg + GC_H_NEXT) << 8))
    for (k = 0, n = GB(pg + GC_H_BUMP); k < n; k++)
      if (GB(pg + GC_H_BITS + (k >> 3)) & (1 << (k & 7))) {
        word c = (word)(pg + GC_CELL0 + 4 * k);
        mark_child(gw(c));
        mark_child(gw((word)(c + 2)));
      }
  for (p = gc_ohead; p; p = gw((word)(p - 5)))
    if ((GB(p - 1) & 0x80) && (GB(p - 1) & 0x0F) != GC_K_RAW && (GB(p - 1) & 0x0F))
      for (i = 0; i < GB(p - 3); i++) mark_child(gw((word)(p + 2 * i)));
}

// ---- sweep ----------------------------------------------------------------

static void gc_sweep(void) {
  word pg, p, head, cell;
  int k, last;

  gc_nfreed = gc_nlive = 0;

  for (pg = gc_first; pg; pg = (word)(GB(pg + GC_H_NEXT) << 8)) {
    last = -1;
    for (k = 0; k < GB(pg + GC_H_BUMP); k++)
      if (GB(pg + GC_H_BITS + (k >> 3)) & (1 << (k & 7))) { last = k; gc_nlive++; }

    // the free list from the unmarked cells below the last live one
    head = 0;
    for (k = last; k >= 0; k--) {
      if (GB(pg + GC_H_BITS + (k >> 3)) & (1 << (k & 7))) continue;
      cell = (word)(pg + GC_CELL0 + 4 * k);
      gsetw(cell, GC_FREE);
      gsetw((word)(cell + 2), head);
      head = cell;
      gc_nfreed++;
    }
    gc_nfreed = (word)(gc_nfreed + (GB(pg + GC_H_BUMP) - (last + 1)));
    GB(pg + GC_H_FREE) = (uchar)head;      // 0: none
    GB(pg + GC_H_BUMP) = (uchar)(last + 1);
    memset(soft_heap + pg + GC_H_BITS, 0, 8);
  }

  // objects: the marked stay, the unmarked go on the free list
  for (p = gc_ohead; p; p = gw((word)(p - 5))) {
    uchar t = GB(p - 1);

    if (t & 0x80) GB(p - 1) = (uchar)(t & 0x7F);
    else if (t & 0x0F) {
      GB(p - 1) = GC_OT_BITS;
      gsetw(p, gc_ofree);
      gc_ofree = p;
    }
  }
}

// mark all that's reachable. a, d: the values in flight (a cons's
// arguments), roots too
static void gc_mark(word a, word d) {
  word before;

  gc_nwork = 0;
  gc_depth = 0;
  gc_overflow = 0;
  gc_nmarked = 0;
  mark_word(a);
  mark_word(d);
  gc_roots();
  while (gc_overflow) {
    before = gc_nmarked;
    gc_overflow = 0;
    gc_rescan();
    if (gc_nmarked == before) break;
  }
  gc_nwork += 2ul * gc_nmarked;
}

// gc_stats: the heap's statistics, printed. After a mark (gc_mark),
// before the sweep: the marks stay.
//   title  the first line's: a collection's, or the out of memory's
//
// Not a SAFE image (conservative): the values aren't tagged, a number can
// look like a pointer, "live" is at most that many.
//
// Each line starts a new one ("\n[GC] ..."): ptest cuts the block out of
// a run's output, the line it split joined again
static void gc_stats(const char *title) {
  word pg, p, cell, npg = 0;
  unsigned long given = 0, live = 0, nfree = 0, fresh = 0;
  unsigned long nobj = 0, olive = 0, ofree = 0, owords = 0;
  uchar k, n;

  // the pages: handed out (bump), of them live (marked), on the free
  // list (walked: a car GC_FREE can be a number, not a SAFE image)
  for (pg = gc_first; pg; pg = (word)(GB(pg + GC_H_NEXT) << 8)) {
    npg++;
    n = GB(pg + GC_H_BUMP);
    given += n;
    fresh += GC_NCELL - n;
    for (k = 0; k < n; k++)
      if (GB(pg + GC_H_BITS + (k >> 3)) & (1 << (k & 7))) live++;
    for (cell = GB(pg + GC_H_FREE); cell; cell = GB(pg + cell + 2))
      nfree++;
  }

  // the objects: live (marked), free (on the free list), the rest garbage
  for (p = gc_ohead; p; p = gw((word)(p - 5))) {
    uchar t = GB(p - 1);

    nobj++;
    owords += GB(p - 3);
    if (t & 0x80) olive++;
    else if (!(t & 0x0F)) ofree++;
  }

  printf("\n[GC] %s, %s\n", title,
    gc_safe ? "SAFE" : "not SAFE: conservative, live at most");
  printf("[GC] conses:  %lu in %u pages: %lu handed out, %lu never\n",
    (unsigned long)npg * GC_NCELL, (unsigned)npg, given, fresh);
  printf("[GC]          handed out: %lu live, %lu garbage, %lu free\n",
    live, given - live - nfree, nfree);
  printf("[GC] objects: %lu (%lu words): %lu live, %lu garbage, %lu free\n",
    nobj, owords, olive, nobj - olive - ofree, ofree);
  printf("[GC] heap:    %u bytes: static %u, objects %u, pages %u, between %u\n",
    (unsigned)SOFT_HEAP_MAX, (unsigned)gc_obj_lo,
    (unsigned)(soft_top - gc_obj_lo), (unsigned)(SOFT_HEAP_MAX - soft_pg),
    (unsigned)(soft_pg - soft_top));
}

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

  if (!gc_ncollect) return;
  sprintf(what, "total:   %u collections,", (unsigned)gc_ncollect);
  printf("\n");
  gc_times(what);
  printf("[GC] pause:   %.3f ms the longest; pages %u, budget %u\n",
    GC_MS(gc_tmax), (unsigned)gc_npage, (unsigned)gc_budget);
}
#endif

// collect. a, d: as gc_mark
static void gc_collect(word a, word d) {
  #ifdef GC_VERBOSE
  clock_t t = clock(), p, one;
  char title[32];
  #endif

  gc_mark(a, d);

  // the statistics (their time not counted)
  #ifdef GC_VERBOSE
    p = clock();
    one = p - t;
    sprintf(title, "collection %u", (unsigned)(gc_ncollect + 1));
    gc_stats(title);
    t = clock();
    gc_tprint += t - p;
  #endif

  gc_sweep();
  gc_cur = gc_first;
  gc_ncollect++;

  // this one's time, the GC's so far
  #ifdef GC_VERBOSE
    p = clock();
    one += p - t;
    gc_tgc += one;
    if (one > gc_tmax) gc_tmax = one;
    sprintf(title, "time:    %.3f ms,", GC_MS(one));
    gc_times(title);
    gc_tprint += clock() - p;
  #endif

  #ifdef GC_TRACE
  if (gc_trace)
    fprintf(stderr, "[GC %u: %u live, %u freed, pages %u, objects to %u]\n",
      (unsigned)gc_ncollect, (unsigned)gc_nlive, (unsigned)gc_nfreed,
      (unsigned)((SOFT_HEAP_MAX - soft_pg) / GC_PAGE), (unsigned)soft_top);
  #endif
}

// gc_report: the heap's statistics, printed (out of memory). A mark, the
// counts, the marks cleared: nothing freed, nothing changed.
//   a, d   the values in flight, as gc_mark
static void gc_report(word a, word d) {
  word pg, p;
  char title[32];

  gc_mark(a, d);
  sprintf(title, "out of memory, %u collections", (unsigned)gc_ncollect);
  gc_stats(title);

  // the marks cleared
  for (pg = gc_first; pg; pg = (word)(GB(pg + GC_H_NEXT) << 8))
    memset(soft_heap + pg + GC_H_BITS, 0, 8);
  for (p = gc_ohead; p; p = gw((word)(p - 5)))
    GB(p - 1) = (uchar)(GB(p - 1) & 0x7F);
}

// ---- allocation -----------------------------------------------------------

// ivm_cons: (car . cdr), 0: no room. A collection when out
static ivmvar gc_cons(ivmvar a, ivmvar d) {
  word cell = gc_take();

  if (!cell) {
    gc_collect(a, d);

    // the budget grows: too few conses for the collection's cost
    if (gc_budget && gc_nalloc < (unsigned long)GC_K * gc_nwork &&
        gc_budget <= GC_MAXPAGE / GC_GROW)
      gc_budget = (word)(gc_budget * GC_GROW);
    gc_nalloc = 0;
    cell = gc_take();

    // none free: a page over the budget (no room: out of memory)
    if (!cell && gc_budget) {
      gc_budget = 0;
      cell = gc_take();
      gc_budget = gc_npage;
    }
  }
  if (!cell) return 0;
  gc_nalloc++;
  gsetw(cell, a);
  gsetw((word)(cell + 2), d);
  return cell;
}

// an object of len words (1..255), zeroed: p, 0: no room
static ivmvar gc_obj(uchar len, uchar kind) {
  word p, prev, base;
  int again;

  if (!len) return 0;
  for (again = 0; again < 2; again++) {

    // a free one of this len
    for (prev = 0, p = gc_ofree; p; prev = p, p = gw(p)) {
      if (GB(p - 3) != len) continue;
      if (prev) gsetw(prev, gw(p)); else gc_ofree = gw(p);
      GB(p - 1) = (uchar)(GC_OT_BITS | kind);
      memset(soft_heap + p, 0, 2u * len);
      return p;
    }

    // a new one, the top of the objects
    base = (word)((soft_top + 3) & ~3);
    if ((unsigned)base + GC_OHDR + 2u * len <= soft_pg) {
      p = (word)(base + GC_OHDR);
      memset(soft_heap + base, 0, GC_OHDR + 2u * len);
      gsetw(base, gc_ohead);
      GB(base + 2) = len;
      GB(base + 3) = (uchar)((p >> 8) ^ GC_MAGIC);
      GB(base + 4) = (uchar)(GC_OT_BITS | kind);
      gc_ohead = p;
      gc_ostart[p >> 5] |= (uchar)(1 << ((p >> 2) & 7));
      soft_top = (word)(p + 2 * len);
      return p;
    }

    // out: collect once, look again
    if (again) break;
    gc_collect(0, 0);
  }
  return 0;
}

#endif // IVM_GC_C
