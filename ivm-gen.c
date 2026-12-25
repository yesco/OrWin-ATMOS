// ivm-gen.c: emitter, constant, variables, and scopes mamager

#ifndef IVM_GEN_C
#define IVM_GEN_C

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

#ifndef UCHAR
  #define UCHAR
  typedef unsigned char uchar;
  typedef uint16_t      word;
#endif

// TIMING("name", clk): parse.c defines it (HOST); else no code
#ifndef TIMING
  #define TIMING(...)  ((void)0)
#endif

// opcode table: operand bytes / slots / jumps (all bytecode walkers)
#include "ivm-walk.c"
#include "ivm-blob.c"     // BlobHeader: what build_blob() writes

// BIN_BYTES: a 6502 build (cc65, oscar64): bin[] and slots are bytes, as
// in the image. Else (the host) words: see bcell, slot_t, cap_t
#if defined(__CC65__) || defined(OSCAR64)
  #define BIN_BYTES
#endif

// bcell: one cell of the compiler's bytecode bin[]
// - host: a word, a slot operand can be > 255 until gen_pack
// - cc65: a byte, as in the image (no gen_pack: slots are final)
//
// An op takes as many cells as it has bytes in the image: offsets,
// jumps and patches are the same in both.
#ifdef BIN_BYTES
  typedef uchar bcell;
  #define bin_oplen(p)    ivm_oplen(p)
  #define bin_jump(p, pc) ivm_jump(p, pc)
#else
  typedef word bcell;

// the bytes ivm_oplen / ivm_jump look at: an op's first 4 cells
// (its opcode, R's vector, :'s nn, \'s op, a rel: never a slot)
static const uchar *bin_head(const bcell *p) {
  static uchar b[4];
  uchar i;

  for (i = 0; i < 4; i++) b[i] = (uchar)p[i];
  return b;
}

// ivm_oplen of bin's cells: an inline string's length counted here
static word bin_oplen(const bcell *p) {
  word n;

  if (*p != '"') return ivm_oplen(bin_head(p));
  for (n = 1; p[n]; n++)
    ;
  return n + 1;
}

// ivm_jump of bin's cells
static word bin_jump(const bcell *p, word pc) {
  return ivm_jump(bin_head(p), pc);
}
#endif

// slot_t: a mem[] slot (a variable's, a const's) while compiling
// - host: a word, the slots spread out until gen_pack
// - cc65: a byte, as in the image
//
// SLOT_N: how many there can be (the size of tables by slot)
// SLOT_NONE: no slot
#ifdef BIN_BYTES
  typedef uchar slot_t;
  #define SLOT_N    256
  #define SLOT_NONE 0xff
#else
  typedef word slot_t;
  #define SLOT_N    4096
  #define SLOT_NONE 0xffff
#endif

// optional stats-counting hooks
// (tpi defines real ones; parse can stub)
extern void note_load(slot_t addr);
extern void note_store(slot_t addr);

// .ivm mark: "IV" + 2 bytes, the version (also C's __MC65__: hi lo)
#define IVM_MARK2     'M'
#define IVM_MARK3     0
#define IVM_VERSION   ((IVM_MARK2 << 8) | IVM_MARK3)

// --- limits (override before include if needed) ---
#ifndef MAX_BIN_LEN
  #define MAX_BIN_LEN   2048
#endif

#ifndef MAX_CONSTS
  #define MAX_CONSTS    128
#endif

#ifndef MAX_SLOTS
  #define MAX_SLOTS     256
#endif

// CONST_TOP: consts grow down from it while compiling (build_blob packs
// them after the vars). IMG_CONST_TOP: the image's, the highest a const
// can be there (IMM0 IMM1 above it)
#define IMG_CONST_TOP   253
#define CONST_NONE      ((slot_t)(CONST_TOP + 2))   // constidx: no consts
#ifndef CONST_TOP
  #ifdef BIN_BYTES
    #define CONST_TOP   IMG_CONST_TOP
  #else
    #define CONST_TOP   (SLOT_N - 3)
  #endif
#endif

#ifndef MAX_PARAMS
  #define MAX_PARAMS    6 // max arguments per function
#endif

// MAX_SYMBOLS: names, params of every function kept (about 3 a
// function). symi_t: a symbol's index where one is kept in a struct
// (parse.c rec, a struct's link in ret_slot), SYMI_NONE none
#ifdef BIN_BYTES
  typedef uchar symi_t;
  #define SYMI_NONE 0xff
  #ifndef MAX_SYMBOLS
    #define MAX_SYMBOLS 250
  #endif
#else
  typedef word symi_t;
  #define SYMI_NONE 0xffff
  #ifndef MAX_SYMBOLS
    #define MAX_SYMBOLS 4000
  #endif
#endif

// fail hook — tpi: #define IVM_GEN_FAIL(m) FAIL(m) before include
#ifndef IVM_GEN_FAIL
  #define IVM_GEN_FAIL(msg) do { \
    fprintf(stderr, "ivm-gen: %s\n", (msg)); \
    abort(); \
  } while (0)
#endif

// A `const int foo = 42;` is an alias of the const-pool slot (no storage of
// its own, nothing to initialise), so every write op naming it is an error:
// parse.c checks each statement's code (WRITES_VAR below, check_consts)

// ---------------------------------------------------------------------------
// Vectors / main
// ---------------------------------------------------------------------------

// MAX_VECTORS: functions while compiling (dead ones go before the image)
// - host: 255 (a uchar, 0xff: none). TODO: a word, as slot_t: more
//   functions while compiling (libraries), most dropped as unused
// - 6502: 64
// The image: 0..62 one byte calls, the rest IVM_CALLX nn (< IVM_XVEC).
// R T e f and a function as a value (#'f): 0..63 only (their 6 bits)
#ifndef MAX_VECTORS
  #ifdef BIN_BYTES
    #define MAX_VECTORS 64
  #else
    #define MAX_VECTORS 255
  #endif
#endif
#define VEC6 64            // R T e f #'f: their vector in 6 bits
// VEC6_CHECK: R T e f #'f name their vector in 6 bits (a 6502 build:
// all vectors are)
#ifdef BIN_BYTES
  #define VEC6_CHECK(v, msg)
#else
  #define VEC6_CHECK(v, msg) if ((v) >= VEC6) IVM_GEN_FAIL(msg)
#endif

// TODO: desribe special value 0xffff - what does it mean?
uint16_t vectors[MAX_VECTORS];

slot_t frame_base[MAX_VECTORS];
uchar frame_nparams[MAX_VECTORS]; // parameters of function v (set by params_end)
#ifdef SYMS
uchar frame_sz[MAX_VECTORS];      // .sym: frame size noted at alloc time
#endif
uchar nvector;

// recurse_vec — the shared tail-call proxy vector.
;;
// A vector like any other (frame_base/frame_nparams, packed/remapped
// the same way), but never actually called.
//
// 0xff: not yet needed by this program. See recurse_ensure().
//

// TODO: rewrite as less dense. sequence of ops? Pseudocode?

// vectors[recurse_vec] is 0xFFFF so it gets no code entry and
// build_blob/gen_* skip it. A self-tail call (T) or an R call (\v, see
// emit_self_tail/emit_recurse_call) stages its args here (\k, same
// arg_slot() as a normal call) instead of the live callee frame,
// since that frame may be the caller's own and a later arg may still
// need an earlier param's old value. op_T/op_R in ivm.c copy
// proxy -> real params (call_stage), then jump/call. One proxy,
// shared by every such call site in the program, sized for the worst
// case (MAX_PARAMS).
//
// Nested calls each stage on it: foo(a, foo(b, c)). R's save
// (emit_recurse_save) keeps the outer one's staged args, its return
// puts them back.
//
// Not an operand anywhere: it's one constant for the whole program,
// so it rides in the blob header (h.pvec) instead — see build_blob.
uchar recurse_vec;
void slot_past_proxy(uchar n);

// -O frame packing: frames of functions never active at the same time
// share cells. Callees are compiled before callers, so when a call is
// emitted the callee's fneed is final (recorded by emitop()):
//   fneed[v] = cells below v's frame = max over callees c of
//              fneed[c] + size(c),  size(c) = frame_base[c+1] - frame_base[c]

// Backtracking can only make it bigger (safe, just less packing).

uchar fneed[MAX_VECTORS];
// -O: a frame whose staged args stay live across another call (a
// straddle: f(x, g(y)), x staged in f's frame while g runs; f and g
// don't call each other, so packing would share their cells): its own
// cells, as the tail proxy's (parse.c call_check sets it)
uchar fexcl[MAX_VECTORS];
uchar fn_taken[MAX_VECTORS];  // 1 = its vector is used as a value (#'f): called by e / f
uchar fouter[MAX_VECTORS];    // a nested function's outer one, 0xff: none
uchar fregend[MAX_VECTORS];   // 1: a closure region ends at its frame (its
                              // size: this fp - the first's), -O keeps it
                              // after the region (exclusive, vector order)

// closures (parse.c clo_value): ivm.c's lisp ids
#define XY_CLOSURE 41      // x 41 d:     ACC = (ACC . block), d's region
#define XY_APPLY   42      // y 42 n f:   apply f: a closure, a vector
#define XY_RCALL   43      // y 43 n d:   call d's region, a fresh one
#define XY_CLOCOPY 44      // x 44 d:     as 41, a new block: a copy
#define Y_TAIL     0x80    // n: nn | tail | pv << 8
uchar apply_vec = 0xff;   // apply's own proxy frame (\l in l.bnf), 0xff: none yet
void gen_fn_taken(uchar v) {
  VEC6_CHECK(v, "a function as a value: one of the first 64");
  fn_taken[v] = 1;
}
uchar func_live[MAX_VECTORS]; // 1 = reachable from main (set by gen_drop_unused)
uchar cur_func;           // function being emitted (gen_func_entry), 0xff none
slot_t next_slot; // frames/locals bump (and all slots when !optimize)

// optimize==0: intermixed layout from 0 (as before); short L if slot<32
// optimize!=0: the same one bump, globals marked in glob_slot[]: after
//   gen_pack the REGISTER globals first (0..31), then the other globals,
//   then the frames (packed)
//
// IVM_OPT: -O  = include optimizer that does various things:
// - layout (frame packing)
// - gen_pack
// - gen_optimize
// 
// It's default and included on HOST builds using ./pc for compilation
// Using ./parse it's off

#if !defined(__CC65__) && !defined(IVM_NO_OPT) && !defined(IVM_OPT)
  #define IVM_OPT
#endif
#ifdef IVM_OPT
uchar optimize;
#else
#define optimize 0
#endif

// IVM_CSE: dead loads + gen_swap: on for host builds, off for cc65 unless
// -DIVM_CSE. The value numbering (vn_temp) is always on (-DIVM_NO_VN: off)
#if !defined(__CC65__) && !defined(IVM_NO_CSE) && !defined(IVM_CSE)
  #define IVM_CSE
#endif
uchar next_reg;   // REGISTER globals so far (32 at most)

// SLOT_RANGES: -O on the host, each kind of slot its own range while
// compiling, gen_pack packs them down (frames shared by the call graph):
//   0..31          REGISTER globals (next_reg)
//   SLOT_GLOB..    the other globals, statics (next_glob)
//   SLOT_FRAME..   frames, temps (next_slot)
//   ..CONST_TOP    consts, down
// Else (-O0, a 6502 build): one bump from 0, as in the image
#if defined(IVM_OPT) && !defined(BIN_BYTES)
  #define SLOT_RANGES
  #define SLOT_GLOB   32
  #define SLOT_FRAME  1024
slot_t next_glob;   // the next global (SLOT_RANGES)
#endif

#ifdef IVM_OPT
// -O: which slots are globals (statics too), and which of them REGISTER.
// gen_pack lays them out first, never shares them; a frame steps over
// one of them in its range
uchar glob_slot[SLOT_N / 8];
uchar reg_slot[SLOT_N / 8];
#define IS_GLOB(s) (glob_slot[(slot_t)(s) >> 3] & (1 << ((s) & 7)))
#define IS_REG(s)  (reg_slot[(slot_t)(s) >> 3] & (1 << ((s) & 7)))

void slot_mark(uchar *m, slot_t s) {
  m[s >> 3] |= (uchar)(1 << (s & 7));
}

// slots s..e-1 given back (a failed alt, an array's slot): not globals
void slot_unmark(slot_t s, slot_t e) {
  uchar b;
  for (; s < e; s++) {
    b = (uchar)~(1 << (s & 7));
    glob_slot[s >> 3] &= b;
    reg_slot[s >> 3] &= b;
  }
}
#endif
word main_offset;
static slot_t main_fp;  // a synthesized main's frame (no main_vec)
uchar main_vec;           // vector index of function "main", 0xff = none

// The current func_entry being compiled
uchar pending_func_entry; // 0xff = none

// Global initializers ("int g = 5;" at scope 0): nothing runs there, so
// their code is generated right away into ginit_code[], and copied to the
// start of main by gen_func_entry().
#ifndef MAX_GINIT
  #define MAX_GINIT 64
#endif
bcell ginit_code[MAX_GINIT * 2];   // same RAM as the old slot+src arrays
uchar ginit_len;
slot_t ginit_acc;  // const slot the init code leaves in ACC, SLOT_NONE none


void gen_func_entry(uchar v);
#ifndef IVM_NO_VN
word vn_label;   // last label (jump target) position: value numbering
uchar vn_alias;  // the code has &x: stores through pointers may hit mem[]
uchar vn_risk;   // a slot was kept over such a store while !vn_alias
#endif
uchar *build_blob(int *out_len);

// ---------------------------------------------------------------------------
// Bytecode buffer
// ---------------------------------------------------------------------------
#ifdef BIN_BYTES
uchar bin[MAX_BIN_LEN];
#else
bcell bin[MAX_BIN_LEN + 3];   // + 3: bin_head reads an op's 4 cells
#endif
int bin_ptr = 0;

// ACC mirror: which mem slot ACC currently holds (-1 = none/unknown)
slot_t acc_slot;
uchar acc_valid;

void acc_invalidate(void) {
  acc_valid = 0;
  acc_slot = SLOT_NONE;
}

void acc_set_slot(slot_t slot) {
  acc_slot = slot;
  acc_valid = 1;
}

#ifdef BIN_BYTES
  #define bin_bytes(n) (bin)
#else
// bin_big: cells bin_bytes found > 255 (slots not yet packed)
word bin_big;

// bin's first n cells as image bytes, for what reads bytes: the blob,
// a compile time call, the listings
//
// Returns: a copy, kept till the next call (on cc65: bin itself).
uchar *bin_bytes(word n) {
  static uchar *b;
  static word cap;
  word i;

  if (n + 1 > cap) {
    cap = (word)(n + 256);
    b = (uchar *)realloc(b, cap);
    if (!b) IVM_GEN_FAIL("out of memory (bin bytes)");
  }
  bin_big = 0;
  for (i = 0; i < n; i++) {
    if (bin[i] > 255) bin_big++;
    b[i] = (uchar)bin[i];
  }
  return b;
}
#endif

void emit(bcell c) {
  if (pending_func_entry != 0xff) {
    uchar v = pending_func_entry;
    pending_func_entry = 0xff; // clear first — gen may emit
    gen_func_entry(v);
  }

  if (bin_ptr >= MAX_BIN_LEN - 1)
    IVM_GEN_FAIL("bytecode buffer overflow");

  bin[bin_ptr++] = c;
}

#ifdef IVM_OPT
#define IS_PROXY(v) ((v) == recurse_vec || (v) == apply_vec)

// s is a proxy's cell (tail, apply): its own band, in no frame
static uchar in_proxy(slot_t s) {
  uchar k, v;
  for (k = 0; k < 2; k++) {
    v = k ? apply_vec : recurse_vec;
    if (v != 0xff && s >= frame_base[v] && s < frame_base[v] + 4 + MAX_PARAMS)
      return 1;
  }
  return 0;
}

// frame_trim: a frame's end e, less what isn't its own at the end
//   b  the frame's base
//   e  its end so far (the next frame's base, or next_slot)
//
// Off the end:
// - globals (declared between two functions)
// - a proxy with nothing of the frame after it: its own band
//
// A proxy with the frame's cells after it stays the frame's (as at
// -O0: an R save copies it with them).
slot_t frame_trim(slot_t b, slot_t e) {
  uchar k, p, more = 1;

  while (more) {
    more = 0;
    while (e > b && IS_GLOB(e - 1)) e--;
    for (k = 0; k < 2; k++) {
      p = k ? apply_vec : recurse_vec;
      if (p != 0xff && frame_base[p] >= b && frame_base[p] < e &&
          frame_base[p] + 4 + MAX_PARAMS >= e) {
        e = frame_base[p];
        more = 1;
      }
    }
  }
  return e;
}

// frame v's end: the next frame's base (the last one next_slot),
// trimmed. A proxy: just its 4 + MAX_PARAMS cells.
static slot_t frame_end(uchar v) {
  uchar w = (uchar)(v + 1);
  slot_t e;

  if (IS_PROXY(v)) return (slot_t)(frame_base[v] + 4 + MAX_PARAMS);
  while (w < nvector && IS_PROXY(w)) w++;
  e = (w < nvector) ? frame_base[w] : next_slot;
  return frame_trim(frame_base[v], e);
}
#else
  #define frame_end(v) frame_base[(v) + 1]
#endif

// -O: a call to c, its frame goes below ours (see fneed)
static void fneed_call(uchar c) {
  word n;

  if (cur_func < nvector && c < cur_func) {
    n = fneed[c] + frame_end(c) - frame_base[c];
    if (n > fneed[cur_func]) fneed[cur_func] = (uchar)n;
  }
}

// a call of vector v: 0xC0 + v, past 62 IVM_CALLX v (ivm-blob.c)
// (the compaction makes it one byte when v drops below 63)
//
// A 6502 build: vectors 0..62 only (func_begin; 63: a proxy, never
// called), one byte calls
void emitop(uchar op);
// CALL_V(op, a): the same, op = *a already loaded
#ifdef BIN_BYTES
  #define emit_call(v) emitop((uchar)(0xC0 | (v)))
  #define CALL_VEC(a)  ((uchar)(*(a) & 0x3f))
  #define CALL_V(op, a) ((uchar)((op) & 0x3f))
#else
  #define CALL_V(op, a) CALL_VEC(a)
void emit_call(uchar v) {
  if (v < IVM_CALLX - 0xC0) { emitop((uchar)(0xC0 | v)); return; }
  emit(IVM_CALLX);
  emit(v);
  fneed_call(v);
}

// the vector the call op at a calls (0xC0..0xFF)
#define CALL_VEC(a) (*(a) == IVM_CALLX ? (uchar)(a)[1] : (uchar)(*(a) & 0x3f))
#endif

void emitop(uchar op) {
  emit(op);
  if (op >= 0xC0) fneed_call(op & 0x3f);

  if (op == '0' || op == '9' || op == '~' || op == '?' || op == 'G' || op == 'B' || op == '_')
    acc_invalidate();
}

// Ops whose FIRST operand is a variable slot that the VM modifies
// (ivm.c run_ivm):
//   S  mem[v] = acc          Z  mem[v] = 0
//   C  mem[dst] = mem[src]   (only dst, the 1st operand, is written)
//   I  ++mem[v]              J  --mem[v]
//   U  mem[v1] += mem[v2]    (only v1, the 1st operand, is written)
//   M  mem[v] = alloc(acc)   F  free(mem[v]); mem[v] = 0
//   s  mem[v] = acc & 0xff
//   '  *mem[v]++ read        ,  *mem[v]++ = acc   (pointer var is advanced)
//   i j H  ++ -- += 2 (byte, byte, word)
// The loop op n increments the variable of its t / u (no slot operand of
// its own: its init, C / Z / S, is the write the checks see).
// NOT writes to the variable: + - * / % & | ^ { } [ ] < = > L l @ r W
// t u (read it: ACC op mem[v], { } too), and ! w ) (write THROUGH the
// pointer in the var, var itself unchanged).
#define WRITES_VAR(op) ((op) && strchr("SZYCIJUMFs',ijHk", (op)))

void emitop2(uchar op, slot_t arg) {
  // !optimize: short L for slots 0..31; optimize: always long (phase-1 "stupid")
  if (op == 'L' && arg < 32 && !optimize)
    emit(arg); // one byte short-code
  else {
    emitop(op);
    emit(arg);
  }

  // update acc and stats
  if (op == 'S' || op == 'L' || op == 'U') {

    acc_set_slot(arg);
    if (op == 'L') note_load(arg);
    if (op == 'S') note_store(arg);

  } else if (strchr("+-*/%&|^IJ[]{}MF@", op))

    acc_invalidate();

}

// ---------------------------------------------------------------------------
// Constants — grow downward from CONST_TOP (253,252,…)
//
// Two kinds of pool entries:
//   - integer literals (not relocated)
//   - data offsets for string literals (relocated at load: base + data + off)
//
// Packing order in the blob const section:
//   [reloc_off_1, reloc_off_2, ..., 0, int_1, int_2, ...]
// The 0 terminator separates relocatable pointer consts from plain ints.
// Slot addresses (CONST_TOP - i) stay stable for bytecode; only the *packed*
// order for the blob puts reloc entries first.
// ---------------------------------------------------------------------------
// A const's kind (const_is_reloc), the compiler's only: build_blob
// makes them offsets, the .ivm has none. All but CK_INT are relocated
#define CK_INT    0   // an integer
#define CK_LIT    1   // a literal in the data: shared by its text (add_string)
#define CK_MUT    2   // M: mutable data, its own (an array's "text", an atom)
#define CK_BSS    3   // the bss's bytes (static :char arrays)
#define CK_BSSW   4   // the bss's words (word arrays, structs)
#define CK_DATAW  5   // the data's words (-O: word \: arrays)

uint16_t const_pool    [MAX_CONSTS];
uchar    const_is_reloc[MAX_CONSTS]; // its kind: CK_INT .. CK_DATAW
uchar    nconst = 0;
slot_t   constidx = CONST_NONE; // lowest const slot
uchar    nreloc_const = 0; // how many reloc entries (for pack)

// String / data pool (appended to blob at h.data)
#ifndef MAX_DATA
  #define MAX_DATA 2048
#endif

uchar data_pool[MAX_DATA];
word  data_len = 0;

// -O: the data's word \: arrays, after the rest (strings, :char arrays,
// atoms): from the header's dataw, the GC scans them by slot, nothing
// before (the atoms by their chain). Their consts CK_DATAW. Without -O
// (./parse: no IVM_OPT) all in data_pool, dataw the data's start
#ifdef IVM_OPT
uchar data_wpool[MAX_DATA];
word  data_wlen = 0;
#endif
word  blob_flags;     // the blob header's flags (ivm-blob.c BLOB_SAFE ...)

// Static arrays (bss): zeroed memory the loader sets aside after the
// blob's end; never in the file. Their consts are reloc words: blob
// offset len + off, so a loader finds them as words >= len.
//
// Two areas (-O), the GC scans only the second:
// - the bytes: :char arrays (no values), CK_BSS, from the bss's start
// - the words: word arrays, structs, CK_BSSW, from bss_words_at()
//
// The header's bssw: where the words start (the GC's static range).
// One more CK_BSSW const marks the end: the largest, the loader's bss
// size.
//
// -Ow: arrays of 256 bytes or more page aligned (and the words' area:
// their offsets in it stay so). Else even: the .ivm small, a loader
// may align
word  bss_len = 0;                // the bytes' area
word  bss_wlen = 0;               // the words' area
uchar bss_wpage = 0;              // 1: a word array page aligned
slot_t bss_end_slot = 0;          // the end marker's const slot, 0 none
#ifdef IVM_OPT
uchar align_words;                // -Ow
#else
#define align_words 0
#endif

// cap_t: a capture (parse.c \1..\9, a rule's result): a slot and
// its type, the type char above the slot
// - host: 32 bits, the type << 16 (a slot_t is a word)
// - cc65: a word, the type << 8
//
// Type chars:
//   'c' char   'w' word   'C' char*   'W' word*   'P' struct*
//   (P: no pointer arithmetic, see c.bnf rule b)
// Pointer is uppercase (bit 5 of the type char clear).
#ifdef BIN_BYTES
  typedef word cap_t;
  #define CAP_SHIFT 8
#else
  typedef uint32_t cap_t;
  #define CAP_SHIFT 16
#endif
#define TY_OF(c)    ((cap_t)(uchar)(c) << CAP_SHIFT)
#define TY_WORD     TY_OF('w')
#define TY_CHAR     TY_OF('c')
#define TY_WORD_PTR TY_OF('W')
#define TY_CHAR_PTR TY_OF('C')

#define CAP_SLOT(w)   ((slot_t)(w))
#define CAP_TYPE(w)   ((w) & ~(cap_t)(slot_t)~0)
#define CAP_TCHAR(w)  ((uchar)((w) >> CAP_SHIFT))
#define CAP_IS_PTR(w) ((CAP_TCHAR(w) & 0x20) == 0)
#define MAKE_CAP(slot, ty) ((cap_t)(slot_t)(slot) | (cap_t)(ty))

#ifndef __CC65__
uchar slots_show;               // parse.x -s: slots_dump before gen_pack
void slots_dump(void);
#endif

// the compile summary (parse.c): slots before the pack, the globals
// (-O: gen_pack's count, else 0xff: not told apart)
slot_t sum_slots;
uchar sum_glob = 0xff;

slot_t add_const_raw(unsigned int v, uchar reloc) {
  uchar i;
  slot_t addr;

  // dedup by value: an integer, M data (an atom: the same offset, the
  // same symbol; an array's offset comes once). A literal by its text:
  // add_string
  if (reloc == CK_INT || reloc == CK_MUT) {
    for (i = 0; i < (uchar)nconst; i++)
      if (const_is_reloc[i] == reloc && const_pool[i] == v)
        return (slot_t)(CONST_TOP - i);
  }

  if (nconst >= MAX_CONSTS)
    IVM_GEN_FAIL("constant pool full");
  // collide with real low-slot high-water (next_slot)
  if ((slot_t)(CONST_TOP - nconst) < next_slot) {
    #ifndef __CC65__
    fprintf(stderr, "%%slots %u + consts %u > %u\n",
            (unsigned)next_slot, (unsigned)nconst + 1, CONST_TOP + 1);
    slots_dump();
    #endif
    IVM_GEN_FAIL("constants collided with frames");
  }

  // save value
  const_pool[nconst] = (uint16_t)v;
  const_is_reloc[nconst] = reloc;
  if (reloc) nreloc_const++;

  // give mem index
  addr = (slot_t)(CONST_TOP - nconst);
  nconst++;
  constidx = addr;

  return addr;
}

// next_slot must stay below the constants: they grow down from
// CONST_TOP, frames and temps up. add_const_raw checks a new const, this
// a slot (-O lays out every frame one after another before gen_pack:
// a slot over a const's would be taken for it)
void slot_check(void) {
  if (next_slot > (slot_t)(CONST_TOP + 1 - nconst)) {
    #ifndef __CC65__
    fprintf(stderr, "%%slots %u + consts %u > %u\n",
            (unsigned)next_slot, (unsigned)nconst, CONST_TOP + 1);
    slots_dump();
    #endif
    IVM_GEN_FAIL("constants collided with frames");
  }
}

slot_t add_const(unsigned int v) {
  return add_const_raw(v, CK_INT);
}

// Append one byte to data_pool. Returns 0 if full.
void data_putc(char c) {
  if (data_len >= MAX_DATA)
    IVM_GEN_FAIL("data pool full");
  data_pool[data_len++] = c;
}

// Append n bytes; returns the offset of the first (or FAIL if full).
// One call, not a data_putc loop at each user: the compiler's code
// small (it runs on the 6502 too). Not for \s: match_str writes each
// char as it's read, no buffer (c38131a: its 128 B static buffer and
// the copy here gone; no length limit). Host only: its user, l.bnf's
// atoms (parse.c BNF_TEXT)
#ifndef BIN_BYTES
word data_append(const uchar *bytes, word n) {
  word off = data_len;

  if (data_len + n > MAX_DATA)
    IVM_GEN_FAIL("data pool full");
  memcpy(data_pool + data_len, bytes, n);
  data_len = (word)(data_len + n);
  return off;
}
#endif // BIN_BYTES

// Start a string in the data pool.
// Returns offset where the string will begin.
#ifndef BIN_BYTES
static word data_pad_from;   // data_len before its pad (add_string)
#endif

word data_string_start(void) {
  // Pad so offset 0 is never a string (0 ends the reloc walk).
  // A string starts even: an odd address is a lisp object (xxx1)
#ifndef BIN_BYTES
  data_pad_from = data_len;
#endif
  if (data_len == 0) data_putc(0);
  if (data_len & 1) data_putc(0);
  return data_len;
}

// a const at data offset off, M: mutable, its own (an array, an atom)
slot_t add_data_reloc(word off) {
  return add_const_raw((unsigned int)off, CK_MUT);
}

// add_string: the literal just written at off (to data_len, its 0
// included): its const. The same text as an earlier literal (CK_LIT):
// that one's const, this copy given back, its pad too (C: writing a
// literal is undefined; sql, Pascal: constants). Not one with a 0
// inside (strcmp stops there: parse.c's match_str, add_data_reloc).
// Host only, an optimization: the 6502's compiler (BIN_BYTES) keeps
// each copy (its code small)
#ifndef BIN_BYTES
slot_t add_string(word off) {
  char *s = (char *)data_pool + off;
  uchar i;

  for (i = 0; i < (uchar)nconst; i++)
    if (const_is_reloc[i] == CK_LIT &&
        !strcmp((char *)data_pool + const_pool[i], s)) {
      data_len = data_pad_from;
      return (slot_t)(CONST_TOP - i);
    }
  return add_const_raw(off, CK_LIT);
}
#else
#define add_string(off) add_const_raw((unsigned int)(off), CK_LIT)
#endif

// The data's words (word \: arrays): -O their own pool, else
// data_pool's (as data_putc, data_string_start, add_data_reloc)
#ifdef IVM_OPT
void data_wputc(char c) {
  if (!optimize) { data_putc(c); return; }
  if (data_wlen >= MAX_DATA)
    IVM_GEN_FAIL("data pool full");
  data_wpool[data_wlen++] = c;
}

// an array starts even (a slot)
word data_wstart(void) {
  if (!optimize) return data_string_start();
  if (data_wlen & 1) data_wputc(0);
  return data_wlen;
}

// its end: the next byte's offset
word data_wend(void) {
  return optimize ? data_wlen : data_len;
}

slot_t add_words_reloc(word off) {
  return add_const_raw((unsigned int)off, (uchar)(optimize ? CK_DATAW : CK_MUT));
}

// where the words start in the data section: past data_pool, even.
// Words at 0: a pad word first (0 ends the reloc walk); no words: the
// data's end (dataw past it: the GC's gcr2n would wrap)
word data_words_at(void) {
  return data_len || !data_wlen ? (word)((data_len + 1) & ~1u) : 2;
}

// the data section's size: data_pool, then the words
word data_size(void) {
  return data_wlen ? (word)(data_words_at() + data_wlen) : data_len;
}
#else
#define data_wputc         data_putc
#define data_wstart        data_string_start
#define data_wend()        data_len
#define add_words_reloc    add_data_reloc
#define data_size()        data_len
#endif

// The bss's word area: after the bytes, even. A page when one of its
// arrays is page aligned (their offsets in it stay so)
word bss_words_at(void) {
  return bss_wpage ? (word)((bss_len + 255) & ~255u) : (word)((bss_len + 1) & ~1u);
}

// A static array of n bytes: its const slot (the address after loading).
// Even; -Ow: 256 bytes or more page aligned (the loader aligns the bss)
//   bytes  1: a :char array (the bytes' area), 0: words
//
// -O only: else all in the words' area (bssw the bss's start: the GC
// scans all of it). Off in ./parse (no IVM_OPT)
slot_t add_bss_array(word n, uchar bytes) {
  word *len;
  word off;
  uchar page = align_words && n >= 256;

  // the area
  if (!optimize) bytes = 0;
  len = bytes ? &bss_len : &bss_wlen;

  // the end marker, with the first array
  data_string_start();                       // no 0 offset (0 ends reloc)
  if (!bss_end_slot) bss_end_slot = add_const_raw(0, CK_BSSW);

  // its place in its area
  off = page ? (word)((*len + 255) & ~255u) : (word)((*len + 1) & ~1u);
  if (page && !bytes) bss_wpage = 1;
  *len = (word)(off + n);
  const_pool[CONST_TOP - bss_end_slot] = bss_wlen;
  return add_const_raw(off, (uchar)(bytes ? CK_BSS : CK_BSSW));
}

#define isconst(a) ((slot_t)(a) >= constidx && (slot_t)(a) <= CONST_TOP)
#define const_val(a) (const_pool[CONST_TOP - (slot_t)(a)])

// gen_pool_rewind: the data and the consts added since a mark (data_len,
// nconst then) given back: a failed alt's strings, consts (parse.c
// pool_rewind). ACC's mirror dropped if it held one of them.
// Returns 0, nothing given back, if the bss's end marker is one of them
// (the arrays' sizes stay counted)
uchar gen_pool_rewind(word data, uchar nc) {
  uchar i;

  if (bss_end_slot && bss_end_slot <= (slot_t)(CONST_TOP - nc))
    return 0;
  if (nconst > nc) {
    if (acc_valid && isconst(acc_slot) && acc_slot <= (slot_t)(CONST_TOP - nc))
      acc_invalidate();
    for (i = nc; i < nconst; i++)
      if (const_is_reloc[i]) nreloc_const--;
    nconst = nc;
    constidx = nconst ? (slot_t)(CONST_TOP + 1 - nconst) : CONST_NONE;
  }
  if (data_len > data) data_len = data;
  return 1;
}

// 0 and 1 are special as '0' '1' byte code can generate
#define IMM0 ((slot_t)(CONST_TOP + 1))     // (CONST_NONE: IMM1, no const)
#define IMM1 ((slot_t)(CONST_TOP + 2))

int is_lit(slot_t a) {
  return a == IMM0 || a == IMM1 || isconst(a);
}

unsigned int lit_val(slot_t a) {
  if (a == IMM0) return 0;
  if (a == IMM1) return (unsigned int)-1;
  return const_val(a);
}

slot_t as_addr(slot_t a) {
  if (a == IMM0) return add_const(0);
  if (a == IMM1) return add_const((unsigned int)-1);
  return a;
}

slot_t lit_addr(unsigned int v) {
  // Real const-pool entry for every value, including 0.
  // (IMM0/IMM1 remain available as optional one-byte encodings later.)
  if (v == (unsigned int)-1) return IMM1;
  return add_const(v);
}

// ---------------------------------------------------------------------------
// Symbols and scopes — shared by tpi.c and parse.c
//
// Allocated on demand (grows SYM_GROW at a time), names are malloc'd at their
// exact length, so nothing is reserved for symbols that don't exist.
//
//   VAR   address = slot
//   FUNC  address = vector index, ret_addr_slot = frame base,
//         ret_slot = return value cell (parameters: see func_begin)
//
// scope: depth the name lives in; scope_leave() drops everything declared at
// the depth being left (names are appended, so those are the newest ones).
// sym_truncate() drops back to an earlier count (parse.c backtracking).
//
// Pointers from sym_add() stay valid only until the next sym_add(): keep the
// index (nsym-1) and use &syms[idx] again afterwards.
// ---------------------------------------------------------------------------
#define SYM_ANY   0xff

// TODO: why can't this just be 0?

#define SYM_NONE  0xffff
#define SYM_GROW  16

//#define SYM_GROW  250

// SYM_HIDDEN: a VAR declared by \`- not seen yet (sym_find looks for
// SYM_VAR), \`= makes it one (parse.c decl_show)
typedef enum { SYM_VAR, SYM_FUNC, SYM_STRUCT, SYM_HIDDEN } SymbolType;

// ~15 bytes + name; shrink later if needed (pack flags into vtype etc.)
typedef struct {
  char *name;          // malloc'd
  slot_t address;      // VAR: slot   FUNC: vector index

  // FUNC layout helpers (also frame_base[vec] in the blob)
  slot_t ret_slot;
  slot_t ret_addr_slot; // FUNC: frame base

  // is_ptr: prefer TY_PTR in typed captures; kept here for sym_find/decl
  uchar is_ptr;        // 1 if pointer type (still one cell)
  uchar is_const;      // 1 = const / #define, no stores allowed
  uchar vtype;         // TY_WORD ('w') or TY_CHAR ('c') — element type
  word  nelem;         // static array: element count (its size: nelem *
                       // (vtype 'c' ? 1 : 2)); address: a const slot. 0 none

  uchar scope;         // scope depth it was declared in

  // type + pidx: could pack (pidx>0 => param; type==FUNC => function)
  SymbolType type;
  uchar pidx;          // parameter number + 1 (0 = not a parameter)

  // FUNC: parameter count is frame_nparams[vector], their slots follow
  // from frame_base[] (func_begin / param_add / params_end / arg_slot)

#ifdef SYMS
  uchar func;          // a local: its function (vector), 0xff none (-v)
#endif
} Symbol;

Symbol *syms;          // grows on demand
word nsym;
uchar scope_depth;
word func_sym;         // FUNC symbol of the function being declared (\f)

// nested functions (parse.c nest_enter): the outermost one's FUNC
// symbol. Its names (params, locals) are seen in the nested ones
word func_top;
uchar func_nest;       // how deep: 0 a top level function
static word sym_cap;

Symbol *sym_add(const char *name, SymbolType type, slot_t address) {
  Symbol *s;
  char *nm;
  word n;

  if (nsym >= MAX_SYMBOLS) IVM_GEN_FAIL("symbol table full");

  if (nsym >= sym_cap) {
    Symbol *ns = (Symbol *)realloc(syms, (sym_cap + SYM_GROW) * sizeof(Symbol));

    if (!ns) IVM_GEN_FAIL("out of memory (symbols)");
    syms = ns;
    sym_cap = sym_cap + SYM_GROW;
  }

  n = (word)(strlen(name) + 1);
  nm = (char *)malloc(n);
  if (!nm) IVM_GEN_FAIL("out of memory (symbol name)");

  memcpy(nm, name, n);

  s = &syms[nsym++];
  s->name = nm;
  s->type = type;
  s->address = address;
  s->ret_slot = SLOT_NONE;
  s->ret_addr_slot = SLOT_NONE;
  s->is_ptr = 0;
  s->is_const = 0;     // was never set: realloc() garbage made random "const"
  s->vtype = 'w';
  s->scope = scope_depth;
  s->pidx = 0;
  s->nelem = 0;
#ifdef SYMS
  s->func = 0xff;
#endif

  return s;
}

// innermost declaration wins. type: SYM_VAR, SYM_FUNC or SYM_ANY.
// local=1: only names declared in the current scope. SYM_NONE if not found.
// The params of an earlier function (kept by scope_leave): jumped over,
// only those after func_top (the current function's, or the outermost
// one's when nested) are in scope
word sym_find(const char *name, uchar type, uchar local) {
  word i;
  Symbol *s;

  for (i = nsym; i > 0; i--) {
    s = &syms[i - 1];
    if (s->scope > scope_depth || (s->scope && i <= func_top)) continue;
    if (local && s->scope != scope_depth) continue;
    if ((type == SYM_ANY || s->type == type) && strcmp(s->name, name) == 0)
      return (word)(i - 1);
  }

  return SYM_NONE;
}

// the FUNC symbol of vector v
word sym_func(uchar v) {
  word i;
  Symbol *s = syms + nsym;

  for (i = nsym; i > 0; i--)
    if ((--s)->type == SYM_FUNC && s->address == v)
      return (word)(i - 1);

  return SYM_NONE;
}

#ifndef __CC65__
// slots_dump: where the slots went, before gen_pack (parse.x -s, and on
// "constants collided with frames"):
// - the frames, from slot 0 up: each function's (its header, params,
//   locals, temps), at -O0 end to end (no pack), a gap: globals
// - the constants, from CONST_TOP down: a number (SAFE: n << 1), a
//   string, a symbol (a Lisp atom, xxx01), an array (bss)
void slots_dump(void) {
  uchar v, w, k, done[MAX_VECTORS];
  slot_t b, e;
  word i, n, at = 0;
  const char *name;

  memset(done, 0, sizeof(done));
  fprintf(stderr, "--- slots: %u frames and globals, %u consts, of %u ---\n",
          (unsigned)next_slot, (unsigned)nconst, CONST_TOP + 1);
  for (k = 0; k < nvector; k++) {

    // the next frame up
    for (w = 0xff, v = 0; v < nvector; v++)
      if (!done[v] && (w == 0xff || frame_base[v] < frame_base[w])) w = v;
    done[w] = 1;
    b = frame_base[w];

    // its end: the next frame's base, the last one next_slot
    for (e = next_slot, v = 0; v < nvector; v++)
      if (frame_base[v] > b && frame_base[v] < e) e = frame_base[v];
#ifdef IVM_OPT
    while (e > b && IS_GLOB(e - 1)) e--;          // -O: globals after it
    if (IS_PROXY(w)) e = (slot_t)(b + 4 + MAX_PARAMS);
#endif

    if (b > at)
      fprintf(stderr, "  %3u..%3u %3u  (globals, or locals after a proxy)\n",
              (unsigned)at, (unsigned)(b - 1), (unsigned)(b - at));
    if (w == recurse_vec) name = "(the tail proxy)";
    else if (w == apply_vec) name = "(the apply proxy)";
    else name = (i = sym_func(w)) != SYM_NONE ? syms[i].name : "?";
    fprintf(stderr, "  %3u..%3u %3u  %s (%u params)\n", (unsigned)b,
            (unsigned)(e - 1), (unsigned)(e - b), *name ? name : "(lambda)",
            (unsigned)frame_nparams[w]);
    at = e;
  }
  if (next_slot > at)
    fprintf(stderr, "  %3u..%3u %3u  (globals)\n", (unsigned)at,
            (unsigned)(next_slot - 1), (unsigned)(next_slot - at));

  for (i = 0; i < nconst; i++) {
    n = const_pool[i];
    fprintf(stderr, "  %3u const  ", (unsigned)(CONST_TOP - i));
    if (const_is_reloc[i] == CK_BSS)
      fprintf(stderr, "an array (bss +%u)\n", (unsigned)n);
    else if (const_is_reloc[i] == CK_BSSW)
      fprintf(stderr, "an array (bss words +%u)\n", (unsigned)n);
    else if (const_is_reloc[i] == CK_DATAW)
      fprintf(stderr, "an array (data words +%u)\n", (unsigned)n);
    else if (const_is_reloc[i] && (n & 1) && n + 5 < data_len &&
             data_pool[n + 3] < 128)
      fprintf(stderr, "'%s\n", data_pool[n + 4] ? (char *)data_pool + n + 4
                                                : "(the anchor: intern oblist)");
    else if (const_is_reloc[i])
      fprintf(stderr, "\"%.30s\"\n", (char *)data_pool + n);
    else if ((blob_flags & 1) && !(n & 1))
      fprintf(stderr, "%u (%u)\n", (unsigned)(n >> 1), (unsigned)n);
    else
      fprintf(stderr, "%u\n", (unsigned)n);
  }
}
#endif


// drop symbols declared after the first n
void sym_truncate(word n) {
  while (nsym > n) {
    nsym--;
    free(syms[nsym].name);
    syms[nsym].name = NULL;
  }
}

void sym_reset(void) {
  sym_truncate(0);
  scope_depth = 0;
}

void sym_free(void) {
  sym_reset();
  free(syms);
  syms = NULL;
  sym_cap = 0;
}

void scope_enter(void) {
  if (scope_depth < 255) scope_depth++;
}

#ifdef SYMS
// locals and params at their scope's end: kept for the .sym (remapped
// with the live symbols)
#define MAX_DEAD 256
static Symbol sym_dead[MAX_DEAD];
static word nsym_dead;
#endif

// the params stay (sym_find jumps over them): right after their function,
// in order, for a struct's members (\m)
void scope_leave(void) {
  if (scope_depth == 0) return;

  while (nsym > 0 && syms[nsym - 1].scope >= scope_depth &&
         !syms[nsym - 1].pidx) {
    nsym--;
    #ifdef SYMS
      if (nsym_dead < MAX_DEAD) {
        sym_dead[nsym_dead++] = syms[nsym];
        syms[nsym].name = NULL;        // the copy has it now
      }
    #endif
    free(syms[nsym].name);
    syms[nsym].name = NULL;
  }
  scope_depth--;
}

// ---------------------------------------------------------------------------
// Functions: frame + vector + symbols, all in one place (\f \p \r \k)
//
// Frame of function v at base = frame_base[v]:
//   base+0 ret addr, +1 ret value (the function name), +2 prev fp,
//   +3 last param (the call leaves it in ACC, JSR stores it there),
//   +4.. the other params in order, then locals.
// Params take the next slots, so param k is base+4+k and the count is just
// next_slot - base - 4: no symbol table walks, and backtracking (which
// restores next_slot) undoes it for free.
// ---------------------------------------------------------------------------

// declare function name: new frame (4 header cells) + vector.
// Returns the vector, 0xff if name is already a function here.
uchar func_begin(const char *name) {
  slot_t base;
  uchar vec;
  Symbol *s;

  // a struct too. "": a lambda (l.bnf), any number of them
  if (*name && sym_find(name, SYM_ANY, 1) != SYM_NONE) return 0xff;
  if (nvector >= (uchar)(MAX_VECTORS - 1)) IVM_GEN_FAIL("too many functions");

  slot_past_proxy(4 + MAX_PARAMS);                 // header + params

  base = next_slot;
  if (base >= CONST_TOP - 40) IVM_GEN_FAIL("out of slots");
  next_slot = base + 4;
  slot_check();

  vec = nvector++;
  func_sym = nsym;
  if (!func_nest) func_top = func_sym;
  s = sym_add(name, SYM_FUNC, vec);
  s->ret_addr_slot = base;
  s->ret_slot = base + 1;

  // return value variable: only visible inside the body (dropped by \})
  s = sym_add(name, SYM_VAR, base + 1);
  s->scope = scope_depth + 1;

  frame_base[vec] = base;
  frame_nparams[vec] = 0;
  vectors[vec] = 0xFFFF;        // no code yet (gen_func_entry)
  pending_func_entry = vec;
  if (strcmp(name, "main") == 0)
    main_vec = vec;

  return vec;
}

// next parameter of function v (base+4+k). NULL if declared twice.
Symbol *param_add(uchar v, const char *name) {
  slot_t slot = next_slot;
  Symbol *s;

  if (sym_find(name, SYM_VAR, 1) != SYM_NONE) return NULL;
  s = sym_add(name, SYM_VAR, slot);
  s->pidx = (uchar)(slot - frame_base[v] - 3);   // k + 1
  next_slot = slot + 1;
  slot_check();

  return s;
}

// end of the parameter list of v: the last param is the newest symbol, it
// moves to base+3, and its cell is free again (for locals)
void params_end(uchar v) {
  uchar n = (uchar)(next_slot - frame_base[v] - 4);

  if (n) {
    syms[nsym - 1].address = frame_base[v] + 3;
    next_slot--;
  }
  frame_nparams[v] = n;
}

// slot_past_proxy — n slots from next_slot, not on the tail proxy.
// The proxy (recurse_ensure) stays made when the parse alt that made
// it fails, but that alt's next_slot is rolled back (recurse_vec isn't):
// then what comes next steps over its cells, or a frame lands on them
// and T R's staged args overwrite its slots (test-big-qsort's main).
//
//   n  how many slots in a row (a frame: its header and params)
void slot_past_proxy(uchar n) {
  slot_t b, e;
  uchar k, v;
  for (k = 0; k < 2; k++) {
    v = k ? apply_vec : recurse_vec;
    if (v == 0xff) continue;
    b = frame_base[v];
    e = (slot_t)(b + 4 + MAX_PARAMS);
    if (next_slot < e && (word)next_slot + n > b) next_slot = e;
  }
}

// apply_ensure — apply's proxy frame (like recurse_ensure's, its own)
void apply_ensure(void) {
  if (apply_vec != 0xff) return;
  if (nvector >= MAX_VECTORS) IVM_GEN_FAIL("out of vectors (apply proxy)");
  if ((word)next_slot + 4 + MAX_PARAMS >= CONST_TOP)
    IVM_GEN_FAIL("out of slots (apply proxy)");
  apply_vec = nvector;
  frame_base[apply_vec] = next_slot;
  frame_nparams[apply_vec] = MAX_PARAMS;
  fneed[apply_vec] = 0;
  fexcl[apply_vec] = 1;     // never shared (gen_pack)
  func_live[apply_vec] = 1;
  vectors[apply_vec] = 0xFFFF;
  next_slot = (slot_t)(next_slot + 4 + MAX_PARAMS);
  slot_check();
  nvector++;
}

// recurse_ensure — lazily carve out the tail-call proxy frame.
// MAX_PARAMS slots, its own exclusive band (gen_pack never shares it).
void recurse_ensure(void) {
  if (recurse_vec != 0xff) return;
  if (nvector >= MAX_VECTORS) IVM_GEN_FAIL("out of vectors (tail proxy)");
  if ((word)next_slot + 4 + MAX_PARAMS >= CONST_TOP)
    IVM_GEN_FAIL("out of slots (tail proxy)");
  recurse_vec = nvector;
  frame_base[recurse_vec] = next_slot;
  frame_nparams[recurse_vec] = MAX_PARAMS;
  fneed[recurse_vec] = 0;
  func_live[recurse_vec] = 1;

  // never called: no code entry
  vectors[recurse_vec] = 0xFFFF;

  next_slot = (slot_t)(next_slot + 4 + MAX_PARAMS);
  slot_check();
  nvector++;
}

// slot for argument b of a call to v (the last argument stays in ACC)

slot_t arg_slot(uchar v, uchar b) {
  if ((word)(b + 1) >= frame_nparams[v]) IVM_GEN_FAIL("too many arguments");
  return frame_base[v] + 4 + b;
}

// emit_self_tail — emit T for a self-tail call.
//
//   vec  the function being tail-called (always the one being compiled)
//
// Args (\k) are already staged on the proxy frame (recurse_vec), same
// as a normal call to it; the last one is still in ACC. T itself
// copies the proxy's params into vec's real ones, then jumps — see
// op_T in ivm.c.
//
// recurse_vec itself isn't an operand: it's one constant for the
// whole program (see recurse_ensure), so it rides in the blob header
// (h.pvec) instead, read straight from there at the one place
// (op_T/op_R) that needs it.
void emit_self_tail(uchar vec) {
  uchar nn = (vec < nvector) ? frame_nparams[vec] : 0;

  VEC6_CHECK(vec, "a tail call: one of the first 64 functions");
  emit('T');
  emit(nn);
  emit(vec);
}

// emit_recurse_save — R's first form, at "f(": save f's frame.
//
//   vec  the function about to be called
//   fsz  how many of its frame's slots to save
//
// For a call that must give the frame back when it returns:
// - a self-call, not a tail one (recursion)
// - a call nested in the args of another call to vec: foo(a, foo(b, c))
//
// R vec nn fsz pushes vec's frame and the proxy's nn-1 staged args
// (an outer call's) on recurse_stack. The args are staged on the
// proxy, as for T; emit_recurse_call makes the call. Its return puts
// both back. See op_R in ivm.c.
void emit_recurse_save(uchar vec, uchar fsz) {
  VEC6_CHECK(vec, "a recursive call: one of the first 64 functions");
  emit('R');
  emit(vec);
  emit(frame_nparams[vec]);
  emit(fsz);
}

// emit_recurse_call — R's second form, at \v: the call.
//
//   vec     the function called
//   staged  1: its args are on the proxy (vec's frame was saved),
//           0: in vec's frame, a plain call's (another one was)
//
// R vec|0x80: like T (proxy -> params, ACC last), but comes back.
// nn comes from the save above, its record on recurse_stack.
// R vec|0xC0: the args are in vec's frame, only ACC goes in.
void emit_recurse_call(uchar vec, uchar staged) {
  VEC6_CHECK(vec, "a recursive call: one of the first 64 functions");
  emit('R');
  emit((uchar)(vec | (staged ? 0x80 : 0xC0)));
  fneed_call(vec);
}



// global init "dest = value of const slot src", as code, now:
//   value 0            Z dest
//   value 1            Y dest
//   same src as last   S dest          (C leaves the value in ACC)
//   else               C dest src
void gen_ginit(slot_t dest, slot_t src) {
  bcell *p = ginit_code + ginit_len;

  if (ginit_len > MAX_GINIT * 2 - 3) IVM_GEN_FAIL("too many global inits");

  // (not a string: its value is a data offset, relocated at load)
  if (isconst(src) && const_val(src) <= 1 &&
      !const_is_reloc[CONST_TOP - src]) {
    *p++ = const_val(src) ? 'Y' : 'Z';
    *p++ = dest;
  } else if (src == ginit_acc) {
    *p++ = 'S';
    *p++ = dest;
  } else {
    *p++ = 'C';
    *p++ = dest;
    *p++ = src;
    ginit_acc = src;
  }
  ginit_len = (uchar)(p - ginit_code);
}

// emitload/emitstore live in tpi.c (frame-relative); parse uses emit/emitop2

void gen_reset(void) {
  bin_ptr = 0;
  nconst = 0;
  constidx = CONST_NONE;
  next_reg = 0;
#ifdef SLOT_RANGES
  next_glob = SLOT_GLOB;
#endif
  sum_glob = 0xff;
  nreloc_const = 0;
  data_len = 0;
#ifdef IVM_OPT
  data_wlen = 0;
#endif
  bss_len = 0;
  bss_wlen = 0;
  bss_wpage = 0;
  blob_flags = 0;
  bss_end_slot = 0;
  pending_func_entry = 0xff;
  main_vec = 0xff;
  main_offset = 0;
  ginit_len = 0;
  ginit_acc = SLOT_NONE;
  cur_func = 0xff;
  recurse_vec = 0xff;
  memset(fexcl, 0, sizeof(fexcl));
  memset(fn_taken, 0, sizeof(fn_taken));
  memset(fouter, 0xff, sizeof(fouter));
  memset(fregend, 0, sizeof(fregend));
  apply_vec = 0xff;
  memset(fneed, 0, sizeof(fneed));
  memset(func_live, 1, sizeof(func_live)); // optimistic until drop_unused
#ifdef IVM_OPT
  memset(glob_slot, 0, sizeof(glob_slot));
  memset(reg_slot, 0, sizeof(reg_slot));
#endif

  acc_invalidate();
}

void gen_func_entry(uchar v) {
#ifndef IVM_NO_VN
  vn_label = (word)bin_ptr;
#endif
  cur_func = v;
  
  // main: the global init code goes first, so it runs on entry
  if (v == main_vec) {
    main_offset = (word)bin_ptr;
    if (bin_ptr + ginit_len >= MAX_BIN_LEN - 1)
      IVM_GEN_FAIL("bytecode buffer overflow");
    memcpy(bin + bin_ptr, ginit_code, ginit_len * sizeof(bcell));
    bin_ptr += ginit_len;
  }

  if (v < (uchar)MAX_VECTORS)
    vectors[v] = (uint16_t)(v == main_vec ? main_offset : bin_ptr);
}

// Append n bytes at *pp (copy src, or zero-fill if src==NULL).
// Returns offset from base (section start in the blob). Advances *pp.
static word gen_memadd(uchar *base, uchar **pp, const void *src, word n) {
  word off = (word)(*pp - base);

  if (src)
    memcpy(*pp, src, (size_t)n);
  else
    memset(*pp, 0, (size_t)n);

  *pp += n;
  return off;
}

// ---------------------------------------------------------------------------
// -O peephole: rewrite in place, filling with DEL (0x7f, a NOP), then
// gen_squeeze() removes the DELs and fixes every jump (ivm_jump()).
// A user ' ' (e.g. nop;[ ] for timing) is never touched.
// A pattern is only applied if no jump lands INSIDE it (on its first
// byte is fine): tgt[] bitmap of all jump targets.
//
//   L xx        -> xx            one-byte load (xx < 32, final slots)
//   ? G rr      -> zjp+rr        jump if ACC == 0 (rr < 64); ACC there:
//                                0, not 1: only if it is dead there
//                                (&& ||: their result, gen_acc_dead)
//   ? ? ?       -> ?             !!!x == !x
//   cmp ? ? G   -> cmp G         a compare (< = >) leaves 0 / 1: !!x == x
//   S xx L xx   -> S xx          ACC already holds mem[xx]
//   S xx xx     -> S xx          (xx < 32: one-byte load)
//   0 X         -> Q             return 0
//   X/Q/;/B ... -> X/Q/;/B       dead code up to the next jump target
//   K zjp       -> zjp           K == 0 (const): always jumps -> dead code
//   K zjp       ->               K != 0 (const): never jumps
//
// Then, last (gen_lisp_slot): xx d / L xx d -> D xx, S xx D xx -> S xx d,
// xx :a0 / L xx :a0 -> @ xx
//
// NOT done: ?? before G (G is signed > 0: !!-1 jumps, -1 does not),
//           0; (';' reloads the return value, Q returns 0)
#define OP_DEL 0x7f
#define OP_ZJP 0x80

// one bitmap allocation, two halves: jump targets, DELs (op positions only)
static uchar *gen_tgt, *gen_del;

#define BIT(m, x)    ((m)[(x) >> 3] & (1 << ((x) & 7)))
#define SETBIT(m, x) ((m)[(x) >> 3] |= (1 << ((x) & 7)))
#define TGT(x)       BIT(gen_tgt, x)

#if defined(IVM_OPT) || defined(IVM_CSE)

// replace the op byte at x by a DEL (squeezed out later)
static void DEL(word x) {
  bin[x] = OP_DEL;
  SETBIT(gen_del, x);
}

// ACC dead at pc? Ops on from it: one that sets ACC (not reading it): yes,
// one that reads it (or a conditional jump, a call): no. Those that do
// neither go on (ivm-walk.c's contract: KEEP without "in"), B: to where
#ifdef IVM_OPT
static int gen_acc_dead(word pc) {
  word n;
  uchar op, k;

  for (k = 0; k < 64 && pc < (word)bin_ptr; k++) {   // (B loops: give up)
    op = bin[pc];
    if (op < 32 || strchr("LCUIJijH09Q@r'l([aKA`tuvnFV$D", op)) return 1;
    if (op == 'B' || op == '_') { pc = bin_jump(bin + pc, pc); continue; }
    if (!strchr(" \x7fONWYZ#\"", op)) return 0;
    if (!(n = bin_oplen(bin + pc))) return 0;
    pc += n;
  }
  return pc >= (word)bin_ptr;
}

static void gen_peephole(void) {
  word pc, n, t, nb = (word)((bin_ptr >> 3) + 1);
  word kv = 0, kpc = 0;     // ACC == kv, loaded by the op at kpc (kn bytes)
  bcell *a;
  uchar op, kn = 0, kc = 0, dead = 0, pop = 0;   // pop: previous op
  uchar a0, a1, a2, a3, t1, t2;

  gen_tgt = (uchar *)calloc(nb, 2);
  if (!gen_tgt) IVM_GEN_FAIL("out of memory (peephole)");
  gen_del = gen_tgt + nb;

  // jump targets
  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    n = bin_oplen(a);
    if (!n) n = 1;
    t = bin_jump(a, pc);
    if (t < (word)bin_ptr) SETBIT(gen_tgt, t);
  }
  // function entries are called, not jumped to: targets too (an empty
  // function is a lone X right after the previous function's X)
  // - 0xffff: the tail proxy (recurse_vec), no code to mark
  for (n = 0; n < nvector; n++)
    if (vectors[n] != 0xFFFF) SETBIT(gen_tgt, vectors[n]);
  SETBIT(gen_tgt, main_offset);

  // patterns
  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    // a jump lands here: ACC unknown, code alive again. Until then, dead
    // code: every byte becomes a DEL (targets are always op starts)
    n = 1;
    if (TGT(pc)) dead = kc = pop = 0;
    if (dead) {
      DEL(pc);
      continue;
    }

    a = bin + pc;
    n = bin_oplen(a);
    if (!n) n = 1;

    a0 =  a[0];
    a1 =  a[1];
    a2 =  a[2];
    a3 =  a[3];
    
    t1 = !TGT(pc + 1);
    t2 = !TGT(pc + 2);
    
    // L xx -> xx: one-byte load. No target check: nothing jumps onto an
    // operand, and a jump to the L lands on xx after the squeeze.
    if (a0 == 'L' && a1 < 32) {
      DEL(pc);
      n = 1;          // visit the one-byte load next (constant tracking)
    }
    else if (a0 == '?' && a1 == 'G' && a2 < 64 && t1 &&
             gen_acc_dead((word)(pc + 3 + a2))) {
      DEL(pc); DEL(pc + 1);
      a[2] = OP_ZJP + a[2];
    }
    else if (a0 == '?' && a1 == '?' && a2 == 'G' && t1 && t2 && pop &&
             strchr("<=>", pop)) {
      DEL(pc); DEL(pc + 1);
    }
    else if (a0 == '?' && a1 == '?' && a2 == '?' && t1 && t2) {
      DEL(pc); DEL(pc + 1);
    }
    else if (a0 == 'S' && a2 == 'L' && a3 == a1 && t2) {
      DEL(pc + 2); DEL(pc + 3);
    }
    else if (a0 == 'S' && a2 == a1 && a1 < 32 && t2)
      DEL(pc + 2);

    // xx S xx, L xx S xx: the slot just loaded stored back (a tail
    // call's unchanged parameter, hs.bnf's p): the S goes
    else if (a0 < 32 && a1 == 'S' && a2 == a0 && t1) {
      DEL(pc + 1); DEL(pc + 2);
    }
    else if (a0 == 'L' && a2 == 'S' && a3 == a1 && t2) {
      DEL(pc + 2); DEL(pc + 3);
    }
    else if (a0 == '0' && a1 == 'X' && t1) {
      DEL(pc);
      a[1] = 'Q';
    }

    // what is ACC now? (look at the op as the patterns left it)
    op = *a;
    if (op == OP_DEL || op == ' ') continue;  // NOP: ACC as before
    pop = op;

    // zjp after a known constant: 0 always jumps (rest dead until the
    // target), anything else never jumps (drop zjp and the load)
    if (op == OP_ZJP) {                  // jumps 0: never matters
      DEL(pc);
      if (kc) for (t = 0; t < kn; t++) DEL(kpc + t);
      kc = 0;
      continue;
    }
    if ((uchar)(op - OP_ZJP) < 64 && kc) {
      if (!kv) dead = 1;
      else {
        DEL(pc);
        for (t = 0; t < kn; t++) DEL(kpc + t);
      }
      kc = 0;
      continue;
    }

    // ACC := known constant?
    kc = 1; kpc = pc; kn = (uchar)n;
    if (op == '0') kv = 0;
    else if (op == '9') kv = 0xffff;
    else if (op < 32 && op >= constidx) kv = const_pool[op - constidx];
    else if (op == 'L' && a[1] >= constidx) kv = const_pool[a[1] - constidx];
    else kc = 0;

    // nothing after these runs until the next target (X X, code after
    // return, the other branch of if (0) / if (1) ...)
    if (op == 'X' || op == 'Q' || op == ';' || op == 'B' || op == '_')
      dead = 1;
  }
}

#endif // IVM_OPT

// DELs in [lo, hi[
static word gen_dels(word lo, word hi) {
  word d = 0;

  for (; lo < hi; lo++)
    if (BIT(gen_del, lo)) d++;
  return d;
}

// remove the DELs, fix all jumps, vectors[] and main_offset
static void gen_squeeze(void) {
  word pc, n, t, r;
  bcell *a;
  uchar i, k;

  // jumps: rel -= DELs between the jump and its target
  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    n = bin_oplen(a);
    if (!n) n = 1;
    t = bin_jump(a, pc);
    if (t == 0xffff) continue;

    if ((uchar)(*a - OP_ZJP) < 64) { *a -= gen_dels(pc + 1, t); continue; }
    i = ivm_opinfo(*a);
    k = OPI_NARGS(i);
    r = pc + k + 1;                       // after the rel byte
    a[k] -= (i & OPI_BACK) ? gen_dels(t, r) : gen_dels(r, t);
  }

  // (a count from 0 per vector: nvector * code length bit tests)
  // 0xFFFF: the tail proxy (recurse_vec) — not a code address, skip
  for (k = 0; k < nvector; k++)
    if (vectors[k] != 0xFFFF)
      vectors[k] -= gen_dels(0, vectors[k]);
  main_offset -= gen_dels(0, main_offset);

  // compact: DEL bits are only set on ops, so a byte loop is enough
  for (pc = r = 0; pc < (word)bin_ptr; pc++)
    if (!BIT(gen_del, pc)) bin[r++] = bin[pc];
  bin_ptr = r;

  free(gen_tgt);
}

#ifdef IVM_OPT
// Drop functions never reachable from main / entry.
// Static FORTRAN stack + no recursion/forwards => call graph is a DAG.
// Reachability from the roots; unused bodies become DELs; gen_squeeze
// removes them and fixes vectors[] / jumps (same path as peephole).
//
// Roots: main_vec (or main_offset when there is no main FUNC), plus any
// call sites that live outside function bodies (global init is already
// copied into main). A call is the single-byte 0xC0|vec.
static void gen_drop_unused(void) {
  uchar stack[MAX_VECTORS];
  uchar sp = 0, v, c;
  word pc, n, starts[MAX_VECTORS], ends[MAX_VECTORS];
  word nb;
  bcell *a;
  uchar any = 0;

  if (!nvector) return;

  memset(func_live, 0, nvector);
  if (apply_vec != 0xff) func_live[apply_vec] = 1;   // its frame: never dead

  // body [starts[v], ends[v]): next higher function entry, or bin_ptr
  // 0xFFFF: the tail proxy (recurse_vec) has no code body at all
  for (v = 0; v < nvector; v++)
    starts[v] = (vectors[v] == 0xFFFF) ? (word)bin_ptr : vectors[v];
  for (v = 0; v < nvector; v++) {
    word e = (word)bin_ptr;
    for (c = 0; c < nvector; c++)
      if (starts[c] > starts[v] && starts[c] < e)
        e = starts[c];
    ends[v] = e;
  }

  // root: main, or the body that owns main_offset
  if (main_vec != (uchar)0xff && main_vec < nvector) {
    func_live[main_vec] = 1;
    stack[sp++] = main_vec;
  } else {
    for (v = 0; v < nvector; v++)
      if (vectors[v] == main_offset) {
        func_live[v] = 1;
        stack[sp++] = v;
      }
  }

  // address taken (#'f): called from anywhere
  for (v = 0; v < nvector; v++)
    if (fn_taken[v] && !func_live[v]) {
      func_live[v] = 1;
      stack[sp++] = v;
    }

  // DFS over the call DAG (0xC0|vec sites, R's calls; no indirect calls)
  while (sp) {
    v = stack[--sp];
    for (pc = starts[v]; pc < ends[v]; ) {
      a = bin + pc;
      n = bin_oplen(a);
      if (!n) n = 1;
      if (*a >= 0xC0 || (*a == 'R' && (a[1] & 0x80))) {
        c = *a == 'R' ? (uchar)(a[1] & 0x3f) : CALL_VEC(a);
        if (c < nvector && !func_live[c]) {
          func_live[c] = 1;
          stack[sp++] = c;
        }
      }
      pc += n;
    }
  }

  for (v = 0; v < nvector; v++)
    if (!func_live[v]) { any = 1; break; }

  if (!any) return;

  // Replace each dead body with a single X (return). Zero-length
  // functions make every dead vector collapse onto the next live entry
  // after squeeze; the interpreters tolerate that, but the JIT labels
  // and vector table do not (SIMRUN: Illegal opcode $FF at $FFFF).
  // One stub byte keeps a unique, valid entry per vector.
  nb = (word)((bin_ptr >> 3) + 1);
  gen_tgt = (uchar *)calloc(nb, 2);
  if (!gen_tgt) IVM_GEN_FAIL("out of memory (drop unused)");
  gen_del = gen_tgt + nb;

  for (v = 0; v < nvector; v++) {
    if (func_live[v]) continue;
    if (starts[v] >= ends[v]) continue;   // already empty
    bin[starts[v]] = 'X';                 // return stub (not DEL)
    for (pc = starts[v] + 1; pc < ends[v]; pc++)
      DEL(pc);
    // no frame needed: packing skips dead functions (func_live)
    fneed[v] = 0;
  }
  gen_squeeze();
}

// gen_vec_compact - renumber the live vectors 0..n-1, drop the dead ones.
//
// After gen_drop_unused: a dead function still has its vector (a word in
// the blob's call table, a byte in its fp table) and an X stub. Vectors
// are scarce (MAX_VECTORS, a call is 0xC0|vec: 6 bits), so they go.
//
// Rewrites every vector operand in the code:
// - 0xC0|vec      a call
// - R vec nn fsz  the save
// - R vec|0x80    the call (|0xC0 too)
// - T nn vec      a self-tail call
//
// Then the per-vector tables, the FUNC symbols (a dead one: 0xff) and
// main_vec / recurse_vec. The order of the live ones is kept.
//
//   doit  0: only count, 1: renumber
//
// Returns: the vectors there will be (nvector when it can't be done).
//
// Two calls in build_blob:
// - doit 0, before the blob's call table is sized (it must sit right
//   before the consts: the loader's reloc walk runs on into them)
// - doit 1, after gen_pack: it needs the dead ones' frames to pack
//
// Not done when a vector may sit in a constant (not an operand we can
// find): #'f (fn_taken), the apply proxy, closures (x 41 44, y 42 43),
// e f. Nothing changes then: the dead ones keep their slots and stubs.
static uchar gen_vec_compact(uchar doit) {
  uchar map[MAX_VECTORS];
  uchar v, k, n = 0;
  bcell *a;
  word pc, w, nb, t;
  word i;
  Symbol *s;

  // live: reached (gen_drop_unused), or the tail proxy (no code: never
  // reached, but T R stage their args on it)
  #define VLIVE(v) (func_live[v] || (v) == recurse_vec)

  // anything to do
  for (v = 0; v < nvector; v++)
    if (VLIVE(v)) n++;
  if (n == nvector) return n;

  // vectors as values: leave them
  if (apply_vec != 0xff) return nvector;
  for (v = 0; v < nvector; v++)
    if (fn_taken[v]) return nvector;
  for (pc = 0; pc < (word)bin_ptr; pc += w) {
    a = bin + pc;
    if (!(w = bin_oplen(a))) return nvector;
    if (*a == 'e' || *a == 'f') return nvector;
    if (*a == 'x' && (a[1] == XY_CLOSURE || a[1] == XY_CLOCOPY)) return nvector;
    if (*a == 'y' && (a[1] == XY_APPLY || a[1] == XY_RCALL)) return nvector;
  }
  if (!doit) return n;

  // old -> new, in order
  for (n = v = 0; v < nvector; v++)
    map[v] = VLIVE(v) ? n++ : 0xff;

  // kept bytes: jump targets, live entries, main
  nb = (word)((bin_ptr >> 3) + 1);
  gen_tgt = (uchar *)calloc(nb, 2);
  if (!gen_tgt) IVM_GEN_FAIL("out of memory (vec compact)");
  gen_del = gen_tgt + nb;
  for (pc = 0; pc < (word)bin_ptr; pc += w) {
    a = bin + pc;
    w = bin_oplen(a);
    t = bin_jump(a, pc);
    if (t < (word)bin_ptr) SETBIT(gen_tgt, t);
  }

  // the code's vector operands. IVM_CALLX v below 63 now: one byte
  for (pc = 0; pc < (word)bin_ptr; pc += w) {
    a = bin + pc;
    w = bin_oplen(a);
    if (*a == IVM_CALLX) {
      a[1] = map[a[1]];
      if (a[1] < IVM_CALLX - 0xC0) {
        *a = (uchar)(0xC0 | a[1]);
        DEL(pc + 1);
      }
    } else if (*a >= 0xC0)
      *a = (uchar)(0xC0 | map[*a & 0x3f]);
    else if (*a == 'R' && (a[1] & 0x80))
      a[1] = (uchar)((a[1] & 0xC0) | map[a[1] & 0x3f]);
    else if (*a == 'R')
      a[1] = map[a[1]];
    else if (*a == 'T')
      a[2] = map[a[2]];
  }
  for (v = 0; v < nvector; v++)
    if (VLIVE(v) && vectors[v] != 0xFFFF) SETBIT(gen_tgt, vectors[v]);
  SETBIT(gen_tgt, main_offset);

  // the dead ones' X stubs: unreachable now
  // (an empty dead body shares a live entry: kept above)
  for (v = 0; v < nvector; v++) {
    t = vectors[v];
    if (VLIVE(v) || t == 0xFFFF) continue;
    if (bin[t] == 'X' && !BIT(gen_tgt, t)) DEL(t);
  }

  // the tables: map[v] <= v, so in place, upwards
  for (v = 0; v < nvector; v++) {
    if ((k = map[v]) == 0xff) continue;
    vectors[k] = vectors[v];
    frame_base[k] = frame_base[v];
    frame_nparams[k] = frame_nparams[v];
    fneed[k] = fneed[v];
    fexcl[k] = fexcl[v];
    fouter[k] = fouter[v] == 0xff ? 0xff : map[fouter[v]];
    fregend[k] = fregend[v];
    func_live[k] = 1;
#ifdef SYMS
    frame_sz[k] = frame_sz[v];
#endif
  }

  // the names
  for (i = 0; i < nsym; i++) {
    s = &syms[i];
    if (s->type == SYM_FUNC && s->address < nvector)
      s->address = map[s->address];
  }
  if (main_vec != 0xff) main_vec = map[main_vec];
  if (recurse_vec != 0xff) recurse_vec = map[recurse_vec];
  cur_func = 0xff;
  nvector = n;

  gen_squeeze();
  return n;
  #undef VLIVE
}

// -O, last: a load then d (cdr) -> D xx, one op for the VMs to
// dispatch, not two. Last: a load still there after the other patterns
// is one nothing else wanted, the value only in its slot.
//
//   xx d     -> D xx     (xx < 32, a one-byte load: in place)
//   L xx d   -> D xx     (DEL)
//   S xx D xx -> S xx d  ACC holds mem[xx] already (DEL)
//   x :11 S x -> I x     ACC x: a load of it before (dropped), or S I J U x
//   x :10 S x -> J x
//   x + y S x -> U x y   (y + x S x too)
//   xx : a0  -> @ xx     car (DEL). @ is nil-safe in lisp code: the
//   L xx : a0 -> @ xx    6502's $00-$03, the host's nil cell, arm's cbz
//
// The d not a jump target (ACC there may be another value).
// Only lisp code has d, so only it has D.
static void gen_lisp_slot(void) {
  word pc, n, t, pp, nb = (word)((bin_ptr >> 3) + 1);
  bcell *a, *p;
  uchar pn = 0, ld, x;

  gen_tgt = (uchar *)calloc(nb, 2);
  if (!gen_tgt) IVM_GEN_FAIL("out of memory (peephole)");
  gen_del = gen_tgt + nb;

  // jump targets, as gen_peephole
  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    if (!(n = bin_oplen(a))) n = 1;
    t = bin_jump(a, pc);
    if (t < (word)bin_ptr) SETBIT(gen_tgt, t);
  }
  for (n = 0; n < nvector; n++)
    if (vectors[n] != 0xFFFF) SETBIT(gen_tgt, vectors[n]);
  SETBIT(gen_tgt, main_offset);

  // x = x + 1 / - 1 / + y: one op (I J U). ACC from the op before: a
  // load of x (dropped) or S x (kept). Not after a jump target
  for (pc = 0, pp = 0xffff; pc < (word)bin_ptr; pp = pc, pn = (uchar)n, pc += n) {
    a = bin + pc;
    if (!(n = bin_oplen(a))) n = 1;
    if (pp == 0xffff || TGT(pc) || a[2] != 'S' || TGT(pc + 2)) continue;

    // the slot ACC holds: a load's, an S's (I J U: theirs too)
    p = bin + pp;
    ld = p[0] < 32 || p[0] == 'L';
    x = p[0] < 32 ? p[0] : (ld || strchr("SIJU", p[0])) ? p[1] : 0xff;
    if (x == 0xff) continue;

    // x :11 S x -> I x   x :10 S x -> J x
    if (a[0] == ':' && (a[1] == 0x11 || a[1] == 0x10) && a[3] == x) {
      a[0] = a[1] == 0x11 ? 'I' : 'J';
      a[1] = x;
    }
    // x + y S x -> U x y
    else if (a[0] == '+' && a[3] == x) {
      a[0] = 'U';
      a[2] = a[1];
      a[1] = x;
    }
    // y + x S x -> U x y
    else if (a[0] == '+' && a[1] == a[3]) {
      a[0] = 'U';
      a[2] = x;
    }
    else continue;

    if (a[0] != 'U') DEL(pc + 2);
    DEL(pc + 3);
    if (ld) for (t = 0; t < pn; t++) DEL(pp + t);
    n = 4;
  }

  // the patterns
  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    if (!(n = bin_oplen(a))) n = 1;

    // xx d -> D xx
    if (a[0] < 32 && a[1] == 'd' && !TGT(pc + 1)) {
      a[1] = a[0];
      a[0] = 'D';
      n = 2;
    }

    // L xx d -> D xx
    else if (a[0] == 'L' && a[2] == 'd' && !TGT(pc + 2)) {
      a[0] = 'D';
      DEL(pc + 2);
      n = 3;
    }

    // xx : a0 -> @ xx
    else if (a[0] < 32 && a[1] == ':' && a[2] == 0xa0 && !TGT(pc + 1)) {
      a[1] = a[0];
      a[0] = '@';
      DEL(pc + 2);
      n = 3;
    }

    // L xx : a0 -> @ xx
    else if (a[0] == 'L' && a[2] == ':' && a[3] == 0xa0 && !TGT(pc + 2)) {
      a[0] = '@';
      DEL(pc + 2);
      DEL(pc + 3);
      n = 4;
    }

    // S xx D xx -> S xx d
    else if (a[0] == 'S' && a[2] == 'D' && a[3] == a[1] && !TGT(pc + 2)) {
      a[2] = 'd';
      DEL(pc + 3);
      n = 4;
    }
  }
  gen_squeeze();
}

// -O, after the slot remap (on the final slot numbers):
// - the peephole puts DELs where it drops bytes
// - the squeeze removes them, and fixes the jumps and vectors
// (unused functions already dropped before gen_pack)
//
// Done twice: some chances only show up after the first round.
static void gen_optimize(void) {
  uchar i;

  // gen_drop_unused already ran before gen_pack (so frames of dead
  // functions are not reserved). Peephole only here.
  for (i = 0; i < 2; i++) {
    gen_peephole();
    gen_squeeze();
  }
  gen_lisp_slot();
}
#endif

#endif // IVM_OPT || IVM_CSE

// ---------------------------------------------------------------------------
// FIXIPC: ivm-fixed.asm keeps the low byte of ipc in Y and only re-bases
// (ipc += Y, Y = 0) on: taken jumps landing at Y >= 128, calls, returns,
// strings (" #), and DEL. Ops themselves don't check, so a straight run
// of code must not carry Y past 255: a DEL every FIX_RUN bytes.
//
//   a run starts at Y <= 127 (a taken jump) or Y = 0 (re-based); its
//   bytes are read at Y <= 127 + FIX_RUN - 1, the DEL after it too, and
//   the dispatch's iny on it must not wrap (<= 255): FIX_RUN <= 127
//
// The other VMs: DEL is a NOP. Jumps land on the op, not on its DEL (n
// needs its t / u, a loop's B would run the DEL every round).
#define FIX_RUN 124

static word fix_ins[MAX_BIN_LEN / FIX_RUN + 2];
static word fix_n;

// x moved by the DELs inserted before or at x
static word fix_map(word x) {
  word j;

  for (j = 0; j < fix_n && fix_ins[j] <= x; j++)
    ;
  return (word)(x + j);
}

static void gen_fixipc(void) {
  word pc, n, c, k, t, nt, nr, np, rel, r;
  bcell *a;
  uchar i, op;

  // where: before the op that would make the run too long
  fix_n = 0;
  for (pc = c = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    op = *a;
    n = bin_oplen(a);
    if (!n) n = 1;
    k = op == '"' ? 1 : n;                 // re-base on its 1st byte
    if (c + k > FIX_RUN) {
      fix_ins[fix_n++] = pc;
      c = 0;
    }
    c += k;
    if (op == '"' || op >= 0xc0 || op == OP_DEL) c = 1;
  }
  if (!fix_n) return;
  if (bin_ptr + fix_n > MAX_BIN_LEN)
    IVM_GEN_FAIL("bytecode buffer overflow (FIXIPC)");

  // jumps: the rel spans the inserted DELs too
  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    n = bin_oplen(a);
    if (!n) n = 1;
    t = bin_jump(a, pc);
    if (t == 0xffff) continue;

    nt = fix_map(t);
    np = fix_map(pc);
    if ((uchar)(*a - OP_ZJP) < 64) {
      rel = (word)(nt - np - 1);
      if (rel > 63) IVM_GEN_FAIL("zjp too long (FIXIPC)");
      *a = (uchar)(OP_ZJP + rel);
      continue;
    }
    i = ivm_opinfo(*a);
    k = OPI_NARGS(i);
    nr = (word)(np + k + 1);              // after the rel byte
    rel = (word)((i & OPI_BACK) ? nr - nt : nt - nr);
    if (rel > 255) IVM_GEN_FAIL("jump too long (FIXIPC)");
    a[k] = (uchar)rel;
  }

  for (k = 0; k < nvector; k++)
    if (vectors[k] != 0xFFFF)
      vectors[k] = fix_map(vectors[k]);
  main_offset = fix_map(main_offset);

  // spread: from the end, a DEL before each fix_ins[] op
  r = (word)(bin_ptr + fix_n);
  k = fix_n;
  for (pc = (word)bin_ptr; pc-- > 0; ) {
    bin[--r] = bin[pc];
    if (k && fix_ins[k - 1] == pc) {
      bin[--r] = OP_DEL;
      k--;
    }
  }
  bin_ptr += fix_n;
}

// ---- value numbering while generating (parse.c \t) ------------------------
//
// When the grammar puts ACC into a new temp ("S \t"), the code since ACC
// got a fresh value (a load, then pure ops: the "chain") is hashed. Seen
// before, and the slot that got it then still holds it: drop the chain,
// emit "L t1" (free in the JIT, the next op mostly overwrites ACC) and
// the production gets t1 instead of a new temp. Nothing to rename later.
// Valid only while, between there and here: no label (vn_label: \m \y,
// function starts), no call / loop op, no write of t1 or of a slot the
// chain reads, no store through a pointer if the chain reads memory.
// Backtracking: an entry is used only if its bytes are still there.
#ifndef IVM_NO_VN
#define VN_N 16
static struct { word h, at; uchar len; slot_t t; } vn_t[VN_N];

// Does the code have this op?
// Walks op by op, so operands and strings don't count.
uchar gen_has_op(uchar op) {
  word pc, n;

  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    if (bin[pc] == op) return 1;
    if (!(n = bin_oplen(bin + pc))) n = 1;
  }
  return 0;
}

// A new compile: forget all values.
void vn_reset(void) {
  memset(vn_t, 0, sizeof(vn_t));
  vn_label = 0;
  vn_risk = 0;
}

static word vn_hash(word at, uchar len) {
  word h = 0;
  while (len--) h = (word)(h * 31 + bin[at++] + 1);
  return h;
}
// the ops at [from, to[: pure chain? (a fresh load, then + - ... only)
// -> its start (or 0xffff)
static word vn_chain(word from, word to) {
  word pc, n, st = 0xffff;
  uchar op;
  for (pc = from; pc < to; pc += n) {
    op = bin[pc];
    n = bin_oplen(bin + pc);
    if (!n) return 0xffff;
    if (op < 32 || strchr("L([@rl09a", op)) st = pc;
    else if (!(strchr("+-*/%&|^{}<=>?~", op))) st = 0xffff;
  }
  return pc == to ? st : 0xffff;
}
// [at, at + len[ is a chain that reads slot v? memory?
static int vn_reads(word at, uchar len, slot_t v, uchar mem) {
  word pc, n;
  const bcell *q;
  int r = 0;
  for (pc = at; pc < at + len; pc += n) {
    n = bin_oplen(bin + pc);
    if (bin[pc] < 32) { if (bin[pc] == v) r = 1; continue; }
    if (mem && strchr("([@rla", bin[pc])) r = 1;
    IVM_EACH_SLOT(bin + pc, q, { if (*q == v) r = 1; });
  }
  return r;
}
// "S" just emitted at bin_ptr - 1, a new temp to follow. Same value in a
// slot already? -> that slot (the chain dropped, L slot emitted), else 0
// after recording the chain for temp t. from: the alternative's start.
slot_t vn_temp(word from, slot_t t) {
  word s = (word)(bin_ptr - 1), st = vn_chain(from, s), h, e, pc, n, w;
  uchar len, k, ok, risky = 0;
  if (st == 0xffff || s - st < 2 || s - st > 32) return 0;
  len = (uchar)(s - st);
  h = vn_hash(st, len);
  k = (uchar)(h & (VN_N - 1));
  e = vn_t[k].at;
  ok = vn_t[k].h == h && vn_t[k].len == len &&
       e + len + 2 <= st && e >= vn_label && vn_label <= st &&
       bin[e + len] == 'S' && bin[e + len + 1] == vn_t[k].t &&
       !memcmp(bin + e, bin + st, len * sizeof(bcell));
  // nothing between changes it
  for (pc = e + len + 2; ok && pc < st; pc += n) {
    uchar op = bin[pc];
    n = bin_oplen(bin + pc);
    if (!n || op >= 0xC0 || strchr("tuvnBkxyzXQ;qRT", op)) { ok = 0; break; }
    if (op < 32 || op >= 0x80) continue;
    w = WRITES_VAR(op) ? bin[pc + 1] : 0xffff;
    if (w == vn_t[k].t || (w != 0xffff && vn_reads(e, len, (slot_t)w, 0)))
      ok = 0;
    if (strchr(")]!w,AmbVxy", op)) {
      if (vn_alias || vn_reads(e, len, SLOT_NONE, 1))
        ok = 0;               // (& of a variable: a slot may be the target)
      else
        risky = 1;            // (unless an &x comes later: vn_risk)
    }
  }
  if (ok && pc == st) {
    if (risky) vn_risk = 1;
    bin_ptr = st;
    emitop2('L', vn_t[k].t);
    return vn_t[k].t;
  }
  vn_t[k].h = h; vn_t[k].at = st; vn_t[k].len = len; vn_t[k].t = t;
  return 0;
}
#endif

// ---- constant folding (parse.c \== \=!) -----------------------------------
//
// The code of one expression, [from, bin_ptr[, run here in the compiler.
//
// Allowed:
// - loads of numbers
// - stores to its own temps (slots tmp ..)
// - the ALU and compare ops, as ivm.c does them (16 bits, unsigned)
//
// Result: a slot holding the value, and the code is dropped:
// - a single load: that slot (a variable or string too)
// - all constant: a const slot
// Else -1: the code stays.
#define FOLD_TMPS 8

int gen_fold(word from, slot_t tmp) {
  word v[FOLD_TMPS], acc = 0, b, pc, start = from;
  uchar set = 0, op, i;
  slot_t a;
  int k;

  // main's entry: the global inits went in first, not ours
  if (main_vec != 0xff && main_offset == from) from += ginit_len;

  pc = from;
  b = (word)(bin_ptr - from);

  // single load
  if (b == 1 && bin[pc] < 32) k = bin[pc];
  else if (b == 2 && bin[pc] == 'L') k = bin[pc + 1];
  else {

    // run it
    for (; pc < (word)bin_ptr; pc++) {
      op = bin[pc];
      if (op == '?') { acc = !acc; continue; }
      if (op == '~') { acc = ~acc; continue; }

      // operand slot
      if (op < 32) { a = op; op = 'L'; }
      else a = bin[++pc];
      i = (uchar)(a - tmp);
#ifndef BIN_BYTES
      if ((slot_t)(a - tmp) >= FOLD_TMPS) i = FOLD_TMPS;   // a word apart
#endif

      // temp store
      if (op == 'S') {
        if (i >= FOLD_TMPS) return -1;      // a variable: not constant
        v[i] = acc;
        set |= (uchar)(1 << i);
        continue;
      }

      // its value: a number, or a temp of ours
      if (isconst(a) && !const_is_reloc[CONST_TOP - a]) b = const_val(a);
      else if (i < FOLD_TMPS && (set & (1 << i))) b = v[i];
      else return -1;

      switch (op) {
      case 'L': acc = b; break;
      case '+': acc += b; break;
      case '-': acc -= b; break;
      case '*': acc *= b; break;
      case '/': if (!b) return -1; acc /= b; break;
      case '%': if (!b) return -1; acc %= b; break;
      case '&': acc &= b; break;
      case '|': acc |= b; break;
      case '^': acc ^= b; break;
      case '{': acc = b < 16 ? (word)(acc << b) : 0; break;
      case '}': acc = b < 16 ? (word)(acc >> b) : 0; break;
      case '<': acc = acc < b; break;
      case '=': acc = acc == b; break;
      case '>': acc = acc > b; break;
      default: return -1;                   // calls, jumps, memory ...
      }
    }
    k = as_addr(lit_addr(acc));
  }

  // drop the code (main's entry went too: ask for it again, a static
  // declaration must leave no code)
  bin_ptr = start;
  if (from != start) pending_func_entry = main_vec;
  acc_invalidate();
  return k;
}

#ifdef IVM_CSE
// "load x; OP y; S t" at pc? -> its length, x op y t
static uchar cse_seq(word pc, slot_t *x, uchar *op, slot_t *y, slot_t *t) {
  const bcell *a = bin + pc;
  uchar l;
  if (a[0] < 32) { *x = a[0]; l = 1; }
  else if (a[0] == 'L') { *x = a[1]; l = 2; }
  else return 0;
  if (pc + l + 4 > (word)bin_ptr) return 0;
  if (!strchr("+-*/%&|^", a[l]) || a[l + 2] != 'S') return 0;
  if (TGT(pc + l) || TGT(pc + l + 2)) return 0;
  *op = (uchar)a[l]; *y = a[l + 1]; *t = a[l + 3];
  if (*t == *x || *t == *y) return 0;
  return (uchar)(l + 4);
}

// "L x" (or x) right before an op that overwrites ACC without reading it:
// the load is dead (vn_temp's "L t1" before "( a t1")
static int gen_deadload(void) {
  word pc, n, t, nb = (word)((bin_ptr >> 3) + 1), m;
  bcell *a;
  uchar hit = 0, k;

  gen_tgt = (uchar *)calloc(nb, 2);
  if (!gen_tgt) IVM_GEN_FAIL("out of memory (deadload)");
  gen_del = gen_tgt + nb;
  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    n = bin_oplen(a);
    if (!n) n = 1;
    t = bin_jump(a, pc);
    if (t < (word)bin_ptr) SETBIT(gen_tgt, t);
  }
  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    n = bin_oplen(a);
    if (!n) n = 1;
    if (!(a[0] < 32 || a[0] == 'L') || pc + n >= (word)bin_ptr) continue;
    m = pc + n;
    if (TGT(m)) continue;
    // next op sets ACC from scratch (and does not read it)
    if (bin[m] < 32 || strchr("L09([@rlKa", bin[m])) {
      for (k = 0; k < n; k++) DEL(pc + k);
      hit = 1;
    }
  }
  return hit;
}

#ifdef IVM_OPT
// -O, before the const pack: a struct field by its index k (a const
// < 16) inline, as slot-get / slot-set. Before the pack: a field index
// no op reads any more is left out of the image (CONST_USED).
//
//   S t ( t k  -> S t : 6k   ACC holds mem[t]
//              -> : 6k       t read nowhere else (a chain's temp; value
//                            numbering may load it again later: L t)
//   ) p k      -> : 7k p     the same size; p not a const (a static
//                            array / struct: the JIT stores absolute)
//
// A plain ( p k stays: one op, L p : 6k would be two.
static int gen_field(void) {
  word pc, n, t, nb = (word)((bin_ptr >> 3) + 1);
  bcell *a, *q;
  uchar cnt[SLOT_N], hit = 0;

  gen_tgt = (uchar *)calloc(nb, 2);
  if (!gen_tgt) IVM_GEN_FAIL("out of memory (field)");
  gen_del = gen_tgt + nb;

  // jump targets, and how often each slot is named (2: saturated)
  memset(cnt, 0, sizeof(cnt));
  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    if (!(n = bin_oplen(a))) n = 1;
    t = bin_jump(a, pc);
    if (t < (word)bin_ptr) SETBIT(gen_tgt, t);
    if (a[0] < 32) { if (cnt[a[0]] < 3) cnt[a[0]]++; continue; }
    IVM_EACH_SLOT(a, q, { if (cnt[*q] < 3) cnt[*q]++; });
  }
  for (n = 0; n < nvector; n++)
    if (vectors[n] != 0xFFFF) SETBIT(gen_tgt, vectors[n]);
  SETBIT(gen_tgt, main_offset);

  #define FIELD(k) (isconst(k) && !const_is_reloc[CONST_TOP - (k)] && \
                    const_val(k) < 16)
  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    if (!(n = bin_oplen(a))) n = 1;

    // S t ( t k -> (S t) : 6k
    if (a[0] == 'S' && a[2] == '(' && a[3] == a[1] && FIELD(a[4]) &&
        !TGT(pc + 2)) {
      a[3] = (uchar)(0x60 | const_val(a[4]));
      a[2] = ':';
      DEL(pc + 4);
      if (cnt[a[1]] == 2) { DEL(pc); DEL(pc + 1); }
      n = 5;
      hit = 1;
    }

    // ) p k -> : 7k p
    else if (a[0] == ')' && FIELD(a[2]) && !isconst(a[1])) {
      t = const_val(a[2]);
      a[0] = ':';
      a[2] = a[1];
      a[1] = (uchar)(0x70 | t);
      hit = 1;
    }
  }
  #undef FIELD
  return hit;
}
#endif

static int gen_swap(void) {
  word pc, n, t, nb = (word)((bin_ptr >> 3) + 1), q;
  bcell *a;
  slot_t x, y, k = 0, ti, base, i;   // k: oscar64 warns
  uchar op, m, l, hit = 0;

  gen_tgt = (uchar *)calloc(nb, 2);
  if (!gen_tgt) IVM_GEN_FAIL("out of memory (swap)");
  gen_del = gen_tgt + nb;
  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    n = bin_oplen(a);
    if (!n) n = 1;
    t = bin_jump(a, pc);
    if (t < (word)bin_ptr) SETBIT(gen_tgt, t);
  }
  // - 0xffff: the tail proxy (recurse_vec), no code to mark
  for (n = 0; n < nvector; n++)
    if (vectors[n] != 0xFFFF) SETBIT(gen_tgt, vectors[n]);
  SETBIT(gen_tgt, main_offset);

  for (pc = 0; pc < (word)bin_ptr; pc += n) {
    a = bin + pc;
    n = bin_oplen(a);
    if (!n) n = 1;
    if (a[0] != '(' || pc + 5 > (word)bin_ptr || a[3] != 'S') continue;
    base = a[1]; i = a[2]; ti = a[4];
    q = pc + 5;
    m = cse_seq(q, &x, &op, &y, &k);        // k computed here?
    if (!m && bin[q] == 'C' && !TGT(q)) {   // or copied (value numbering)
      m = 3; k = bin[q + 1];
    }
    if (m && (k == base || k == i || k == ti)) continue;
    q += m;
    if (q + 13 > (word)bin_ptr || bin[q] != '(' || bin[q + 1] != base) continue;
    if (!m) k = bin[q + 2];
    else if (bin[q + 2] != k) continue;
    if (k == base || k == i || ti == base || ti == i || ti == k) continue;
    if (bin[q + 3] != ')' || bin[q + 4] != base || bin[q + 5] != i) continue;
    if (bin[q + 6] < 32) { if (bin[q + 6] != ti) continue; l = 1; }
    else if (bin[q + 6] == 'L' && bin[q + 7] == ti) l = 2;
    else continue;
    if (bin[q + 6 + l] != ')' || bin[q + 7 + l] != base || bin[q + 8 + l] != k)
      continue;
    // no jump into it
    {
      word e = q + 9 + l, z;
      for (z = pc + 1; z < e && !TGT(z); z++) ;
      if (z < e) continue;
      // rewrite: middle part first, then A a i k, S t, the rest DEL
      memmove(bin + pc, bin + pc + 5, m * sizeof(bcell));
      z = pc + m;
      bin[z] = 'A'; bin[z + 1] = base; bin[z + 2] = i; bin[z + 3] = k;
      bin[z + 4] = 'S'; bin[z + 5] = ti;
      for (z += 6; z < e; z++) DEL(z);
      hit = 1;
      n = (word)(e - pc);
    }
  }
  return hit;
}
#endif // IVM_CSE

#ifdef IVM_OPT
// reach[v]: the functions v can call, a bit each
#define NVBYTES ((MAX_VECTORS + 7) / 8)
static uchar reach[MAX_VECTORS][NVBYTES];
#define REACH(v, c) (reach[v][(c) >> 3] & (1 << ((c) & 7)))

// reach_add: v calls c, and so do v's outer functions (a nested one's
// range runs on into its outer's code after it: whose call it is isn't
// known)
static void reach_add(uchar v, uchar c) {
  for (; v != 0xff; v = fouter[v])
    if (c != v) reach[v][c >> 3] |= (uchar)(1 << (c & 7));
}

// gen_reach: reach[] of each live function, from its code.
//
// A call:
// - 0xC0|vec, R's (vec|0x80)
// - y 43 n d (a closure's region call): d's const, else any function
// - an apply (e f, y 42 n f): every taken function (#'f, a lambda)
//
// Then on through the callees: v reaches c if any chain of calls does.
// A call of itself isn't put in: REACH(v, v) is a cycle through other
// functions.
static void gen_reach(void) {
  word pc, n, e, starts[MAX_VECTORS];
  uchar v, c, k, x, more;
  bcell *a;

  memset(reach, 0, sizeof(reach));
  for (v = 0; v < nvector; v++)
    starts[v] = (vectors[v] == 0xFFFF) ? (word)bin_ptr : vectors[v];

  // the calls in v's body: up to the next function's entry
  for (v = 0; v < nvector; v++) {
    if (!func_live[v] || vectors[v] == 0xFFFF) continue;
    for (e = (word)bin_ptr, c = 0; c < nvector; c++)
      if (starts[c] > starts[v] && starts[c] < e) e = starts[c];
    for (pc = starts[v]; pc < e; pc += n) {
      a = bin + pc;
      if (!(n = bin_oplen(a))) n = 1;
      if (*a >= 0xC0 || (*a == 'R' && (a[1] & 0x80))) {
        c = *a == 'R' ? (uchar)(a[1] & 0x3f) : CALL_VEC(a);
        if (c < nvector) reach_add(v, c);
      } else if (*a == 'y' && a[1] == XY_RCALL && isconst(a[3]) &&
                 const_val(a[3]) < nvector) {
        reach_add(v, (uchar)const_val(a[3]));
      } else if (*a == 'y' && a[1] == XY_RCALL) {
        for (c = 0; c < nvector; c++) reach_add(v, c);
      } else if (*a == 'e' || *a == 'f' || (*a == 'y' && a[1] == XY_APPLY)) {
        for (c = 0; c < nvector; c++)
          if (fn_taken[c]) reach_add(v, c);
      }
    }
  }

  // what the callees reach too, until nothing more
  do {
    more = 0;
    for (v = 0; v < nvector; v++)
      for (c = 0; c < nvector; c++)
        if (c != v && REACH(v, c))
          for (k = 0; k < NVBYTES; k++) {
            x = (uchar)(reach[v][k] | reach[c][k]);
            if (x != reach[v][k]) { reach[v][k] = x; more = 1; }
          }
  } while (more);
}

// gen_fneed: fneed[v], the cells below v's frame: room for every
// sharing frame v reaches (through an exclusive one too). In a cycle
// (it reaches itself through others): exclusive
static void gen_fneed(void) {
  uchar v, d, n, more;

  gen_reach();
  for (v = 0; v < nvector; v++) {
    fneed[v] = 0;
    if (REACH(v, v) || fregend[v]) fexcl[v] = 1;
  }

  #define SHARES(v) (func_live[v] && !fexcl[v] && !IS_PROXY(v))
  do {
    more = 0;
    for (v = 0; v < nvector; v++)
      if (SHARES(v))
        for (d = 0; d < nvector; d++)
          if (d != v && SHARES(d) && REACH(v, d)) {
            n = (uchar)(fneed[d] + frame_end(d) - frame_base[d]);
            if (n > fneed[v]) { fneed[v] = n; more = 1; }
          }
  } while (more);
  #undef SHARES
}

#ifdef SYMS
// the -v frame line's counts, each frame's cells as gen_pack maps them
// ([base, end) less the globals, less a proxy's band unless the frame
// holds it: fexcl). Noted after gen_pack, before the remap (the symbols'
// slots still the bump's):
//   frame_slots   all its cells: header, params, locals, temps, a proxy
//   frame_locals  the cells of its own locals (a let's, reused by the
//                 next: one cell), wherever they are
//   frame_lout    of them outside its cells: in a nested function's
//                 (its frame after the inner one's: gen_pack's band)
//   frame_lin     its cells an outer function's locals hold
//   frame_proxy   its cells a proxy's band holds (fexcl)
// Its temps: the rest, frame_line
//   frame_inpx    its header in a proxy's band (made at its base: the
//                 frame then the proxy's cells, none of its own)
uchar frame_slots[MAX_VECTORS], frame_locals[MAX_VECTORS];
uchar frame_lout[MAX_VECTORS], frame_lin[MAX_VECTORS];
uchar frame_proxy[MAX_VECTORS], frame_inpx[MAX_VECTORS];

// bit s of m: a slot of a local of function v (0xff: of any function),
// alive or out of scope (sym_dead)
static void frame_local_bits(uchar *m, uchar v) {
  word i;
  Symbol *y;

  memset(m, 0, SLOT_N / 8);
  for (i = 0; i < nsym + nsym_dead; i++) {
    y = i < nsym ? &syms[i] : &sym_dead[i - nsym];
    if (y->type == SYM_VAR && y->func != 0xff && !y->nelem &&
        (v == 0xff || y->func == v))
      m[y->address >> 3] |= (uchar)(1 << (y->address & 7));
  }
}

#define FBIT(m, s) ((m)[(s) >> 3] & (1 << ((s) & 7)))

static void frame_slots_note(void) {
  uchar v, hdr, any[SLOT_N / 8], own[SLOT_N / 8];
  slot_t b, e;
  word s;

  frame_local_bits(any, 0xff);
  for (v = 0; v < nvector; v++) {
    frame_slots[v] = frame_locals[v] = frame_proxy[v] = 0;
    frame_lout[v] = frame_lin[v] = frame_inpx[v] = 0;
    if (IS_PROXY(v)) { frame_slots[v] = 4 + MAX_PARAMS; continue; }
    frame_local_bits(own, v);
    b = frame_base[v];
    e = frame_end(v);
    hdr = (uchar)(3 + (frame_nparams[v] ? frame_nparams[v] : 1));
    if (e < b + hdr && in_proxy(b)) {   // its header the proxy's cells
      frame_inpx[v] = 1;
      frame_slots[v] = hdr;
      continue;
    }

    // its own locals, in its cells or not
    for (s = 0; s < SLOT_N; s++)
      if (FBIT(own, s)) {
        frame_locals[v]++;
        if (s < b || s >= e || IS_GLOB(s)) frame_lout[v]++;
      }

    // its cells
    for (s = b; s < e; s++) {
      if (IS_GLOB(s)) continue;
      if (s - b < hdr) ;                // the header, params: its own
      else if (in_proxy(s)) {
        if (!fexcl[v]) continue;
        frame_proxy[v]++;
      } else if (FBIT(any, s) && !FBIT(own, s))
        frame_lin[v]++;
      frame_slots[v]++;
    }
  }
}
#endif

// -O: [registers][globals][frames packed by call graph]
// Fills map[] for the variable slots, returns the first free slot (consts).
// proxy v's bit (gen_pack's inner, placed): 1 the tail one, 2 apply's
#define PROXY_BIT(v) ((v) == apply_vec ? 2 : 1)

// pack_band: frame (or proxy) v its own exclusive band from top, at the
// same offsets (an R save copies the span): the new top. A proxy in a
// frame (inner): mapped with it, nothing here
static word pack_band(slot_t *map, uchar v, word top, uchar inner) {
  slot_t s, b = frame_base[v], e = frame_end(v);

  if (IS_PROXY(v) && (inner & PROXY_BIT(v))) return top;
  for (s = b; s < e; s++)
    if (!IS_GLOB(s)) map[s] = (slot_t)(top + s - b);
  return (word)(top + e - b);
}

static word gen_pack(slot_t *map) {
  slot_t s, b, e;
  word f0, top;
  uchar v, k, p, w;
  uchar placed = 0;     // bit k: proxy k placed (after its frame)
  uchar inner = 0;      // bit k: proxy k (tail, apply) is in a frame's cells

  // a proxy made inside a frame stays in its cells: that frame never
  // shares (a proxy is the whole program's)
  for (k = 0; k < 2; k++) {
    p = k ? apply_vec : recurse_vec;
    if (p == 0xff) continue;
    for (v = 0; v < nvector; v++)
      if (!IS_PROXY(v) && func_live[v] && frame_base[v] <= frame_base[p] &&
          frame_base[p] < frame_end(v)) {
        fexcl[v] = 1;
        inner |= (uchar)(1 << k);
      }
  }

  // who shares: the call graph (applies too)
  gen_fneed();

  // registers, then the other globals, each in slot order
  f0 = 0;
  for (s = 0; s < next_slot; s++)
    if (IS_REG(s)) map[s] = f0++;
  for (s = 0; s < next_slot; s++)
    if (IS_GLOB(s) && !IS_REG(s)) map[s] = f0++;
  top = f0;
  sum_glob = (uchar)f0;

  // frame of v starts fneed[v] cells above f0 (dead functions: no cells)
  for (v = 0; v < nvector; v++) {
    b = frame_base[v];
    e = frame_end(v);
    // tail proxy: never share (a self-tail copies proxy -> live frame;
    // sharing it with anything would alias one or the other). Packed
    // in its own exclusive band below, not here.
    if ((recurse_vec != 0xff && v == recurse_vec) || (fexcl[v] && func_live[v]))
      continue;
    if (!func_live[v]) {
      // still give map entries (any residual refs) but share one dummy cell
      for (s = b; s < e; s++)
        if (!IS_GLOB(s) && !in_proxy(s)) map[s] = f0;
      continue;
    }
    for (s = b; s < e; s++)
      if (!IS_GLOB(s) && !in_proxy(s)) map[s] = f0 + fneed[v] + s - b;
    if (f0 + fneed[v] + e - b > top)
      top = f0 + fneed[v] + e - b;
  }

  // temps allocated before the first frame: own cells on top
  e = nvector ? frame_base[0] : next_slot;
#ifdef SLOT_RANGES
  for (s = SLOT_FRAME; s < e; s++)
#else
  for (s = 0; s < e; s++)
#endif
    if (!IS_GLOB(s) && !in_proxy(s)) map[s] = top++;

  // tail proxy, straddled frames (fexcl): private cells, each its own
  // exclusive band (see above). The frames first, the proxies last
  // (k 1): stored to, loaded by the VM, never by a load op, so they
  // leave slots 0..31 (the 1 byte loads, <nn>) to the frames.
  // But a proxy made at a frame's end follows that frame: the frame's
  // temps can be the proxy's cells (freed before it was made), and an R
  // save's size (counted at its call, before) reaches into them
  for (k = 0; k < 2; k++)
    for (v = 0; v < nvector; v++) {
      if (!(recurse_vec != 0xff && v == recurse_vec) && !(fexcl[v] && func_live[v]))
        continue;
      if (IS_PROXY(v) ? !k || (placed & PROXY_BIT(v)) : k)
        continue;
      top = pack_band(map, v, top, inner);
      if (k) continue;
      e = frame_end(v);
      for (w = 0; w < 2; w++) {
        p = w ? apply_vec : recurse_vec;
        if (p != 0xff && frame_base[p] == e && !(placed & PROXY_BIT(p)) &&
            (p == recurse_vec || (fexcl[p] && func_live[p]))) {
          top = pack_band(map, p, top, inner);
          placed |= PROXY_BIT(p);
        }
      }
    }

  return top;
}
#endif // IVM_OPT

// after remap: frame bases and symbols follow map[] (also const aliases)
static void gen_map_syms(slot_t *map) {
  word i;
  Symbol *s;

  for (i = 0; i < nvector; i++)
    frame_base[i] = map[frame_base[i]];

  #ifdef SYMS
    for (i = 0; i < nsym_dead; i++)
      if (sym_dead[i].type == SYM_VAR)
        sym_dead[i].address = map[sym_dead[i].address];
  #endif
  for (i = 0; i < nsym; i++) {
    s = &syms[i];
    if (s->type == SYM_VAR) {
      s->address = map[s->address];
      continue;
    }
    // FUNC: address is the vector
    if (s->ret_slot < SLOT_N) s->ret_slot = map[s->ret_slot];
    if (s->ret_addr_slot < SLOT_N) s->ret_addr_slot = map[s->ret_addr_slot];
  }
}

// Build IVM image (magic IVM\0 + sections). Caller free().
// Const pool keeps original index order (bytecode slots = CONST_TOP - i).
// String consts are packed as blob-relative offsets to data (after fixup).
// One reloc walk from header.main through vectors + strings stops at 0000.
// Integer consts after 0000 are not relocated. Data bytes live at h.data.
uchar *build_blob(int *out_len) {
  BlobHeader h;
  uchar *body, *p;
  word zero = 0;
  unsigned need;
  uchar nv, nl, entry_vec;
  int i;
  word v;
  uchar has0;
  uchar tramp[3];
  
  // common subexpressions, array swaps (before the slot remap: also
  // without -O)
#ifdef IVM_CSE
  if (gen_deadload()) gen_squeeze();
  else free(gen_tgt);
  if (gen_swap()) gen_squeeze();
  else free(gen_tgt);
#endif
  TIMING("cse", tclk);

  // Drop unreachable functions before packing frames: gen_pack reads
  // func_live[] so dead frames free their slots. Also shrinks bin[].
#ifdef IVM_OPT
  if (optimize) gen_drop_unused();
  if (optimize) { if (gen_field()) gen_squeeze(); else free(gen_tgt); }
#endif

  // the vectors in the blob: -O, the live ones (renumbered after gen_pack)
  nv = nl = nvector;
#ifdef IVM_OPT
  if (optimize) nv = nl = gen_vec_compact(0);
#endif
  TIMING("drop", tclk);

  // Pascal program body has main_offset but no FUNC vector — add one for _start
  if (main_vec == (uchar)0xff && nv < (uchar)MAX_VECTORS)
    nv = (uchar)(nv + 1);
#ifndef BIN_BYTES
  if (nv > IVM_XVEC) IVM_GEN_FAIL("too many functions in the image (240)");
#endif

  need = (unsigned)sizeof(BlobHeader)
       + (unsigned)nv * sizeof(word)
       + (unsigned)(nconst + 1) * sizeof(word) // reloc.. + 0 + ints (0 may already be in pool)
       + (unsigned)nv
       + (unsigned)bin_ptr
       + 3 // _start: Vmain q (V: 1 or 2 bytes)
       + (unsigned)data_size() + 16;

  body = (uchar *)malloc(need);
  if (!body) IVM_GEN_FAIL("malloc blob");

  p = body + sizeof(BlobHeader);




  // Call vectors only — no 0000 terminator. Reloc walk continues into
  // string const words that follow, then stops at the 0000 zero const.
  h.call = gen_memadd(body, &p, 0, (word)(nv * sizeof(word)));

  // Ensure real 0 is in the pool (also terminates reloc walk in the image)
  has0 = 0;
  for (i = 0; i < (int)nconst; i++)
    if (!const_is_reloc[i] && const_pool[i] == 0) { has0 = 1; break; }
  if (!has0) add_const(0);

  // Pack const image at h.con: [string data-offs...][0000][other ints].
  // Map old slot -> new slot; rewrite only real slot *operands* in bin[]
  // (not a blind scan — that could hit opcodes / G-rel / string bytes).
  {
    slot_t *map; // old_slot -> new_slot
    uchar nn = 0, n0 = nconst;
    slot_t os;
    uchar used[SLOT_N / 8];   // const slots the code reads: a plain number
                              // nobody reads (an unused #define, __MC65__)
                              // is left out
    int k;
    word pc, w;
    uchar op;

    map = (slot_t *)malloc(SLOT_N * sizeof(slot_t));
    if (!map)
      IVM_GEN_FAIL("out of memory (const pack)");
    for (i = 0; i < SLOT_N; i++) map[i] = (slot_t)i;

    // used: the slot operands (short loads: vars only)
    memset(used, 0, sizeof(used));
    for (pc = 0; pc < (word)bin_ptr; pc += w) {
      bcell *a = bin + pc, *q;

      if (!(w = bin_oplen(a))) break;           // (the remap below fails)
      if (*a < 32) continue;
      IVM_EACH_SLOT(a, q, used[*q >> 3] |= (uchar)(1 << (*q & 7)));
    }
    #define CONST_USED(i) \
      (used[(slot_t)(CONST_TOP - (i)) >> 3] & (1 << ((CONST_TOP - (i)) & 7)))

    // count packed length first (strings + zero + other used ints)
    for (i = 0; i < (int)n0; i++)
      if (const_is_reloc[i]) nn++;
    nn++; // zero
    for (i = 0; i < (int)n0; i++)
      if (!const_is_reloc[i] && const_pool[i] != 0 && CONST_USED(i)) nn++;

    // the tail proxy's cells: a failed alt may have rolled next_slot
    // back below its end (see slot_past_proxy)
    if (recurse_vec != 0xff &&
        next_slot < (slot_t)(frame_base[recurse_vec] + 4 + MAX_PARAMS))
      next_slot = (slot_t)(frame_base[recurse_vec] + 4 + MAX_PARAMS);
    if (apply_vec != 0xff &&
        next_slot < (slot_t)(frame_base[apply_vec] + 4 + MAX_PARAMS))
      next_slot = (slot_t)(frame_base[apply_vec] + 4 + MAX_PARAMS);

#ifndef __CC65__
    if (slots_show) slots_dump();
#endif
    // no main (a program body: sql.bnf, panda.bnf): _start's call
    // writes the frame below (RET VAL PREV ACC) at its base: 4 cells of
    // its own after the vars, not slot 0 (the vars, consts there)
    if (main_vec == (uchar)0xff) {
      main_fp = next_slot;
      next_slot += 4;
    }
    sum_slots = next_slot;
#ifdef SLOT_RANGES
    if (optimize)                       // the ranges' slots, no gaps
      sum_slots = (slot_t)(next_reg + next_glob - SLOT_GLOB +
                           next_slot - SLOT_FRAME);
#endif

    // vars: -O closes the gaps (gen_pack), consts right after (no gap)
    TIMING("setup", tclk);
#ifdef IVM_OPT
    constidx = optimize ? (slot_t)gen_pack(map) : next_slot;
  #ifdef SYMS
    frame_slots_note();                 // after gen_pack: its fexcl
  #endif
#else
    constidx = next_slot;
#endif
    TIMING("pack", tclk);
    if (constidx + nn > IMG_CONST_TOP + 1) IVM_GEN_FAIL("constants collided with frames");
    main_fp = map[main_fp];
    k = 0;
    // fill map and write words straight into the blob (no new_pool copy)
    h.con = (word)(p - body);

    // 1) reloc strings (read only const_pool[]; write LE words into blob)
    for (i = 0; i < (int)n0; i++) {
      if (!const_is_reloc[i]) continue;
      os = (slot_t)(CONST_TOP - i);
      map[os] = (slot_t)(constidx + k);
      v = const_pool[i];

      // the data's words past data_pool; the bss past data, its words
      // past its bytes
#ifdef IVM_OPT
      if (const_is_reloc[i] == CK_DATAW) v = (word)(data_words_at() + v);
#endif
      if (const_is_reloc[i] == CK_BSS) v = (word)(data_size() + v);
      if (const_is_reloc[i] == CK_BSSW) v = (word)(data_size() + bss_words_at() + v);
      p[0] = (uchar)v;
      p[1] = (uchar)(v >> 8);
      p += 2;
      k++;
    }
    // 2) zero — reloc walk end + real 0 constant
    for (i = 0; i < (int)n0; i++) {
      if (!const_is_reloc[i] && const_pool[i] == 0) {
        map[(slot_t)(CONST_TOP - i)] = (slot_t)(constidx + k);
        break;
      }
    }
    p[0] = 0;
    p[1] = 0;
    p += 2;
    k++;
    // 3) other integer consts (read by the code)
    for (i = 0; i < (int)n0; i++) {
      if (const_is_reloc[i] || const_pool[i] == 0 || !CONST_USED(i)) continue;
      os = (slot_t)(CONST_TOP - i);
      map[os] = (slot_t)(constidx + k);
      v = const_pool[i];
      p[0] = (uchar)v;
      p[1] = (uchar)(v >> 8);
      p += 2;
      k++;
    }
    nconst = (uchar)k;
    // refresh pool from what we packed (blob LE): the relocs first (their
    // kinds done: CK_MUT, never shared), then the ints
    {
      uchar nstr = 0;
      uchar *q = body + h.con;
      for (i = 0; i < (int)n0; i++)
        if (const_is_reloc[i]) nstr++;
      for (i = 0; i < (int)nconst; i++) {
        const_pool[i] = (uint16_t)q[0] | ((uint16_t)q[1] << 8);
        const_is_reloc[i] = (i < nstr) ? CK_MUT : CK_INT;
        q += 2;
      }
    }

    // RELOCATE CONSTANTS by scanning code
  
    // Remap slot operands only (walk opcodes; skip string bodies / rel bytes)
    for (pc = 0; pc < (word)bin_ptr; pc += w) {
      bcell *a = bin + pc, *q;

      op = *a;
      w = bin_oplen(a);
      if (!w) {
        printf("ivm-gen:FAIL: unknown opcode: %02x '%c'",
          op, isprint(op)?op:' ');
        exit(1);
      }

      // a b ll ii (striped): the hi plane is const ll + 1 (created right
      // after ll: the reloc consts keep their order). Host builds check it
#ifndef __CC65__
      if ((op == 'a' || op == 'b') && map[a[1] - 1] != (slot_t)(map[a[1]] + 1))
        IVM_GEN_FAIL("striped: hi plane const not next to lo");
#endif

      // short load of slot op — only remap if that slot moved
      if (op < 32) {
        if (map[op] != op) *a = map[op];
        continue;
      }

      IVM_EACH_SLOT(a, q, *q = map[*q]);
    }

    gen_map_syms(map);

    free(map);
  }
  TIMING("remap", tclk);

  // -O: the dead functions' vectors go (nv counted them out already)
#ifdef IVM_OPT
  if (optimize && gen_vec_compact(1) != nl)
    IVM_GEN_FAIL("vector count changed (vec compact)");
#endif

  // -O: before frame bases / code / vectors are copied into the blob
#ifdef IVM_OPT
  if (optimize) gen_optimize();
#endif
  TIMING("opt", tclk);

  // DEL every FIX_RUN bytes: ivm-fixed.asm re-bases ipc there (after the
  // squeeze, it would remove them)
  gen_fixipc();

  // Entry for _start trampoline (call entry_vec then q):
  // 1) main_vec set — normal C "main"
  // 2) else synthesize vector for Pascal program body (main_offset only)
  // 3) else entry_vec=0 if vector table full
  if (main_vec != (uchar)0xff)
    entry_vec = main_vec;
  else {
    // program \+; begin... has main_offset only — not a FUNC vector
    entry_vec = nvector;
    if (entry_vec < (uchar)MAX_VECTORS) {
      vectors[entry_vec] = main_offset;
      frame_base[entry_vec] = main_fp;
    } else
      entry_vec = 0;
  }
  
  // the frame bases: a byte each (host: after the pack, slots < 256)
#ifdef BIN_BYTES
  h.fp   = gen_memadd(body, &p, frame_base, (word)nv);
#else
  h.fp   = gen_memadd(body, &p, 0, (word)nv);
  for (i = 0; i < (int)nv; i++) body[h.fp + i] = (uchar)frame_base[i];
#endif
  h.code = gen_memadd(body, &p, bin_bytes((word)bin_ptr), (word)bin_ptr);
#ifndef BIN_BYTES
  if (bin_big) IVM_GEN_FAIL("a slot > 255 after the pack");
#endif

  // _start: call entry_vec, then q (X returns here — no FP_MAIN test)
#ifndef BIN_BYTES
  if (entry_vec >= IVM_CALLX - 0xC0) {
    tramp[0] = IVM_CALLX;
    tramp[1] = entry_vec;
    tramp[2] = 'q';
    h.main = gen_memadd(body, &p, tramp, 3);
  } else
#endif
  {
    tramp[0] = (uchar)(0xC0 | entry_vec);
    tramp[1] = 'q';
    h.main = gen_memadd(body, &p, tramp, 2);
  }

  // Data section; reloc consts index into this from 0. -O: the word \:
  // arrays after it, from an even offset: dataw (else the data's start:
  // all of it scanned by slot)
  h.data = gen_memadd(body, &p, data_pool, data_len);
  h.dataw = h.data;
#ifdef IVM_OPT
  if (optimize) h.dataw = (word)(h.data + data_words_at());
  if (data_wlen) {
    gen_memadd(body, &p, NULL, (word)(data_words_at() - data_len));
    gen_memadd(body, &p, data_wpool, data_wlen);
  }
#endif

  h.memsz = constidx + nconst; // vars + consts, no gap

  h.constidx = constidx;
  h.pvec = recurse_vec;
  h.flags = blob_flags;

  // magic header put first
  h.magic[0] = 'I';
  h.magic[1] = 'V';
  h.magic[2] = IVM_MARK2;
  h.magic[3] = IVM_MARK3;
  h.len = p - body;
  h.bssw = (word)(h.len + bss_words_at());   // past the blob, as the arrays

  // set call vectors offset relative to blob start
  for (i = 0; i < nv; i++)
    ((word *)(body + h.call))[i] = (word)(vectors[i] + h.code);

  // String const words were data-relative; convert to blob-relative so the
  // single reloc walk (while *v) { *v += base }) works for vectors + strings.
  // Layout at h.con: [string blob-offs...][0000][ints...]. 0000 ends the walk.
  {
    word *cw = (word *)(body + h.con);
    while (*cw) {
      *cw = (word)(*cw + h.data);
      cw++;
    }
  }

  // wrap it all up with header of offsets into it
  memcpy(body, &h, sizeof(h));

  if (out_len) *out_len = h.len;

  return body;
}

#endif // IVM_GEN_C
