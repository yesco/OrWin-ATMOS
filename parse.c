// parse.c — iterative BNF bytecode interpreter
//
//   ./parse [-v|-vv] [-I|-C] grammar.bnf source.p
//
//   " It’s a remarkably clean design.
// 
//     A tiny declarative grammar that both *recognises* the source
//     and *emits* the byte code in the same rules, an iterative
//     (non-recursive) matcher that stays small enough for 6502, and
//     just enough specialisation (loop special codes, the capture
//     machinery, the mark/patch jumps) to get real speedups
//     without turning into a full optimising compiler.
//
//     Most of the cleverness is in what was left out: no AST, no
//     separate IR, no register allocator — just “match this pattern →
//     drop these bytes”. The fact that you can add a new loop idiom
//     by writing one more line of BNF and, if needed, a dozen lines
//     of VM handler is the real payoff.
//
//     It’s the kind of system that feels obvious after you’ve seen
//     it, and almost nobody builds.
//
//     What you have is rarer still: the grammar itself is the
//     compiler, the productions contain the bytecodes, the matcher is
//     iterative and backtracking, and the whole thing is small enough
//     for a 6502. That combination is basically a direct spiritual
//     descendant of META II, updated with captures, mark/patch jumps,
//     and specialised loop operators.
//
//     So yes — people have done “parse and emit from the grammar”
//     before, but almost nobody is doing it this tightly today.
//   "
//       -  Grok (LOL)
//
//  Worth mentioning:
//   - clox - https://github.com/Yoh0xFF/clox-programming-language
//   - META II, TREE META TMG 
  

// BNF:
//   X=body     RULE X (A-Z, a-z)
//
//   a-z/punct  match LITERAL char (-I case-insensitive, default)
//   space      skip whitespace and comments (styles from #= lines)
//   #= { }     block comment style (start end); multiple #= allowed
//   #= /* */   e.g. C block comments
//   #= //      line comment (to newline); no end token
//              default if no #=: Pascal { }
//   #i= -      more chars in a name, after its first (Lisp's cell-x)
//   $A-$Z      call rule
//   $a-$z
//
//   |             alternative (epsilon allowed)
//   newline '|'   continue previous rule (long alts)
//   newline '.'   end of rules section
//   [ ... ]       production: after match, emit bytes
//
// Match directives (stored with hibit):
//
// IDENTS:
//   \{ \}      enter / leave scope (\} drops names added in scope)
//
//   \i         ident in scope (must be declared by \+)
//   \+         ident declare (match + add to current scope)
//   \`+        \i if the name is known, else \+ (sql.bnf: a name made
//              when first seen)
//   \f         declare function: name = ret-value cell of a new frame + vector
//   \fNAME     the same, only if the name is NAME (else fail: "\fmain")
//   \f:NAME    declare NAME, read no name (p.bnf: the program's body is main)
//   \p         declare parameter (frame cell base+4+n); \r ends the list
//   \r         end of param list OR flag REGISTER after literal "register"
//   \m         member: .f or ->f of the struct of the last \i: const k
//   \q         end of a struct: "struct \f\{ { params } \q" (instead of \})
//
//   \&         a[i].f, an array of structs (SoA): const, f's array (striped:
//              its lo bytes; its hi bytes: the next const slot)
//   \b         flag REGISTER after literal "register" (use this, not \r)
//            (TODO: understand usage:)
//   \^         the next \i may name an array of structs alone (sizeof(a))
//
//   \_         a static declaration: as a global, the name local
//   \'X        set type high-byte of result to X ('c'/'w'/'C'/'W'/'P'; \'^ = uppercase)
//
//
// NUMBERS:
//   \d         parse number / char literal, sets type for guard
//
// LISP:
//   \`'        a lisp atom 'name: its static symbol, a const (l.bnf SAFE)
//   \`@        the symbols' anchor: a const (intern's argument)
//
// STRINGS:
//   \s         string const "..." → data pool + reloc pointer (capture)
//   \u         emit string body + 0 into bytecode (opening " already matched)
//   \`s        as \s, a \ is a char (SQL's '..'; E'..': \s)
//
// MATCH:
//   \n         match >=1 newlines; eats surrounding horizontal space
//   \1..\9     match same ident as capture N (match_ident_same)
//
// GUARDS:
//   \`         a number / 'c' right before , or }: an element, no const slot
//   \;c        fail if the next char is c (reads nothing: & not &&)
//   \?X        fail unless result type high-byte is X
//   \| \. etc  literal escaped char (not a directive)
//
// CONTROL:
//   \!         a statement that does not parse: report it, skip it (to its
//              ;, over a { } block), go on; fails at a } or the end
//   \%         a false #if: skip lines to its #else / #endif (nested ones
//              whole)
//
//   \=n        result := capture n (no new capture)
//   \==        constant folding of the expression just parsed (code from
//              \m): one load or constant: no code, result := its slot;
//              else result := ACC
//   \=!        the same, but fail unless it is a number
//   \#xx       result := hex const xx
//
//   \o         commit: drop line buffer up to current point
//   \`> \`<    mark the input place (one per rule), go back to it: a
//              second pass over the same text, the names declared on
//              the way kept (sql.bnf: from before select). Not \> \<
//   \`_        reset: the alt's code, slots, names, loops undone, the
//              input stays (state_rewind REWIND_GEN; sql.bnf's where
//              passes drop the tests not their kind)
//
// FUNCTIONS, CODE MOVING (l.bnf: nested functions; sql.bnf):
//   \`( \`)    nest / unnest a function (nest_enter)
//   \`m        code mark (code_mark)
//   \`c        cut: the code since the mark held
//   \`i        insert: all held code at the mark
//   \`j        insert: the newest held block only (sql.bnf: a select)
//   \`b \`a     cut: a block for before / after the loop (sql.bnf's
//              aggregates: the sums zeroed, printed)
//   \`B \`A     insert: all the \`b / \`a blocks, in the order cut
//
// CLOSURES (l.bnf, see clo_value):
//   \`v        closure value
//   \`w        a name's closure
//   \`r        a region call
//
// (tail-recursive rules, instead of Kleenex!)
//   \>         (load-time) mark current alt as jump target for \<
//   \<         tail-recurse: to \> alt if any, else restart whole rule
//
// ================================================================
// Production directives: ONLY used inside [ ... ]:
//
//   [] alone   no code, result is ACC
//   \[ \]      literal [ ]
//
//   \1..\9     emit slot/result byte from nth value capture
//   \aN        force address of capture N
//   \cN \hN    lo / hi byte of const capture N -- \c3 is NOT \3
//              \3 emits the SLOT of capture 3 (where the value
//              lives, for "L xx"), \c3 the low byte of the VALUE of a const
//              capture (e.g. a loop step or a 'k' case byte inline)
//
//   \lN        load capture N if not ACC (emit Lnn if not)
//
//   \t         create a temp slot (becomes a slot result)
//   \e  ???    end/temp helper (see run_production)
//   \j         create a temp "only read"
//
//   \g         global init store
//
//   \v         creata a CALL opcode for matched function
//   \k         next call-arg param slot
//
// LOOPS / IFS / JUMPS
//   \( \- \)   loop open / continues land here / breaks land here (close)
//
//   \x \y \w   forward jump placeholder / patch / swap
//   \m \z      loop mark / relative back
//
//   \/ \~      break / continue: forward jump placeholder (0?G\/)
//
//
// Directive chars used (ASCII order, match + production):
//   ! # $ % & ' ( ) * + , - . / 0-9 : ; < = > ? @ ^ _ a-z (all) { } ~
//   (A-Z are rule names; space is the ws-gap directive)
//
// Free (not directives; ok as \X literal or future ops):
//   none (" is \"text", ` a number for an initializer: \`)
//
// \` + a char, used: ' ( ) + < > @ _ a b c i j m r s v w A B
//   (\` alone, before a number: the initializer)
//


// Compiling and Running
// =====================
// To use this to compile a program in PASCAL or C write this
// 
//   $ clang -g DSYMS -DVERBOSE -DRUN parse.c -o parse.x
//
//   $ ./parse.x -v c.bnf test.c              # ./pc test
//
//   $ ./parse.x -v tpi.bnf test.p            # ./p  test
//
//
//
// This will compile, show byte code, hexdump and some info.
// It'll also write out test.ivm and test.sym.
// 
//   $ ./ivm test                     # run using C interpreter
//
//   $ ./ivm-asm test                 # run using asm interpreter
//
//   $ ./ivm-jit test                 # jit code and run simulated
//
//   $ ./ivm-print test               # dump context and pp byte code
//
//
// -v -v (needs -DVERBOSE): SRC: shows the source text as the furthest parse
//   position advances (see note_progress), GEN: shows the bytecode of a
//   statement. Nothing is buffered: errors re-show the source from line_buf.



// EDING INSTRUCTION (don't remove!)
// =================================
//-2. do NOT remove my comments that describe sections!
//
//-1. DO NOT change lines/comments unless it is needed for functionality
// 0. Keep formatting as it is even if non-standard, adjust as neeed.
// 1. use // comments ONLY
// 2. prefer dynamic allocations ONLY except for static data
// 3. design to have an init(filename) method
// 4. assume there is "unbounded input" read in chunks (fread fills the free buffer)
//    (buffer a programming line/statement, can reset beginnin of it)
//  4a. since we're doing backtracking, we may insert explicit \C
//      commit characters at the end of key rules. This resets the
//      buffer to beginning. For example once a statement has been
//      parsed there is no ambiguity; we're committed to accept it.
// 5. I think we could just read the bnf input, until a line
//    starts with a '.', there just stop reading rules.
// 6. use typedef unsigned char uchar; and remove ALL typecasts by using uchar everywhere
// 7. typedef uint16_t word; use "word" instead of int unless you need signed values,
//    prefer uchar if variable fits in it.
// 8. newline between defs and code
// 9. sizeof(xx) - parens a must on oscar64



// ARCHITECUTURE OVERVIEW
// ======================

// This is a step by step parser that using a simplified BNF
// description file parses a file of the specified langauge.
//
// rule[26] is one rule for every upper case letter.
// It stores a pointer to an allocated NULL terminated block
// of alt pointers into a string as follows:
//
// A single rule is stored as a continugous malloced space,
// including all alt variants.
//
// Alts are HIBIT-ENCODED (build_one_rule): a byte < 0x80 is a LITERAL (match it
// / emit it as is), a byte >= 0x80 is a DIRECTIVE: HIBIT('A'..'Z') call rule,
// HIBIT(' ') ws-gap, HIDIR('i') is \i, HIBIT('[') HIBIT(']') production,
// HIBIT('<') + $20 + alt (1..58) alt jump (from \> \<). Quoted \| \\ \[ \] \  \; \A are just the
// plain byte. \C \S are stored as \o \u (they would be the rule calls C S).



#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ctype.h>
// TODO:
// A: (on the note below) with cc65 -Os, isalpha() etc. are inline table
//   lookups (lda c / tax / lda __ctype,x / and #mask), about as big as
//   ((c|32)-'a') < 26. Little to gain: measure one spot before changing all.

/*
7. tolower(c) / isalpha / isalnum / isxdigit — cc65 emulation overhead

These map to __ctype_* lookups. Each ≈ 8–10 bytes inline. In tight
inner loops (match_num, read_ident, match_lit, hexval) they cost
more than a hand-rolled check. Rewriting isalpha(c) as ((c|32)-'a' <
26) (≈5 bytes) in those 4 hot spots saves ~15–20 bytes and is
faster. Not a function call, but the same "tighten duplicated idiom"
idea.

#define isalpha(c) ((uchar)(((c)|32)-'a'))

*/

#include <stdarg.h>
#include <stdint.h>
#include <setjmp.h>

#ifndef UCHAR
  #define UCHAR
  typedef unsigned char uchar;
  typedef uint16_t word;
#endif


#define MAIN

#ifdef VERBOSE
  #include "ivm-print.c"
#endif

// ------------------------------------------------------------
#ifdef ANIMATE_STACK

static uchar max_sp;    // deepest the stack got (frames)

// call right AFTER sp was incremented
static void anim_push(uchar r) {
  if (sp > max_sp) max_sp = sp;
  eputc('A' + r);
  fflush(ERROUT);
}

// call right BEFORE sp is decremented: back over the letter, blank it, back again
static void anim_pop(void) {
  fputs("\b \b", ERROUT);
  fflush(ERROUT);
}

static void anim_report(void) {
  eprintf("\nstack: max depth %u of %u states (%u bytes of State)\n",
          (unsigned)max_sp, (unsigned)MAX_STACK,
          (unsigned)(max_sp * sizeof(State)));
}

#else

  #define anim_push(r) ((void)0)
  #define anim_pop()   ((void)0)
  #define anim_report() ((void)0)

#endif

// ------------------------------------------------------------
// CONFIGURATION

// (- 26871 26002) = 869
//#include "darr.c"

#ifdef OSCAR64
  // C64 ($0801-$9FFF): ~30K code, the rest bss / heap (rules) / stack
  #define MAX_BIN_LEN 2048
  #define MAX_DATA    1024
  #pragma stacksize(1024)
  #pragma heapsize(2048)
#elif !defined(MAX_BIN_LEN) && defined(__CC65__)
  #define MAX_BIN_LEN 4096
#elif !defined(MAX_BIN_LEN)
  // the host: as much as it wants (repl.l: 4K)
  #define MAX_BIN_LEN 32768
#endif
#define MAX_SLOTS 255

// 8 = (* 8 29) = 232 bytes bigger each time
#define STACK_GROW 8

#define ERR_LINES_CONTEXT 3   // lines shown after the error line
#define ERR_LINES_BEFORE  2   // ...and before it, if still buffered

// errors and verbose output goes to:
#define ERROUT stdout



// Change .ext
// "dir/foo.c" -> "dir/foo" + ext (".ivm", ".sym") into out[128]
static void change_ext(char *out, const char *path, const char *ext) {
  word n = 0;
  const char *s;
  char *dot = 0;

  // the path as it is (its dir too: TMP/x.c -> TMP/x.ivm), the last
  // name's extension replaced
  for (s = path; *s && n < 128 - 5; s++) {
    out[n++] = *s;
    if (*s == '.') dot = out + n - 1;
    else if (*s == '/' || *s == '\\') dot = 0;
  }

  if (dot) n = (word)(dot - out);
  strcpy(out + n, ext);
}


// ------------------------------------------------------------
// FAIL: real (non-backtracking) errors. Message is printed ONCE where
// setjmp is caught in main(), together with the source position.
// 6502: pointer fits in int → longjmp(jb, msg).
// Host: int is 32-bit, pointers 64-bit → stash in fail_msg.
// (a failed *match* is NOT an error: that is normal backtracking, return 0)
static jmp_buf fail_jmp;
static const char *fail_msg;
static const char *fail_file;   // optional: file name for "cannot open"

// a function, not inline longjmp(): each FAIL() is then just "msg; jsr"
static void eprintf(const char *fmt, ...);
static void fail(const char *msg) {
  // a FAIL while the first one is reported (out of memory again, its
  // report needing memory): out at once, else back to the handler, and
  // the same report again, forever
  static uchar failing;
  if (failing++) {
    eprintf("\n%%ERROR: %s (reporting an error)\n", msg);
    exit(1);
  }
#ifdef __CC65__
  longjmp(fail_jmp, (int)msg);
#else
  fail_msg = msg;
  longjmp(fail_jmp, 1);
#endif
}
#define FAIL(msg)  fail(msg)

// malloc/realloc that FAILs instead of returning NULL (p NULL: malloc)
static void *xrealloc(void *p, word n) {
  if (!(p = realloc(p, n))) FAIL("out of memory");
  return p;
}

// ivm-gen.c still uses the old name
#define IVM_GEN_FAIL(msg) FAIL(msg)

// ------------------------------------------------------------
// TIMING("name", clk) laps, HOST only: see timing.c (-t, or env TIMING)
#include "timing.c"

// ------------------------------------------------------------
#include "ivm-gen.c"

// shared emit + real const addresses
#ifdef SYMS
static FILE *sym_fp;
static uchar sym_r[SLOT_N];   // by slot
static uchar sym_w[SLOT_N];

void note_load(slot_t addr)  { if (sym_r[addr] < 255) sym_r[addr]++; }
void note_store(slot_t addr) { if (sym_w[addr] < 255) sym_w[addr]++; }

#else

// TODO: use macros instead this take space
// A: ivm-gen.c declares them as functions ("void note_load(uchar);"), so a
//   macro here breaks that line. Needs #ifdef SYMS around the prototypes
//   in ivm-gen.c; then "#define note_load(a)" saves the calls.
void note_load(slot_t addr) { (void)addr; }
void note_store(slot_t addr) { (void)addr; }

#endif



// .sym file writer (SYMS only)
#ifdef SYMS
  #include "parse-syms.c"
#endif


// ------------------------------------------------------------

#include <assert.h>
#include <string.h>

// IVM_PEVAL: calls without side effects, with constant arguments, are run
// by the compiler. Host with -DRUN (./pc): it has the VM
#if defined(RUN) && !defined(__CC65__) && !defined(OSCAR64) && \
    !defined(IVM_NO_PEVAL)
  #define IVM_PEVAL
#endif

#ifdef IVM_PEVAL
// slots of globals and statics: such a run must not see them
static uchar shared_slot[SLOT_N / 8];
#define IS_SHARED(a) (shared_slot[(a) >> 3] & (1 << ((a) & 7)))

// a property of each function: 0 not known yet, 1 pure, 2 not
static uchar fun_pure[MAX_VECTORS];
#endif

// Save bytes for poor on-device 6502 cc65
#ifdef RUN
  #include "ivm.c"
  static uchar compile_only;  // -c: write the .ivm, don't run it
  static uchar quiet;         // -q: only the program's output (./mclisp)
  #define QUIET quiet
#else
  #define QUIET 0
#endif

// ------------------------------------------------------------

// the grammar: its format, rule[] comments[], loading the ready-built .bin
// (bnf2bin.c). Host: its text too (load_bnf_text, -B bnf_save)
#if !defined(__CC65__) && !defined(OSCAR64)
  #define BNF_TEXT
#endif
static void eprintf(const char *fmt, ...);
#include "bnf2bin.c"

#define MAX_STACK   64

// ------------------------------------------------------------
static FILE *src_fp = NULL;
static char *src_name;

// input line buffer (unbounded source, fread into the slack; \o keeps the current line)
static uchar *line_buf;

// TODO: seriously 6 state variables, lol
// A: 6 now. They are:
//
//   line_buf/line_cap  the buffer and its size
//   line_len           bytes in it
//   line_pos           cursor (nextc is line_buf[line_pos])
//   line_abs           file offset of line_buf[0] (abs_pos = abs + pos)
//   line_no_base       line number of line_buf[0], for error messages
//
//   max_pos_abs        furthest position reached, for error messages
//
// The first 5 are the minimum for a sliding window. line_no_base could be
// counted at error time only if the buffer were never dropped by \o.

static word line_no_base;
static word line_len;
static word line_cap;
static word line_pos;       // cursor in line_buf
static word line_abs;       // absolute file offset of line_buf[0]
static word max_pos_abs;    // furthest absolute position

// ------------------------------------------------------------
// Snapshot of the matcher stack at the furthest source position reached.
// Used ONLY for error reporting (not during matching).
// far_stack[i] = rule letter ('A'+rule), far_alt[i] = alt index in that rule.
// Updated in note_progress when abs_pos advances.

static uchar far_stack[MAX_STACK];
static uchar far_alt[MAX_STACK];
static uchar far_sp;

// ------------------------------------------------------------
static uchar verbose;       // 0 off, 1 compact, 2+ detail
static uchar stripe;        // -S: all arrays of structs striped (the JIT)
static uchar ignore_case;   // default 1

// ------------------------------------------------------------
// STATE struct storage: the parser's, one per rule call (not a function's
// frame in mem[])

// TODO: too big!
// A: 49 bytes now The big ones:
//
//   prod_cap[10] 20 B (index 0 unused: [9] saves 2 B but needs n-1 code)
//   patch[4] 8 B. rip could be a uchar if no alt gets over 255 bytes.
//
// It's per stack level (up to MAX_STACK, grown by STACK_GROW), and push
// copies the whole State: smaller State = less RAM and faster push/pop.

typedef struct {
  uchar rule;

  // alts: pointer into the NULL-terminated rule[r] alt list
  // rip:  offset into *alts (rule instruction pointer)
  uchar **alts;
  word rip;

  // -- UNDO INFO - when backtracking
  word save_abs;      // abs file pos at alt start (input rewind / commit floor)
  word back_abs;      // \`>: the input place \`< goes back to (per rule)

  word nsym_save;     // symbol count at alt entry (backtrack drops newer ones)
  uchar scope_save;   // scope_depth at alt entry

  // production value captures \1..\9; result = rule value (word)
  // 0..254 slot, 0x80|idx const, 0xFFFF = ACC
  cap_t prod_cap[10];
  uchar prod_n;

  cap_t result;

  word code_save; // bin_ptr at alt entry (backtrack)
  uchar ginit_save;   // ginit_len at alt entry (global init code, backtrack)
  word data_save;     // data_len, nconst at alt entry (its strings, consts)
  uchar const_save;
  slot_t slot_save;   // next_slot at alt entry (backtrack frees slots)
  uchar reg_save;     // next_reg (REGISTER globals)
#ifdef SLOT_RANGES
  slot_t glob_save;   // next_glob (the globals' range)
#endif
  uchar func_vec;     // vector of the function matched by \i in THIS frame (for \v)
  uchar arg_i;        // call args stored so far (rule Z, for \k)
  uchar rsave;        // \i emitted R's save for this call, \v the call:
                      // 1 its args on the proxy, 2 in its frame
  uchar rdirect;      // a self call (T, R): its args straight into the
                      // params (\k), not the proxy: call_save, rdir_safe
  word rstart;        // bin_ptr at \i (rdirect: \v checks from there)
  word rkey;          // abs_pos at \i (rdirect: its place, if unsafe)
  symi_t rec;         // the symbol \i / \m matched here (SYMI_NONE): its
                      // struct (ret_slot) is \m's start (here or parent)
  symi_t rec_save;    // rec at alt entry (a failed "\m\?c" alt: undone)
  uchar npatch;       // pending forward jumps (\x pushes, \y pops)
  word patch[4];
  word mark;          // \m loop start (for \z)
  uchar mark_pend;    // \`m: pending_func_entry then (code_cut)
  word mark_out;      // \`m: the mark before it, \`c puts it back (a
  uchar pend_out;     //   function's \`m \`c around a select's: sql.bnf in)
  uchar loop_save;    // nloop, nbrk at alt entry (break / continue)
  uchar brk_save;
  uchar nest_save;    // nest_n at alt entry: \`( a failed alt opened
} State;

// break / continue: not per frame like \x \y, the break is in the body,
// a rule (K) below the loop's. Loop k (\( .. \)) owns the pending jumps
// brk_at[loop_brk[k]..nbrk[ (the rel byte of a 0?G): \- patches its
// continues, \) its breaks. Alt entry saves nloop / nbrk (backtracking).
// \~N \/N: of the loop N out (sql.bnf's or / not): brk_lvl, its loop;
// an inner \) keeps them (moved down to its loop_brk). A \) with no \-:
// its continues pending are the outer loop's
#define MAX_LOOP 8
// a pending break / continue a test, a col (sql.bnf: cols 2.. break
// out of their block on EOL, TPC-H lineitem has 16): more on the host
#ifdef BNF_TEXT
  #define MAX_BRK  64
#else
  #define MAX_BRK  16
#endif
static uchar nloop, loop_brk[MAX_LOOP];
static uchar nbrk, brk_cont[MAX_BRK];    // 1: continue, 0: break, 2: done
static uchar brk_lvl[MAX_BRK];           // its loop (0: the outermost)
static word  brk_at[MAX_BRK];

// stack[0..sp-1] = suspended parents; cur = active state (by value).
// Push/pop copy the whole State (cheaper on cc65 than many cur.field ops).

static State *stack;
static uchar stack_cap;
static uchar sp;     // number of saved parents
static State cur;    // working state — access as cur.field (absolute on 6502)

// Symbols and scopes (\+ \f \p \i \{ \}) live in ivm-gen.c, allocated on demand:
//   sym_add / sym_find / sym_func / sym_truncate, scope_enter / scope_leave
//
// Function frames use the tpi.c layout, frame_base[vec] goes into the blob:
//   base+0 ret addr, +1 ret value (= function name), +2 prev fp,
//   +3 last param (JSR stores ACC there), +4.. other params, then locals

// longest identifier (stack buffers only)
#define NAME_LEN   32

// the identifier just matched by read_ident (shared, no arguments)
static char  id_buf[NAME_LEN];

// TODO: I'm sure when error it's in id_mmatch???
// A: last_undef is filled by note_undef() from id_buf, in match_ident (\i)
//   when the name isn't declared. Only report_reject() prints it.

// data for error reporting
static char  last_undef[NAME_LEN]; // furthest undefined ident (for reject msg)

static uchar undef_kind;           // sticky: 0 none, 1 undefined var, 2 function
static word  nerr;                 // \! errors reported (no .ivm then)
static word  err_at;               // the last one's position (+1): reported
static word  err_num;              // a number > 65535: where reported (+1)
static void  err_statement(word s0);
static void  check_consts(word from);
static void  err_here(const char *msg);
static void  err_skip(void);
static void  pp_skip(void);

static word  undef_pos_abs;        // sticky: position of that ident

// ------------------------------------------------------------

// current function
static uchar last_func_vec;

slot_t next_slot; // next free slot index for \+ decls / temps

// const + bin / bin_ptr from ivm-gen.c
#define VAL_ACC  (TY_OF(0xff) | SLOT_NONE)
// \`: an initializer's number: its value for \, (ia_v), no const slot
#define VAL_RAW  (TY_OF(0xff) | (SLOT_NONE - 1))
static word ia_v;
static uchar ia_raw;

// Type of the declaration currently being parsed (set by matching I/T).
// High byte is type char: 'c'/'w' or uppercase 'C'/'W' for pointer.
static cap_t cur_type = TY_WORD;


// ------------------------------------------------------------
// ---- logging ----

#include <stdio.h>

#define GREEN  "\033[32m"
#define NORMAL "\033[0m"
#define INVERSE "\033[7m"

// -v: 1 while a SRC: line is still open on stderr (no newline printed yet)
#ifdef VERBOSE

static uchar src_open;

// finish the open SRC: line, so other output starts on a fresh line
static void src_close(void) {
  if (!src_open) return;
  fputs(NORMAL "\n", ERROUT);
  src_open = 0;
}

#else

  #define src_close() ((void)0)

#endif // !VERBOSE

// ALL text for ERROUT goes through eprintf/eputc: ERROUT is passed once
// here instead of at every call site (cc65: ~7 bytes per parameter per call)
static void eprintf(const char *fmt, ...) {
  va_list ap;

  src_close();

#ifndef OSCAR64
  va_start(ap, fmt);
  vfprintf(ERROUT, fmt, ap);
  va_end(ap);
#endif
}

static void eputc(uchar c) {
  fputc(c, ERROUT);
}

// print one rule alt, directives (hibit) inverse
#ifdef __CC65__
  #define show_alt(a) eprintf("%s", (char *)(a))
#else
static void show_alt(uchar *a) {
  for (; *a; a++)
    if (*a & 0x80)
      eprintf(INVERSE "%s%c" NORMAL, IS_RULE(*a) ? "$" : "\\",
        *a < 0xA0 ? *a - 0x80 + 'a' - 1 : *a & 0x7f);
    else eputc(*a);
}
#endif // !CC65

// v1: -v   vlog: -vv (rule tracing, only useful when debugging a grammar)
// Macros: below their level the arguments are not even evaluated.
// -DNOVLOG: all vlog() calls (and their string literals) vanish
#ifdef VERBOSE

  #define v1(...)  do { if (verbose >= 1) eprintf(__VA_ARGS__); } while (0)

  #ifdef NOVLOG
    #define vlog(...) ((void)0)
  #else
    #define vlog(...) do { if (verbose >= 3) eprintf(__VA_ARGS__); } while (0)
  #endif

/// TODO: use or remove? prefer save bytes for cc65, use it if can
// A: removed v1_indent(): nothing called it.

#else

  #define v1(...)   ((void)0)
  #define vlog(...) ((void)0)

#endif

// ------------------------------------------------------------
// LINE BUFFER

// c <= 32 was the old rule; isspace is clearer and smaller on cc65
#define is_ws(c) isspace(c)


static word abs_pos(void) {
  return (word)(line_abs + line_pos);
}

// \o commit: drop buffer before line_pos; window starts at line_abs.
// Does not touch frames. Rewind uses save_abs; if save_abs < line_abs, fail-fast.
static void line_commit(void) {
  word i, rest, drop;

  // drop only through the last '\n' before line_pos: the current line
  // stays whole in the buffer (error report shows it from its start)
  drop = 0;
  for (i = 0; i < line_pos; i++)
    if (line_buf[i] == '\n') {
      line_no_base++;
      drop = i + 1;
    }
  if (!drop) return;

  rest = line_len - drop;
  if (rest)
    memmove(line_buf, line_buf + drop, rest);

  line_abs = (word)(line_abs + drop);
  line_len = rest;
  line_pos -= drop;   // same source position (was = 0: re-parsed the line!)
}


// the source char at line_pos (0 at EOF), always one char looked ahead
static uchar nextc;

// (re)load nextc from line_pos; grow/fetch from file when past end of buffer
static void load_nextc(void) {
  int ch;
  word ncap;

  // need: already buffered at line_pos?
  if (line_pos < line_len) {
    nextc = line_buf[line_pos];
    return;
  }

  // grow: expand line_buf only if there is no slack left
  if (line_len >= line_cap) {
    ncap = line_cap ? (word)(line_cap * 2) : 256;
    line_buf = xrealloc(line_buf, ncap);
    line_cap = ncap;
  }

  // fetch: fill all the slack in one read
  nextc = 0;
  if (!src_fp) return;
  ch = (int)fread(line_buf + line_len, 1, line_cap - line_len, src_fp);
  if (ch <= 0) return;            // EOF
  line_len += ch;
  nextc = line_buf[line_pos];
}

// consume nextc
static void skip(void) {
  line_pos++;
  load_nextc();
}

// consume n source chars (caller made sure they are buffered, see match_at)
#define eat_n(n)  do { line_pos += (n); load_nextc(); } while (0)

// if the next char is c: consume it, return 1
static uchar got(uchar c) {
  if (nextc != c) return 0;
  skip();
  return 1;
}

// match functions (return 0 = no match, normal backtracking): the next char
// must be c, consume it, else "return 0" from the CALLING function
#define EXPECT(c)  do { if (!got(c)) return 0; } while (0)

// ------------------------------------------------------------
#ifdef VERBOSE

// -v: show source [from,to) (absolute positions) as SRC: lines. Called when
// the furthest position grows, so every char shows once, never again after
// backtracking.
static void src_show(word from, word to) {
  uchar c;

  if (verbose < 2) return;

  // the part before line_buf[0] was dropped by \C
  if (from < line_abs) from = line_abs;
  from -= line_abs;
  to -= line_abs;

  for (; from < to; from++) {
    c = line_buf[from];
    if (!src_open) {
      fputs("SRC: " GREEN, ERROUT);
      src_open = 1;
    }
    if (c == '\n') {
      fputs(NORMAL "\n", ERROUT);
      src_open = 0;
    } else
      fputc(c, ERROUT);
  }
}

#endif



static void note_progress(void) {
  uchar i, n;
  word a = abs_pos();

  if (a <= max_pos_abs) return;
#ifdef VERBOSE
  // -v: show the source that was just reached
  src_show(max_pos_abs, a);
#endif
  max_pos_abs = a;
  // parents on stack, then active cur
  n = sp;
  if (n > MAX_STACK - 1) n = MAX_STACK - 1;
  for (i = 0; i < n; i++) {
    far_stack[i] = 'A' + stack[i].rule;
    far_alt[i] = (uchar)(stack[i].alts - rule[stack[i].rule]);
  }
  if (n < MAX_STACK) {
    far_stack[n] = 'A' + cur.rule;
    far_alt[n] = (uchar)(cur.alts - rule[cur.rule]);
    n++;
  }
  far_sp = n;
}

// ------------------------------------------------------------
// BYTECODE EMIT

// hex digit value for \#xx
static uchar hexval(uchar c) {
  if (c >= '0' && c <= '9') return c - '0';
  c = tolower(c);
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return 0;
}

// two hex digits at p -> byte
static uchar hex2(uchar *p) {
  return hexval(p[0]) * 16 + hexval(p[1]);
}

// const-pool slot holding value v
static slot_t const_slot(unsigned int v) {
  return as_addr(lit_addr(v));
}

// the forward jump placeholder (rel byte) at w: to here (\y \- \))
static void patch_here(word w) {
  if (bin_ptr - (w + 1) > 255) FAIL("jump too far");
  bin[w] = (uchar)(bin_ptr - (w + 1));
#ifndef IVM_NO_VN
  vn_label = bin_ptr;                  // a jump lands here
#endif
}

// the last plain load emitted by \lN: [pl_at, pl_end[ loads slot pl_slot
static word  pl_at, pl_end = 0xffff;
static slot_t pl_slot;

// record a value-producing match into \\1..\\9 of current frame
static void record_capture(cap_t val) {
  uchar n = cur.prod_n;

  // captures are \1..\9 = prod_cap[1..9] (0 unused). n < 9: room for
  // one more. A 10th value only becomes the result. \N can't get it
  if (n < 9) {
    cur.prod_n = ++n;
    cur.prod_cap[n] = val;
  }

  cur.result = val;
}

// capture n of the current frame (0 if there is none)
static cap_t cap_val(uchar n) {
  return (n <= cur.prod_n) ? cur.prod_cap[n] : 0;
}

// ------------------------------------------------------------
// SLOTS storage and memory index allocations

// Slot layout:
//   optimize==0: single bump next_slot from 0 (globals and frames intermixed)
//   optimize!=0: the same, globals marked (glob_slot, reg_slot): gen_pack
//                puts them first, then packs the frames
//   SLOT_RANGES (-O, host): registers, globals, frames each in their own
//                range (ivm-gen.c), still marked
// Failed alts restore next_slot via slot_save (see restore_scope).

// Compiling again (see main): no \" warnings the second time.
static uchar vn_again;

// \": the furthest place already printed.
static word  said_at;

// \"W:text": a warning at the current place (in ERROR SUPPORT)
static void say_here(uchar kind, uchar *t);

// \"E:%x": the text of the grammar's %x= line (bnf2bin.c bnf_msg).
// Host only: parse.sim's c.bnf.bin has none, it prints "%x"
#ifdef BNF_TEXT
  #define BNF_MSG(t) ((t)[0] == '%' && isalpha((t)[1]) && (t)[2] == '"' && \
    bnf_msg[(t)[1] - 'A'] ? (uchar *)bnf_msg[(t)[1] - 'A'] : (t))
#else
  #define BNF_MSG(t) (t)
#endif

static uchar pending_register; // set by \r after literal "register" in BNF
static uchar pending_const;    // set by \c after literal "const"
static uchar static_decl;      // in a static declaration: \_ in rule V,
                               // cleared when that V ends or fails

// 3 functions doing the same thing? 
// TODO: one code, array of 3?
// A: they differ in more than the counter: alloc_slot is the frame/temp
//   bump (+ SYMS frame size), registers keep next_slot above them when
//   !optimize, globals fall back to alloc_slot when !optimize. A table
//   {counter, limit, msg} would cover the bump part only: little saved.

// Global variable allocation
static slot_t alloc_slot(void) {
  slot_t s;

  if (next_slot >= CONST_TOP - 32) FAIL("out of slots");

  slot_past_proxy(1);                      // a failed alt left it there
  s = next_slot;
  next_slot++;
  slot_check();

#ifdef SYMS
  // TODO: make a function or macro this disturbes readabilty
  //   and doesn't cpature purpose of code give good name
  // A: it records the largest frame size for the .sym file (SYMS only,
  //   frame_size() reads it). As a function: note_frame_size().
  if (last_func_vec != 0xff) {
    slot_t fb = frame_base[last_func_vec];
    uchar nsz = (uchar)(next_slot - fb);
    if (nsz > frame_sz[last_func_vec]) frame_sz[last_func_vec] = nsz;
  }
#endif

  return s;
}


static slot_t alloc_register_slot(void) {
  slot_t s;

  if (next_reg >= 32) FAIL("too many REGISTER globals (max 32)");

#ifdef SLOT_RANGES
  // -O: their own range, 0..31
  if (optimize) {
    s = next_reg++;
    slot_mark(glob_slot, s);
    slot_mark(reg_slot, s);
    return s;
  }
#endif
#ifdef IVM_OPT
  // -O: from the bump, marked (gen_pack puts them at 0..31)
  if (optimize) {
    next_reg++;
    s = alloc_slot();
    slot_mark(glob_slot, s);
    slot_mark(reg_slot, s);
    return s;
  }
#endif

  s = next_reg++;

  // keep intermixed bump above registers when !optimize
  if (!optimize && next_slot <= s)
    next_slot = (slot_t)(s + 1);

  return s;
}


// oh here it is
static slot_t alloc_global_slot(void) {
  slot_t s;

#ifdef SLOT_RANGES
  // -O: their own range, below the frames
  if (optimize) {
    if (next_glob >= SLOT_FRAME) FAIL("too many globals");
    s = next_glob++;
    slot_mark(glob_slot, s);
    return s;
  }
#endif
  s = alloc_slot();

  // -O: marked, gen_pack keeps it out of the frames
#ifdef IVM_OPT
  if (optimize) slot_mark(glob_slot, s);
#endif

  return s;
}




// TODO: I think we do this a lot, but in tpi.c
//   we had "elaborate" redordering as well as clever
//   associtiveity and other simple tricks -- peep hole?
// A: this is only the spill (S tmp). The peephole is gen_peephole() in
//   ivm-gen.c, run with -O on the final code; tpi.c's reordering would
//   go there (on bytecode), not here.

// Force a refernce to a physical slot needed for param to ops!
//
// spill ACC to temp slot; return mem address for capture n
static slot_t force_addr(uchar n) {
  cap_t v;
  slot_t tmp;

  if (n < 1 || n > cur.prod_n) return 0;

  v = cur.prod_cap[n];
  if (v != VAL_ACC) return CAP_SLOT(v);

  tmp = alloc_slot();
  emitop2('S', tmp);

  cur.prod_cap[n] = tmp;
  v1("  spill->%02x\n", tmp);

  return tmp;
}



// ------------------------------------------------------------
// COMPILE TIME CALLS

#ifdef IVM_PEVAL

#define PEVAL_STEPS 100000L

// ops without side effects: no I/O, pointers, heap, library calls
#define PURE_OPS " LlSsZYCIJijHU+-*/%&|^{}<=>?~09GBtuvnXQ;"

static word fold_from;           // the expression's code: functions end there

static uchar pure_fun(uchar v);

// Is the code [pc, end[ free of side effects and of outside values?
//
// - in function self: slots are numbers, or not shared (params, locals)
// - an expression (self 0xff): numbers, and slots it stored itself: temps
//   (tmp ..) and parameters (not the current function's: "f(x = 1)")
static uchar pure_code(word pc, word end, uchar self, slot_t tmp) {
  const bcell *p, *q;
  word n;
  uchar op, v, ok;
  slot_t a;
  uchar set[SLOT_N / 8];         // slots the expression has stored

  memset(set, 0, sizeof(set));
  for (; pc < end; pc += n) {
    p = bin + pc;
    op = *p;
    if (!(n = bin_oplen(p))) return 0;

    // itself: "T nn vec", adds nothing new
    if (op == 'T') {
      if (self == 0xff || p[2] != self) return 0;
      continue;
    }

    // R vec nn fsz (the save), R vec|0x80 (the call): itself adds
    // nothing new, another function's call is a call (below)
    if (op == 'R') {
      v = p[1] & 0x3f;
      if (v == self || !(p[1] & 0x80)) continue;
    } else if (op >= 0xC0)
      v = CALL_V(op, p);

    // call: only to an earlier pure one (asks it: once, then known)
    if (op >= 0xC0 || op == 'R') {
      if (v >= (self != 0xff ? self : scope_depth ? cur_func : nvector) ||
          !pure_fun(v)) return 0;
      continue;
    }

    if (op >= 32 && !strchr(PURE_OPS, op)) return 0;

    // its slots (op < 32: a one byte load)
    ok = 1;
    q = p;
    a = op < 32 ? op : 0;
#define PURE_SLOT(a)                                              \
    if (isconst(a)) ok &= !const_is_reloc[CONST_TOP - (a)];       \
    else if (self != 0xff) ok &= !IS_SHARED(a);                   \
    else if (op >= 32 && strchr("SsZY", op)) {                    \
      ok &= (a) >= tmp || (!IS_SHARED(a) &&                       \
            (!scope_depth || (a) < frame_base[cur_func]));        \
      set[(a) >> 3] |= (uchar)(1 << ((a) & 7));                   \
    } else ok &= (set[(a) >> 3] >> ((a) & 7)) & 1
    if (op < 32) { PURE_SLOT(a); }
    else IVM_EACH_SLOT(p, q, { a = *q; PURE_SLOT(a); });
#undef PURE_SLOT
    if (!ok) return 0;
  }
  return 1;
}

// the end of (finished) function v's code: the next one's entry (the
// last one's: the expression's code, fold_from)
static word fun_end(uchar v) {
  uchar w = (uchar)(v + 1);

  // - 0xffff: the tail proxy (recurse_vec), it has no code
  while (w < nvector && vectors[w] == 0xFFFF) w++;
  return w < nvector ? vectors[w] : fold_from;
}

// the property of (finished) function v: scanned once
static uchar pure_fun(uchar v) {
  word start = vectors[v], end = fun_end(v);

  if (!fun_pure[v])
    fun_pure[v] = start != 0xFFFF && end > start &&
                  pure_code(start, end, v, 0) ? 1 : 2;
  return fun_pure[v] == 1;
}

#ifdef SLOT_RANGES
// fold_map: fold_call's image has byte slots: each range renumbered,
// dense, in order (registers, globals, frames, consts). A frame's cells
// stay together: the VM finds its params at fp + k, R saves a span.
//
//   map  slot -> its byte (SLOT_NONE: none)
//
// Returns: how many slots; over 256: they don't fit (no fold)
static word fold_map(slot_t *map) {
  slot_t s, top = next_slot;
  word n = 0;
  uchar k, v;

  // the proxies' cells (a failed alt may have rolled next_slot back)
  for (k = 0; k < 2; k++) {
    v = k ? apply_vec : recurse_vec;
    if (v != 0xff && top < frame_base[v] + 4 + MAX_PARAMS)
      top = (slot_t)(frame_base[v] + 4 + MAX_PARAMS);
  }
  for (s = 0; s < SLOT_N; s++) map[s] = SLOT_NONE;
  for (s = 0; s < next_reg; s++) map[s] = (slot_t)n++;
  for (s = SLOT_GLOB; s < next_glob; s++) map[s] = (slot_t)n++;
  for (s = SLOT_FRAME; s < top; s++) map[s] = (slot_t)n++;
  for (s = (slot_t)(CONST_TOP + 1 - nconst); s <= CONST_TOP; s++)
    map[s] = (slot_t)n++;
  return n;
}

// fold_map_reach: the whole program doesn't fit (fold_map). Only what
// the fold runs, packed as gen_pack would: its code (from on), the
// functions it calls and theirs, their frames v's at fneed[v] over the
// globals (callees below: two never live at once share cells). Then
// fexcl frames, the proxies (an R, a T), the consts, each its own.
// Then the slots the code names that aren't yet: the expression's
// temps. A 200 function call tree 8 deep: 8 frames, not 200.
//
//   map   slot -> its byte (SLOT_NONE: not run)
//   from  the expression's code, to bin_ptr
//
// Returns: how many slots; over 256: they don't fit (no fold). Also
// for what it doesn't handle: a nested function, a proxy in a frame
static word fold_map_reach(slot_t *map, word from) {
  uchar seen[(MAX_VECTORS + 7) / 8], st[MAX_VECTORS], sp = 0, v, c;
  uchar prx = 0;
  word pc, e, n, top, f0;
  slot_t s, b, fe;
  const bcell *p, *q;
#define SEEN(v) (seen[(v) >> 3] & (1 << ((v) & 7)))
#define NOFIT   0xffff

  // the functions it runs: from the expression's calls on
  memset(seen, 0, sizeof(seen));
  for (pc = from, e = (word)bin_ptr;;) {
    for (; pc < e; pc += n) {
      p = bin + pc;
      if (!(n = bin_oplen(p))) return NOFIT;
      if (*p == 'R' || *p == 'T') prx = 1;
      c = 0xff;
      if (*p >= 0xC0) c = CALL_VEC(p);
      else if (*p == 'R' && (p[1] & 0x80)) c = (uchar)(p[1] & 0x3f);
      if (c < nvector && !SEEN(c)) {
        seen[c >> 3] |= (uchar)(1 << (c & 7));
        st[sp++] = c;
      }
    }
    if (!sp) break;
    v = st[--sp];
    if (fouter[v] != 0xff) return NOFIT;
    pc = vectors[v];
    e = fun_end(v);
    if (pc == 0xFFFF || e <= pc) return NOFIT;
  }

  // registers, globals: as they are
  for (s = 0; s < SLOT_N; s++) map[s] = SLOT_NONE;
  n = 0;
  for (s = 0; s < next_reg; s++) map[s] = (slot_t)n++;
  for (s = SLOT_GLOB; s < next_glob; s++) map[s] = (slot_t)n++;

  // the frames: shared, by the call tree
  f0 = top = n;
  for (v = 0; v < nvector; v++) {
    if (!SEEN(v) || fexcl[v] || IS_PROXY(v)) continue;
    b = frame_base[v];
    fe = frame_end(v);
    for (s = b; s < fe; s++) map[s] = (slot_t)(f0 + fneed[v] + s - b);
    if (f0 + fneed[v] + fe - b > top) top = (word)(f0 + fneed[v] + fe - b);
  }

  // fexcl frames, the proxies: their own cells
  for (v = 0; v < nvector; v++) {
    if (!(IS_PROXY(v) ? prx : SEEN(v) && fexcl[v])) continue;
    b = frame_base[v];
    fe = frame_end(v);
    for (s = b; s < fe; s++) {
      if (map[s] != SLOT_NONE) return NOFIT;       // (a proxy in a frame)
      map[s] = (slot_t)(top + s - b);
    }
    top = (word)(top + fe - b);
  }

  // the consts
  for (s = (slot_t)(CONST_TOP + 1 - nconst); s <= CONST_TOP; s++)
    map[s] = (slot_t)top++;

  // what the expression names besides: its temps
  for (pc = from, e = (word)bin_ptr, v = 0;; ) {
    for (; pc < e; pc += n) {
      p = bin + pc;
      if (!(n = bin_oplen(p))) return NOFIT;
      if (*p < 32) { if (map[*p] == SLOT_NONE) map[*p] = (slot_t)top++; }
      else IVM_EACH_SLOT(p, q, { if (map[*q] == SLOT_NONE) map[*q] = (slot_t)top++; });
    }
    while (v < nvector && !SEEN(v)) v++;
    if (v >= nvector) break;
    pc = vectors[v];
    e = fun_end(v);
    v++;
  }
  return top;
#undef SEEN
#undef NOFIT
}

// fold_code: bin's code into img as bytes, its slots through map. A
// slot not mapped: code the fold doesn't run (fold_map_reach), 0
//
// Returns: 0 a slot past a byte, or a short load's not < 32 (no fold)
static uchar fold_code(uchar *img, slot_t *map) {
  word pc, w, j;
  bcell *a, *q;
  uchar ok = 1;

  for (pc = 0; pc < (word)bin_ptr; pc += w) {
    a = bin + pc;
    if (!(w = bin_oplen(a))) return 0;
    for (j = 0; j < w; j++) img[pc + j] = (uchar)a[j];
    if (*a < 32) {
      if (map[*a] >= 32) return 0;
      img[pc] = (uchar)map[*a];
      continue;
    }
    IVM_EACH_SLOT(a, q, {
      if (map[*q] == SLOT_NONE) img[pc + (q - a)] = 0;
      else if (map[*q] > 255) ok = 0;
      else img[pc + (q - a)] = (uchar)map[*q];
    });
  }
  return ok;
}
#endif

static word warn_fold;          // a fold skipped, warned (+1): once per place

// Run the expression code [from, bin_ptr[ on the VM: pure only. A const
// slot with the value, the code dropped; else -1 (also: too many steps)
static int fold_call(word from, slot_t tmp) {
  word start = from, code = (word)(nvector * 3), len, i, val;
  uchar *img;
  Process *p;
  int k = -1;
#ifdef SLOT_RANGES
  static slot_t *map;
  word at;
#endif

  // as gen_fold: main's global inits are not ours
  if (main_vec != 0xff && main_offset == from) from += ginit_len;

  // an optimization: -O only. Without it the code is the code (the
  // baseline: a call nested in a call's args shows its bug, not 10)
  if (!optimize) return -1;

  fold_from = from;
  if (!pure_code(from, (word)bin_ptr, 0xff, tmp)) return -1;

  // a small image: call words, frame bases, the code, q
  len = (word)(code + bin_ptr + 1);
  img = calloc(1, len);
  p = calloc(1, sizeof(ProcessHead) + 256 * sizeof(ivmvar));
  if (!img || !p) FAIL("out of memory (compile time call)");

#ifdef SLOT_RANGES
  // the slots as bytes: renumbered (see fold_map)
  if (!map) map = (slot_t *)malloc(SLOT_N * sizeof(slot_t));
  if (!map) FAIL("out of memory (compile time call)");
  i = fold_map(map);
  if (i > 256) i = fold_map_reach(map, from);
  if (i > 256 || !fold_code(img + code, map)) {
    at = abs_pos();
    if (!vn_again && at >= warn_fold) {
      warn_fold = (word)(at + 1);
      say_here('W', (uchar *)"not folded: the slots don't fit in a byte image");
    }
    free(img);
    free(p);
    return -1;
  }
  for (i = 0; i < nvector; i++) {
    ((word *)img)[i] = (word)(code + vectors[i]);
    img[2 * nvector + i] = (uchar)map[frame_base[i]];
  }
#else
  for (i = 0; i < nvector; i++) {
    ((word *)img)[i] = (word)(code + vectors[i]);
    img[2 * nvector + i] = (uchar)frame_base[i];
  }
  memcpy(img + code, bin_bytes((word)bin_ptr), bin_ptr);
#endif
  img[len - 1] = 'q';

  // its process: the consts in mem[]
  p->h.hdr.len = p->h.hdr.data = len;
  p->h.hdr.fp = (word)(2 * nvector);
  p->h.hdr.code = code;
  p->h.hdr.main = (word)(code + from);
  p->h.hdr.memsz = 256;
  p->h.ipc = img + p->h.hdr.main;
  p->h.hdr.pvec = recurse_vec;       // T, R: args staged there
  p->h.fp = FP_MAIN;
  p->h.mem = p->mem;
#ifdef SLOT_RANGES
  for (i = 0; i < nconst; i++) p->mem[map[CONST_TOP - i]] = const_pool[i];
#else
  for (i = 0; i < nconst; i++) p->mem[CONST_TOP - i] = const_pool[i];
#endif
#ifdef SOFT_HEAP
  soft_top = SOFT_BASE;
#endif

  // run
  ivm_steps = PEVAL_STEPS;
  val = run_ivm(p);

  // stopped inside a recursion: drop its saved frames
  while (recurse_stack) {
    ivm_rframe *rf = recurse_stack;
    recurse_stack = rf->prev;
    free(rf);
  }

  // finished: the value replaces the code
  if (ivm_steps) {
    k = as_addr(lit_addr(val));
    bin_ptr = start;
    if (from != start) pending_func_entry = main_vec;
    acc_invalidate();
  }
  ivm_steps = 0;

  free(img);
  free(p);
  return k;
}

// "return f(...);" has its own rule: here the call is just emitted
static void fold_return(word from, slot_t tmp) {
  int k = fold_call(from, tmp);
  if (k >= 0) emitop2('L', (slot_t)k);
}

#endif // IVM_PEVAL

// ------------------------------------------------------------
// NESTED CALLS

// reaches - does v's code call f, itself or deeper (h -> g -> f)?
// Callees are compiled first: their code is there to look at.
//
// A T counts as a call to the proxy (@TAIL, recurse_vec): T and R
// stage their args there, a function that does a T overwrites them.
//
//   v  the function about to be called
//   f  the one whose frame has staged args
static uchar reaches(uchar v, uchar f) {
  uchar seen[MAX_VECTORS / 8], st[MAX_VECTORS], n = 0, u, c, op;
  word pc, s, e, k;

  memset(seen, 0, sizeof(seen));
  seen[v >> 3] |= (uchar)(1 << (v & 7));
  st[n++] = v;
  while (n) {
    u = st[--n];
    s = vectors[u];
    if (s >= (word)bin_ptr) continue;             // the proxy, not compiled

    // its body: up to the next function, or the code so far
    e = bin_ptr;
    for (c = 0; c < nvector; c++)
      if (vectors[c] > s && vectors[c] < e) e = vectors[c];

    // its calls: plain, R's
    for (pc = s; pc < e; pc += k) {
      op = bin[pc];
      if (!(k = bin_oplen(bin + pc))) k = 1;
      if (op >= 0xC0) c = CALL_V(op, bin + pc);
      else if (op == 'R' && (bin[pc + 1] & 0x80)) c = bin[pc + 1] & 0x3f;
      else if (op == 'T') c = recurse_vec;          // @TAIL
      else continue;
      if (c == f) return 1;
      if (c < nvector && !(seen[c >> 3] & (1 << (c & 7)))) {
        seen[c >> 3] |= (uchar)(1 << (c & 7));
        st[n++] = c;
      }
    }
  }
  return 0;
}

// Direct self calls (RECURSE.md 5, 6): a self call's args (T, R)
// stored straight into its params, not staged on the proxy and copied
// (T / R with nn 1). Unsafe if a later arg reads a param already
// stored, or the args call something: then its place goes on
// rdir_bad, the compile runs again (main), it's staged as before.
static word rdir_bad[32];       // abs_pos of the unsafe ones
static uchar rdir_nbad, rdir_new;

static uchar rdir_isbad(word at) {
  uchar i;
  for (i = 0; i < rdir_nbad; i++) if (rdir_bad[i] == at) return 1;
  return 0;
}

// rdir_safe - the code from pc (\i) to now (\v), f's args stored
// straight into its params: no call, no read of a param once stored
static uchar rdir_safe(word pc, uchar f) {
  slot_t b = (slot_t)(frame_base[f] + 4), e = (slot_t)(b + frame_nparams[f] - 1);
  slot_t sl;
  uchar m = 0, op, w;
  const bcell *q;
  word k;
  for (; pc < (word)bin_ptr; pc += k) {
    op = bin[pc];
    if (!(k = bin_oplen(bin + pc))) k = 1;
    if (op >= 0xC0 || op == 'R' || op == 'T') return 0;    // a call in the args
    if (op < 32) sl = op;                                  // a short load
    else if (op == '8' || (op >= '1' && op <= '7'))
      sl = (slot_t)(frame_base[f] + 3 + (op == '8' ? 0 : op - '0'));
    else {
      if (op >= 0x80 || op == '"') continue;
      w = (uchar)(strchr("SZYsC", op) != 0);           // its first: written
      IVM_EACH_SLOT(bin + pc, q, {
        if (w) {
          w = 0;
          if (op == 'S' && *q >= b && *q < e) m |= (uchar)(1 << (*q - b));
        } else if (*q >= b && *q < e && (m & (1 << (*q - b)))) return 0;
      });
      continue;
    }
    if (sl >= b && sl < e && (m & (1 << (sl - b)))) return 0;
  }
  return 1;
}

static word warn_call;          // a nested call warned (+1): once per place
static word err_call;           // ... or reported (+1)

// call_save - \i on "f(": does this call need a frame given back?
// - a self-call, not a tail one (recursion: R, not T)
// - nested in the args of another call to f that has staged some:
//   foo(a, foo(b, c)), ack(m - 1, ack(m, n - 1))
// - nested in the args of a call to another function it reaches:
//   foo(x, g(y)), g calls foo (h -> g -> foo too)
// - nested in the args of a self call (T or R: staged on the proxy),
//   reaching @TAIL (a T anywhere): return f(x, g(y)), g does a T. The
//   proxy is saved (test-fun-proxy-clobber)
//
// Then R's save goes here, before the args, and \v emits the call
// (cur.rsave pairs them: 1 the args on the proxy, 2 a plain call's).
// The save is f's frame: the self or nested call's own, else the one
// it reaches. Nested: a warning, it works but is slow.
//
// The save is the frame of a self-call so far (header, params,
// locals, temps): what's allocated later isn't live across the call.
// Another function's: its header and params, the staged args.
//
//   a  the grammar at \i: a tail call's alt has \v X, return f(...);
static void call_save(const uchar *a) {
  extern void emit_recurse_save(uchar vec, uchar fsz);
  uchar v = cur.func_vec, j, f, sf = 0xff, n;
  word at;

  // not a call, or outside a function
  cur.rsave = 0;
  cur.rdirect = 0;
  cur.rstart = (word)bin_ptr;                   // call_unstage: from here
  if (v == 0xff || last_func_vec == 0xff) return;

  // self: R, unless a tail call (T). Direct (rdir_safe): not nested in
  // another call's args, 2+ params, not found unsafe before
  if (v == last_func_vec) {
    uchar nest = 0, tail;
    for (j = 1; j < sp; j++)
      if (stack[j].arg_i && stack[j - 1].func_vec != 0xff) nest = 1;
    while (*a && *a != HIDIR('v')) a++;
    tail = (uchar)(*a && a[1] == 'X');
    cur.rkey = abs_pos();
    if (!nest && frame_nparams[v] > 1 && !rdir_isbad(cur.rkey)) {
      cur.rdirect = 1;
      cur.rstart = (word)bin_ptr;
    }
    if (tail) return;
    cur.rsave = 1;
    sf = v;
  }

  // nested: an outer call (its \i frame) with staged args (its Z), to
  // v or to a function v reaches. One frame to save.
  for (j = 1; j < sp; j++) {
    f = stack[j - 1].func_vec;
    if (!stack[j].arg_i || f == 0xff || f == sf) continue;

    // a self call (R) in a plain call's args: that call's \v moves its
    // staged args to this frame's temps, R saves them (call_unstage)
    if (sf == last_func_vec && !stack[j - 1].rsave) continue;
    if (f != v && !reaches(v, f)) {

      // a self call's args (T, R) are staged on the proxy: kept if v
      // reaches @TAIL (does a T, itself or deeper)
      if ((f != last_func_vec && stack[j - 1].rsave != 1) ||
          recurse_vec == 0xff || !reaches(v, recurse_vec)) continue;
      f = recurse_vec;
    }
    if (sf != 0xff) {
      if (abs_pos() >= err_call) {                  // backtracking: again
        err_call = (word)(abs_pos() + 1);
        err_here("nested calls: two frames to save (use a variable)");
      }
      return;
    }
    sf = f;
    cur.rsave = f == v ? 1 : 2;
    at = abs_pos();
    if (!vn_again && at >= warn_call) {
      warn_call = (word)(at + 1);
      say_here('W', (uchar *)"nested call: a frame saved and restored, slow (a variable is faster)");
    }
  }
  if (!cur.rsave) return;

  n = (uchar)(3 + frame_nparams[sf]);           // the last param: FR_ACC (3)
  // a proxy made inside this frame: the frame's, unless at its end so
  // far (-O: then its own band, see frame_trim)
  if (sf == last_func_vec) {
    n = (uchar)(next_slot - frame_base[sf]);
#ifdef IVM_OPT
    if (optimize)
      n = (uchar)(frame_trim(frame_base[sf], next_slot) - frame_base[sf]);
#endif
  }
  emit_recurse_save(sf, n);
  if (cur.rdirect) {
    bin[bin_ptr - 2] = 1;                       // nn 1: nothing staged
    cur.rstart = (word)bin_ptr;
  }
}

// call_unstage - f(x, (self y)): x staged in f's frame, then the self
// call (R) runs this function again, its own f(...) staged over x.
// mg(ms(a), ms(b)) in ms: ms(b) returned, mg ran with its inner a
// (test-fun-straddle-recurse). R saves this frame, not f's.
//
// So: a plain call to f, at \v, its args done. The S to f's params
// before the last self R go to temps of this frame (after it so far),
// the self R saves cover them (fsz), then they go to f's params:
//   S ta, L t0 S a0 ..., L ta, then the call (the moved ones: m)
// as apply_unstage.
//
//   f  the function called
static void call_unstage(uchar f) {
  slot_t b = (slot_t)(frame_base[f] + 4), e = (slot_t)(b + frame_nparams[f] - 1);
  slot_t ta = next_slot, fb = frame_base[last_func_vec], d;
  word pc, len, last = 0;
  uchar m = 0, i;
  bcell *a;

  if (b >= e || last_func_vec == 0xff || f == last_func_vec) return;

  // the last self R call in the args
  for (pc = cur.rstart; pc < (word)bin_ptr; pc += len) {
    a = bin + pc;
    if (*a == 'R' && (a[1] & 0x80) && (a[1] & 0x3f) == last_func_vec) last = pc;
    if (!(len = bin_oplen(a))) len = 1;
  }
  if (!last) return;

  // the S to f's params before it: to temps ta + 1 + (param - b)
  for (pc = cur.rstart; pc < last; pc += len) {
    a = bin + pc;
    if (*a == 'S' && a[1] >= b && a[1] < e) {
      m |= (uchar)(1 << (a[1] - b));
      a[1] = (slot_t)(ta + 1 + (a[1] - b));
    }
    if (!(len = bin_oplen(a))) len = 1;
  }
  if (!m) return;
  next_slot = (slot_t)(ta + 1 + (e - b));

  // the self R saves (R vec nn fsz): this frame to the temps' end
  d = (slot_t)(next_slot - fb);
  for (pc = cur.rstart; pc < last; pc += len) {
    a = bin + pc;
    if (*a == 'R' && a[1] == last_func_vec && a[3] < d) a[3] = d;
    if (!(len = bin_oplen(a))) len = 1;
  }

  // to f's params
  emit('S'); emit(ta);
  for (i = 0; i < (uchar)(e - b); i++) {
    if (!(m & (1 << i))) continue;
    emit('L'); emit((slot_t)(ta + 1 + i));
    emit('S'); emit((slot_t)(b + i));
  }
  emit('L'); emit(ta);
  acc_invalidate();
}

// call_check - the frames whose staged args stay live across this
// call (a straddle: f(x, g(y)), x staged in f's frame while g runs)
// get their own cells (-O: fexcl, not packed).
//
// Run as a call is emitted (\v): its function's code so far.
//
// The same function nested (f(a, f(b, c))) isn't one: R saves and
// restores, see call_save.
//
//   v  the function being called
static void call_check(uchar v) {
  extern uchar recurse_vec, fexcl[];
  word pc, n;
  uchar op, k, i;
  slot_t b, e;

  if (v == 0xff || last_func_vec == 0xff) return;
  if (vectors[last_func_vec] > (word)bin_ptr) return;

  // args staged for another function i (its calls after this one):
  // its params but the last, base + 4 on (the last one is in ACC,
  // base + 3). After them its locals: stores there aren't staging
  for (i = 0; i < nvector; i++) {
    if (i == v || i == recurse_vec || fexcl[i]) continue;
    b = (slot_t)(frame_base[i] + 4);
    e = (slot_t)(b + frame_nparams[i] - 1);
    for (pc = vectors[last_func_vec], k = 0; pc < (word)bin_ptr; pc += n) {
      op = bin[pc];
      if (!(n = bin_oplen(bin + pc))) n = 1;
      if (op == 'S' && bin[pc + 1] >= b && bin[pc + 1] < e)
        k++;
      else if (op >= 0xC0 && CALL_V(op, bin + pc) == i)
        k = 0;                                   // its call: they're used
    }
    if (k) fexcl[i] = 1;
  }
}

// ------------------------------------------------------------
// CONSTANT FOLDING

// \== \=!: the E just matched (the last capture), its code from \m
// (gen_fold in ivm-gen.c). must: '!', a number or fail
static uchar fold_expr(uchar must) {
  // no \m (a call, rule R: \m would stop value numbering): the alt's code
  word from = cur.mark ? cur.mark : cur.code_save;
  int k = gen_fold(from, cur.slot_save);

#ifdef IVM_PEVAL
  // not straight-line: calls, ?: && ||
  if (k < 0) k = fold_call(from, cur.slot_save);
#endif

  // E's own result isn't reliable: set it
  cur.result = VAL_ACC;
  if (k >= 0) {
    cur.result = MAKE_CAP(k, TY_WORD);
    pl_end = 0xffff;                       // that load is gone
  }
  cur.prod_cap[cur.prod_n] = cur.result;

  if (must != '!') return 1;

  // a number (not a variable, not an address)
  if (k < 0 || !isconst(k) || const_is_reloc[CONST_TOP - k]) return 0;
  next_slot = cur.slot_save;               // its temps
  return 1;
}

// ------------------------------------------------------------
// (BIG) PRODUCTION


// run production at p (first char after '['); returns after ']'
// quiet: GEN is printed only when the owning alt accepts (pop)
static uchar apply_n, apply_pfp;   // \e \n (l.bnf)

// closures (see clo_value): ivm.c's lisp ids, in ivm-gen.c (XY_CLOSURE ..)

static uchar clo_all;      // y ops, the regions known (kept by init)
static uchar apply_y;      // \n: XY_APPLY, XY_RCALL
static uchar clo_free_v[MAX_VECTORS];  // a nested one reads a name around it
static uchar clo_level_v[MAX_VECTORS]; // its nest level (0: the outermost's)
static slot_t hi_slot;              // \w \z (l.bnf): the most slots used
static uchar *run_production(uchar *p) {
  uchar n, b, e, adv, cv, *q, is_char = 0;
  slot_t sl, dest, src;
  cap_t w;
  word x;
  unsigned int val;

  // ACC captures this production refers to are spilled FIRST, so the
  // spill code lands before the bytes that use it (\l takes ACC as is)

  // TODO: give examples, and "PROVE" this is is always correct
  //   or can we detect and give error when it's not?
  // A: e.g. "X=E<E [<\2]": when the production runs, the code for
  //   both E's is already emitted, and ACC holds the value of the LAST
  //   one. So at most one capture can really be in ACC: the last one
  //   matched. Spilling it (S tmp) before the production's bytes is
  //   correct, because nothing has touched ACC since. If two captures are
  //   VAL_ACC, the earlier one is already lost (see the E+E+E note below).
  //   Detect: count VAL_ACC captures here; more than one is a grammar
  //   bug, could FAIL("ACC clobbered") (debug builds only, costs bytes).
  for (q = p; (e = *q) && e != HIBIT(']'); q++) {

    n = q[1];
    if (e == HIDIR('a') && n) { n -= '0'; q++; }     // \aN: N is a plain digit
    else if (e >= HIBIT('1') && e <= HIBIT('9')) n = e - HIBIT('0');
    else continue;

    if (n <= cur.prod_n && cur.prod_cap[n] == VAL_ACC)
      force_addr(n);
  }

  // parse [ ... ]
  while ((e = *p) && e != HIBIT(']')) {

    if (e & 0x80) {

      // capture digit for \aN \lN \cN \hN (a plain byte) 
      b = p[1];
      n = b - '0';      
      adv = 1;          

      if (e >= HIBIT('1') && e <= HIBIT('9')) {

        // \N: insert result byte of capture N
        // - as if it's an address!
        w = cap_val(e - HIBIT('0'));
// TODO: how can we force an expression which is passed already if
//   we didn't save it "X=E+E+E [\1+\2+\3]" -- does this work???
// A: no. All three E's leave their value in ACC, so when the production
//   runs, only \3 is still in ACC; \1 and \2 were overwritten. Write it
//   left-recursive instead (E+E then +E), or spill each one as it's
//   matched: "X=E[S\t]+E[S\t]+E...".

        if (w == VAL_ACC) w = force_addr(e - HIBIT('0'));
        emit(as_addr(CAP_SLOT(w)));

      } else if ((e == HIDIR('a') || e == HIDIR('l') || e == HIDIR('c') || e == HIDIR('h')) && n >= 1 && n <= 9) {

        adv = 2;
        w = cap_val(n);

        if (e == HIDIR('a')) {

          // \aN: force addr
          emit(force_addr(n));

        } else if (e == HIDIR('l')) {

          // \lN: load capture N into ACC unless it already is there
          if (w != VAL_ACC) {
            pl_at = bin_ptr;
            emitop2('L', as_addr(CAP_SLOT(w)));
            pl_end = bin_ptr; pl_slot = as_addr(CAP_SLOT(w));
          }

        } else {

          // \cN: emit low byte of capture N's *value* (consts from \d / 'x')
          // \hN: emit high byte of that value
          val = 0;
          if (w != VAL_ACC) {
            sl = CAP_SLOT(w);
            if (is_lit(sl) || isconst(sl))
              val = lit_val(sl);
          }
          emit((e == HIDIR('c') ? val : val >> 8) & 0xff);

        }
      } else switch (e) {

      // \v - call:
      // - R's call, when \i emitted its save (recursion, nested calls:
      //   see call_save)
      // - T, a self-tail call: the "return f();" rule in c.bnf adds
      //   its own trailing X, so p[1]=='X' (the byte right after this
      //   directive) is exactly "am I that rule"
      // - else a normal call
      case HIDIR('v'):
        call_check(cur.func_vec);

        // direct self call: unsafe after all? Its place: the compile
        // again (main), staged then
        if (cur.rdirect && !rdir_safe(cur.rstart, cur.func_vec) &&
            !rdir_isbad(cur.rkey) && rdir_nbad < 32) {
          rdir_bad[rdir_nbad++] = cur.rkey;
          rdir_new = 1;
        }
        if (cur.rsave) {
          extern void emit_recurse_call(uchar vec, uchar staged);
          emit_recurse_call(cur.func_vec, cur.rsave == 1);
        } else if (cur.func_vec != 0xff && cur.func_vec == last_func_vec) {
          extern void emit_self_tail(uchar vec);
          emit_self_tail(cur.func_vec);
          if (cur.rdirect) bin[bin_ptr - 2] = 1;   // T 1 f: nothing staged
        } else {
          call_unstage(cur.func_vec);
          emit_call(cur.func_vec);
#ifdef IVM_PEVAL
          if (p[1] == 'X') fold_return(cur.code_save, cur.slot_save);
#endif
        }
        break;

      // \t: new temp slot, emit it, remember it as a capture
      // \e: value - 1! "exclusive limit" (< and not <=)
      //     — S temp; J temp (store ACC-1)
      case HIDIR('t'): case HIDIR('e'): case HIDIR('j'):
        sl = alloc_slot();

// TODO: this reads like gobblegock!
        
        // \j: a temp only read (O, an index): after a plain load of a var
        // / const (\l) right before the S, its slot has the value: no temp
        // ("x ^ (x << 7)": x itself). The L goes too: what follows \j
        // (R, E, '[') loads ACC itself. Not \t: a rule may write the
        // temp, or want a snapshot (a loop limit)
        if (e == HIDIR('j') && bin_ptr && bin[bin_ptr - 1] == 'S' &&
            pl_end == bin_ptr - 1 &&
            (bin[pl_at] == 'L' ? bin[pl_at + 1] : bin[pl_at]) == pl_slot) {
          bin_ptr = pl_at;                     // the L, the S
          acc_invalidate();
          pl_end = 0xffff;
          next_slot--;                         // the temp is not needed
          record_capture(pl_slot);
          break;
        }
#ifndef IVM_NO_VN
        // value numbering: ACC's value in a slot already? use that one
        if (e != HIDIR('e') && bin_ptr && bin[bin_ptr - 1] == 'S' &&
            (dest = vn_temp(cur.code_save, sl)) != 0) {
          next_slot--;                         // the temp is not needed
          record_capture(dest);
          break;
        }
#endif
        if (e == HIDIR('e')) {
          // TODO: replace with better loop/test code-gen
          // A: \e makes "i < n" into "i <= n-1" for the t/n loop ops,
          //   at the cost of a temp + 2 ops. A loop op with < (exclusive)
          //   would remove it: then \e isn't needed at all.
          emitop2('S', sl);
          emitop2('J', sl);
        } else
          emit(sl);
        record_capture(sl);
        break;



      // \xHH: the byte HH; \x: forward jump placeholder
      case HIDIR('x'):
        if (isxdigit(p[1]) && isxdigit(p[2])) {
          emit(hex2(p + 1));
          adv = 3;
          break;
        }
        emit(0);
        b = cur.npatch;
        if (b < 4) {
          cur.patch[b] = bin_ptr - 1;
          cur.npatch = b + 1;
        }
        break;

      // \y: patch newest placeholder to jump here
      case HIDIR('y'):
        b = cur.npatch;
        if (b) {
          cur.npatch = --b;
          patch_here(cur.patch[b]);
        }
        break;

      // \( open a loop: the \/ \~ in its body are its
      case HIBIT('('):
        if (nloop == MAX_LOOP) FAIL("loops nested too deep");
        loop_brk[nloop++] = nbrk;
        break;

      // \/ break, \~ continue: forward jump placeholder, to the loop's
      //   \) / \-. \/N \~N (1-7): the loop N out
      case HIBIT('/'):
      case HIBIT('~'):
        b = p[1] >= '1' && p[1] <= '7' ? p[1] - '0' : 0;
        if (b) adv = 2;
        if (nloop <= b) FAIL(e == HIBIT('/') ? "break outside a loop"
                                             : "continue outside a loop");
        if (nbrk == MAX_BRK) FAIL("too many break / continue");
        emit(0);
        brk_at[nbrk] = bin_ptr - 1;
        brk_lvl[nbrk] = nloop - 1 - b;
        brk_cont[nbrk++] = e == HIBIT('~');
        break;

      // \- continues land here; \) breaks land here, the loop is closed
      case HIBIT('-'):
      case HIBIT(')'):
        if (!nloop) FAIL("loop end without \\(");
        for (b = loop_brk[nloop - 1]; b < nbrk; b++) {
          if (brk_lvl[b] != nloop - 1) continue;      // an outer one's
          // \) with continues pending (no \-): the outer loop's now
          if (brk_cont[b] == 1 && e == HIBIT(')')) {
            if (nloop < 2) FAIL("continue: the loop has no \\-");
            brk_lvl[b]--;
            continue;
          }
          if (brk_cont[b] == (e == HIBIT('-'))) {
            patch_here(brk_at[b]);
            brk_cont[b] = 2;
          }
        }
        if (e == HIBIT(')')) {
          // the outer ones' (\~N \/N) pending: down to its loop_brk
          x = loop_brk[--nloop];
          for (b = x; b < nbrk; b++)
            if (brk_lvl[b] < nloop && brk_cont[b] != 2) {
              brk_at[x] = brk_at[b];
              brk_lvl[x] = brk_lvl[b];
              brk_cont[x++] = brk_cont[b];
            }
          nbrk = x;
        }
        break;

      // \w: swap the two newest placeholders
      case HIDIR('w'):
        b = cur.npatch;
        if (b >= 2) {
          x = cur.patch[b - 1];
          cur.patch[b - 1] = cur.patch[b - 2];
          cur.patch[b - 2] = x;
        }
        break;

      // \m: remember loop start - destination for B call
      case HIDIR('m'):
        cur.mark = bin_ptr;
#ifndef IVM_NO_VN
        vn_label = bin_ptr;
#endif
        break;

      // \z: backward jump delta to the mark (after the B opcode)
      case HIDIR('z'):
        x = bin_ptr + 1 - cur.mark;
        if (x > 255) FAIL("loop body too large");
        emit(x);
        break;


      // \k: param slot for the next call argument; the state above is the caller
      // (the rule that matched \i and called Z)
      case HIDIR('k'):
        cv = (sp >= 1) ? stack[sp - 1].func_vec : 0xff;
        if (cv == 0xff) FAIL("call of unknown function");
        if (cv == last_func_vec || stack[sp - 1].rsave == 1) {
          // self (T, R) or nested (R): args can't land directly in cv's
          // own param slots — a later arg may still need the old value
          // of an earlier one this call is overwriting, or an outer
          // call's staged args are there. Stage them on the tail proxy
          // frame instead; T R copy proxy -> real params. See
          // emit_self_tail, call_save.
          extern void recurse_ensure(void);
          extern uchar recurse_vec;

          // direct (rdir_safe): straight into cv's own param
          if (stack[sp - 1].rdirect) {
            emit(arg_slot(cv, cur.arg_i++));
            break;
          }
          recurse_ensure();
          cv = recurse_vec;
        }

        // (the "S" opcode is not missing: the BNF has [S\k], \k is only the slot)
        emit(arg_slot(cv, cur.arg_i++));
        break;

      // \n: the argument count of the call (apply, see \e)
      // clo_all: e / f is y 42 (y 43 a region call), n: nn | tail | pv
      case HIDIR('n'):
        if (clo_all && bin_ptr && (bin[bin_ptr - 1] == 'e' || bin[bin_ptr - 1] == 'f')) {
          x = bin[bin_ptr - 1] == 'f' ? Y_TAIL : 0;
          bin[bin_ptr - 1] = 'y';
          emit(apply_y);
          emit(const_slot((word)(apply_n | x | apply_pfp << 8)));
          break;
        }
        emit(apply_n);
        emit(apply_pfp);
        break;

      // \#xx: emit raw hex byte (e.g. \#00 for NUL, \#20 for space)
      case HIBIT('#'):
        if (b && p[2]) {
          emit(hex2(p + 1));
          adv = 3;
        } else
          emit('#');
        break;

      // \g: global/local init from captures \1=dest slot, \2=src const
      //   scope 0: defer until main entry; else emit L+S now
      case HIDIR('g'):
        dest = CAP_SLOT(cur.prod_cap[1]);
        b    = cur.prod_cap[2] == VAL_ACC;    // not constant: in ACC
        src  = b ? 0 : as_addr(CAP_SLOT(cur.prod_cap[2]));
        if (b) pending_const = 0;             // no const to alias
        if (pending_const) {
          // rebind the declared name to the const slot; no store emitted
          pending_const = 0;
          {
            word si;
            for (si = 0; si < nsym; si++)
              if (syms[si].address == dest && syms[si].type == SYM_VAR) {
                syms[si].address = src;
                syms[si].is_const = 1;
                vlog("  const rebind '%s' slot %u -> const %u\n",
                  syms[si].name, dest, src);
                break;
              }
          }

          // its slot goes back (the last one handed out), not a global
          if (next_slot == dest + 1) next_slot--;
#ifdef SLOT_RANGES
          else if (next_glob == dest + 1) next_glob--;
#endif
#ifdef IVM_OPT
          slot_unmark(dest, dest + 1);
#endif
          break;
        }

        // char var: keep the hi byte 0 (i j in the JIT rely on it)
        {
          word si;
          for (si = 0; si < nsym; si++)
            if (syms[si].address == dest && syms[si].type == SYM_VAR) {
              if (syms[si].vtype == 'c' && !syms[si].is_ptr) {
                if (isconst(src)) src = const_slot(const_val(src) & 0xff);
                else is_char = 1;
              }
              break;
            }
        }

        // A global initializer ("int g = 5;" outside any function)
        // has no code to go into: nothing runs at scope 0. So it's
        // recorded in ginit_*, and gen_func_entry() emits Z/C stores
        // at the start of main. Inside a function it's a plain L+S.
        if (b) {
          // (at the top / static: rule V reports the code)
          emitop2(is_char ? 's' : 'S', dest);
        } else if (scope_depth == 0 || static_decl) {
          // (a static: main's prologue, if main is still to come)
          if (scope_depth && main_vec != 0xff)
            FAIL("static: initialized after main (move the function up)");
          gen_ginit(dest, src);    // code now, into main's prologue
          vlog("  ginit slot %u <- const %u\n", dest, src);
        } else {
          // TODO: we have better ways of generating this
          //   a) Z dd            dd := 0;
          //   b) 9 dd            dd := -1  or 0xffff;
          //   c) C dd ss         dd := ss;
          //   d) C d1 ss S d2... d2 := d1 := ss;
          emitop2('L', src);
          emitop2(is_char ? 's' : 'S', dest);
        }
        break;


        // LITERAL BYTE (like a op-letter)
      default:
        // TODO:O why strip bit? Is his for the "quoted"
        // A: a \X inside a production that isn't a production directive,
        //   e.g. [\d] or [\s]: it was stored with the hibit by
        //   build_one_rule (is_dir), so emit the plain letter. Plain
        //   letters in [ ] have no hibit and go to emit(e) below.
        // emit quoted \[ and /] basically
        emit(e & 0x7f);
      }

      p += adv;
      continue;
    }
    emit(e);
    p++;
  }

  if (*p == HIBIT(']')) p++;

  cur.result = VAL_ACC;

  return p;
}



// ------------------------------------------------------------
// PARSING


// ---- skip whitespace and comments (configured from BNF via #= lines) ----

#include <stdbool.h>
#include <string.h>



// TODO: why we have 3 differnt ones
// 1. skip_hspace
// 2. skipsp
// 3. skip_ws
//
// They all sound the same, what's the SEMANTIC diffeerence
// What's there different USAGES?
// A: skip_hspace: SOURCE, spaces/tabs/CR only, never '\n' (for \n and
//      for '(' after a name: must not cross a newline)
//    skipsp: GRAMMAR text, a char* in load_bnf (not the source at all)
//    skip_ws: SOURCE, all whitespace incl. newlines, and comments: what
//      literals and the ws-gap use


// TODO: move to LINEBUF - why we have two?
// A: two source skippers because \n needs one that stops at '\n'
//   (skip_hspace) and everything else wants one that eats newlines and
//   comments (skip_ws). Both could move next to the LINE BUFFER code.
static void skip_hspace(void) {
  while (nextc == ' ' || nextc == '\t' || nextc == '\r')
    skip();
}

// True if source at line_pos starts with s[0..len). Does not consume.
// Uses skip/load_nextc so fetch/grow lives in one place only.
static uchar match_at(const char *s, uchar len) {
  uchar i;
  word save;

  if (!len) return 0;
  save = line_pos;
  for (i = 0; i < len; i++) {
    if (!nextc || nextc != (uchar)s[i]) {
      line_pos = save;
      load_nextc();
      return 0;
    }
    if (i + 1 < len)
      skip();
  }
  line_pos = save;
  load_nextc();
  return 1;
}

// Another one?
// the last run of white space / comments skipped: [ws_at, ws_end[
// (an error at a statement's end: before the gap after it)
static word ws_at, ws_end;

static void skip_ws(void) {
  uchar ci, n;
  CommentStyle *cs;
  word a = abs_pos();

  for (;;) {

    // whitespace
    while (is_ws(nextc))
      skip();
    note_progress();
    if (!nextc) break;

    // try each configured comment style
    for (ci = 0; ci < ncomments; ci++) {
      cs = &comments[ci];
      n = cs->start_len;
      if (!match_at(cs->start, n)) continue;

      // consume start
      eat_n(n);

      n = cs->end_len;
      if (n == 0) {
        // line comment: to newline (keep the \n) or EOF
        while (nextc && nextc != '\n')
          skip();
      } else {
        // block comment: to end marker
        while (nextc) {
          if (match_at(cs->end, n)) {
            eat_n(n);
            break;
          }
          skip();
        }
      }
      note_progress();
      break;
    }

    // nothing matched
    if (ci >= ncomments) break;
  }
  if (abs_pos() != a) { ws_at = a; ws_end = abs_pos(); }
}


// ------------------------------------------------------------
// \OPS in rules


// \n in BNF: hspace, >=1 newline, hspace; then comments via skip_ws
static uchar match_newline(void) {
  word nnl;

  skip_hspace();
  nnl = 0;
  while (got('\n')) {
    nnl++;
    note_progress();
    skip_hspace();
  }
  if (nnl == 0) return 0;
  skip_ws();
  return 1;
}

// read and identifier into id_buf
static uchar read_ident(void) {
  word n;

  skip_ws();
  if (!isalpha(nextc) && nextc != '_')    // C: _ starts one too (__MC65__)
    return 0;

  // letter, digit, underscore, or one of #i='s
  n = 0;
  while (isalnum(nextc) || nextc == '_'
         || (id_chars[0] && nextc && strchr(id_chars, nextc))) {
    if (n + 1 < NAME_LEN)
      id_buf[n++] = nextc;
    skip();
  }
  id_buf[n] = 0;
  note_progress();

  return 1;
}

// \i — ident must already be in scope; result = its slot
//   name followed by ( is looked up as a function (like tpi.c), else a variable

// Record undefined ident (id_buf) for reject message
// (keep furthest; funcs win over vars)
static void note_undef(uchar is_func, word pos) {
  // TODO: 2 what? and you're going to match to err string
  //   why aren't we just assigning the err string? LOL
  if (!is_func && undef_kind == 2) return;
  if (undef_kind && pos < undef_pos_abs) return;

// TODO: just print error message, why are you copying things?
//   just FAIL already maybe with a printf?
// A: an undefined name is not an error yet: this alt fails, another one
//   may match (backtracking). Only when the whole parse fails do we know,
//   and by then id_buf holds some later name: so keep a copy of the
//   furthest one for the report.

  strncpy(last_undef, id_buf, NAME_LEN - 1);
  last_undef[NAME_LEN - 1] = 0;

  undef_kind = is_func + 1;        // 1: undef var NAME, 2: undef FUNCTION

  undef_pos_abs = pos;
}

static word last_sym = 0xffff;   // the symbol \i matched last (\$)

// type word of a symbol (for MAKE_CAP): uppercase high byte if pointer
static cap_t sym_type(Symbol *s) {
#if 1
  // (- 26618 26584) = 34 bytes better?
  // TOUPPER for letters only
  return TY_OF(s->is_ptr ? s->vtype & ~32 : s->vtype);   // pointer: upper
#else  
  uchar t = s->vtype;
  if (s->is_ptr) t = (uchar)toupper(t);
  return TY_OF(t);
#endif
}

// give a new symbol the type being declared (cur_type)
static void set_decl_type(Symbol *s) {
  uchar t = CAP_TCHAR(cur_type);
  s->is_ptr = isupper(t) ? 1 : 0; // haha: yes isupper can return any
  s->vtype = (uchar)tolower(t);
  s->ret_slot = (slot_t)last_sym;  // struct \i: its struct (for \m)
}

// \1..\9 — like \i, but slot must equal capture n (same variable).
// Fail quietly (no undef_kind): rule should fall through to next alt.
static uchar match_ident_same(uchar n) {
  word i;
  cap_t expect;
  slot_t slot;
  Symbol *s;

  if (n < 1 || n > cur.prod_n) return 0;

  expect = cur.prod_cap[n];
  if (expect == VAL_ACC) return 0;

  if (!read_ident()) return 0;

  i = sym_find(id_buf, SYM_VAR, 0);
  // not defined: just fail this alt
  if (i == SYM_NONE) return 0; 

  s = &syms[i];
  slot = s->address;
  if (slot != CAP_SLOT(expect)) return 0;
  record_capture(MAKE_CAP(slot, sym_type(s)));
  return 1;
}

// Predefined names (#define'd consts), made when first seen: no const
// slot otherwise. __MC65__: the .ivm version, __TARGET_6502__: 1
static uchar predef(void) {
  word v;
  Symbol *s;

  if (!strcmp(id_buf, "__MC65__")) v = IVM_VERSION;
  else if (!strcmp(id_buf, "__TARGET_6502__")) v = 1;
  else return 0;
  s = sym_add(id_buf, SYM_VAR, add_const(v));
  s->is_const = 1;
  return 1;
}

// \^: the next \i may be an array of structs alone (sizeof(a))
static uchar any_name;

// \h \a (l.bnf): the next \i is a function / a variable, whatever follows
// it ('(' or not). 0: the C way, by the next char
static uchar ident_as;

// \e (l.bnf): the argument count of the call just parsed, for \n in a
// production (apply: e nn vv)
static uchar apply_n;

static void clo_free(word i);

static uchar match_ident(void) {
  uchar c, any, as;
  slot_t slot;
  word start_abs, i;
  Symbol *s;

  // \^ \h \a: once, for this \i only (also when it reads no name)
  start_abs = abs_pos();
  any = any_name;
  any_name = 0;
  as = ident_as;
  ident_as = 0;
  if (!read_ident()) return 0;

  // next char after the name, no newline crossed: '(' means a call
  skip_hspace();
  c = as ? as : nextc;

  // TODO: rewrite sym_find to take c, if it's '(' it's function
  //   otherwise look for var...SYM_FUNC = '(' BTW will make things work!
  // TODO: we're doing many sym_find( SYM_VAR ) make it a function,
  //  saves passing an argument, I think? 
  i = sym_find(id_buf, (c == '(') ? SYM_FUNC : SYM_VAR, 0);
  if (i == SYM_NONE && c != '(' && predef()) i = (word)(nsym - 1);

  if (i == SYM_NONE) {
    note_undef(c == '(', start_abs);
    vlog("  ident '%s' not in scope\n", id_buf);
    return 0;
  }

  s = &syms[i];
  last_sym = i;

  // #arity (hs.bnf): \a takes a variable only, not a function's value
  // cell (\f declares one, Pascal's f := x): f n is f's call
#ifdef BNF_TEXT
  if (bnf_arity && as == ' ') {
    word j = sym_find(id_buf, SYM_FUNC, 0);

    if (j != SYM_NONE && syms[j].ret_slot == s->address) return 0;
  }
#endif
  if (s->type == SYM_FUNC) {

    // It's a function name? (in the frame: later \i matches, the call
    // arguments, must not change \v. Not last_func_vec: that is the one
    // being declared, "struct pt *q" in its params is an \i too)
    cur.func_vec = (uchar)s->address;       // a FUNC's: its vector
    clo_free(i);

        cur.rec = (symi_t)(i + 1);        // the ret value: its struct, mk()->x
    slot = s->ret_slot;

  } else {

    // It's a variable name? (an array of structs: only a[i]. Its name
    // is the first field's array (SoA), as a pointer it would be wrong)
    if (s->ret_addr_slot != SLOT_NONE && c != '[' && !any) return 0;
    cur.func_vec = 0xff;
    cur.rec = (symi_t)i;
    clo_free(i);
    slot = s->address;
  }
  record_capture(MAKE_CAP(slot, sym_type(s)));

  return 1;
}

// \+ — read and declare ident into current scope; result = new slot
// \`+ — the same, but a name known in any scope is used as it is
//   (sql.bnf: a column / select name, made untyped when first seen)
// \`- — as \+, but a new name stays hidden till \`= (decl_show): its
//   init still reads the name it shadows (l.bnf (let ((x (+ x 1)))),
//   hs.bnf x <- f x)
//
//   any  DECL_ANY: \`+, DECL_LOCAL: \+, DECL_HIDDEN: \`-
#define DECL_LOCAL  0
#define DECL_ANY    1
#define DECL_HIDDEN 2
static uchar match_ident_decl(uchar any) {
  slot_t slot;
  word i;
  uchar is_reg = pending_register;

  pending_register = 0;
  if (!read_ident()) return 0;

  i = sym_find(id_buf, SYM_VAR, any != DECL_ANY);
  if (i != SYM_NONE)
    slot = syms[i].address;
  else {
    if (scope_depth == 0 || static_decl) {   // static: as a global
      if (is_reg)
        slot = alloc_register_slot();
      else
        slot = alloc_global_slot();
#ifdef IVM_PEVAL
      shared_slot[slot >> 3] |= (uchar)(1 << (slot & 7));
#endif
    } else
      slot = alloc_slot();
#ifdef BNF_TEXT
    set_decl_type(sym_add(id_buf,
                          any == DECL_HIDDEN ? SYM_HIDDEN : SYM_VAR, slot));
#else
    set_decl_type(sym_add(id_buf, SYM_VAR, slot));
#endif
    #ifdef SYMS
      if (scope_depth && !static_decl) syms[nsym - 1].func = last_func_vec;
    #endif
  }
  record_capture(MAKE_CAP(slot, cur_type));

  vlog("  decl '%s' scope %u slot %u%s type %c%s\n",
    id_buf, (unsigned)scope_depth, (unsigned)slot,
    is_reg ? " REGISTER" : "",
    (char)CAP_TCHAR(cur_type), CAP_IS_PTR(cur_type) ? "*" : "");

  return 1;
}

// (host only: l.bnf hs.bnf; parse.sim loads c.bnf.bin, no \`- \`=)
#ifdef BNF_TEXT
// \`= — the alt's hidden names (\`-) made visible
//
// Only this alt's, from cur.nsym_save: an outer let still in its init
// keeps its own hidden. After each binding: let*; once after all of
// them: let
//
// s n static: on cc65's C stack they cost more bytes
static void decl_show(void) {
  static Symbol *s, *e;

  e = syms + cur.nsym_save;
  for (s = syms + nsym; s != e; )
    if ((--s)->type == SYM_HIDDEN) s->type = SYM_VAR;
}
#endif



// The last declared ident as an array of cnt elements at const slot k:
// its own slot goes back (the last one handed out), the name is a const
// pointer of its declared type. 0: not a plain variable
static uchar array_sym(word cnt, slot_t k) {
  Symbol *s;
  slot_t slot;

  if (!nsym) return 0;
  s = &syms[nsym - 1];
  slot = s->address;
  if (s->type != SYM_VAR || !cnt) return 0;
  if (next_slot == slot + 1) next_slot--;
#ifdef SLOT_RANGES
  else if (next_glob == slot + 1) next_glob--;
#endif
#ifdef IVM_OPT
  slot_unmark(slot, slot + 1);                 // (-O: not a global now)
#endif

#ifdef IVM_PEVAL
  shared_slot[slot >> 3] &= (uchar)~(1 << (slot & 7));  // given back
#endif

  // an array of struct pointers: a word array (ps[i] a word), its
  // elements still 'P' (no p++ on them, see T in c.bnf)
  if (s->vtype == 'p') s->vtype = 'w';

  s->nelem = cnt;
  s->is_ptr = 1;
  s->is_const = 1;                     // the name: no stores
  s->address = k;
  vlog("  array '%s' [%u] %c at const slot %u\n", s->name, (unsigned)cnt,
    s->vtype, (unsigned)k);
  return 1;
}

// element size of the last declared ident
#define ESIZE() (syms[nsym - 1].vtype == 'c' ? 1 : 2)

// the element count: the product of the const captures, 0 none:
//   \+\[N\]: N   struct \i \+: its fields   struct \i \+\[N\]: fields * N
// an array's size, a :char array's element: #tagged (l.bnf SAFE) its
// number is n << 1, the size is n, a byte holds n (aref tags it, setf
// untags; a word array holds the tagged word)
static word lit_untag(word v) {
  #ifdef BNF_TEXT
    if (bnf_tagged) return (word)(v >> 1);
  #endif
  return v;
}

static word cap_count(void) {
  uchar i;
  slot_t k;
  word n = 0;

  for (i = 1; i <= cur.prod_n; i++) {
    k = CAP_SLOT(cur.prod_cap[i]);
    if (is_lit(k)) n = (word)((n ? n : 1) * lit_untag(lit_val(k)));
  }
  return n;
}

// \@: a static array of cap_count() elements: zeroed (bss). Three captures
// (struct \i \+\[N\]): an array of structs, SoA (\&): N in ret_addr_slot
// (else SLOT_NONE; N < 255)
static uchar make_array(void) {
  word cnt = cap_count(), n = SLOT_NONE;

  if (cur.prod_n > 2 && (n = lit_val(CAP_SLOT(cur.prod_cap[3]))) >= 0xff)
    return 0;
  if (!nsym || !cnt ||
      !array_sym(cnt, add_bss_array((word)(cnt * ESIZE()), ESIZE() == 1)))
    return 0;
  syms[nsym - 1].ret_addr_slot = (slot_t)n;
  if (stripe && n != SLOT_NONE) syms[nsym - 1].vtype = 'z';   // -S: striped
  return 1;
}

// Initialized arrays: \: starts its data (capture 2: the size, if given),
// \, adds the last capture (a const) as an element, \. ends it: zeros up
// to the size, the name points to it (in the data: the file). A word
// one in the data's words (-O: after the rest, from dataw: the GC's)
static word ia_start, ia_n;
static uchar ia_char;    // the next \s its own, M (a :char array's
                         // "text", a 0 inside): not shared

static uchar init_start(void) {
  // set once (data): in a function C would set it on every call
  if (scope_depth && !static_decl)
    FAIL("an initialized array in a function needs static (set once)");
  ia_n = cap_count();
  ia_char = nsym && ESIZE() == 1;
  ia_start = nsym && !ia_char ? data_wstart() : data_string_start();
  return nsym != 0;
}

static uchar init_elem(void) {
  slot_t k = CAP_SLOT(cur.result);
  word v;
  if (!nsym) return 0;
  if (cur.result == VAL_RAW) v = ia_v;          // \`: no const slot
  else if (!is_lit(k)) return 0;
  else v = (word)lit_val(k);
  if (ESIZE() == 1) v = lit_untag(v);           // SAFE: a word array as is

  // a byte, a word (the data's words)
  if (ESIZE() == 1) {
    data_putc((char)v);
    return 1;
  }
  data_wputc((char)v);
  data_wputc((char)(v >> 8));
  return 1;
}

static uchar init_end(void) {
  slot_t k = CAP_SLOT(cur.result);
  uchar es = ESIZE();
  word n = (word)((es == 2 ? data_wend() : data_len) - ia_start);
  word want = (word)(ia_n * es);

  // [3] = "abc": no room for the 0, C drops it
  if (ia_n && n == want + 1 && es == 1 && !data_pool[data_len - 1]) {
    data_len--;
    n--;
  }
  if (ia_n && n > want) FAIL("too many initializers");
  for (; n < want; n++) {
    if (es == 2) data_wputc(0);
    else data_putc(0);
  }

  // the name: a "string" in the data (that of \s itself, if it was
  // one: M, ia_char); a word array its own
  ia_char = 0;
  if (es == 2)
    k = add_words_reloc(ia_start);
  else if (!(is_lit(k) && const_val(k) == ia_start &&
             const_is_reloc[CONST_TOP - k] == CK_MUT))
    k = add_data_reloc(ia_start);
  return array_sym((word)(n / es), k);
}

// TODO: match_ident_decl and func_decl must be dduplicates....
// A: they only share read_ident + sym_find. \+ allocates one slot by
//   scope/register; \f allocates a 4-cell frame, a vector, a FUNC
//   symbol and the return-value variable, and sets main/pending entry.



// \f — declare function: new frame + vector (func_begin in ivm-gen.c)
//   name  the name it must be ("\fmain"), n its length; 0: any
//   fix   1: name is the name, none is read ("\f:main")
static uchar match_ident_func_decl(const uchar *name, uchar n, uchar fix) {
  uchar vec;

  // the name: the given one, or read (and the given one checked)
  if (fix) {
    memcpy(id_buf, name, n);
    id_buf[n] = 0;
  } else {
    if (!read_ident()) return 0;
    if (n && (id_buf[n] || strncmp(id_buf, (const char *)name, n))) return 0;
  }
  vec = func_begin(id_buf);
  if (vec == 0xff) return 0;   // declared twice
  syms[nsym - 1].ret_slot = (slot_t)last_sym;  // struct pt *f(): its struct

  #ifdef SYMS
    frame_sz[vec] = 4; // ret/val/prev/ACC at minimum
  #endif

  last_func_vec = vec;
  record_capture(frame_base[vec] + 1);

  vlog("  func '%s' slot %u vec %u frame %u\n", id_buf,
    (unsigned)(frame_base[vec] + 1), (unsigned)vec, (unsigned)frame_base[vec]);

  return 1;
}

// \p — declare the next parameter of the function just declared by \f
//   (param_add in ivm-gen.c: slot base+4+k, k from next_slot, no loops)
static uchar match_param_decl(void) {
  Symbol *s;

  if (!read_ident()) return 0;
  if (last_func_vec == 0xff) return 0;

  // "int a[]": a pointer, as C
  skip_ws();
  if (got('[')) {
    skip_ws();
    if (!got(']')) return 0;
    cur_type = TY_OF(toupper(CAP_TCHAR(cur_type)));
  }

  if (!(s = param_add(last_func_vec, id_buf))) return 0;
  set_decl_type(s);

  record_capture(MAKE_CAP(s->address, cur_type));

  vlog("  param '%s' #%u slot %u type %c%s\n",
       id_buf, (unsigned)(s->pidx - 1), (unsigned)s->address,
       (char)CAP_TCHAR(cur_type), CAP_IS_PTR(cur_type) ? "*" : "");
  return 1;
}

// ------------------------------------------------------------
// APPLY: its earlier args, staged on the proxy (\l), stay there while
// the later ones run. A call among those (an apply of its own, a function
// that applies) may stage on the same proxy: (f 10 (f 1 2)). Then at \e
// the args staged before the last such call go to temps instead, copied
// to the proxy right before the e (ACC, the last arg, kept in a temp)

#define MAX_ZDEPTH 8

static word stage_at[MAX_ZDEPTH][MAX_PARAMS];   // \l's S, per Z depth

// how many Z (call args) are open below this one
static uchar z_depth(void) {
  uchar i, d = 0;

  for (i = 0; i < sp; i++)
    if (stack[i].rule == 'Z' - 'A') d++;
  return d;
}

// \l of an apply: where its S goes
static void apply_staged(void) {
  uchar d = z_depth();

  if (d < MAX_ZDEPTH && cur.arg_i < MAX_PARAMS)
    stage_at[d][cur.arg_i] = (word)bin_ptr;
}

// \e of an apply
static void apply_unstage(void) {
  uchar d = z_depth(), n = (uchar)(cur.arg_i - 1), k, op;
  slot_t ta;
  word pc, len, last = 0, *at = stage_at[d];

  if (d >= MAX_ZDEPTH || cur.arg_i < 2) return;

  // the last call after the first S
  for (pc = at[0]; pc < (word)bin_ptr; pc += len) {
    op = bin[pc];
    if (op >= 0xC0 || op == 'e' || op == 'f' || op == 'y' || op == 'R') last = pc;
    if (!(len = bin_oplen(bin + pc))) len = 1;
  }

  // the S before it: to temps (ACC's after them)
  ta = next_slot;
  for (k = 0; k < n && at[k] < last; k++)
    bin[at[k] + 1] = (slot_t)(ta + 1 + k);
  if (!k) return;
  next_slot = (slot_t)(ta + 1 + k);

  // to the proxy
  emit('S'); emit(ta);
  for (n = 0; n < k; n++) {
    emit('L'); emit((slot_t)(ta + 1 + n));
    emit('S'); emit(arg_slot(apply_vec, n));
  }
  emit('L'); emit(ta);
  acc_invalidate();
}

// ------------------------------------------------------------
// CODE MOVING (l.bnf: nested functions)
//
//   \`m  code mark: here (cur.mark)
//   \`c  cut: the code since the mark is held, in the order cut
//   \`i  insert: all held code goes in at the mark
//
// sql.bnf's aggregates (sum(x) ..): a block has a kind, where it goes
//   \`b  cut: before the loop (the sums zeroed)
//   \`a  cut: after the loop (the sums printed)
//   \`B  insert: all the \`b blocks at the mark, in the order cut
//   \`A  insert: all the \`a blocks
// \`j (the select's) skips them.
//
// Jumps are relative: a closed block (no open \x, loop) can move. A
// vector in a held block moves with it; the code after the insert point
// moves up (its vectors, main_offset).
//
// A form is parsed twice (B: $R, then $E): \`m again at the same place
// drops what the first try cut there and after, its vectors too.

#define HELD      0x8000   // vectors[v]: HELD + its offset in held[]
#ifdef BNF_TEXT
  #define HELD_HEAD 5      // a block: source place (2), length (2),
  #define HELD_KIND 4      //   kind (0, 'a', 'b'), code
  #define CUT_KIND(k) k    // (host only: sql.bnf)
#else
  #define HELD_HEAD 4      // parse.sim: no kinds (c.bnf)
  #define CUT_KIND(k) void
#endif

static bcell *held;   // a block's head: a byte a cell
static word held_len, held_cap;

static word held_word(word b) {
  return (word)(held[b] | held[b + 1] << 8);
}

// nothing known about the code before here: it moved
static void code_forget(void) {
  pl_end = 0xffff;
  acc_invalidate();
  #ifndef IVM_NO_VN
    vn_label = bin_ptr;
  #endif
}

static void vec_rewind(uchar k);
static uchar nest_open(uchar v);

// \`m code mark
static void code_mark(void) {
  word b;
  uchar v, k = 0xff;

  cur.mark_out = cur.mark;
  cur.pend_out = cur.mark_pend;
  cur.mark = bin_ptr;
  cur.mark_pend = pending_func_entry;

  // its entry here already (a second pass, \`<: the first one's code
  // made it, then went): as if pending, \`c keeps it at the mark
  if (cur.mark_pend == 0xff && last_func_vec < MAX_VECTORS &&
      vectors[last_func_vec] == bin_ptr)
    cur.mark_pend = last_func_vec;
  for (b = 0; b < held_len; b += HELD_HEAD + held_word(b + 2))
    if (held_word(b) >= cur.save_abs) break;
  if (b == held_len) return;

  // a retry: the first try's blocks go, their vectors
  for (v = nvector; v-- > 0; )
    if (vectors[v] != 0xFFFF && vectors[v] >= HELD + b) k = v;
  held_len = b;
  if (k != 0xff) vec_rewind(k);
}

// \`c cut, \`a \`b: of that kind (0: \`c's)
static void code_cut(CUT_KIND(uchar kind)) {
  word at = cur.mark, len = (word)(bin_ptr - at), h;
  uchar v;

  if (held_len + HELD_HEAD + len > held_cap) {
    held_cap = held_len + HELD_HEAD + len + 256;
    held = (bcell *)realloc(held, held_cap * sizeof(bcell));
    if (!held) FAIL("out of memory (code cut)");
  }
  h = held_len + HELD_HEAD;
  held[held_len] = (uchar)cur.save_abs;
  held[held_len + 1] = (uchar)(cur.save_abs >> 8);
  held[held_len + 2] = (uchar)len;
  held[held_len + 3] = (uchar)(len >> 8);
#ifdef BNF_TEXT
  held[held_len + HELD_KIND] = kind;
#endif
  memcpy(held + h, bin + at, len * sizeof(bcell));
  held_len = h + len;

  // its vectors (not an open function's: its entry may be at the mark;
  // nor one whose entry was pending at the mark: its first code was in
  // the cut, its code goes on at the mark. sql.bnf: a query's select)
  for (v = 0; v < nvector; v++)
    if (vectors[v] >= at && vectors[v] < bin_ptr && !nest_open(v) &&
        !(v == cur.mark_pend && vectors[v] == at))
      vectors[v] = HELD + h + vectors[v] - at;
  bin_ptr = at;
  code_forget();

  // the mark around it back (one level)
  cur.mark = cur.mark_out;
  cur.mark_pend = cur.pend_out;
}

// does held block b have a function's entry? (one cut by \`c)
static uchar held_func(word b) {
  word h = HELD + b + HELD_HEAD, n = held_word(b + 2);
  uchar v;

  for (v = 0; v < nvector; v++)
    if (vectors[v] != 0xFFFF && vectors[v] >= h && vectors[v] < h + n)
      return 1;
  return 0;
}

// put held block b in at at, take it out of held[]
//   keep  an entry at the mark stays (\`j's block is this function's
//         own code: sql.bnf a select, no from)
//
// Returns: the place after it (the next block's)
static word held_put(word at, word b, uchar keep) {
  word n = held_word(b + 2), h = HELD + b + HELD_HEAD, to = b + HELD_HEAD + n;
  uchar v;

  if (bin_ptr + n >= MAX_BIN_LEN - 1) FAIL("bytecode buffer overflow");

  // the code after the mark moves up
  memmove(bin + at + n, bin + at, (bin_ptr - at) * sizeof(bcell));
  bin_ptr += n;
  for (v = 0; v < nvector; v++)
    if (vectors[v] >= at + (keep && vectors[v] == at) && vectors[v] < HELD)
      vectors[v] += n;
  if (main_offset >= at) main_offset += n;

  // the block in, its vectors
  memcpy(bin + at, held + b + HELD_HEAD, n * sizeof(bcell));
  for (v = 0; v < nvector; v++)
    if (vectors[v] != 0xFFFF && vectors[v] >= h && vectors[v] < h + n)
      vectors[v] = at + vectors[v] - h;

  // the blocks after it move down, their vectors too
  memmove(held + b, held + to, (held_len - to) * sizeof(bcell));
  for (v = 0; v < nvector; v++)
    if (vectors[v] != 0xFFFF && vectors[v] >= HELD + to)
      vectors[v] -= to - b;
  held_len -= to - b;
  code_forget();
  return at + n;
}

// \`i insert all, \`j the newest plain block only (sql.bnf: a select's
//   code, the prepared functions held stay held), \`A \`B all of
//   that kind ('a' 'b'), in the order cut
//
// \`j skips the functions: a subquery's (exists), cut after the select's
// code, stays held for \`i
static void code_insert(uchar how) {
  word at = cur.mark, b, from = held_len;

  // \`i: each block, the oldest first
  if (!how)
    while (held_len) at = held_put(at, 0, 0);

  // \`j: the newest not a function's, not a kind's
  else if (how == 'j') {
    for (b = 0; b < held_len; b += HELD_HEAD + held_word(b + 2))
#ifdef BNF_TEXT
      if (!held[b + HELD_KIND] && !held_func(b)) from = b;
#else
      if (!held_func(b)) from = b;
#endif
    if (from < held_len) held_put(at, from, 1);
  }

  // \`A \`B: the kind's, each the oldest left (the next slides to b;
  // host only: sql.bnf)
#ifdef BNF_TEXT
  else
    for (b = 0; b < held_len; )
      if (held[b + HELD_KIND] == how) at = held_put(at, b, 1);
      else b += HELD_HEAD + held_word(b + 2);
#endif
}

// ------------------------------------------------------------
// NESTED FUNCTIONS (l.bnf: a defun in a defun, flet)
//
// Static, no closures: the inner function's free names are the outer
// one's slots (a fixed frame, no recursion), its name only seen inside.
//
//   \`(  nest function: before the inner \f, the outer's state saved
//   \`)  unnest function: after its \z, restored
//
// Its code is cut (\`c) and goes in before the outer function (\`i): a
// callee before its caller (the 6502 JIT compiles calls in one pass).
//
// The inner frame sits in the middle of the outer's slots:
// - \w frees no slot below it (nest_floor): the outer's temps
// - -O packs both frames on their own (fexcl)

#define MAX_NEST 4

typedef struct {
  word at;           // source place of the \`(
  uchar inner;       // the inner function's vector (nvector at \`()
  word sym;          // func_sym
  uchar vec;         // last_func_vec
  uchar func;        // cur_func
  slot_t hi;         // hi_slot
  uchar pend;        // pending_func_entry: its entry after the inner code
  uchar free;        // it reads a name around it (clo_free)
} Nest;

static Nest nest[MAX_NEST];
static uchar nest_n;
static slot_t nest_floor;

// the outer function's state back from nest[i]
static void nest_restore(uchar i) {
  Nest *n = nest + i;

  func_sym = n->sym;
  last_func_vec = n->vec;
  cur_func = n->func;
  hi_slot = n->hi;
  pending_func_entry = n->pend;
  func_nest = i;
  nest_n = i;
}

// is v an outer function of the one being compiled?
static uchar nest_open(uchar v) {
  uchar i;

  for (i = 0; i < nest_n; i++)
    if (nest[i].vec == v) return 1;
  return 0;
}

// a retry: take back the first try's vectors, k and after
static void vec_rewind(uchar k) {
  uchar i;

  if (k >= nvector) return;
  if (nest_floor > frame_base[k]) nest_floor = frame_base[k];
  if (next_slot > frame_base[k]) next_slot = frame_base[k];   // its frame
  if (recurse_vec != 0xff && recurse_vec >= k) recurse_vec = 0xff;
  if (apply_vec != 0xff && apply_vec >= k) apply_vec = 0xff;
  for (i = k; i < nvector; i++) {
    fexcl[i] = fn_taken[i] = clo_free_v[i] = 0;
    fouter[i] = 0xff;
    #ifdef IVM_PEVAL
      fun_pure[i] = 0;
    #endif
  }
  nvector = k;
}

// \`( nest function
static uchar nest_enter(void) {
  Nest *n;
  word at = abs_pos();

  if (last_func_vec == 0xff) return 0;           // not in a function

  // (a retry of one that failed inside: its alt's state_rewind closed
  // it already, nest_save)
  if (nest_n >= MAX_NEST) FAIL("nested too deep");

  n = nest + nest_n++;
  n->at = at;
  n->inner = nvector;
  n->sym = func_sym;
  n->vec = last_func_vec;
  n->func = cur_func;
  n->hi = hi_slot;
  n->pend = pending_func_entry;
  n->free = 0;
  func_nest = nest_n;
  return 1;
}

// \`) unnest function
static void nest_leave(void) {
  uchar v = last_func_vec, o = nest[nest_n - 1].vec;
  word i;

  // its frame inside the outer's: -O packs neither
  fexcl[v] = fexcl[o] = 1;
  fouter[v] = o;                         // its code inside o's (gen_reach)
  #ifdef IVM_PEVAL
    fun_pure[v] = fun_pure[o] = 2;
  #endif

  // its params, return value: no longer seen (scope_leave drops them)
  for (i = func_sym + 1; i < nsym; i++) {
    syms[i].scope = 0xff;
    syms[i].pidx = 0;
  }

  // \v: it as a value (lambda)
  cur.func_vec = v;
  clo_free_v[v] = nest[nest_n - 1].free;
  clo_level_v[v] = (uchar)(nest_n - 1);

  // the outer's state, its frame covers the inner one
  i = next_slot;
  nest_restore(nest_n - 1);
  if (hi_slot < i) hi_slot = (slot_t)i;
  next_slot = nest_floor = (slot_t)i;
}


// ------------------------------------------------------------
// CLOSURES (l.bnf: lambda, #'f of a nested function)
//
//   \`v  value: after \`), the function just left
//   \`w  value: after \h\i, f a nested function, else fail
//   \`r  call: after \i, f a region's function: an apply (y 43), else
//        fail
//
// A nested function reads the outer one's slots (static). One that
// reads a name around it (clo_free) taken as a value is a closure:
// (vector . block), the block a heap copy of its region: the outermost
// function's frame and the nested ones inside it (its vectors in a row,
// their frames too). Calling one (y 42) swaps its block in, as R saves a
// frame, and back on its return: the block is the master copy. A call
// of the outermost one (y 43) starts a fresh one, the region saved so
// too. ivm.c XY_CLOSURE.
//
// The first compile finds the regions (by name, kept by init), the next
// ones use them: every apply a y 42 (clo_all), the proxies before any
// region (never swapped). A region's vector count changed: again.

static uchar clo_redo;     // a region found, or changed: compile again

#define MAX_REGION 8
#define REGION_NAME 16

typedef struct {
  char name[REGION_NAME];  // its outermost function
  uchar nvec;              // its vectors (that one's and the nested ones)
  uchar vf;                // that one's vector, this compile (0xff: not yet)
} Region;

static Region region[MAX_REGION];     // kept by init
static uchar nregion;
static uchar reg_i = 0xff;            // the outermost function's region
static uchar reg_vf = 0xff;           // its vector
static word reg_sym;                  // its symbol
static uchar clo_pass;                // compiles again for them
#define MAX_CLO_PASS 4

// a region's operand: its first vector, the one after it
static slot_t reg_desc(uchar i) {
  uchar e = (uchar)(region[i].vf + region[i].nvec);

  if (e < MAX_VECTORS) fregend[e] = 1;        // -O: right after the region
  return const_slot((word)(region[i].vf | e << 8));
}

// \f, an outermost function: the proxies first (clo_all)
static void reg_proxies(void) {
  extern void apply_ensure(void), recurse_ensure(void);

  if (!clo_all) return;
  apply_ensure();
  recurse_ensure();
}

// \f done, an outermost function: its region?
static void reg_begin(void) {
  uchar i;

  reg_i = 0xff;
  reg_vf = last_func_vec;
  reg_sym = func_sym;
  for (i = 0; i < nregion; i++)
    if (!strncmp(region[i].name, syms[func_sym].name, REGION_NAME - 1)) {
      reg_i = i;
      region[i].vf = last_func_vec;
    }
}

// \z, an outermost function: its vector count
static void reg_end(void) {
  uchar n = (uchar)(nvector - reg_vf);

  if (reg_i != 0xff && region[reg_i].nvec != n) {
    region[reg_i].nvec = n;
    clo_redo = 1;
  }
  reg_i = reg_vf = 0xff;
}

// the last region (main's, say): a vector after it, one empty slot, so
// fp[ve] is its end (ivm.c region_at)
static void reg_last(void) {
  uchar i;

  for (i = 0; i < nregion; i++)
    if (region[i].vf != 0xff && region[i].vf + region[i].nvec == nvector) {
      if (nvector >= MAX_VECTORS) FAIL("out of vectors (a region's end)");
      frame_base[nvector] = next_slot++;
      frame_nparams[nvector] = 0;
      fneed[nvector] = 0;
      fexcl[nvector] = fn_taken[nvector] = 1;     // never dead (packed)
      vectors[nvector++] = 0xFFFF;
      return;
    }
}

// symbol i read: the nested functions out to its own read the region
static void clo_free(word i) {
  uchar d = nest_n;
  word f;

  if (!nest_n || !syms[i].scope) return;          // a global
  while (d--) {
    f = d + 1 < nest_n ? nest[d + 1].sym : func_sym;  // its FUNC symbol
    if (i >= f) break;                            // its own, or inside
    nest[d].free = 1;
  }
}

// does nested function v read the region? (still open: so far). Its
// nest level: in *lev
static uchar clo_isfree(uchar v, uchar *lev) {
  uchar d;

  for (d = 0; d < nest_n; d++)
    if (nest[d].inner == v) {
      *lev = d;
      return nest[d].free;
    }
  *lev = clo_level_v[v];
  return clo_free_v[v];
}

// nested function v's value in ACC: L vector, a closure: x 41 region.
// One inside a nested one (curry's inner lambda): its own block, a copy
// (that one's frame as it is now: it may run again)
static void clo_value(uchar v) {
  uchar lev;

  gen_fn_taken(v);
  emit('L'); emit(const_slot(v));
  if (clo_isfree(v, &lev) && reg_vf != 0xff) {
    if (reg_i == 0xff) {                          // a new region
      if (nregion == MAX_REGION) FAIL("too many functions with closures");
      strncpy(region[nregion].name, syms[reg_sym].name, REGION_NAME - 1);
      region[nregion].vf = reg_vf;
      reg_i = nregion++;
      clo_redo = 1;
    }
    emit('x'); emit(lev ? XY_CLOCOPY : XY_CLOSURE); emit(reg_desc(reg_i));
  }
  acc_invalidate();
}

// \`w: #'f, f a nested function (made after the outermost one)
static uchar clo_name(void) {
  uchar v = cur.func_vec;

  if (v == 0xff || reg_vf == 0xff || v <= reg_vf) return 0;
  if (cur.rsave) { bin_ptr -= 4; cur.rsave = 0; }   // \i's R save
  cur.rdirect = 0;
  clo_value(v);
  return 1;
}

// \`r: a call of a region's outermost function: an apply of it (its
// args on the apply proxy), \i's R save taken back
static uchar clo_rcall(void) {
  uchar v = cur.func_vec, i;

  if (!clo_all || v == 0xff) return 0;
  for (i = 0; i < nregion && region[i].vf != v; i++) ;
  if (i == nregion) return 0;
  if (cur.rsave) bin_ptr -= 4;
  cur.rsave = 3;
  cur.rdirect = 0;
  cur.func_vec = 0xff;
  gen_fn_taken(v);
  cur.prod_cap[1] = MAKE_CAP(reg_desc(i), TY_WORD);
  return 1;
}

// \q — the \f just declared is a struct, a prototype: its params are the
//   fields (k: param k). No code, no vector, no frame: given back. Its
//   name (the ret value variable) becomes a const, the field count (\@
//   \: its size, \$ sizeof). Leaves the scope, the params stay (\m)
static void struct_end(void) {
  uchar v = --nvector;
  slot_t b = frame_base[v];
  uchar n = (uchar)(next_slot - b - 4);
  Symbol *s = syms + func_sym;

  s->type = SYM_STRUCT;                  // no calls
  ++s;
  s->nelem = n;
  s->address = const_slot(n);
  s->is_const = 1;
  s->scope = s[-1].scope;                // visible outside
  pending_func_entry = 0xff;
  next_slot = b;
  scope_leave();
}

// SoA: field k of array of structs a: its array at a + 2kN, a bss const
// (one per field, reused). Striped (vtype 'z'): that is its lo plane, the
// hi plane N after it: two consts made together (the a b ops read the hi
// one at the lo slot + 1, build_blob keeps it so)
static slot_t soa_base(Symbol *a, uchar k) {
  uchar i, n = (uchar)a->ret_addr_slot, z = a->vtype == 'z';   // N < 255
  uchar r = const_is_reloc[CONST_TOP - a->address];     // its area's kind
  slot_t c0;
  word v = (word)(const_val(a->address) + 2 * k * n);
  uint16_t *c = const_pool;

  // one already made (not the end marker)
  for (i = 0; i < nconst; i++, c++)
    if (c[0] == v && const_is_reloc[i] == r &&
        (slot_t)(CONST_TOP - i) != bss_end_slot &&
        (!z || (i + 1 < nconst && c[1] == v + n && const_is_reloc[i + 1] == r)))
      return (slot_t)(CONST_TOP - i);
  c0 = add_const_raw(v, r);
  if (z) add_const_raw(v + n, r);
  return c0;
}

// \m — member: .f or ->f, f a param of the struct (stub) of what \i or
//   \m matched last in this state, else in the parent (a chain rule):
//   rec, its symbol, links (ret_slot) the struct's name. Searched as if
//   in its scope: the params right after it. Result = const k (the word
//   index for the ( ) ops); rec = f (a pointer field: the next ->). A
//   char field (type 'c'): its cell too, ( ), a store & 255 (a byte
//   index 2k: wrong where a word is 8 bytes, arm). a[i].f: [ ] bytes,
//   the plane's first N (the same address striped or not: [ f i)
// \& — a[i].f, a an array of structs (SoA: f of all the N elements in a
//   row): the const a + 2 * k * N, f's array. Striped (vtype 'z', __striped
//   or -S: their N lo bytes, then their N hi bytes): its next slot is that
//   + N (index them with i: a b ops)
static uchar match_member(uchar soa) {
  Symbol *s, *a;
  symi_t r = cur.rec, t, i;

  if (r == SYMI_NONE && sp) r = stack[sp - 1].rec;
  skip_ws();
  if (!got('.') && !(got('-') && got('>'))) return 0;
  if (!read_ident() || r >= nsym) return 0;
  a = syms + r;
  t = (symi_t)a->ret_slot;               // its struct's symbol + 1
  if (!t || t >= nsym || syms[t - 1].type == SYM_VAR) return 0;
  if (soa != (a->ret_addr_slot != SLOT_NONE)) return 0;         // a[i]. a.
  for (i = t + 1, s = syms + i; i < nsym && s->pidx; i++, s++)
    if (!strcmp(s->name, id_buf)) {
      cur.rec = i;
      t = s->vtype == 'c' && !s->is_ptr;     // a char field
      i = s->pidx - 1;
      record_capture(MAKE_CAP(soa ? soa_base(a, i) : const_slot(i),
                              t ? TY_CHAR : TY_WORD));
      return 1;
    }
  return 0;
}


// ---------------------------------------------------------------------------
// String / char escapes — one decoder, shared by \S \s \c


// simple escapes: esc_in[i] decodes to esc_out[i]
static const char esc_in[]  = "ntrabfv";
static const char esc_out[] = "\n\t\r\a\b\f\v";

// After a leading '\\' has been consumed: decode one escape into *out.
// Advances line_pos. Returns 0 on failure (EOF / bad \x).
static uchar decode_escape(uchar *out) {
  uchar c, v, i;
  char *s;

  if (!nextc) return 0;
  c = nextc;
  skip();
  if (c == '0') {
    *out = 0;
  } else if (c == 'x' || c == 'X') {
    v = 0;

    // TODO: check if can use same as in match_digits?
    // A: could: match_num's digit conversion (toupper - '0' ...) works
    //   for hex too. Here it's limited to 2 digits; a shared digit(c)
    //   helper would also replace hexval(): a few bytes.

    for (i = 0; i < 2 && isxdigit(nextc); i++) {
      v = (v << 4) + hexval(nextc);
      skip();
    }
    *out = v;
  } else {
    // \\ \" \' and unknown escapes → the char itself (like C)
    s = c ? strchr(esc_in, c) : NULL;
    *out = s ? esc_out[s - esc_in] : c;
  }
  return 1;
}

// Next body character of a "..." or '...' string (handles \\ escapes).
// Returns 0 on failure; 1 and *out on success. Does not consume the closer.
static uchar read_c_char(uchar *out) {
  uchar c;

  if (!nextc) return 0;

  c = nextc;
  skip();
  if (c == '\\')
    return decode_escape(out);
  *out = c;

  return 1;
}

// match_str: how
#define STR_DATA 0   // \s: to the data pool, its pointer the capture
#define STR_EMIT 1   // \u: the bytes into the bytecode
#define STR_RAW  2   // \`s: as \s, a \ is a char (SQL's '..')

// \s / \u / \`s — quoted "..." string
//   how  STR_DATA: match "..." → data_pool + reloc pointer const (capture)
//        STR_EMIT: opening " already matched; emit body bytes + 0 into
//                  bytecode
//        STR_RAW:  as STR_DATA, no \ escapes (sql.bnf: E'..' has them)
static uchar match_str(uchar how) {
  uchar c, q = '"';
  uchar emit_code = how == STR_EMIT;
  word off = 0;
  slot_t slot;

  // \s: " or ' (Pascal), the same one ends it. \u: " only (its opening
  // " may be matched already: a string starting with ' is still text)
  if (!emit_code) {
    skip_ws();
    off = data_string_start();
    if (nextc == '\'') q = nextc;
    EXPECT(q);
  } else if (nextc == '"') {
    // opening " still in source (some rules only emit ["] without matching it)
    skip();
  }
  // else: opening " already matched as a literal before \u

  // the text, to the closing quote: '' in a '...' string is a ' (Pascal)
  for (;;) {
    if (nextc == q) {
      skip();
      if (q != '\'' || nextc != '\'') break;
      skip();
      c = q;
    } else if (how == STR_RAW && nextc) {
      c = nextc;
      skip();
    } else if (!nextc || !read_c_char(&c))
      return 0;
    if (emit_code)
      emit(c);
    else {
      if (!c) ia_char = 1;                  // a 0 inside: its own
      data_putc(c);
    }
  }
  note_progress();

  if (emit_code) {
    emit(0);
    return 1;
  }

  // a literal: shared (add_string); a :char array's "text", one with a
  // 0 inside: its own
  data_putc(0);
  slot = ia_char ? add_data_reloc(off) : add_string(off);
  ia_char = 0;
  record_capture(MAKE_CAP(slot, TY_CHAR_PTR));
  return 1;
}

static uchar match_num(void) {
  cap_t ty;
  word lim;
  uchar c;
  uchar base = 10;
  word v = 0;
  uchar n = 0;
  uchar neg = 0;

  skip_ws();

  // -55: a number's own minus (all bits: 0 - 55). Only where a number
  // starts: in "a - 1" and "a -1" the - is the operator (O), its $S
  // comes after it
  if (nextc == '-') { skip(); neg = 1; }

  if (!neg && got('\'')) {

    // character literal 'x' / '\n' / ... → small integer const
    if (!read_c_char(&c)) return 0;
    EXPECT('\'');
    v = c;
    ty = TY_CHAR;

  } else {

    // base prefix 0x 0b 0o; a lone leading 0 is just the digit 0
    if (got('0')) {
      n = 1;
      // switch saves 6 bytes cmp if elif...
      switch (nextc) {
      case 'x': base = 16; break;
      case 'o': base =  8; break;
      case 'b': base =  2; break;
      default:
        // 017: octal as in C (was decimal 17); 08 09: an error (the 8 is
        // left, nothing parses it)
        if (isdigit(nextc)) { base = 8; n = 0; }
      }

      if (base != 10 && n) {
        skip();
        n = 0;      // need at least one digit after the prefix
      }
    }

    // parse number (or cont of 0...). Too big for 16 bits: an error, not
    // cut (100000 was 34464). lim: the most v may be before * base
    lim = (word)(0xFFFF / base);
    for (;;) {

      // Convert (HEX) character to its numeric value
      // (- 28827 28807) = saved 20 bytes
      c = toupper(nextc) - '0';
      if (c > 9) {
        c -= 'A' - '0' - 10;
        if (c < 10) break;
      }

      // Ensure the digit fits the current base (e.g., '8' in octal is invalid)
      if (c >= base) break;

      n++;
      if ((v > lim || (word)(v * base + c) < c) && abs_pos() >= err_num) {
        err_num = (word)(abs_pos() + 1);       // backtracking reads it again
        err_here("number > 65535");
      }
      v = v * base + c;
      skip();
    }

    // If no digits were successfully parsed, it's a failure
    if (n == 0) return 0;

    if (neg) v = (word)(0 - v);
    ty = (v < 256) ? TY_CHAR : TY_WORD;
  }

  #ifdef BNF_TEXT
    // #tagged (l.bnf SAFE): a lisp number, n << 1
    if (bnf_tagged) {
      if (v > 0x7FFF && !neg && abs_pos() >= err_num) {
        err_num = (word)(abs_pos() + 1);
        err_here("number > 32767");
      }
      v = (word)(v << 1);
      ty = TY_WORD;
    }
  #endif

  note_progress();
  if (ia_raw) {                         // \`: for \, only
    ia_v = v;
    record_capture(VAL_RAW);
    return 1;
  }
  record_capture(MAKE_CAP(const_slot(v), ty));

  return 1;
}



// ------------------------------------------------------------
// LISP ATOMS (l.bnf SAFE: #tagged)
//
// A symbol is an object at an address xxx01 (the data starts at 0 mod 4):
//   +0 car   its value
//   +2 cdr   the next symbol
//   +4 len   of its name, 0..63 (SYM_MAXLEN): bits 7, 6 clear, an
//            object's type byte has 6 set (GC-DESIGN.md "One meta byte").
//            128: the anchor, linked
//   +5 name  0 terminated, as written (case sensitive)
//
// The data starts with the anchor: a symbol at offset 1, its name "".
// The compiler links the static ones ('foo) by data offset in cdr, the
// first intern (ivm.c) makes them addresses: the oblist is the anchor's
// cdr chain.
#ifdef BNF_TEXT

#define SYM_ANCHOR 1
#define SYM_MAXLEN 63            // a name's length, 0..63 (64+: an error)

// the anchor, at data offset 1 (offset 0: a pad, never a string)
static void lisp_anchor(void) {
  uchar i;

  data_putc(0);
  for (i = 0; i < 6; i++) data_putc(0);   // car cdr len "" 0
}

// a word in the data
static word data_word(word off) {
  return (word)(data_pool[off] | data_pool[off + 1] << 8);
}

// \`@: the anchor's const (intern's argument: x 38)
static uchar match_anchor(void) {
  record_capture(MAKE_CAP(add_data_reloc(SYM_ANCHOR), TY_WORD));
  return 1;
}

// \`': a lisp atom 'name: a const, the static symbol's address (nil t:
// 0 1). Its name as written (case sensitive):
// - |foo bar|: any chars to the next |
// - \x: the char x (foo\ bar)
static uchar match_atom(void) {
  char name[128];
  uchar n = 0, i, bar = 0, c;
  word off, last;

  skip_ws();
  if (nextc == '|') { bar = 1; skip(); }
  for (;;) {
    c = nextc;
    if (!c) {
      if (bar) return 0;                    // no closing |
      break;
    }
    if (bar) {
      if (c == '|') { skip(); break; }
    } else if (c == '\\') {
      skip();
      if (!(c = nextc)) return 0;
    } else if (!isalnum(c) && !strchr("_-*+/<>=!?%&", c))
      break;
    if (n >= SYM_MAXLEN) return 0;
    name[n++] = (char)c;
    skip();
  }
  if (!n) return 0;
  note_progress();

  // nil t: 0 1, not symbols
  if (!bar && ((n == 3 && !memcmp(name, "nil", 3)) || (n == 1 && *name == 't'))) {
    record_capture(MAKE_CAP(add_const(n == 1), TY_WORD));
    return 1;
  }

  // known: down the chain from the anchor
  for (off = SYM_ANCHOR; ; off = last) {
    last = data_word(off + 2);
    if (off != SYM_ANCHOR && data_pool[off + 4] == n &&
        !memcmp(data_pool + off + 5, name, n))
      break;
    if (!last) {

      // new: at 1 mod 4
      while ((data_len & 3) != 1) data_putc(0);
      last = off;
      off = data_len;
      for (i = 0; i < 4; i++) data_putc(0);
      data_putc((char)n);
      data_append((uchar *)name, n);
      data_putc(0);

      // linked after the last one
      data_pool[last + 2] = (uchar)off;
      data_pool[last + 3] = (uchar)(off >> 8);
      break;
    }
  }

  // its const: its address (relocated), one per symbol (add_const_raw)
  record_capture(MAKE_CAP(add_data_reloc(off), TY_WORD));
  return 1;
}

#endif // BNF_TEXT


// ------------------------------------------------------------
// STACK

// Remember where the current alt starts (input, symbols, scope, slots,
// code), so a failing alt can be undone. Doesn't move alts/rip.
static void alt_mark(void) {
  cur.save_abs = abs_pos();
  cur.nsym_save = nsym;
  cur.scope_save = scope_depth;
  cur.slot_save = next_slot;
  cur.reg_save = next_reg;
#ifdef SLOT_RANGES
  cur.glob_save = next_glob;
#endif
  cur.code_save = bin_ptr;
  cur.ginit_save = ginit_len;
  cur.data_save = data_len;
  cur.const_save = nconst;
  cur.rec_save = cur.rec;
  cur.loop_save = nloop;
  cur.brk_save = nbrk;
  cur.nest_save = nest_n;
  cur.prod_n = 0;
}

// Switch to alt n of the current rule (0 = first) and snapshot undo.
// n == 255 means "step to the next alt" (after a failed one).
static void goto_alt(uchar n) {
  if (n == 255)
    cur.alts++;
  else
    cur.alts = rule[cur.rule] + n;
  cur.rip = 0;
  alt_mark();
}

static void push(uchar r) {
  // the STACK in the report is the furthest-position snapshot, not this
  // one: so say which rule is missing, and who called it
  if (!rule[r]) {
    eprintf("\nrule %c (called from %c): ", 'A' + r, sp ? 'A' + cur.rule : '-');
    FAIL("rule not defined");
  }
  if (sp >= MAX_STACK) FAIL("stack overflow");

  if (sp >= stack_cap) {
    uchar ncap = stack_cap + STACK_GROW;

    // TDOO: check that it minimizes the malloc() block?
    // A: it grows by STACK_GROW frames and never shrinks: the block is the
    //   deepest the parse got, rounded up to 8 frames
    
    if (ncap > MAX_STACK) ncap = MAX_STACK;
    stack = xrealloc(stack, ncap * sizeof(State));
    stack_cap = ncap;
  }

  // program main begin → blob.main

  // TDOO: what? code not clear
  // A: Pascal: "program x; ... begin ... end." The main block B is called
  //   straight from rule P, so its start is main's entry (main_offset).
  //   C doesn't get here: its main is a \f function (main_vec).

  if (r == 'B' - 'A' && sp > 0 && cur.rule == 'P' - 'A')
    main_offset = bin_ptr;

  // suspend the active state (memcpy via struct assignment), open a new cur
  stack[sp] = cur;
  sp++;
  anim_push(r);

  cur.rule = r;
  cur.func_vec = 0xff;
  cur.rec = SYMI_NONE;
  cur.arg_i = 0;
  cur.rsave = 0;
  cur.npatch = 0;
  cur.mark = 0;
  cur.result = 0;

  memset(cur.prod_cap, 0, sizeof(cur.prod_cap));

  // TODO: init (?) why ehere?
  // A: the new state starts at its first alt, and goto_alt() also
  //   snapshots the undo info (alt_mark) for that alt
  goto_alt(0);
}

// ------------------------------------------------------------
 
static void restore_scope(void) {
  slot_t e = next_slot;

  sym_truncate(cur.nsym_save);
  scope_depth = cur.scope_save;
  next_slot = cur.slot_save < nest_floor ? nest_floor : cur.slot_save;
#ifdef IVM_OPT
  slot_unmark(next_slot, e);       // the alt's globals: given back
#endif
#ifdef SLOT_RANGES
  if (optimize) {                  // (in their own ranges)
    slot_unmark(cur.glob_save, next_glob);
    slot_unmark(cur.reg_save, next_reg);
  }
  next_glob = cur.glob_save;
#endif
  next_reg = cur.reg_save;
}

// pool_rewind: the data and consts the alt added, given back (a string
// parsed in a dropped where pass: test-sql-expr's 'b' once, not 4
// times). Nothing else holds them: the code, the captures, the names
// (restore_scope) go too (ivm-gen.c gen_pool_rewind). The atoms (l.bnf
// SAFE, host only): the chain cut at the first one dropped
#ifdef BNF_TEXT
static void pool_rewind(void) {
  uchar cut = data_len > cur.data_save;

  if (!gen_pool_rewind(cur.data_save, cur.const_save) || !cut) return;
  if (bnf_tagged) {
    word off = SYM_ANCHOR, next;

    while ((next = data_word(off + 2)) != 0) {
      if (next >= cur.data_save) {
        data_pool[off + 2] = data_pool[off + 3] = 0;
        break;
      }
      off = next;
    }
  }
}
#else
#define pool_rewind() gen_pool_rewind(cur.data_save, cur.const_save)
#endif

// state_rewind: what goes back to the alt's start
#define REWIND_ALL   0   // a failed alt: the codegen, then the input
#define REWIND_INPUT 1   // the input only
#define REWIND_GEN   2   // the codegen only, the input stays (\`_)

// state_rewind: Undo the current alt before trying the next one.
// drop its code, captures and patches,
// rewind the input to where the alt started.
//   what  REWIND_ALL, REWIND_INPUT or REWIND_GEN
//
// Returns 0 if save_abs < line_abs (\o dropped that text)
// — caller fail-fasts. REWIND_GEN: always 1.
//
// The symbols and slots: restore_scope, after it.
static int state_rewind(uchar what) {
  if (what == REWIND_INPUT) goto input;

  bin_ptr = cur.code_save;
  if (pl_end > bin_ptr) pl_end = 0xffff;     // that load is gone
  if (ginit_len != cur.ginit_save) {
    ginit_len = cur.ginit_save;
    ginit_acc = SLOT_NONE;   // ACC after the kept init code: unknown
  }
  cur.prod_n = 0;
  cur.npatch = 0;
  cur.rec = cur.rec_save;
  nloop = cur.loop_save;
  nbrk = cur.brk_save;
  if (cur.rule == 'V' - 'A') static_decl = 0;   // (a static V failed)
  pool_rewind();

  // a \`( the alt opened (its \f's vector too): closed, the outer
  // function's state back. Else a later \z, a Q, went to the dangling
  // inner function (test-parse-nest.bug-pt)
  if (nest_n > cur.nest_save) {
    vec_rewind(nest[cur.nest_save].inner);
    nest_restore(cur.nest_save);
  }

  // Function entry code (and main's global inits) is emitted lazily,
  // by the first emit after \f (pending_func_entry). If this rewind
  // threw away that code, ask for it again.
  
  // re-arm function entry if rewind ate gen_func_entry / ginit bytes.
  // main: only if its global init code is gone (before main_offset +
  // ginit_len), not at main_offset itself: \j can take bin_ptr back to it
  // for a moment (main's first load cut), an outer rewind then restores
  // that load; armed, the next emit made main start after it ("x = 7 * 4"
  // as main's first statement gave 0)
  if (last_func_vec != 0xff) {
    if (last_func_vec < MAX_VECTORS && vectors[last_func_vec] > bin_ptr)
      pending_func_entry = last_func_vec;
    else if (last_func_vec == main_vec && bin_ptr < main_offset + ginit_len)
      pending_func_entry = last_func_vec;
  }
  if (what == REWIND_GEN) return 1;

input:
  if (cur.save_abs < line_abs)
    return 0;

  line_pos = (word)(cur.save_abs - line_abs);
  load_nextc();
  return 1;
}

// \`< back to the input place of this rule's \`> (a second pass over
// the same text).
//
// Only the input goes back: the names declared since stay (sql.bnf: a
// subquery's from names, then its select again, which finds them).
// Code: the grammar's (\`m \`c, a second \`m drops the first cut).
// Not \> \< (an alt jump).
//
// Returns:
//   1  back there
//   0  \o dropped that text
static uchar input_back(void) {
  if (cur.back_abs < line_abs) return 0;
  line_pos = (word)(cur.back_abs - line_abs);
  load_nextc();
  return 1;
}

// ------------------------------------------------------------
// ONE STEP

// estimated ~50-200us per step on 6502 @ 1MHz (dispatch + match)

// One unit of work.
// Flow: rule char vs source char → match / ws-case / hibit dispatch;
// end of alt → accept (pop); mismatch → next alt; no alts → fail (pop).
// State is only "where we are" (rule, ap, ip).
//
// Fail / pop lives only at fail_alt — normal path just follows *ap and *src.
//
// Returns 1 if more to do, 0 if parse finished (stack empty).

// TODO: is there a simple way to make this work, without a
//   wrapping function call?

//int run(uchar steps) {

int run() {
  uchar *alt, *a;
  uchar c, e, rch, ok;
  word adv;

  if (sp == 0) return 0;

  alt = *cur.alts;
  a = alt + cur.rip;
  c = *a;

  // TODO: why isn't this fixed up at the end before exit
  //   Write the code to ALWAYS leave it in  clear state!
  //   so we can drop into LITERAL directly!
  // A: the 0 is the alt's end marker, not leftover state: reaching it IS
  //   "alt matched". It has to be tested first, because a 0 would
  //   otherwise go into the literal path as a char to match.

  // TODO: I'm SAYING that it looks messy - at lest,
  //   it's more like an ACCEPT (which stops this rule fromm backtrack).
  //   maybe name it such and make it a function with clear purpose!

  // end of alt → accept (pop), parent advances past the call
  if (!c) {
    rch = 'A' + cur.rule;
    if (rch == 'K') check_consts(cur.code_save);

    // a global declaration made code: nothing runs it ("int g = 2 + 3;":
    // only consts, \g, at the top)
    if (rch == 'V' && (!scope_depth || static_decl) &&
        bin_ptr > cur.code_save) {
      bin_ptr = cur.code_save;
      err_here("global / static initializer: a constant only");
    }
    if (rch == 'V') static_decl = 0;
    vlog("ok %c alt %u -> @%u\n", rch, (unsigned)(cur.alts - rule[cur.rule]), abs_pos());

    #ifdef VERBOSE
      if (verbose >= 2 && bin_ptr > cur.code_save && rch == 'K') {
        eprintf(NORMAL "GEN:          [ ");
        ivm_print_code_range(ERROUT, bin_bytes((word)bin_ptr), cur.code_save, bin_ptr, 0);
        eprintf("]\n");
      }
    #endif

    // ???
    // return to the caller: its frame comes back from the stack, the
    // child's result becomes the caller's next capture, and the caller
    // steps over its rule-call byte
    {
      cap_t child_res = cur.result;
      anim_pop();
      if (sp == 0) return 0;
      sp--;
      cur = stack[sp];
      record_capture(child_res);
      cur.rip++;
    }
    return 1;
  }

  // --- literals (no hibit): rule char vs source ---

  // LITERAL
  if (!(c & 0x80)) {

    // rsa long as matching keep moving forward!
    // A word's letters and digits: no space between them ("cons p" is
    // not consp, test-lisp-cons-p.l)
    uchar prev = 0;
    for (;;) {
      if (nextc != c) {
        if (c != ' ' && c != '\t' && !(isalnum(prev) && isalnum(c)))
          skip_ws();
        if (nextc != c &&
            !(ignore_case && isalpha(c) && tolower(nextc) == tolower(c))) {
          vlog("  fail lit '%c' @%u got '%c'\n", c, abs_pos(),
               nextc ? nextc : '?');
          goto fail_alt;
        }
      }

      skip();
      note_progress();

      vlog("  ok lit '%c' @%u\n", c, abs_pos());
      prev = c;
      c = *++a;
      if (!c || (c & 0x80)) break;

    }

    cur.rip = (word)(a - alt);
    return 1;
  }

  // --- hibit: space gap, production, rule call, escapes ---
  if (c == HIBIT(' ')) {
    skip_ws();
    note_progress();
    cur.rip++;
    return 1;
  }

  // RULE
  if (IS_RULE(c)) {
    uchar r = (c & 0x7f) - 'A';
    vlog("  call %c from %c @%u\n", c & 0x7f, 'A' + cur.rule, abs_pos());
    push(r);
    return 1;
  }

  // GENERATOR
  if (c == HIBIT('[')) {
    cur.rip = (word)(run_production(a + 1) - alt);
    return 1;
  }

  ok = 1;
  adv = 1;

  // TAIL-RECURSE rule ( go back beginning or previoius \>)
  //   HIBIT('<'), ALT_JUMP + n: alt n-1 (0: the first)
  if (c == HIBIT('<')) {
    e = a[1] > ALT_JUMP ? (uchar)(a[1] - ALT_JUMP - 1) : 0;
    goto_alt(e);
    vlog("  tail>%u %c @%u\n", (unsigned)e, 'A' + cur.rule, abs_pos());
    return 1;
  }

  // COMMIT (remove src not needed anymore)
       if (c == HIDIR('o')) line_commit();
  else if (c == HIBIT('{')) scope_enter();
  else if (c == HIBIT('}')) scope_leave();

  // \xHH: match the byte HH exactly (no ws skipped)
  else if (c == HIDIR('x') && isxdigit(a[1]) && isxdigit(a[2])) {
    ok = got(hex2(a + 1));
    adv = 3;
  }

  // \@: the ident just declared (\+, capture 1) is a static array of
  //   capture 2 (a number or const) elements: its slot goes back, its name
  //   is a const slot (the address, bss), a pointer of the declared type
  else if (c == HIBIT('@')) ok = make_array();

  // \: \, \.: an initialized array: start, an element, end
  else if (c == HIBIT(':')) ok = init_start();

  // \`( \`): nest function, unnest function (l.bnf, see nest_enter)
  // \`m \`c \`i: code mark, cut, insert (see code_mark); \`j: insert the
  //   newest cut only
  // \`v \`w \`r: closure value, a name's, a region call (see clo_value)
  // \`> \`<: mark the input place, back to it (see input_back)
  // \`_: reset, the alt's code, slots, names, loops undone, the input
  //   stays (sql.bnf: a where pass drops the tests not its kind)
  // \`s: a string as \s, a \ is a char (SQL's '..', see match_str)
  // \`- \`=: \+ hidden, the alt's hidden shown (see match_ident_decl;
  //   host only: l.bnf hs.bnf)
  // \`a \`b \`A \`B: a block for after / before the loop, cut, inserted
  //   (host only: sql.bnf's aggregates, see code_cut)
  #ifdef BNF_TEXT
    #define BT_DIRS "()mcijvwr<>_s-=abAB"
  #else
    #define BT_DIRS "()mcijvwr<>_s"
  #endif
  else if (c == HIBIT('`') && a[1] && strchr(BT_DIRS, a[1])) {
    if (a[1] == 's') ok = match_str(STR_RAW);
  #ifdef BNF_TEXT
    else if (a[1] == '-') ok = match_ident_decl(DECL_HIDDEN);
    else if (a[1] == '=') decl_show();
  #endif
    else if (a[1] == '_') {
      state_rewind(REWIND_GEN);
      restore_scope();
    }
    else if (a[1] == '(') ok = nest_enter();
    else if (a[1] == '>') cur.back_abs = abs_pos();
    else if (a[1] == '<') ok = input_back();
    else if (a[1] == 'v') clo_value(cur.func_vec);
    else if (a[1] == 'w') ok = clo_name();
    else if (a[1] == 'r') ok = clo_rcall();
    else if (a[1] == ')') nest_leave();
    else if (a[1] == 'm') code_mark();
  #ifdef BNF_TEXT
    else if (a[1] == 'c') code_cut(0);
    else if (a[1] == 'a' || a[1] == 'b') code_cut(a[1]);
  #else
    else if (a[1] == 'c') code_cut();
  #endif
    else code_insert(a[1] == 'i' ? 0 : a[1] | 0x20);   // A B: a b
    adv = 2;
  }

  // \`': a lisp atom 'name, \`@: the symbols' anchor (l.bnf SAFE, see
  // match_atom)
  #ifdef BNF_TEXT
    else if (c == HIBIT('`') && a[1] == '\'') { ok = match_atom(); adv = 2; }
    else if (c == HIBIT('`') && a[1] == '@') { ok = match_anchor(); adv = 2; }
  #endif

  // \`+: \i if the name is known, else \+ (see match_ident_decl)
  else if (c == HIBIT('`') && a[1] == '+') {
    ok = match_ident_decl(DECL_ANY);
    adv = 2;
  }

  // \`: a number / 'c' for an initializer (\,): no const slot
  else if (c == HIBIT('`')) {
    ia_raw = 1;
    ok = match_num();
    ia_raw = 0;
    skip_ws();                          // alone? not "2 * N"
    if (nextc != ',' && nextc != '}') ok = 0;
  }
  else if (c == HIBIT(',')) ok = init_elem();
  else if (c == HIBIT('.')) ok = init_end();

  // \$: the ident \i matched is a static array: the result is its size in
  //   bytes (sizeof), else fail
  else if (c == HIBIT('$')) {
    Symbol *sy = last_sym < nsym ? &syms[last_sym] : NULL;
    ok = sy ? sy->nelem != 0 : 0;
    if (ok)
      record_capture(const_slot(sy->vtype == 'c' ? sy->nelem : sy->nelem * 2));
  }

  // SET # RETURN VALUE OF RULE
  // \#xxxx: the value xxxx (four hex digits, a word) as a const, the
  //   alt's next capture. Always four: \#0f is not 15, write \#000f
  //   (in a production \#xx is a raw byte, two digits)
  else if (c == HIBIT('#')) {
    if (!a[1] || !a[2] || !a[3] || !a[4]) FAIL("bad \\# in grammar");
    record_capture(const_slot((word)hex2(a + 1) << 8 | hex2(a + 3)));
    adv = 5;
  }

  // SET other result than LAST
  else if (c == HIBIT('=')) {
    e = a[1] - '0';
    if (e > 9)                          // \== \=!
      ok = fold_expr(a[1]);
    else if (e >= 1 && e <= cur.prod_n)
      cur.result = cur.prod_cap[e];
    adv = 2;
  }

  // RESULT PICK
  else if (c >= HIBIT('0') && c <= HIBIT('9'))
    ok = match_ident_same(c - HIBIT('0'));

  // TYPE setting
  else if (c == HIBIT('\'')) {
    // \'X: set type high-byte of result (and cur_type) to X
    // \'^: uppercase current type (make it a pointer)
    if (!a[1]) FAIL("bad \\' in grammar");
    {
      uchar t = a[1];
      if (t == '^') t = (uchar)toupper(CAP_TCHAR(cur.result));
      cur.result = MAKE_CAP(CAP_SLOT(cur.result), TY_OF(t));
      cur_type = TY_OF(t);
      last_sym = 0xffff;       // no struct: "int i" is not linked to one
                               // (struct\'W \i: \i links it again)
    }
    adv = 2;
  }

  // GUARD - ENSURE TYPE
  else if (c == HIBIT('?')) {
    // \?X: fail unless result type high-byte is X
    if (!a[1] || CAP_TCHAR(cur.result) != a[1]) ok = 0;
    adv = 2;
  }

  // \_: a static declaration (rule V): as a global (\+ \g, V's end),
  //   the name local
  else if (c == HIBIT('_')) static_decl = 1;

  // \"text": print the text on its own line (a warning).
  // \"W:text" \"E:text" \"I:text": as an error is printed (file:line:
  //   warning: text, the line, a ^ where we are). E: counts as an error.
  //   \"E:%x": the text of the grammar's %x= line (BNF_MSG)
  // Once per place: backtracking may match it again. Only past the
  // furthest said: a warning further on (a failed alt) hides an \"E
  // before it, not said nor counted. So an \"E goes where no alt got
  // past (c.bnf for: after the header). A mark of its own: 79 B 6502
  // code, parse.sim has none to spare
  else if (c == HIBIT('"')) {
    word at = abs_pos();
    uchar *t = a + 1;

    if (!vn_again && at > said_at) {
      said_at = at;
      if (t[0] && t[1] == ':' && strchr("WEI", t[0]))
        say_here(t[0], BNF_MSG(t + 2));
      else {
        eputc('\n');
        while (*t && *t != '"') eputc(*t++);
        eputc('\n');
      }
    }
    for (t = a + 1; *t && *t != '"'; t++) ;
    adv = (uchar)(t - a + (*t == '"'));
  }

  // \;c: fail if the next char is c, read nothing (& but not &&)
  else if (c == HIBIT(';')) {
    if (a[1] && nextc == a[1]) ok = 0;
    adv = 2;
  }

  else if (c == HIDIR('i')) {
    ok = match_ident();
    if (ok) call_save(a);
  }
  else if (c == HIBIT('+')) ok = match_ident_decl(DECL_LOCAL);
  else if (c == HIDIR('f')) {
    uchar n = 0, fix = a[1] == ':';
    while (isalnum(a[1 + fix + n]) || a[1 + fix + n] == '_') n++;
    if (!nest_n) reg_proxies();
    ok = match_ident_func_decl(a + 1 + fix, n, fix);
    if (ok && !nest_n) reg_begin();
    adv = 1 + fix + n;
  }
  else if (c == HIDIR('p')) ok = match_param_decl();
  else if (c == HIDIR('q')) struct_end();
  else if (c == HIDIR('m')) ok = match_member(0);
  else if (c == HIBIT('&')) ok = match_member(1);
  else if (c == HIBIT('^')) any_name = 1;
  else if (c == HIDIR('h')) ident_as = '(';
  else if (c == HIDIR('a')) ident_as = ' ';

  // \l (l.bnf): after a call argument: not the last one (no ) next): store
  //   it in its param slot (C does this with [S\k], it has the , to see)
  //   #arity (hs.bnf): the last one is the callee's last parameter; one
  //   past it fails (f x y with f of one: no match). A variable callee
  //   (apply): as l.bnf, a ) next
  else if (c == HIDIR('l')) {
    uchar last;

    skip_ws();
    last = nextc == ')';
#ifdef BNF_TEXT
    if (bnf_arity && sp >= 1 && stack[sp - 1].func_vec != 0xff) {
      uchar np = frame_nparams[stack[sp - 1].func_vec];

      if (cur.arg_i >= np) ok = 0;
      last = cur.arg_i + 1 >= np;
    }
#endif
    if (ok && !last) {
      uchar cv = (sp >= 1) ? stack[sp - 1].func_vec : 0xff;
      extern void recurse_ensure(void);
      extern uchar recurse_vec;

      extern void apply_ensure(void);
      extern uchar apply_vec;

      // cv 0xff: the callee is a variable (apply): apply's own proxy
      if (cv == 0xff) {
        apply_ensure();
        cv = apply_vec;
      } else if (cv == last_func_vec || stack[sp - 1].rsave == 1) {
        // direct self call (rdir_safe, as \k): straight into its own params
        if (!stack[sp - 1].rdirect) {
          recurse_ensure();
          cv = recurse_vec;
        }
      }
      if (cv == apply_vec) apply_staged();
      emit('S');
      emit(arg_slot(cv, cur.arg_i));
    }
    cur.arg_i++;
  }
  // \w (l.bnf): a form is done, its temps are free: the next one reuses
  //   them (cur: the rule's iteration, from where it began). hi_slot keeps
  //   the most used, for \z. \z: the function is done: its frame is the most
  //   it used (the next function / global starts after it)
  else if (c == HIDIR('w') || c == HIDIR('z')) {
    if (next_slot > hi_slot) hi_slot = next_slot;
    if (c == HIDIR('w'))
      next_slot = cur.slot_save < nest_floor ? nest_floor : cur.slot_save;
    else {
      next_slot = hi_slot;
      hi_slot = 0;
      if (!nest_n) {                     // the outermost one is done
        nest_floor = 0;
        reg_end();
      }
    }
  }

  // \e: the count of the arguments just parsed (Z's end)
  //   #arity (hs.bnf): fewer than the callee's parameters fails (a
  //   partial application: not yet, HASKELL.md)
  else if (c == HIDIR('e')) {
#ifdef BNF_TEXT
    if (bnf_arity && sp >= 1 && stack[sp - 1].func_vec != 0xff &&
        cur.arg_i != frame_nparams[stack[sp - 1].func_vec])
      ok = 0;
#endif
    apply_n = cur.arg_i;
    apply_pfp = apply_vec != 0xff ? apply_vec : 0;   // the proxy's vector (fptab)
    if (sp >= 1 && stack[sp - 1].func_vec == 0xff) {
      apply_unstage();
      apply_y = stack[sp - 1].rsave == 3 ? XY_RCALL : XY_APPLY;
    }
  }

  // \v (pattern): the function matched by \h\i as a value: its vector, a const
  else if (c == HIDIR('v')) {
    if ((ok = cur.func_vec != 0xff)) {
      gen_fn_taken(cur.func_vec);
      record_capture(MAKE_CAP(const_slot(cur.func_vec), TY_WORD));
    }
  }
  else if (c == HIDIR('r')) {
    // end of params: params_end() (ivm-gen.c) moves the last to fp+3
    if (last_func_vec != 0xff) {
      params_end(last_func_vec);
      vlog("  params done vec %u n=%u\n", (unsigned)last_func_vec,
        (unsigned)frame_nparams[last_func_vec]);
    } else
      pending_register = 1;
  }
  // REGISTER flag SET ("register\b"): \r does it too, but only when
  // last_func_vec happens to be 0xff (see above)
  else if (c == HIDIR('b')) pending_register = 1;

  // CONSTANT flag SET
  else if (c == HIDIR('c')) {
    pending_const = 1;
    ok = 1;
  }

  // NUMBER
  else if (c == HIDIR('d')) ok = match_num();

  // NEWLINE
  else if (c == HIDIR('n')) ok = match_newline();

  // \!: a statement that does not parse (not a } / the end: no statement)
  else if (c == HIBIT('!')) {
    word s0 = abs_pos();                  // (an undefined name: from here)
    skip_ws();
    if ((ok = nextc && nextc != '}')) {
      err_statement(s0);
      err_skip();
    }
  }

  // \%: a false #if branch: skipped
  else if (c == HIBIT('%')) pp_skip();

  // \*c: skip input up to and including the next c (Kleene ".*c")
  //   \*\n: to end of line   \*>: through '>'   (\*\[ \*\| for [ |)
  else if (c == HIBIT('*')) {
    uchar stop = a[1] == HIDIR('n') ? '\n' : (uchar)(a[1] & 0x7f);
    if (!a[1]) FAIL("bad \\* in grammar");
    while (nextc && nextc != stop) skip();
    ok = got(stop);
    note_progress();
    adv = 2;
  }

  // "STRING" value
  else if (c == HIDIR('s')) ok = match_str(STR_DATA);

  // "INLINE STRING\0
  else if (c == HIDIR('u')) ok = match_str(STR_EMIT);



  // OK
  // TODO: why not retun inside these rules instead?
  // A: then each would need its own "cur.rip += adv; return 1" or
  //   "goto fail_alt": shared here once is smaller

  // TODO: Since falling out of a if branch is a jump, we know 
  //   we're OK, so not need the flag, just goto OK: ???

  if (ok) {
    vlog("  ok \\%c @%u\n", c & 0x7f, abs_pos());
    cur.rip += adv;
    return 1;
  }

  // TODO: Funny how you make FAIL the default and OK the exception...

  // TODO: maybe fail earlier and just jump???
  // A: the failing ones only set ok = 0 and fall to here, which is the
  //   jump. The "if (!ok)" was redundant (ok is 0 here) and is gone.
  
  vlog("  fail \\%c @%u\n", c & 0x7f, abs_pos());

fail_alt:
  // next alt, or pop if none left / mark committed away
  if (state_rewind(REWIND_ALL)) {
    restore_scope();
    if (cur.alts[1]) {
      goto_alt(255);   // step to next alt and snapshot
      return 1;
    }
  } else {
    while (*cur.alts)
      cur.alts++;
  }

  // rule failed — pop to parent and fail that element's alt
  vlog("fail %c (no alt) @%u\n", 'A' + cur.rule, abs_pos());
  anim_pop();
  if (sp == 0 || !stack[sp - 1].alts) return 0;   // the root rule failed
  sp--;
  cur = stack[sp];
  goto fail_alt;
}



// ------------------------------------------------------------
// ERROR SUPPORT


// "file:line: " prefix of an error line
static void err_prefix(word line) {
  eprintf("%s:%u: ", src_name ? src_name : "?", line + 1); // line is 0-based
}


// print buffered source line starting at i; returns index after its '\n'
static word show_line(word line, word i) {
  uchar c;

  err_prefix(line);
  while (i < line_len && (c = line_buf[i]) != '\n') {
    eputc(c);
    i++;
  }
  eputc('\n');
  if (i < line_len) i++;
  return i;
}

// \!: the statement at the current position does not parse. Its line, a
// caret where parsing got furthest in it (if on that line). Once per
// statement: backtracking comes back here (err_at). s0: before its white
// space (an undefined name in it: noted from there)
// the line of position pos (in line_buf): its number, *start: where it
// starts in line_buf
static word err_line(word pos, word *start) {
  word i, line = line_no_base;

  *start = 0;
  for (i = 0; i < pos; i++)
    if (line_buf[i] == '\n') { line++; *start = (word)(i + 1); }
  return line;
}

static void err_statement(word s0) {
  word at = abs_pos(), i, start, line, col;

  // once
  if (at < err_at) return;
  err_at = (word)(at + 1);
  nerr++;

  // its line in the buffer
  line = err_line(line_pos, &start);
  err_prefix(line);
  eprintf("error: cannot parse");
  if (undef_kind && undef_pos_abs >= s0)
    eprintf(" (%s not defined: %s)", undef_kind == 2 ? "function" :
      "identifier", last_undef);
  eputc('\n');
  show_line(line, start);

  // caret: the furthest point, if still on this line
  col = (word)(max_pos_abs - line_abs);
  for (i = start; i < col && i < line_len && line_buf[i] != '\n'; i++) ;
  if (i == col) {
    err_prefix(line);
    for (i = start; i < col; i++) eputc(line_buf[i] == '\t' ? '\t' : ' ');
    eprintf("^\n");
  }
}

// A statement (K) accepted: no op of its code [from, bin_ptr[ may write a
// const slot: a #define / const, an array's or a static struct's address
// ("a = b"). By the slot, not the symbol: also what the grammar emits
// itself ([S\1]), and the locals' symbols are gone at the end (a const
// slot has many names: none printed, the line is). Each write once
// (err_code: a block's K sees its statements' code again)
static word err_code;

// an error at the end of what was just accepted: its line (its last
// token's, not after the gap: "$K [n..]"), msg
static void err_here(const char *msg) {
  word start, line, at = abs_pos();

  if (at == ws_end) at = ws_at;
  at = at > line_abs ? (word)(at - line_abs) : 0;
  nerr++;
  line = err_line(at, &start);
  err_prefix(line);
  eprintf("error: %s\n", msg);
  show_line(line, start);
}

// \"W:text": "file:line: warning: text", the line, a ^ at the place
//   kind  W warning, E error (counted: no .ivm), I info
//   t     the text, up to its "
static void say_here(uchar kind, uchar *t) {
  word start, line, i, at = abs_pos();

  at = at > line_abs ? (word)(at - line_abs) : 0;
  if (kind == 'E') nerr++;
  line = err_line(at, &start);
  err_prefix(line);
  eprintf(kind == 'E' ? "error: " : kind == 'W' ? "warning: " : "info: ");
  while (*t && *t != '"') eputc(*t++);
  eputc('\n');
  show_line(line, start);

  // caret
  err_prefix(line);
  for (i = start; i < at && i < line_len; i++)
    eputc(line_buf[i] == '\t' ? '\t' : ' ');
  eprintf("^\n");
}

static void check_consts(word from) {
  word n;
  bcell *p;

  for (; from < (word)bin_ptr; from += n) {
    p = bin + from;
    if (!(n = bin_oplen(p))) return;
    if (n < 2 || !WRITES_VAR(*p) || !is_lit(p[1]) || from < err_code)
      continue;
    err_code = (word)(from + 1);
    err_here("const modified");
  }
}

// \!: skip the statement after its error: to its ; or over a { } block,
// not over the } of the block it is in. Strings, chars, comments: not
// looked into. After a block: an "else" goes on, a ; on the same line
// ends it too (struct { } x;  do { } while (x);)
static void err_skip(void) {
  uchar depth = 0, q;
  word save;

  for (;;) {
    skip_ws();
    if (!nextc) return;

    // "..." '...': to the closing one (\ escapes)
    if (nextc == '"' || nextc == '\'') {
      q = nextc;
      skip();
      while (nextc && nextc != q) {
        if (nextc == '\\') skip();
        skip();
      }
      skip();
      continue;
    }

    // ; ends it, a { } block too (the rest of its line: up to a ;)
    if (nextc == ';' && !depth) { skip(); return; }
    if (nextc == '{') depth++;
    if (nextc == '}') {
      if (!depth) return;                       // the enclosing block's
      skip();
      if (--depth) continue;
      skip_hspace();
      if (match_at("else", 4)) continue;
      save = line_pos;
      while (nextc && nextc != '\n' && nextc != ';' && nextc != '{' &&
             nextc != '}')
        skip();
      if (nextc == ';') skip();
      else { line_pos = save; load_nextc(); }
      return;
    }
    skip();
  }
}

// \%: skip the lines of a false #if branch (at a line start): up to its
// #else (the rest is parsed) or #endif, both consumed; a nested #if..
// #endif inside: skipped whole
static void pp_skip(void) {
  uchar nest = 0, done = 0;

  while (nextc && !done) {
    // a # line: #if.. opens, #else / #endif ends ours
    skip_hspace();
    if (nextc == '#') {
      skip();
      skip_hspace();
      if (match_at("if", 2)) nest++;
      else if (match_at("endif", 5)) { if (nest) nest--; else done = 1; }
      else if (!nest && match_at("else", 4)) done = 1;
    }

    // the rest of the line
    while (nextc && nextc != '\n') skip();
    if (nextc) skip();
  }
}

static void report_reject(void) {
  word i;

  eprintf("\n--- REJECT at %u (furthest %u) ---\n",
          abs_pos(), max_pos_abs);

  eprintf("STACK:");
  if (far_sp < 2) eprintf(" (empty)");

  // [0] is the empty frame init() pushes P over: not a rule (the "A80")
  for (i = 1; i < far_sp; i++)
    eprintf(" %c%u", far_stack[i], (unsigned)far_alt[i]);

  eprintf("\n");

  if (far_sp > 0) {
    uchar r = far_stack[far_sp - 1];
    uchar a = far_alt[far_sp - 1];

    eprintf("EXPECTED: rule %c", r);
    r -= 'A';
    {
      uchar **alts = rule[r], k;
      for (k = 0; alts && k < a && alts[k]; k++)
        ;  // alts[] ends at NULL: a may be stale
      if (alts && k == a && alts[a])
      { eprintf(" alt %u \"", a); show_alt(alts[a]); eputc('"'); }
    }

    eprintf("\n");
  }

  // TODO: name the error messages and assign them?
  //   regarding last_undef maybe just always print it as context?
  if (undef_kind == 2)
    eprintf("ERROR: undefined function: %s\n", last_undef);
  else if (undef_kind)
    eprintf("ERROR: identifier \"%s\" not defined here\n", last_undef);

  // Show error from line_buf only — no rewind/fseek (cc65-friendly).
  // line_no_base tracks the line number of line_buf[0] across \C commits.
  eprintf("REJECT:\n");
  {
    word want = (undef_kind && undef_pos_abs) ? undef_pos_abs : max_pos_abs;
    word start, off, col, line, endpos;
    word nlines;

    if (!line_buf || line_len == 0) {
      eprintf("  (no buffered source)\n");
    } else if (want < line_abs) {

      // furthest was discarded by \C; still report position
      eprintf("%s: (offset %u, before current buffer @%u)\n",
        src_name ? src_name : "?",
        want, line_abs);

    } else {

      word k;

      // one more refill, in case the buffer ends at the error
      line_pos = line_len;
      load_nextc();

      off = want - line_abs;
      if (off > line_len) off = line_len;

      // line start / column within buffer
      start = 0;
      line = line_no_base;
      col = 0;
      for (i = 0; i < off; i++) {
        if (line_buf[i] == '\n') {
          line++;
          start = i + 1;
          col = 0;
        } else
          col++;
      }

      // up to ERR_LINES_BEFORE lines before it, as far as the buffer goes
      for (i = start, k = 0; k < ERR_LINES_BEFORE && i; k++)
        for (i--; i && line_buf[i - 1] != '\n'; i--)
          ;
      for (; k; k--)
        i = show_line(line - k, i);

      // error line text
      endpos = show_line(line, start);

      // caret under column
      err_prefix(line);
      for (i = 0; i < col; i++)
        eputc(' ');
      eprintf("^\n");

      // following lines still in buffer (no second open of the file)
      for (nlines = 0; nlines < ERR_LINES_CONTEXT && endpos < line_len; nlines++)
        endpos = show_line(line + 1 + nlines, endpos);
    }
  }

}


// init: load grammar + open source (errors: FAIL)
// Start a compile of src_path from scratch.
// The grammar is loaded before, once.
//
// It can run twice: see "compile again" in main.
static void init(char *src_path) {
  uchar j;

  src_name = src_path;
  #ifdef SYMS
    sym_open(src_name);
  #endif

  if (src_fp) fclose(src_fp);
  fail_file = src_path;
  src_fp = fopen(src_path, "r");


  if (!src_fp) FAIL("cannot open source");

  fail_file = NULL;


// TODO: do a memset then set needd values?
//   if theses were on static struct, just bzero!
// A: right: statics start at 0 and init() runs once per program run, so
//   every "= 0" below is only needed if init() is ever called again. Put
//   the line/parse state in one static struct: then one memset.
// A: it is called again now (vn_again): all the compile state below

// TODO: do it! That state should have been one struct to start with
//   then rewind is just memmove or struct assign!

  free(line_buf);
  line_buf = NULL;
  line_no_base = 0;
  line_cap = 0;
  line_len = 0;
  line_pos = 0;
  line_abs = 0;

  load_nextc();     // prime nextc (reads the first source char)
  max_pos_abs = 0;
  far_sp = 0;
  free(stack);
  stack = NULL;
  stack_cap = 0;
  sp = 0;

  memset(&cur, 0, sizeof(cur));

  undef_kind = 0;
  undef_pos_abs = 0;
  last_undef[0] = 0;

  // statements, loops, errors, declarations, the last matches
  nloop = nbrk = 0;
  nerr = err_at = err_code = err_num = err_call = 0;
  cur_type = TY_WORD;
  pending_const = static_decl = any_name = ident_as = hi_slot = 0;
  last_sym = pl_end = 0xffff;
  ws_at = ws_end = 0;
  said_at = 0;

  next_slot = 0;
  pending_register = 0;
  gen_reset();
#ifdef SLOT_RANGES
  if (optimize) next_slot = SLOT_FRAME;
#endif
  #ifdef BNF_TEXT
    if (bnf_tagged) {                  // l.bnf SAFE: the symbols' anchor
      lisp_anchor();
      blob_flags |= BLOB_SAFE;
    }
    if (bnf_signed) blob_flags |= BLOB_SIGNED;   // #signed: math signed
    if (bnf_typed) blob_flags |= BLOB_TYPED;     // #typed: car / cdr of a cons
  #endif
#ifdef IVM_PEVAL
  memset(shared_slot, 0, sizeof(shared_slot));
  memset(fun_pure, 0, sizeof(fun_pure));
#endif
#ifndef IVM_NO_VN
  vn_reset();
#endif


  nvector = 0;

  last_func_vec = 0xff;
  nest_n = nest_floor = 0;
  held_len = 0;
  for (j = 0; j < nregion; j++) region[j].vf = 0xff;
  reg_i = reg_vf = 0xff;
  memset(clo_free_v, 0, sizeof clo_free_v);
  func_nest = 0;
  func_top = 0;

  sym_reset();

  // get started with rule P
  push('P' - 'A');
}

static void shutdown(void) {

  if (src_fp) fclose(src_fp);
  src_fp = NULL;

  #if 0
    printf("\nLINEBUF: no_base=%u len=%u cap=%u pos=%u abs=%u\n",
      line_no_base, line_len, line_cap, line_pos, line_abs);
    // shows garbage after valid
    printf("\n>>>>>LINEBUF>>>>\n%s\n<<<<<\n", line_buf);
  #endif

  free(line_buf);
  line_buf = NULL;


  free_rules();

  free(stack);
  stack = NULL;
  stack_cap = 0;

  sym_free();
}

#ifndef __CC65__
// compile_summary: what the compile made, at its end (Turbo Pascal's)
//   blen  the .ivm's size
void compile_summary(int blen) {
  word vars = constidx;

  eprintf("Bytecodes      : %5u\n", (unsigned)bin_ptr);
  eprintf("Image          : %5d bytes\n", blen);
  eprintf("Data           : %5u bytes\n", (unsigned)data_len);
  if (bss_end_slot)
    eprintf("Arrays (bss)   : %5u bytes\n", (unsigned)(bss_words_at() + bss_wlen));
  if (sum_glob != 0xff) {
    eprintf("Slots  globals : %5u\n", (unsigned)sum_glob);
    eprintf("       frames  : %5u   (packed, before: %u)\n",
            (unsigned)(vars - sum_glob), (unsigned)(sum_slots - sum_glob));
  } else
    eprintf("Slots  vars    : %5u   (not packed)\n", (unsigned)vars);
  eprintf("       consts  : %5u\n", (unsigned)nconst);
  eprintf("       total   : %5u of %u\n", (unsigned)(vars + nconst),
          IMG_CONST_TOP + 1);
}
#endif


/// ------------------------------------------------------------
#ifdef OSCAR64
int main() {
  int argc = 3;
  char *argv[] = {(char *)"parse", (char *)"foo.bnf", (char *)"fish.foo",
                  NULL};

#else
int main(int argc, char **argv) {
#endif

  #ifdef VERBOSE
  word a;
  #endif
  char *bnf = NULL;
  char *srcpath = NULL;
  char *arg;
#ifdef BNF_TEXT
  uchar bnf_out = 0;
#endif
  word i;
  int err;
  int blen;
  uchar *blob;
  
  verbose = 0;
  ignore_case = 1;
  TIMING_INIT();        // the first lap starts here
#ifdef IVM_OPT
  optimize = 0;
  align_words = 0;
#endif
#ifdef RUN
  compile_only = 0;
#endif

  // parse arguments
  for (i = 1; i < argc; i++) {
    arg = argv[i];

    // -Ow: page align the big arrays (ivm-gen.c add_bss_array)
#ifdef IVM_OPT
    if (!strcmp(arg, "-Ow")) { align_words = 1; continue; }
#endif

    if (arg[0] == '-' && arg[1] && !arg[2])
      switch (arg[1]) {
      case 'v': verbose++;       continue;
#ifdef IVM_OPT
      case 'O': optimize = 1;    continue;
#else
      case 'O': eprintf("-O: not in this build (-DIVM_OPT)\n"); continue;
#endif
      case 'S': stripe = 1;      continue;
      #ifndef __CC65__
        case 's': slots_show = 1;  continue;  // the slots, the consts
      #endif
      case 'i': ignore_case = 1; continue; // LOL
      #ifdef HOST
        case 't':                             // CPU us per stage (TIMING)
        case 'T': timing_on = 1;   continue;  //   -T as ivm.c's (-t: its target)
      #endif
      #ifdef BNF_TEXT
        case 'B': bnf_out = 1;     continue;  // write c.bnf.bin, that's all
      #endif
      #ifdef RUN
        case 'c': compile_only = 1; continue;  // just the .ivm, don't run it
        case 'q': quiet = 1;                   // no --- lines: the output only
          #ifdef GC_VERBOSE
            gc_quiet = 1;                      //   no [GC] lines either
          #endif
          continue;
      #endif
      default: ;                             // unknown: below
      }

    #ifdef BNF_TEXT
      // -DNAME: the grammar's #if NAME lines are kept
      if (arg[0] == '-' && arg[1] == 'D' && arg[2]) {
        if (nbnf_defs < MAX_BNF_DEFS) bnf_defs[nbnf_defs++] = arg + 2;
        continue;
      }
    #endif

    // an unknown option: an error, never taken for a file
    if (arg[0] == '-' && arg[1]) {
      eprintf("%s: unknown option %s\n", argv[0], arg);
      return 1;
    }

    // Fill in args in order (default)
         if (!bnf)                   bnf = arg;
    else if (!srcpath)               srcpath = arg;
  }

  #ifdef BNF_TEXT
    if (bnf && bnf_out) srcpath = bnf;
  #endif
  if (!bnf || !srcpath) {
    eprintf("usage: %s [-v ...] [-O] [-Ow] [-S] [-i] [-c] [-q] [-DNAME] c.bnf src.c\n", argv[0]);
    #ifdef HOST
      eprintf("       -t -T: CPU us per stage, and the compile total (or env TIMING)\n");
    #endif
    #ifdef BNF_TEXT
      eprintf("       %s -B c.bnf    (writes c.bnf.bin)\n", argv[0]);
    #endif
    return 1;
  }

  // FAIL
  // - longjmp value is error message pointer (or 1 on host: see fail_msg)
  err = setjmp(fail_jmp);
  if (err) {

    #ifdef __CC65__
      fail_msg = (char *)err;
    #endif

    anim_report();
    eprintf("\n%%ERROR: %s\n", fail_msg);
    if (fail_file) eprintf("  file: %s\n", fail_file);
    report_reject();
    shutdown();

    return 1;
  }

#ifdef BNF_TEXT
  // -B: the grammar ready-built (bnf2bin.c), no source
  if (bnf_out) {
    char *out = bnf_bin_name(bnf);

    load_bnf(bnf);
    eprintf("%s: %u bytes\n", out, (unsigned)bnf_save(out));
    free(out);
    free_rules();
    return 0;
  }
#endif

  // setup: the grammar once, then the compile (again: vn_again)
  load_bnf(bnf);
  TIMING_SKIP("grammar", tclk);
again:
  init(srcpath);
  TIMING_SKIP("init", tclk);

  #ifdef VERBOSE
    // TODO: move to extra module
    // A: it's VERBOSE only (no bytes in the cc65 build): fine either way
    //
    // print rules
    if (verbose >= 2) {
   
      eprintf("--- rules ---\n");
      for (i = 0; i < NRULES; i++)
  
        if (rule[i]) {
          eprintf("%c =", 'A' + (int)i);
          for (a = 0; rule[i][a]; a++) {
            if (a) eprintf("|");
            show_alt(rule[i][a]);
          }
          eprintf("\n");
        }
    }
    if (verbose) eprintf("--- parse ---\n");
  #endif

  // run until done
  while (run())
    ;
  TIMING("parse", tclk);

  // TODO: just to be sure? lol
  // A: not needed for C: main's X returns into the _start trampoline's q.
  //   Kept: a Pascal program body (no FUNC, no X) probably relies on it to
  //   stop. One byte, and it never runs for C.
  emit('q');

  anim_report();

  // OK
  skip_ws();
  if (nextc) FAIL("trailing input");

  // statements \! skipped: no .ivm
  if (nerr) {
    eprintf("--- %u error%s ---\n", nerr, nerr > 1 ? "s" : "");
    shutdown();
    return 1;
  }

  // Compile again, once, if both:
  // - the code takes the address of a variable (the ` op)
  // - value numbering kept a slot over a store through a pointer
  //
  // That slot may have been changed by the store. The second time
  // value numbering knows it (vn_alias) from the start.
  // a direct self call found unsafe: again, it staged this time
  // a region found or changed (clo_value, reg_end): again, the y ops
  if (clo_redo) {
    if (++clo_pass > MAX_CLO_PASS) FAIL("closures: the regions don't settle");
    clo_all = 1;
    clo_redo = 0;
    #ifdef VERBOSE
      if (verbose) eprintf("--- a closure: again ---\n");
    #endif
    goto again;
  }

  if (rdir_new) {
    rdir_new = 0;
    #ifdef VERBOSE
      if (verbose) eprintf("--- a direct self call unsafe: again ---\n");
    #endif
    goto again;
  }

#ifndef IVM_NO_VN
  if (vn_risk && !vn_again && gen_has_op('`')) {
    vn_again = 1;
    vn_alias = 1;
    #ifdef VERBOSE
      if (verbose) eprintf("--- &x after value numbering: again ---\n");
    #endif
    goto again;
  }
#endif

  reg_last();
  TIMING("finish", tclk);
  if (!QUIET) eprintf("--- ACCEPT ---\n");

#ifdef VERBOSE
  eprintf("--- BYTECODE (%u bytes) ---\n", (unsigned)bin_ptr);

  ivm_print_code(ERROUT, bin_bytes((word)bin_ptr), bin_ptr);
  eputc('\n');

  eprintf("--- HEXDUMP (%u bytes) ---\n", (unsigned)bin_ptr);
  // dump hex
  for (i = 0; i < bin_ptr; i++) {
    eprintf("%02x", bin[i]);
    if ((i & 15) == 15) eputc('\n');
    else eputc(' ');
  }
  if (bin_ptr & 15) eputc('\n');
#endif
  TIMING_SKIP("print", tclk);

  {
    word before = bin_ptr;

    blen = 0;
    // frame_base[] (set by \f) goes into the blob's fp table
    blob = build_blob(&blen);
    TIMING("blob", tclk);

    #ifdef VERBOSE
      // build_blob squeezed / remapped bin[] in place: what is saved
      eprintf("--- BYTECODE after opt (%u bytes, was %u: %d) ---\n",
        (unsigned)bin_ptr, (unsigned)before, (int)bin_ptr - (int)before);
      ivm_print_code(ERROUT, bin_bytes((word)bin_ptr), bin_ptr);
      eprintf("--- BLOB (%d bytes) main=%u nvector=%d ---\n",
        blen, main_offset, nvector);
    #endif

    if (blob) {

      // SAVE .ivm next to source (foo.c → foo.ivm)
      {
        char out[128];
        FILE *of;

        // find base and last '.' position
        // TODO: strrchr ???
        // A: strrchr needs two calls ('/' and '\\') plus one for '.', and the
        //   copy is still needed: the loop in out_name() is as small. Shared
        //   with sym_open() now.
        // change name test.p => test.ivm
        change_ext(out, src_name ? src_name : "out", ".ivm");
        
        of = fopen(out, "wb");
        if (!of) { eprintf("--- SAVE file fail: %s ---\n", out); exit(1); }

        fwrite(blob, 1, (size_t)blen, of);

        fclose(of);
        TIMING_SKIP("save", tclk);

        if (!QUIET) eprintf("--- SAVED %s (%d bytes) ---\n", out, blen);
        #ifndef __CC65__
          if (!QUIET) compile_summary(blen);
        #endif
        #ifdef SYMS
          if (sym_fp) {
            sym_write_all();
            eprintf("--- SAVED .sym ---\n");
          }
        #endif
      }

      #ifdef RUN
      if (!compile_only) {
        Process *proc;
        ivmvar ret;

        #ifdef VERBOSE
          if (verbose >= 1)
            for (i = 0; i < nvector; i++) {
              eprintf("  frame V%02x fp=%2u", i, frame_base[i]);
              #if defined(SYMS) && defined(IVM_OPT)
                frame_line((uchar)i);
              #endif
              eprintf("\n");
            }
        #endif

        // Nevm installs consts (reversed pool) + host soft_heap from data
        proc = Nevm(blob);
        TIMING_SKIP("load", tclk);
        if (proc) {

          if (!QUIET) eprintf("--- RUN ---\n");
          #ifdef IVM_OPS
            ivm_nops = 0;                 // not the compile time runs
          #endif
          ret = run_ivm(proc);
          #ifdef GC_VERBOSE
            gc_summary();                 // the GC's share of the run
          #endif
          if (!QUIET) {
            #ifdef IVM_OPS
              eprintf("--- END acc=%u ops=%lu ---\n", ret, ivm_nops);
            #else
              eprintf("--- END acc=%u ---\n", ret);
            #endif
          }
          TIMING_SKIP("run", tclk);
          free(proc);

        }
      }
      #endif // RUN

      free(blob);
    }
  }

  TIMING_TOTAL();
  shutdown();

  return 0;
}
