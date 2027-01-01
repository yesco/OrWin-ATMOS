// IVM - Indirect Virtual Machine
// (C) 2026 Jonas S Karlsson

// Indirect Virtual Machine
// ========================
//
// A byte-coded register virtual machine, where
// op-code are mostly alphabetcially readable.
//
// The most generic form is one can can be used
// to run many independent VMs at the same time.
// This naturally gives an overhead during execution
// because of indirect pointers.
//
// The C-code interpreter is about 7-8x slower than
// the asm implementation (all using this file).
//
// There is an embryo of a "jit" where all opcodes
// are expanded to optimal binary code, let's say
// zero page (configurable). This may give a boost
// of ~2x, giving a performance comparable to cc65.
//
//
// Features:
// - ACCumulator based arch. OPs morestly modify ACC.
// - alphabetical memomic byte codes ('L" - load...)
// - Unified global/const/stack/parameter/locals!
// - max 254 registers: [0, N[ per process
// - datatypes: char + word and pointers to them
// - no constants! folded into higher registers...
// - no stack - using FORTRAN-style STATIC STACK
// - parameters + local variables scoped
// - register machine (most: OP iADDR or just OP)
// - 64 single byte ndirect call vectors
// - optimized call by last parameter in ACCumulator
// - single byte load of 32 most common vars
// - common loops optimized for size and speed
// - Pure C implementation (7x, 2.1x using 6502 asm VM)
//
//
// STATIC STACK
// ------------
// It's observed that even large programs have mostly
// less than 256 variables active at any point, this includes
// all global variables, and parameters and local variables
// active on the stack. An array is counted as one variable.
// Recursion isn't directly available. It can be implemented
// using copying to heap allocated objects.
//
// Each function has a logical parameter block:
//   0: return address
//   1: return value
//   2: frame pointer (1 byte free)
//   3: last parameter (load by '8')
// 3+n: parameter n
// ...: local var/temp...
//
// Using a simple call-graphc analysis, functions that
// do not call each other overlap in storage can be packed
// into a single static stack stack.
//   For example, 80 slots comes down to 14 slots! This is
// the job of a compiler/optimizer. This job has been
// done when this engine ivm.c or ivm-vm.asm is run.
// 
//
// MEMORY
// ------
// During optimization, the optimizer should just relocate
// the variable map, and when "compiling" a second time,
// can eactly relocate to using those slots, and more
// efficient instructions, like one-byte loads/saves.
//
// Memory is packed as follows:
//    0-... : registers ++ static stack ++ variables ++ consts
//
// A simple load count analysis, with adoption to recognize
// if an op is inside a loop and thus boost it usage +100 (?),
// should promote the variable to a "register". There are
// single byte load instructions for 0-31 (currently not svae
// pending real usage), where one can estimate byte savings,
// as well as speed saving.
//
// During (second) compilation. A simple emitop('L', index)
// can generate the cheaper single-byte code instruction.
//
// A separate counter, can not if "inside" loop. At least
// directly for the code in that function.
//
// TODO: you could boost a function (set a bit) if it's
// called inside a function and thereby boost it's global
// access (load) count, too.


// BYTE CODES OVERVIEW
// ====================
// 0-31                 - fast var load (load typically 4x more common th store)
// \ x                  - extended: \op signed (\< \> \} \/ \% \* vv),
//                        tagged (\x \d \m \] vv, \.), \a abs, \- negate
// 12345678             - local vars 1-7, 8 ist last var (AX)
//
// ? cdefgh             - FREEE (lisp?)
// ? op                 - ?index stuff, oo 
// tuv                  - loop optimizers: <=IF =IF K=IF
// xyz                  - syscall function LN with 1,2,3 byte args indices+acc



// HIBIT
//   64: 00-3f            - conditional relative jump forward
//   64: (xx)             - vectored calls (max 64 funs)




// BYTE CODE DETAILS
// =================
//
// NOTE: any operator that MODIFIES a variable can only
//   modify the FIRST parameter, it's check in ivm-gen.c
//   constant relocation for "illegalit".
// 
//
//? === not implemented
//
//0-31: global memory read value
// ' '- nop
//  ! - ! vv = store at global address ACC
//  " - inline print string end with \0
//  # - lisp number: ACC &= ~1 (#TIMED: "x 0 name"). FREE: nothing emits it
//      (l.bnf SAFE's >> is \] now); its handlers stay till it's reused
//  $ - strlen "$vv": ACC = strlen(vv)
//  % - mod
//  & - and
//  ' - read next char using pointer++ "'vv": ACC= *vv++;
//  ( - load from indexed array "(aaii" to ACC
//  ) - store to indexed array ACC to ")aaii"
//  *+- mul, add
//  , - write char: inc ptr ",vv": *vv++= ACC;
//  - - subtract
//  . - print number
//  / - div
//  0 - ACC = 0/null/nil
//  1234576 - parameter/local var read
//  8 - first parameter
//  9 - ACC= -1/TRUE/0xffff
//  : - lisp ops ": nn": C...R and more, see LISP OPS
//  ; - return (ACC=returnvalue, for pascal), see X and Q, too.
//  <=> - cmp - lt eq gt => 0 or 1
//  ? - NOT acc (C: !)
//  @ - @ vv = read from global address
//  A - array swap "Abbiijj": swap ((word*)b)[i] and [j], ACC = the old [i]
//  B - back jump "B03" = back 3 bytes
//  C - copy ... cons(acc, $) - a variant of alloc cell and
//  D - CDR: acc= acc[1] == 2 + @
//  E - emit char = putchar(acc)
//  F - free var, set it 0 "Fvv"
//  G - conditional acc > 0: goto 1-255
//  H - word pointer += sizeof(ivmvar): "Hvv" pw = pw + 1;
//  IJ - inc/dec var, leave val in ACC, see ij for byte
//  K - key = getchar (waits?)
//  L - Lvv = load var
//  M - Mvv = calloc ACC bytes store in variable
//  N - print newline
//  O - output next byte "O:" putchar(':')
//  P - print string from ACC global address, acc points to \0
//  Q - "Quit" local function == return 0;
//  R - recurse, two forms (pvec: the proxy, from the header):
//      "R vec nn fsz" at "f(": saves vec's frame (fsz) and the proxy's
//      nn-1 staged args on recurse_stack (malloc'd).
//      "R vec|0x80" at the call: like T, but really calls vec — its
//      return comes back through recurse_return(), puts both back.
//      "R vec|0xC0": the same, vec's args in its frame already.
//  S - store ACC in variable "Svv"
//  T - tailcall "T nn vec pvec": ACC=last arg; earlier args staged on
//      pvec (the shared tail proxy, same setup as a normal call to it).
//      Copy pvec's params into vec's, ACC to FR_ACC, keep FR_RET/FR_PREV,
//      jump to entry. No new link.
//  U - Unified op: ACC= var2 += var2
//  V - moVe "Vddsszz": memmove(dd, ss, zz), ACC = dd (memcpy too)
//  W - write var as number (unsigned) "Wvv"
//  X - return ACC; see ';' and Q
//  Y - yes: variable = 1 "Yvv" (a flag), see Z
//  Z - zero variable Zvv
//
// LISP FUNCTIONS:
           
//     #   - acc &= ~1; (reset bit 0)
//     =vv - EQUAL
//     ?   - NOT
//     X   - return acc
//     Q   - return 0 / nil
//     @pp - CAR(pp)
//     !pp - SETCDR(pp, acc)
//     Dpp - CDR(pp)
// (pp\x02 - SETCDR(pp, acc)
//
//     c   - CONS
//     d   - CDR(acc)
//     e   - EVAL
//     f   - TAIL Function
//     g   - CONDP-IF
//     h   - (h)intern ATOM
//
//     :HH - C...R   HH = high bit set
//
//     :0i 
//
//   TODO:
//
//       0  numberp    xxxx0
//       1  symbolp    xxx01
//       2  objectp    xxx01  typ >= 64
//       3  consp      xxx11
//       4  atomp   ( !xxx11 || objectp!)
//       5  nullp        -
//       6
//       7
//           testers... jump or pretend give 1 or 0?
//
//           if / cond, a test that jumps (g: not a cons, : 0n oo)".
//           Nothing emits them today, and no backend implements the jump;
//           in the C VM they just break. My cleanup comment kept them
//           listed as the reserved 0–3. Should I mark them as that
//           reserved plan, rather than "free"?
//
// common functions:
//
//   TODO:
//
//        8  length
//        9  equal
//       10  member
//       11  assoc
//       12  map (c/car/zip/multi/filter/fold/dolist/dovec)
//       13  append
//       14  nlist
//       15  nth generic
//
//
//     :v# - various lisp related:
//
//       1 - add#(acc)
//       2 - shr#(acc)
//       3 - shl#(acc)
//       4 - nth#(acc)
//       5 - nthcdr#(acc)
//       6 - slot-get   :  acc = slot[acc+#];
//       7 = 111 - slot-set vv:  slot[ptr+#] = acc;
//           pointer arith: ACC = vv + ii * sizeof(*vvv);
//
//   ( \   - TODO: \ambda / closures )
//

//  i   - inc byte var, leave val in ACC "ivv" (char ++)
//  j   - dec byte var, leave val in ACC "jvv" (char --)
//
//  e   - APPLY "e nn pv vv": call function vector mem[vv], nn args (lisp funcall)
//  f   - tail APPLY "f nn pv vv": as e, like T (the callee returns to our caller)
//
//  k   - TODO: switch-case ('k'ase low count (const back)...)
//
//  l   - load byte from slot
//
//  m   - memset ACC=size "m pp vv" 
//
//  n   - next loop (together with tu inc/dec-for)
//
//? op  - TODO: object, 'o' methOd call 'p' ... ?
//  q   - quit program
//  r   - read byte (c@)
//  s   - save byte in slot (reset hibit)

//  t   - loop <= with 'n' ('t' var upper skip)
//  u   - loop <  with 'n' ('u' var upper skip)
//  v   - if ==: "v a #k skip": mem[a] == k (a byte) on, else skip (as t u)

//  w   - write byte (c!)
//  xy  - library call "x id a", "y id a b": ACC = id(a, [b,] ACC), the
//        last argument in ACC (as cc65's AX); ids from 16: ivm_libv
//        "x 0 s": #TIMED, s the name (a string in data, 0: none); ACC kept
//        "x 1 u": ACC = the clock, u 0 ms, 1 us (16 bits, wraps),
//        ivm_clock
//        "x 2 0": a collection, ACC its kind -> the live cells (XY_GC)
//        "x 3 a": ACC += mem[a] words (a pointer and an index: XY_PTR)

//  [ - read index byte array "[ bb ii"  => ACC
//? '\' possible use instead of 'O'!!! \ is like literal... lol
//  \ - extended ops "\x", signed (the word: 16 bit, arm 64). \op: the
//      signed op (<> } / % *), the tagged ones (n << 1, sql.bnf, l.bnf
//      SAFE) a letter:
//      \< vv  \> vv   compare, ACC = 0 / 1
//      \} vv         ACC >>= mem (arithmetic)
//      \/ vv  \% vv  ACC /= mem, ACC %= mem (C's: truncate; by 0: kept)
//      \* vv         ACC *= mem (as *)
//      \x vv         tagged *: (ACC >> 1) * mem
//      \d vv  \m vv  tagged / %: ACC / mem << 1, ACC % mem (by 0: kept)
//      \] vv         tagged >>: ACC >> mem & ~1 (mem: the count, raw)
//      \.            print tagged: even ACC >> 1, odd the string there
//      \a            abs ACC        \- ACC = -ACC
//    (all: ivm.c's, ivm-vm.asm ivm-fixed.asm (ivm-lib.asm: _opbsl), the JITs)
//  ] - write index byte array "] bb ii" <= ACC
//  ^ - xor "^vv"
//  _ - _ oo == Unconditional jump forwaard (ELSE)
//  ` - 1 vv == addr of var
//  { - shift ACC left fixed steps "{nn}
//  | - or w var "|vv"
//  } - shift ACC right "}nn"
//
//  ~ - inverse ACC (oric: gray)
//  - FIXIPC: optimization for interpreter
//
// $80-$bf (64) conditional relative jump (forward) get rid of G
// $bf-$ff (64) subroutine calls (vectorized)


#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include <assert.h>





// IVM_LISP: the lisp ops c d g D : # (and the cons allocator)
// - on by default, -DIVM_NO_LISP: without them (the asm VMs also
//   --asm-define IVM_NO_LISP)
// - in every backend: this VM, ivm-vm.asm, ivm-fixed.asm, the 6502 JIT,
//   arm (ivm-jit.c)
//
// What they cost (cc65 sim6502, bytes, 2026-12):
//
//   build           CODE   all
//   ivm.sim         +934  +937     ivm_cons ivm_colon, the ops
//   ivm-asm.sim     +836  +839     ivm_cons ivm_colon (C), the asm ops
//   ivm-fixed.sim   +844  +847     the same
//   ivm-jit.sim    +2745 +2758     the JIT's emitters (cc65 -DJIT)
//
// An image that conses (c): the 6502 gets ivm-lib's _opcons (60 B, with
// pagealloc 51 and memset 17), arm the JIT's own routine (48 B). Every
// image: 4 B more startup, $00-$03 zeroed (nil's car cdr)
#ifndef IVM_NO_LISP
  #define IVM_LISP
#endif

// CSV_READ: csv_read csv_open (x 24 26, sql.bnf's FROM 'file.csv').
// - the host: on by default (./pc ./sql ./jit, the arm JIT)
// - cc65: only when asked, -DCSV_READ (the ./ivm VMs: the sql tests);
//   parse.sim, the JIT on the 6502 don't need it (its bytes)
#if !defined(__CC65__) && !defined(CSV_READ)
  #define CSV_READ
#endif

#ifndef IVMVARTYPE
  #define IVMVARTYPE uint16_t
  typedef IVMVARTYPE ivmvar;
#endif // IVMVARTYPE


#ifndef UCHAR
  #define UCHAR
  typedef unsigned char   uchar;
  typedef uint16_t        word;
#endif

// the blob header: before ivm-jit.c / ivm-print.c / ivm-image.c use it
#include "ivm-blob.c"

// BLOB_SIGNED (the running image's): the tagged \ ops signed (op_bsl,
// ivm-lib.asm's _opbsl), else unsigned
uchar ivm_signed;


//#define JIT

static word runs = 1;   // -rN

// x / y ids 32..47: the lisp lib (IVM_LISP), in every backend. ACC the
// list (b), a the other argument:
// - 32 nth:    x 32 n: ACC = (nth n ACC)
// - 33 nthcdr: x 33 n: ACC = (nthcdr n ACC)
// - 34 length: x 34 a: ACC = (length ACC), a unused
// - 35 member: x 35 i: ACC = (member i ACC)
// - 36 assoc:  x 36 k: ACC = (assoc k ACC)
// - 37 equal:  x 37 a: ACC = (equal a ACC)
// - 38 intern: x 38 a: ACC = the symbol named ACC (a string), a the
//   symbols' anchor (l.bnf SAFE)
// - 39 prin1:  x 39 a: prints ACC (l.bnf SAFE: tagged), a unused
// - 40 readline: x 40 b: ACC = a line into b (at most ACC - 1 chars)
#define XY_LISP   32
#define XY_NTH    32
#define XY_NTHCDR 33
#define XY_LENGTH 34
#define XY_MEMBER 35
#define XY_ASSOC  36
#define XY_EQUAL  37
#define XY_INTERN 38
#define XY_PRIN1  39
#define XY_READLINE 40
#define XY_LAST   XY_READLINE

// closures (parse.c clo_value): a region d (vectors vf .. ve-1: their
// frames in a row, from fp[vf] to fp[ve]) is d = vf | ve << 8
// - 41 closure: x 41 d: ACC = (ACC block), d's block (a new one if
//   none): the vector, the region's heap copy. Two words on the heap,
//   above 255 (a vector is 0..255)
// - 42 apply:   y 42 n f: f a closure: its block swapped in for the
//   call (as R), the vector its car; else a vector (as e / f).
//   n = nn | Y_TAIL | pv << 8 (e's operands, f's tail)
// - 43 call:    y 43 n d: d's vf, a fresh one (the region saved too)
// - 44 closure: x 44 d: as 41, its own block: the region now (made in
//   a nested function: that one's frame may change)
#define XY_CLOSURE 41
#define XY_APPLY   42
#define XY_RCALL   43
#define XY_CLOCOPY 44
#define Y_TAIL     0x80
#define CLO_MAXVEC 0xff     // above: a closure (the heap is higher)


// write(stdout, buf, n): the fd is faked (always stdout), so it's
// (buf, n). fwrite: in order with putchar (stdio's buffer). Not
// static: ivm-vm.asm's lib_v calls it too (_ivm_write)
uintptr_t ivm_write(uintptr_t b, uintptr_t n) {
  return fwrite((void *)b, 1, (size_t)n, stdout);
}


// CSV parsing
//
// parses from a setup file, using a system buffer
// TODO: handle two simul?
// 
// Returns:
//   even: numper << 1
//   -3  : at end of line
//   -1  : end of file - no more lines
//   odd : startptr of zero-terminated string
//         (valid until for this line)

#ifdef CSV_READ

// (HOST is defined later on: not here)
#ifndef __CC65__
  // normal systems minimal 64KB!
  #define CSV_LEN 4096
#else
  // basically running on 6502
  #define CSV_LEN 1024
#endif

#define CSV_CMD 256  // gzip -dc 'NAME'

#define CSV_EOF (-1)
#define CSV_EOL (-3)

FILE*  csv_file = NULL;
uchar  csv_pipe;            // csv_file is gzip's (pclose)

// the line's chars: csv_buff[1..csv_n], 0 after them. csv_buff is an
// even address: a string's start (csv_start) is odd, its pointer too
uchar *csv_buff, *csv_mem;  // csv_mem: the block (once, csv_open again)
uchar csv_eol;
int csv_n, csv_p, csv_to, csv_start;

// a delimiter (0: the data's end, as a newline)
#define CSV_DELIM(c) (!(c) || (c) == ',' || (c) == ';' || (c) == '\t' \
                      || (c) == '\n' || (c) == '\r')

// csv_read - the next field of a csv file
//   fname  the file: only the first call's (sql.bnf: before the loop)
//          "" or "-": stdin
//          NAME.gz: through gzip -dc (host)
// Host: the line buffer lives in the VM's soft heap, a string's value is
// its offset there (16 bit: P, strcmp, $ get m + it). Else real addresses.
// The JIT's host sim (HOSTSIM, ivm-jit.c: set there, later): in its
// 6502's memory, from its heap
#if defined(JIT) && !defined(__CC65__) && !defined(NOHOSTSIM)
  static uchar cpu_mem[65536];           // cpu6502.c's (included later)
  static word sim_malloc(word n);        // ivm-jit.c's
  #define CSV_ALLOC(n)  (cpu_mem + sim_malloc(n))
  #define CSV_VALUE(p)  ((uintptr_t)((p) - cpu_mem))
  #define CSV_PTR(v)    (cpu_mem + (v))
#elif !defined(__CC65__) && !defined(OSCAR64)    // SOFT_HEAP: defined later
  extern uchar soft_heap[];
  ivmvar ivm_zalloc(word n);
  #define CSV_ALLOC(n)  (soft_heap + ivm_zalloc(n))
  #define CSV_VALUE(p)  ((uintptr_t)((p) - soft_heap))
  #define CSV_PTR(v)    (soft_heap + (v))
#else
  #define CSV_ALLOC(n)  malloc(n)
  #define CSV_VALUE(p)  ((uintptr_t)(p))
  #define CSV_PTR(v)    ((void *)(v))
#endif

uintptr_t csv_read(uintptr_t fname) {
  uchar c, quote = 0, opened = 0, neg;
  int left, r;
  ivmvar n;
  char *f = (char *)fname;
#ifndef __CC65__
  char cmd[CSV_CMD];
#endif

  // setup: open it
  if (csv_buff == NULL) {
    csv_file = stdin;
    csv_pipe = 0;
    if (f && *f && strcmp(f, "-")) {
      r = strlen(f);
      #ifndef __CC65__
      if (r > 3 && !strcmp(f + r - 3, ".gz") && r < CSV_CMD - 16) {
        sprintf(cmd, "gzip -dc '%s'", f);
        csv_file = popen(cmd, "r");
        csv_pipe = 1;
      } else
      #endif
        csv_file = fopen(f, "r");
      if (!csv_file) {
        fprintf(stderr, "csv_read: can't open %s\n", f);
        return CSV_EOF;
      }
    }
    if (!csv_mem) csv_mem = CSV_ALLOC(CSV_LEN + 4);
    csv_buff = csv_mem;
    if (CSV_VALUE(csv_buff) <= 1) { csv_buff = csv_mem = NULL; return CSV_EOF; }
    if (CSV_VALUE(csv_buff) & 1) ++csv_buff;
    csv_p = csv_n = 0;
    csv_eol = 2;
    opened = 1;
  }

  // a line's end (csv_eol 1): its EOL, nothing moves yet (the line's
  // strings stay valid till the next call)
  if (csv_eol == 1) {
    csv_eol = 2;
    return CSV_EOL;
  }

  // a new line (csv_eol 2): the rest moves down, refill after it
  if (csv_eol) {
    left = csv_n - csv_p;
    if (left < 0) left = 0;
    memmove(csv_buff + 1, csv_buff + csv_p + 1, left);
    memset(csv_buff + 1 + left, 0, CSV_LEN + 1 - left);
    r = (int)fread(csv_buff + 1 + left, 1, CSV_LEN - 1 - left, csv_file);
    if (r < 0) r = 0;
    csv_n = left + r;
    csv_p = csv_start = 0;
    csv_eol = 0;
    if (!csv_n) { csv_eol = 2; return CSV_EOF; }

    // the open call (sql.bnf drops it): an EOL
    if (opened) return CSV_EOL;
  }

  // skip spaces
  while ((c = csv_buff[++csv_p]) == ' ');

  // an empty line: no field, its EOL
  if (csv_start == 0 && (c == '\n' || c == '\r')) {
    csv_eol = 1;
    return CSV_EOL;
  }

  // start: odd (one before the first char may be its delimiter)
  csv_start = csv_p;
  if (!(csv_start & 1)) --csv_start;
  csv_to = csv_start;

  // -- NUMBER (a - before it: negative, as the word wraps)
  r = csv_p;
  neg = c == '-' && isdigit(csv_buff[csv_p + 1]);
  if (neg) c = csv_buff[++csv_p];
  if (isdigit(c)) {
    n = 0;
    do {
      n = n * 10 + (c - '0');
      c = csv_buff[++csv_p];
    } while (isdigit(c));

    // spaces after it
    while (c == ' ') c = csv_buff[++csv_p];
    if (CSV_DELIM(c)) {
      csv_eol = !c || c == '\n' || c == '\r';
      return neg ? -(n << 1) : n << 1;
    }

    // other chars: a string after all
    csv_p = r;
    c = csv_buff[csv_p];
  }

  // -- STRING
  // a quoted one ends at its quote ("" inside: one ")
  if (c == '\'' || c == '"') {
    quote = c;
    c = csv_buff[++csv_p];
  }

  while (quote ? c != 0 : !CSV_DELIM(c)) {

    // \x: x as it is
    if (c == '\\') c = csv_buff[++csv_p];

    else if (quote && c == quote) {
      c = csv_buff[++csv_p];
      if (c != quote) {
        while (c == ' ') c = csv_buff[++csv_p];
        break;
      }
    }

    // its place (moves down)
    csv_buff[csv_to++] = c;
    c = csv_buff[++csv_p];
  }

  csv_eol = !c || c == '\n' || c == '\r';

  // zero terminate
  csv_buff[csv_to] = 0;

  return CSV_VALUE(csv_buff) + csv_start;
}

// csv_open - open fname (x 26: sql.bnf's from 'file', before the loop),
//   as csv_read's first call, the open one closed first: a query run
//   again (a prepared one, a call) or the next one starts at line 1
uintptr_t csv_open(uintptr_t fname) {
  if (csv_file && csv_file != stdin) {
  #ifndef __CC65__
    if (csv_pipe) pclose(csv_file);
    else
  #endif
      fclose(csv_file);
  }
  csv_file = NULL;
  csv_buff = NULL;
  return csv_read(fname);
}

#endif // CSV_READ

// csv_print(_, v) - print a csv value (x 25: sql.bnf's select)
//   _  unused (the x op wants a slot: any)
//   v  even: a number (v >> 1), odd: a string. Unsigned: the 16 bit
//      word, doubled, is 0..32767 so, signed only -16384..16383 (arm's
//      _opcsvprint: signed, 64 bit)
static uchar *ivm_lib_m;        // ivm_lib's m: a string's base

uintptr_t csv_print(uintptr_t unused, uintptr_t v) {
  if (v & 1) fputs((char *)ivm_lib_m + v, stdout);
  else       printf("%u", (unsigned)(v >> 1));
  return v;
}



// TODO: rewrite in understandble way!

// x id a / y id a b: the library by vector
// - id 16 on (0-15 reserved),
// - the C ones (cc65's, the host's libc),
//   called as C does: the arguments
//   in order
// - the last one ACC (cc65: in AX).
// - ptr: which arguments (bit 0 the first)
//        and the result  (bit 7) are pointers:
//          m + them (the host's soft heap offsets,
//          the simulator's cpu_mem;
//        m 0: real addresses)
typedef struct { void *f; uchar n, ptr; } LibFn;


static const LibFn ivm_libv[] = {
  { (void *)strcmp,    2, 0x03 },     // 16 strcmp(a, b)
  { (void *)strncmp,   3, 0x03 },     // 17 strncmp(a, b, n)
  { (void *)memcmp,    3, 0x03 },     // 18 memcmp(a, b, n)
  { (void *)strchr,    2, 0x81 },     // 19 strchr(s, c)
  { (void *)memchr,    3, 0x81 },     // 20 memchr(s, c, n)
  { (void *)strcpy,    2, 0x83 },     // 21 strcpy(d, s)
  { (void *)strncpy,   3, 0x83 },     // 22 strncpy(d, s, n)
  { (void *)ivm_write, 2, 0x01 },     // 23 write(stdout, b, n): (b, n)
#ifdef CSV_READ
  { (void *)csv_read,  1, 0x01 },     // 24 csv_read(fname)
#else
  { NULL,              0, 0 },        // 24 (no csv_read: CSV_READ)
#endif
  { (void *)csv_print, 2, 0x00 },     // 25 csv_print(_, v)
#ifdef CSV_READ
  { (void *)csv_open,  1, 0x01 },     // 26 csv_open(fname)
#else
  { NULL,              0, 0 },        // 26 (no csv_open: CSV_READ)
#endif
};
#define IVM_NLIB (sizeof(ivm_libv) / sizeof(ivm_libv[0]))

// id(a0, a1[, a2]): its result (0xffff: no such id)
static word ivm_lib(uchar *m, uchar id, word a0, word a1, word a2) {
  const LibFn *l;
  uintptr_t x0, x1, r;

  id -= 16;
  if (id >= IVM_NLIB) return 0xffff;

  l = &ivm_libv[id];
  if (!l->f) return 0xffff;
  ivm_lib_m = m;
  x0 = l->ptr & 1 ? (uintptr_t)(m + a0) : a0;
  x1 = l->ptr & 2 ? (uintptr_t)(m + a1) : a1;

  // as many as it takes (cc65: the callee pops them, the last in AX)
  if (l->n == 1)
    r = ((uintptr_t (*)(uintptr_t))l->f)(x0);
  else if (l->n == 2)
    r = ((uintptr_t (*)(uintptr_t, uintptr_t))l->f)(x0, x1);
  else
    r = ((uintptr_t (*)(uintptr_t, uintptr_t, uintptr_t))l->f)(x0, x1, a2);

  // 
  if (l->ptr & 0x80)
    return r ? (word)((uchar *)r - m) : 0;

  return (word)(int)r;                     // a compare: an int, its sign
}

// x 1 a: the clock, ACC = the time now in unit a, 16 bits (wraps:
// take differences). The GC's [GC..ms..] too.
//   a  CLOCK_MS  ms (wraps each 65.5 s)
//   a  CLOCK_US  us (wraps each 65.5 ms; arm: 64 bit, no wrap)
//
// cc65: ivm-lib.asm's _opclock (ms) _opclocku (us: its own unit, the
// GC's images don't get it) (sim65: its cycle counter, / 1000 for ms,
// ~/GIT/cc65's sim65, 2.18 has none: 0; the Atmos: TIMER3 * 10, us
// TODO), linked by ./ivm ./ivm-asm ./ivm-fix ./ivm-jit; without the lib
// (NOIVM, parse's RUN) 0. The host: its cpu time. (The JIT's
// REF(opclock) REF(opclocku) take these ones' addresses)
#define XY_CLOCK 1
#define CLOCK_MS 0
#define CLOCK_US 1

// x 2 a: a collection now ((gc x)): ACC its kind, 0 minor (none yet: a
// major one), else major; a unused. ACC = the live cons cells after it
// (0: no GC there: the asm VMs, the host sim, arm; GC_NO_STATS too)
#define XY_GC 2

// x 3 a: ACC += mem[a] words: a word pointer and an index (c.bnf: &a[i],
// p + i, p - i on an int*). The word: 2 bytes here and on the 6502, 8 on
// arm (its JIT's: lsl #3). mem[a] < 0: back
#define XY_PTR 3
#ifdef __CC65__
  #if defined(NOIVM) || defined(RUN)
    #define ivm_clock(u) ((word)0)
  #else
    extern word opclock(void);
    extern word opclocku(void);
    #define ivm_clock(u) ((u) ? opclocku() : opclock())
  #endif
#else
  #include <time.h>
  #define ivm_clock(u) ((word)((unsigned long)clock() * \
                       ((u) ? 1000000 : 1000) / CLOCKS_PER_SEC))
#endif

// a symbol's name: 0..63 bytes, intern of a longer one is nil (its len
// byte's bits 7, 6 clear: ivm-lisp-safe.c, ivm-lib.asm SYM_MAXLEN)
#define LISP_MAXLEN 63

// intern prin1 readline (x 38 39 40), the host's: its VM, the JIT's sim
#if defined(IVM_LISP) && !defined(__CC65__)
  #include "ivm-lisp-safe.c"
#endif

// TIMING laps (HOST): the JIT's stages, see timing.c
#include "timing.c"

#ifdef JIT
  #include "ivm-jit.c"
  #ifndef HOSTSIM
    // its listing (VERBOSE, JIT_TRACE): cc65 compiles all it sees
    #if defined(VERBOSE) || defined(JIT_TRACE)
      #include "disasm.c"
    #endif
    #define JIT_6502    // real 6502: ivm-lib.asm, -o/-t, jsr into the code
  #endif
  static int jit_force_zp = 0;
  static word  jit_zp = 0;          // -zXX: zp base of mem[] (0: auto)
  static word  jit_org = 0;         // -a XXXX: org of generated code (0: auto)
  static char *jit_outfile = NULL;  // -o file
  static char *jit_target = NULL;   // -t sim6502|atmos|raw

#endif

#ifdef JIT_6502
  // ivm-lib.asm (link it FIRST): [start .. end[ is copied by -o
  extern uchar ivmlib_start[], ivmlib_end[];
  // the startup in parts: an image starts at the first it needs
  // (jit_libbeg): init (bss), zpclr (-z), zpinit (-z), start
  extern uchar ivmlib_init[], ivmlib_zpclr[], ivmlib_zpinit[];
  // the lib is in tiers: an -o image ends at the cut after the last
  // routine its code calls (jit_lib_more)
  extern uchar ivmlib_cut0[], ivmlib_cut1[], ivmlib_cut2[], ivmlib_cut3[],
    ivmlib_cut4[], ivmlib_cut5[], ivmlib_cut6[], ivmlib_cut7[];
  // patched operands (startup), vars (heap)
  extern word  ivmlib_dst;
  extern uchar ivmlib_bssp, ivmlib_bssr;   // bss: pages, rest
  extern word  ivmlib_entry, ivmlib_heap, ivmlib_heapend, ivmlib_zpsrc;
  extern uchar ivmlib_gcpages[];      // _opcons's pages: 0 for a new heap
  extern word  ivmlib_gcr1, ivmlib_gcr1n, ivmlib_gcr2, ivmlib_gcr2n;
  extern word  ivmlib_gcr3, ivmlib_gctop;  // the GC's roots (jit_gcroots)
  extern uchar ivmlib_zpdst, ivmlib_zplen, ivmlib_spzp;
  extern uchar ivmlib_zpclen, ivmlib_zpcn, ivmlib_zpcdst;
  extern uchar ivmlib_zplo;           // -z mem[] from here up: the lib's zp below

  #if defined(__SIM6502__) || defined(__SIM65C02__)
    // sim65, run in place = load the -o image into memory: code made for
    // its place after the lib, copied down over the (now unused) compiler
    // by ivmlib_load, which starts it like a loaded image: heap after it,
    // C stack at $F000-$FF00, 'q' exits sim65
    #define JIT_INMEM
    extern word ivmlib_seg[8];            // 4 x (src, len)
    extern word ivmlib_run;               // the loader's JMP: image start
    extern uchar ivmlib_load[];
  #endif
#endif


// --------------------------------------------------------
// OPTIONS

// --- Method of DISPATCH
// 
// (default: switch linear search - very slow on cc65: 66c - 550c)
// = test-byte-sieve-prime =
// 629379221 c - default (/ 385844385 629379221.0) = 39% faster
// 385844385 c - USE_BTABLE - binary if-tree dispatch w goto

// - uses array of labels and goto *arr[op] - CC65 cannot!
//#define USE_LABELS
#define USE_BTABLE


// - 
//#define COUNTOPS


// TODO: just ifndef 6502 or if "onhost"
#ifdef __CC65__
  // nothing
#else
  #ifdef OSCAR64
    #define register 
  #else
    #define HOST
    #define SOFT_HEAP
  #endif
#endif

// 6502 (cc65, oscar64): relocate() turns the blob's offsets into addresses
#if defined(__CC65__) || defined(OSCAR64)
  #define IVM_ABS
#endif

#ifdef COUNTOPS
// host only; fine when profiling ./ivm-count
unsigned long countops = 0;

unsigned long opcount[256] = {0};
unsigned long paircount[256][256] = {0};

unsigned char last_op = 0;
unsigned char last_valid = 0;

#define COUNT(o) count(o)

void count(uchar o) {
  countops++;
  opcount[o]++;
  if (last_valid) paircount[last_op][o]++;
  last_op = o;
  last_valid = (o & 0x80) || !strchr("GBinjmYdQ;X", o);
}
    
// Call after any control-flow change so the next op does not form a pair
#define COUNT_RESET() do { last_valid = 0; } while (0)

void REPORT_COUNTS() {
  int i, j;
  unsigned long total = countops ? countops : 1;

  printf("\n=== COUNTOPS report (%lu ops) ===\n", countops);
  printf("%10s %7s  %-12s  NOTABLE PAIRS (>10%% of this op)\n",
    "COUNT", "PERC%", "----OP----");

  for (i = 0; i < 256; i++) {
    if (!opcount[i]) continue;

    printf("%10lu %6.2f%%  ", opcount[i], 100.0 * opcount[i] / total);

    printf("0x%02X ", i);
    if (i >= 32 && i < 127 && i != ' ') printf("   %c   ", i);
    else                                printf("       ");

    // pairs that start with this op
    for (j = 0; j < 256; j++) {
      if (paircount[i][j] * 10 > opcount[i]) {   // >10%
        printf("  %c%c:%.0f%%",
          (i>=32&&i<127)?i:'?',
          (j>=32&&j<127)?j:'?',
          100.0 * paircount[i][j] / opcount[i]);
      }
    }
    printf("\n");

  }
}

#else

  #define COUNT(o)      ((void)0)
  #define COUNT_RESET() ((void)0)

  #define REPORT_COUNTS ((void)0)

#endif // COUNTOPS 



// Host soft-heap: ivmvar is often 16-bit and cannot hold a real malloc pointer.
// We store an offset into soft_heap as the "pointer" value on non-cc65.
// On cc65/6502, M/F/@/!/(/) use real addresses.
#ifdef SOFT_HEAP

  #ifndef SOFT_HEAP_MAX
    #define SOFT_HEAP_MAX 32768   // addresses are 16-bit ivmvar: 64K is the hard limit
  #endif
  // offsets 0..SOFT_BASE-1 are never handed out: a pointer value 0 means NULL.
  // They stay 0s:
  // - nil's car and cdr: 0..3 (as $00-$03 on the 6502)
  // - t's (lisp, t = 1): car 1..2, cdr 3..4
  //
  // 5 bytes used (0..4). 8: the data starts at an address 0 mod 4, so
  // a static lisp atom can be at xxx01
  #define SOFT_BASE 8
  uchar soft_heap[SOFT_HEAP_MAX];
  word soft_top;
  word soft_pg = SOFT_HEAP_MAX;   // the cons pages (ivm-gc.c) bump down from the top
  #define IVM_PTR(addr) ((addr)?((ivmvar *)(soft_heap + (unsigned)(addr))):0)
  #define IVM_ADR(p)    ((ivmvar)((uchar *)(p) - soft_heap))   // the reverse
  #define IVM_MEM       soft_heap        // + address: its bytes

  // Host range check: n bytes at soft-heap offset a. Only [SOFT_BASE, soft_top)
  // is valid: the blob's strings plus what M handed out. On failure remember
  // what was tried and jump to the badptr: label in run_ivm().
  unsigned long ivm_bad_addr;
  unsigned ivm_bad_n;

  // valid: [SOFT_BASE, soft_top) (the image, objects) and [soft_pg, MAX) (cons pages)
  #define SOFT_OK(a_, n) \
      (((a_) >= SOFT_BASE && (a_) + (n) <= soft_top) || \
       ((a_) >= soft_pg && (a_) + (n) <= SOFT_HEAP_MAX))

  #define CHKP(a, n) do { \
      unsigned long a_ = (unsigned long)(a); \
      if (!SOFT_OK(a_, n)) { \
        ivm_bad_addr = a_; ivm_bad_n = (n); goto badptr; } \
    } while (0)

  // ... the lisp ops': nil's cell [0, SOFT_BASE) is fine too
  #define LISP_BAD(a_, n) \
      (!(SOFT_OK(a_, n) || ((a_) + (n) <= SOFT_BASE)))
  #define CHKPL(a, n) do { \
      unsigned long a_ = (unsigned long)(a); \
      if (LISP_BAD(a_, n)) { ivm_bad_addr = a_; ivm_bad_n = (n); goto badptr; } \
    } while (0)

  // ... and car / cdr of c: c is nil or an object, xxx1:
  // - a cons xxx11
  // - a symbol xxx01 (car: its value, cdr: the next symbol), t = 1
  //
  // Fails as len 0
  #define LISP_NOTCONS(c_) ((c_) && !((c_) & 1))
  #define CHKCONS(c) do { \
      unsigned long c_ = (unsigned long)(c); \
      if (LISP_NOTCONS(c_)) { ivm_bad_addr = c_; ivm_bad_n = 0; goto badptr; } \
    } while (0)

ivmvar ivm_zalloc(word n) {
  // keep word access aligned
  n = (n + sizeof(ivmvar) - 1) & ~(sizeof(ivmvar) - 1); 

  if (!n) {

    return 0; // NULL

  } else if (soft_top + n > soft_pg) {

    printf("\n[IVM] M: out of soft heap (want %u, used %u of %u)\n",
      n, (unsigned)soft_top, (unsigned)SOFT_HEAP_MAX);
    return 0; // NULL

  } else {

    ivmvar r = (ivmvar)soft_top;
    memset(soft_heap + soft_top, 0, n);
    soft_top += n;
    return  r;

  }
}

void ivm_free(ivmvar p) {
  // soft-heap is bump-only; just drop the reference
  // TODO: fix, use handles?
  return;
  (void)p;
}

#else

  #define IVM_PTR(addr) ((ivmvar *)(unsigned)(addr))
  #define IVM_ADR(p)    ((ivmvar)(unsigned)(p))
  #define IVM_MEM       ((uchar *)0)
  #define CHKP(a, n)    ((void)0)
  #define CHKPL(a, n)   ((void)0)
  #define CHKCONS(c)    ((void)0)

ivmvar ivm_zalloc(word n) {
  return (ivmvar)(unsigned)calloc(n, 1);
}

void ivm_free(ivmvar p) {
  free((void *)(unsigned)p);
}
 
#endif

// IVM_GC: cons pages + a mark-sweep GC (ivm-gc.c, see its header). On
// by default, -DIVM_NO_GC: off. The host's soft heap, cc65's ./ivm (the
// C VM). Not ./ivm-asm ./ivm-fix ./ivm-jit:
// - ./ivm-jit: ivm-lib.asm's _opcons and its GC
// - ./ivm-asm (IVM_LIBGC): the same, ivm_cons is the lib's (below)
// - ./ivm-fix: ivm_cons's old blocks below, no GC (TODO)
#if defined(IVM_LISP) && !defined(IVM_NO_GC) && (defined(SOFT_HEAP) || \
    (defined(__CC65__) && !defined(IVMASM) && !defined(FIXED) && !defined(JIT)))
  #define GC_ON
  #include "ivm-gc.c"
#endif

// ivm_nomem: out of memory, a hard stop, exit 255: the heap's statistics
// first (GC_STATS: gc_report), then what ran out
//   what  conses, a closure block, an R record
//   a, d  the values in flight (roots too)
static void ivm_nomem(const char *what, word a, word d) {
  #ifdef GC_STATS
    gc_report(a, d);
  #else
    (void)a; (void)d;
  #endif
  printf("\n[IVM] out of memory: %s\n", what);
  exit(255);
}


#ifdef IVM_LISP

// a block: 64 cells of 2 words (one lost to the ..11 alignment): 256 bytes
// on 6502, 63 conses
#define CONSBLOCKSIZE (64*2*sizeof(ivmvar))
#define BLOCKNCONS    ((CONSBLOCKSIZE / (2*sizeof(ivmvar))) - 1)

ivmvar lastcons = 0;
uchar  consleft = 0;

// a region's block it holds now (closures, see clo_call), by its vf
static ivmvar region_owner[256];
static word region_hi;           // past the highest region in use (gc_roots scans to it)

// region_set: region vf's current block b, region_hi kept past it
static void region_set(uchar vf, ivmvar b) {
  region_owner[vf] = b;
  if (vf >= region_hi) region_hi = vf + 1;
}

#ifdef GC_ON

// a collection first (gc_cons); still none: the stop (ivm_nomem)
ivmvar ivm_cons(ivmvar a, ivmvar d) {
  ivmvar c = gc_cons(a, d);

  if (!c) ivm_nomem("conses", a, d);
  return c;
}

#elif defined(IVM_LIBGC)

// ivm-lib.asm's: _opcons and its GC, the VM's roots (./ivm-asm)
ivmvar __fastcall__ ivm_cons(ivmvar a, ivmvar d);

#else

ivmvar ivm_cons(ivmvar a, ivmvar d) {

  if (!consleft) {
    // allocate a block
    lastcons = ivm_zalloc(CONSBLOCKSIZE);
    if (!lastcons) ivm_nomem("conses", a, d);
    lastcons += CONSBLOCKSIZE;
    // mis-align for cons ...11
    while((lastcons & 0b11) != 0b11) lastcons--;

    consleft = BLOCKNCONS;
  }

  // allocate one (host IVM_PTR uses its arg twice: no -= in it)
  lastcons -= sizeof(ivmvar); *IVM_PTR(lastcons) = d;
  lastcons -= sizeof(ivmvar); *IVM_PTR(lastcons) = a;

  --consleft;

  return lastcons;
}

#endif // GC_ON

// A lisp pointer's word, nil's too: car and cdr of nil (0) are the 0s at
// 0..3 (the 6502's zero page $00-$03, the host's soft_heap below
// SOFT_BASE). So no cons test: (car nil) (cdr nil) are nil, an atom's
// are whatever is there. The host (SOFT_HEAP) does test: CHKCONS.
#define LISP_PTR(a) ((ivmvar *)(IVM_MEM + (unsigned)(a)))

// SAFE (the blob's BLOB_SAFE): a word with its low bit 0 is no pointer
// (nil, a number): its car / cdr nil, not the host's check (arm: tbz)
uchar ivm_safe;
#define LISP_NOPTR(a) (ivm_safe && !((a) & 1))

// Host range check in a function (CHKPL is run_ivm's: goto badptr): on
// failure ivm_bad is set, run_ivm goes to badptr after the call
#ifdef SOFT_HEAP
  uchar ivm_bad;
  #define CHKL(a, n) do { \
      unsigned long a_ = (unsigned long)(a); \
      if (LISP_BAD(a_, n)) { \
        ivm_bad_addr = a_; ivm_bad_n = (n); ivm_bad = 1; return 0; } \
    } while (0)
  #define CHKLCONS(c) do { \
      unsigned long c_ = (unsigned long)(c); \
      if (LISP_NOTCONS(c_)) { \
        ivm_bad_addr = c_; ivm_bad_n = 0; ivm_bad = 1; return 0; } \
    } while (0)
#else
  #define CHKL(a, n) ((void)0)
  #define CHKLCONS(c) ((void)0)
#endif

// IVMLIB_LISP: intern prin1 readline (x 38..40) on the cc65 VMs:
// ivm-lib.asm's, linked by ./ivm ./ivm-asm ./ivm-fix
#if defined(__CC65__) && defined(IVM_LISP) && !defined(JIT) && !defined(NOIVM)
  #define IVMLIB_LISP

// ivm-lib.asm: _ivmlib_xlisp calls one, intern's malloc bumps down
// [heap .. heapend[ (its floor: heap's page)
extern uchar  ivmlib_xid;
extern ivmvar ivmlib_xarg;
extern word   ivmlib_heap, ivmlib_heapend;
extern ivmvar __fastcall__ ivmlib_xlisp(ivmvar l);

// intern's block, a new one when full
#define LIB_HEAP 1024

// ivm_lisplib: x 38..40, ivm-lib.asm's routine (as ivm-lisp-safe.c's)
//   id  XY_INTERN, XY_PRIN1, XY_READLINE
//   a   mem[a]: the symbols' anchor / unused / the buffer
//   l   ACC: the name / the value / the buffer's size
//
// Returns: the new ACC (intern: nil, no memory)
ivmvar ivm_lisplib(uchar id, ivmvar a, ivmvar l) {
  ivmvar r;
  word b;

  // a name of 64 bytes or more: nil (not "no room": no new block)
  if (id == XY_INTERN && strlen((char *)l) > LISP_MAXLEN) return 0;

  ivmlib_xid = id - XY_INTERN;
  ivmlib_xarg = a;

  // intern's nil: no room, a new block and again
  while (!(r = ivmlib_xlisp(l)) && id == XY_INTERN) {
    if (!(b = (word)malloc(LIB_HEAP))) break;

    // + 0xff: the first page all in it (only heap's page counts).
    // Its top even, as malloc's blocks
    ivmlib_heap = b + 0xff;
    ivmlib_heapend = (b + LIB_HEAP) & ~1;
  }
  return r;
}
#endif

#if !defined(IVMASM) && !defined(FIXED)

// ivm_nth: (nth n l), (nthcdr n l): n cdrs (past the end: nil), nth its car
//   id  XY_NTH, XY_NTHCDR
//   n   how many cdrs
//   l   the list
//
// Returns: the element / the rest
ivmvar ivm_nth(uchar id, ivmvar n, ivmvar l) {
  while (n--) {
    CHKLCONS(l);
    CHKL(l + sizeof(ivmvar), sizeof(ivmvar));
    l = *LISP_PTR(l + sizeof(ivmvar));
  }
  if (id == XY_NTHCDR) return l;

  CHKLCONS(l);
  CHKL(l, sizeof(ivmvar));
  return *LISP_PTR(l);
}

#define LISP_CONS(c) (((c) & 3) == 3)

// ivm_equal: (equal a b): the same word, or both conses with equal cars
// and cdrs. The cars by recursion, the cdrs a loop
static ivmvar ivm_equal(ivmvar a, ivmvar b) {
  while (a != b) {
    if (!LISP_CONS(a) || !LISP_CONS(b)) return 0;
    CHKL(a, 2 * sizeof(ivmvar));
    CHKL(b, 2 * sizeof(ivmvar));
    if (!ivm_equal(*LISP_PTR(a), *LISP_PTR(b))) return 0;
    a = *LISP_PTR(a + sizeof(ivmvar));
    b = *LISP_PTR(b + sizeof(ivmvar));
  }
  return 1;
}


// ivm_lisp: x id a, the lisp lib (XY_LISP on, as ivm-lisp.asm)
//   id  XY_NTH .. XY_LAST
//   a   mem[a]
//   l   ACC: the list
//
// Returns: the new ACC
ivmvar ivm_lisp(uchar id, ivmvar a, ivmvar l) {
  ivmvar n = 0, p;

  switch (id) {
  case XY_NTH: case XY_NTHCDR: return ivm_nth(id, a, l);
  case XY_EQUAL: return ivm_equal(a, l);
  #if defined(SOFT_HEAP) && !defined(__CC65__)
    case XY_INTERN:
      #ifdef GC_ON
        gc_anchor = a;              // the atoms' chain: roots (their values)
      #endif
      return lisp_intern(IVM_MEM, a, l, ivm_zalloc);
    case XY_PRIN1: lisp_prin1(IVM_MEM, l); return l;
    case XY_READLINE: return lisp_readline(IVM_MEM, a, l);
  #endif
  #ifdef IVMLIB_LISP
    case XY_INTERN:
      #ifdef GC_ON
        gc_anchor = a;              // the atoms' chain: roots (their values)
      #endif
      return ivm_lisplib(id, a, l);
    case XY_PRIN1: case XY_READLINE:
      return ivm_lisplib(id, a, l);
  #endif
  }

  // length member assoc: down the list's conses
  for (; LISP_CONS(l); l = *LISP_PTR(l + sizeof(ivmvar)), n++) {
    CHKL(l, 2 * sizeof(ivmvar));
    p = *LISP_PTR(l);
    if (id == XY_MEMBER && p == a) return l;
    if (id == XY_ASSOC && LISP_CONS(p)) {
      CHKL(p, sizeof(ivmvar));
      if (*LISP_PTR(p) == a) return p;
    }
  }
  return id == XY_LENGTH ? n : 0;
}

// ivm_colon: the ": nn" ops, see LISP OPS in run_ivm.
// The C VM's only: ivm-vm.asm and ivm-fixed.asm have them inline.
//   bits  nn
//   acc   ACC
//   p     mem[vv] of ": 7# vv" (slot-set), else unused
//
// Returns: the new ACC
ivmvar ivm_colon(word bits, ivmvar acc, ivmvar p) {
  uchar n = bits & 0xf;

  // C....R
  if (bits & 0x80) {

    // drop the marker: the steps are now from the top bit
    bits = (uchar)(bits << 1);

    // a step left while the sentinel isn't at the top: 0 car, 1 cdr
    while (bits & 0x7f) {
      if (LISP_NOPTR(acc)) return 0;
      CHKLCONS(acc);
      if (bits & 0x80) acc += sizeof(ivmvar);
      bits = (uchar)(bits << 1);

      CHKL(acc, sizeof(ivmvar));
      acc = *LISP_PTR(acc);
    }

    return acc;
  }

  switch (bits >> 4) {

  case 0: switch (n) {
  // : 0? oo - TODO: these perform jump forward oo steps if not true
  case 0: // numberpIF
  case 1: // symbolpIF
  case 2: // otherpIF
  case 3: ; // conspIF
    break;
  default: break;

//       0 = numberPIF oo
//       1 = symbolpIF oo
//       2 = stringpIF oo (not malloc:ed)
//      (3 = otherpIF  oo)
//
// 0 .. 3: RESERVED, the plan: a type test that jumps (oo forward if
// not true) in an if / cond, not a 1 / 0 then a zero jump (l.bnf's
// SAFE numberp consp .. TODO). Not done anywhere: here empty, nothing
// emits them.
// 4 .. 15: nothing, on every backend (ivm-vm.asm: "0# nothing"), free.
// The old plan for them (length member assoc equal ..) became x 34 ..
// 37; the GC is x 2 (XY_GC)
    }
    return acc;

  case 1: return acc + (n ? n : -1);    // add#
  case 2: return acc >> n;              // shr#
  case 3: return acc << n;              // shl#

  case 4: return ivm_nth(XY_NTH, n, acc);       // nth#
  case 5: return ivm_nth(XY_NTHCDR, n, acc);    // nthcdr#

  case 6: // slot-get#
    CHKL(acc + n * sizeof(ivmvar), sizeof(ivmvar));
    return *IVM_PTR(acc + n * sizeof(ivmvar));

  case 7: // slot-set# vv
    CHKL(p + n * sizeof(ivmvar), sizeof(ivmvar));
    #if defined(GC_STICKY) && defined(GC_ON)
    GC_STORE(p + n * sizeof(ivmvar), acc);   // the barrier (ivm-gc.c)
    #endif
    *IVM_PTR(p + n * sizeof(ivmvar)) = acc;
    return acc;
  }

  return acc;
}

#endif // !IVMASM !FIXED

#endif // IVM_LISP



// TODO: just for sieve (out of index problem)
//#undef CHKP
//#define CHKP(a, n) ((void)0)





// --- limits
#define MAX_SLOTS      255 // Last one not used, is error

// Frame layout at fp:
//   fp+0  RETURN
//   fp+1  VAL
//   fp+2  PREV
//   fp+3  ACC home / last param  — JSR always stores ACC here (no prologue S)
//   fp+4… earlier params, then locals
#define FR_RET  0
#define FR_VAL  1
#define FR_PREV 2
#define FR_ACC  3
#define FP_MAIN ((uchar)0xFF)

// a stored header/table value -> a real pointer.
// IVM_ABS keeps real pointers everywhere, so just cast; the other
// (ipc-relative) builds store a blob-relative offset instead, so add
// g_loaded. The one conversion op_T/op_R/op_X/the vcall path all
// need, for fp/call-table lookups and jumps.
#ifdef IVM_ABS
  #define VADDR(v) ((uchar *)(unsigned)(v))
#else
  #define VADDR(v) (g_loaded + (v))
#endif

// the reverse: a real pointer -> a storable word.
// For the few spots that save one into mem[] (a return address).
#ifdef IVM_ABS
  #define VWORD(p) ((word)(unsigned)(p))
#else
  #define VWORD(p) ((word)((p) - g_loaded))
#endif

// A real (non-tail) recursive call's own FR_RET, instead of a real
// bytecode address.
// op_X checks for it and runs recurse_return() (pop/restore/free)
// rather than jumping. See op_R, and recurse_stack below (after
// ProcessHead/zp, which recurse_return() needs).
#define RECURSE_RET ((word)0xFFFF)

// No fixed global image buffer — load_blob/finalise malloc.
uchar *g_loaded; // blob base while running


// ===========================================================================
// BLOB: sequential pack, header struct, memcpy sections, 0000 ends reloc.
// ===========================================================================
// PROGRAM BLOB / LOAD / PROCESS / RUN
// ===========================================================================
//
// finalise() builds an *offset-only* blob (constants live in the blob, not
// copied into a 0x80 band of mem as the permanent store).
//
// Layout (all multi-byte fields are offsets from blob base until loader
// rewrites them; reloc walk stops at 0000):
//
//   <prefix / BlobHeader>  // main,code,call,fp,con,data = offsets; memsz = COUNT
//   <call vectors>         // one word per FUNCTION (code entry offset)
//   <0000>                 // end of relocatable vector region
//   NOTE: loader +base must NOT treat memsz as an offset — it is a cell count.
//   <const words>          // pooled constants (NOT relocated)
//   <fp byte array>        // frame_base[v] — subr# → frame pointer slot
//   <code array>           // bytecode
//   <data array>           // future / strings if externalised
//
// loader(base):
//   Relocate first vectors until 0000: while (*v) { *v += base; v++; }
//   That covers BlobHeader prefix + call table. Const section follows 0000
//   and is left as raw values.
//
// Nevm(loaded) → Process:
//   loaded is already relocated (template). Allocates process state:
//     hdr (copy of prefix), ipc, fp, mem, acc, then mem[memsz].
//   Resolves ipc from main; mem → process mem[]; consts via hdr.con.
//   One loaded blob can back many Process instances.
//
// run_ivm(Process *p):
//   memcpy Process head → ZP globals (same layout), interpret, memcpy back.
//   PAR: if operand & 0x80 → consts[n], else mem[slot]
//   (0x80+n is still the bytecode encoding for const indices; can change later)
// ===========================================================================

// BlobHeader: in ivm-blob.c (included at the top), with how to add a field

// Process head — layout of ZP image (memcpy in/out of run_ivm)
typedef struct ProcessHead {
  BlobHeader hdr;
  uchar     *ipc;
  uchar      fp;
  ivmvar    *mem;
  ivmvar     acc;
} ProcessHead;

typedef struct Process {
  ProcessHead h;
  ivmvar mem[1];
} Process;



// ===========================================================================
// HOST DEBUG SUPPORT: consistency check + break into the debugger
// ===========================================================================
#ifdef HOST

#include <signal.h>

extern ProcessHead zp;   // defined further down

// Stop here so gdb/lldb show the state (gdb: `signal 0` to carry on).
// Without a debugger the process dies with SIGTRAP.
// Alternatives: clang's __builtin_debugtrap() (gdb on arm64 may not resume
// past it), or __builtin_trap().
#ifndef IVM_BREAK
  #define IVM_BREAK() raise(SIGTRAP)
#endif

static void ivm_panic(Process *proc, const char *why, const uchar *ipc) {
  BlobHeader *h = &proc->h.hdr;

  printf("\n[IVM CHECK] %s\n", why);
  printf("  g_loaded  %p  len %u  code %u  main %u  data %u\n",
    (void *)g_loaded, h->len, h->code, h->main, h->data);
  printf("  ipc       %p  (blob offset %ld)\n",
    (const void *)ipc, (long)(ipc - g_loaded));
  printf("  zp.ipc    %p  zp.fp %d  zp.acc %u\n",
    (void *)zp.ipc, (int)zp.fp, (unsigned)zp.acc);
  printf("  proc      %p  proc->h.mem %p  zp.mem %p  memsz %u  constidx %u\n",
    (void *)proc, (void *)proc->h.mem, (void *)zp.mem, h->memsz, h->constidx);
  printf("  soft_heap %p  soft_top %u  max %u  base %u\n",
    (void *)soft_heap, (unsigned)soft_top, (unsigned)SOFT_HEAP_MAX,
    (unsigned)SOFT_BASE);
  printf("  last bad access: addr %lu  len %u\n", ivm_bad_addr, ivm_bad_n);
  fflush(stdout);
  IVM_BREAK();
}

// Returns 1 (after reporting + breaking) if the VM state is inconsistent.
static int ivm_check(Process *proc, const uchar *ipc) {
  BlobHeader *h = &proc->h.hdr;
  const char *why = NULL;
  unsigned end = h->data ? h->data : h->len;

  if (!g_loaded)
    why = "g_loaded is NULL";
  else if (ipc < g_loaded || ipc >= g_loaded + h->len)
    why = "ipc is outside the loaded blob";
  else if ((unsigned)(ipc - g_loaded) < h->code || (unsigned)(ipc - g_loaded) >= end)
    why = "ipc is outside the code section";
  else if (zp.fp != FP_MAIN && (unsigned)zp.fp + FR_ACC >= h->memsz)
    why = "fp is beyond mem[] (FP_MAIN excepted)";
  else if (zp.mem != proc->h.mem)
    why = "zp.mem != proc->h.mem";
  else if (memcmp(&zp.hdr, h, sizeof(*h)) != 0)
    why = "zp.hdr was overwritten (differs from proc->h.hdr)";
  else if (soft_top < SOFT_BASE || soft_top > SOFT_HEAP_MAX)
    why = "soft_top out of range";

  if (!why) return 0;
  ivm_panic(proc, why, ipc);
  return 1;
}

#else

  #define ivm_check(proc, ipc) 0

#endif // !__CC65__


#ifdef TRACE
  #undef TRACE
  #define TRACE(proc, p) trace(proc, p)

#define MAIN
#include "ivm-print.c"
#undef MAIN

// blob base while running (already in ivm.c)
extern uchar *g_loaded;

void trace(Process *proc, uchar *ipc) {
  word off_blob;
  word off_code;
  BlobHeader *h = &proc->h.hdr;

  // consistency first: never dereference a bad ipc (see ivm_check)
  if (ivm_check(proc, ipc)) return;

  if (!g_loaded || !ipc) {
    printf("\n????: (no base)\n");
    return;
  }

  off_blob = (word)(ipc - g_loaded);
  off_code = (word)(ipc - (g_loaded + h->code));

  // if there is any process output the line will not be aligned!
  
  printf("\t%04X (code+%04X): %02x %02x %02x %02x  %c   ",
         off_blob, off_code,
         ipc[0], ipc[1], ipc[2], ipc[3],
         (ipc[0] >= 32 && ipc[0] < 127) ? ipc[0] : ' ');

  putchar('\t');
  unsigned i = 0;
  ivm_print_one(stdout, ipc, 69, &i);

  // output of actual variable values!
  putchar('\t');
  for(int j = 1; j < i; ++j) 
    printf(" %5d ", proc->h.mem[ipc[j]]);

  putchar('\n');
}


#else
  #define TRACE(proc, p) (void)0
#endif


// Relocate blob-relative offsets to absolute pointers (cc65/6502 only).
// Header layout: main,code,call,fp,con,data are offsets;
// memsz, constidx are NOT offsets (must not be walked as pointers).
// Reloc region (one contiguous run of blob-relative words):
//   header main..data, call vectors, string const words, 0000.
// memsz/constidx sit BEFORE main and are never walked.
// 0000 ends the walk and is the real zero constant.
void relocate(uchar *base) {
  BlobHeader *h;
  word *v;

  h = (BlobHeader *)base;
  // One contiguous reloc region starting at main (memsz/constidx sit before it
  // and are NOT walked): header offsets, vectors, string const words, then 0000.
  // Every word is blob-relative. 0000 ends the walk (also the real zero const).
  v = &h->main;
#ifdef IVM_ABS
  while (*v) {
    *v = (word)(*v + (word)base);
    v++;
  }
#else
  (void)v;
#endif
}

// Static arrays (bss): reloc const words from end (the blob's end) on are
// offsets into zeroed memory the loader sets aside. m: the const words
// (reloc ones first, 0 ends them). Its size: the largest offset (the
// compiler's end marker)
static word bss_size(ivmvar *m, word end) {
  word n = 0;
  for (; *m; m++)
    if (*m >= end && (word)(*m - end) > n) n = (word)(*m - end);
  return n;
}
// ... they point to at instead
static void bss_move(ivmvar *m, word end, word at) {
  for (; *m; m++)
    if (*m >= end) *m = (ivmvar)(at + (*m - end));
}
#ifdef GC_ON
// the bss (Nevm), for the GC's static ranges:
//   gc_bss    its start (its :char arrays)
//   gc_bssw   its word arrays' start (the header's bssw, moved as the
//             array consts are)
//   gc_bsse   its end
// None: the host all at soft_top, cc65 all 0
static word gc_bss, gc_bssw, gc_bsse;
#endif

Process* Nevm(uchar *loaded) {
  Process *p;
  unsigned int cells, bytes;
  BlobHeader *bh;

  bh = (BlobHeader *)loaded;
  cells = bh->memsz;
  if (!cells) cells = MAX_SLOTS;

  bytes = (unsigned int)(sizeof(ProcessHead) + cells * sizeof(ivmvar));
  p = (Process *)calloc(1, bytes);
  if (!p) {
    printf("calloc fail %u bytes (%u slots)\n", bytes, cells);
    return NULL;
  }

  memcpy(&p->h.hdr, loaded, sizeof(BlobHeader));
  #ifdef GC_ON
    gc_bss = gc_bssw = gc_bsse = 0;   // none yet (the bss block below)
  #endif

  #ifdef IVM_ABS
    p->h.ipc = (uchar *)(unsigned)p->h.hdr.main;
  #else
    p->h.ipc = loaded + p->h.hdr.main;
  #endif

  p->h.fp = FP_MAIN;
  p->h.mem = p->mem;
  p->h.acc = 0;

  // TODO: move out to INIT_SOFT_HEAP(); ?
#ifdef SOFT_HEAP
  // host soft heap: [0..SOFT_BASE) unused (0 == NULL), then the blob's data
  // section (strings), then whatever M allocates. Always (re)initialised.
  soft_top = SOFT_BASE;
  #ifdef IVM_LISP
    consleft = 0;         // its cons block went with the heap
    memset(region_owner, 0, sizeof region_owner);   // its blocks too
  #endif
  if (bh->data && bh->len > bh->data) {
    word n = (word)(bh->len - bh->data);

    if (n > SOFT_HEAP_MAX - SOFT_BASE) n = SOFT_HEAP_MAX - SOFT_BASE;
    memcpy(soft_heap + SOFT_BASE, loaded + bh->data, n);
    soft_top = (word)((SOFT_BASE + n + sizeof(ivmvar) - 1) & ~(sizeof(ivmvar) - 1));   // word aligned
  }
  // mem[] in the soft heap too (not p->mem): ` (&x) is a pointer then
  if (soft_top + cells * sizeof(ivmvar) > SOFT_HEAP_MAX) {
    printf("\n[IVM] mem[]: out of soft heap\n");
    free(p);
    return NULL;
  }
  p->h.mem = (ivmvar *)(soft_heap + soft_top);
  memset(p->h.mem, 0, cells * sizeof(ivmvar));
  soft_top = (word)(soft_top + cells * sizeof(ivmvar));
  #ifdef GC_ON
    gc_bss = gc_bssw = gc_bsse = soft_top;   // no bss (yet)
  #endif
#endif






  // Const image at h.con: [string blob-offs...][0000][ints...].
  // CC65: relocate() already applied base — copy absolute words into mem[].
  // Host SOFT_HEAP: file still blob-relative; data was copied to soft_heap at
  // SOFT_BASE, so string pointer = SOFT_BASE + (blob_off - data).
  // 0000 is real zero; ints after are pure values.
  if (bh->con && bh->constidx != 255) {
    word *pool;
    word nc;
    // via the pointer: mem[1] indexed past [0] is UB (oscar64 folds it to [0])
    ivmvar *m = p->h.mem + bh->constidx;

    #ifdef IVM_ABS
      pool = (word *)(unsigned)bh->con;
    #else
       pool = (word *)(loaded + bh->con);
    #endif

    // consts are the top of mem[]: [constidx, memsz[
    nc = (word)(cells - bh->constidx);
    #ifdef SOFT_HEAP
    {
      // string blob-offsets until the 0000 -> soft_heap addresses; static
      // arrays (offsets past the blob) -> a zeroed, page aligned bss after
      word i, data_off = bh->data, bss, n;
      uchar seen0 = 0;
      memcpy(m, pool, nc * sizeof(ivmvar));
      n = bss_size(m, bh->len);
      bss = (word)((soft_top + 255) & ~255u);
      if (n && bss + n > SOFT_HEAP_MAX) {
        printf("\n[IVM] static arrays: out of soft heap (want %u)\n", n);
        free(p);
        return NULL;
      }
      if (n) { memset(soft_heap + bss, 0, n); soft_top = (word)(bss + n); }
      #ifdef GC_ON
        gc_bss = n ? bss : soft_top;
        gc_bssw = n ? (word)(bss + (bh->bssw - bh->len)) : soft_top;
        gc_bsse = soft_top;
      #endif
      for (i = 0; i < nc; i++) {
        word w = pool[i];
        if (!w) seen0 = 1;
        else if (!seen0)
          w = w >= bh->len ? (word)(bss + (w - bh->len))
                           : (word)(SOFT_BASE + (w - data_off));
        m[i] = w;
      }
    }
    #else
      // relocate() already made the string words absolute: plain copy
      memcpy(m, pool, nc * sizeof(ivmvar));

      // static arrays: a zeroed, page aligned bss (the JIT places its own)
      #if defined(IVM_ABS) && !defined(JIT_6502)
      {
        word end = (word)((unsigned)loaded + bh->len);
        word n = bss_size(m, end);
        uchar *b;
        if (n) {
          b = (uchar *)calloc(1, n + 255);
          if (!b) { printf("bss: calloc fail %u\n", n); free(p); return NULL; }
          #ifdef GC_ON
            gc_bss = (word)(((unsigned)b + 255) & ~255u);
            gc_bssw = (word)(gc_bss + (bh->bssw - end));   // a root range,
            gc_bsse = (word)(gc_bss + n);                  //   by slot
          #endif
          bss_move(m, end, (word)(((unsigned)b + 255) & ~255u));
        }
      }
      #endif
    #endif

    // printf("mem[32]=%u h.mem[32]=%u\n", p->mem[32], p->h.mem[32]);
    
    //printf("con=$%04X pool=$%04X nc=%u [0..3]=%u %u %u %u\n",
      //bh->con, (unsigned)pool, nc, pool[0], pool[1], pool[2], pool[3]);
  }

  #ifdef GC_ON
    // the host: the cons pages + objects start here, what is below
    // (image, atoms, mem[], bss) is the roots' static part. cc65: the
    // GC's region, the roots the image's data (static atoms), mem[], bss.
    // The bss: only its word arrays (its :char arrays hold no values)
    if (!gc_init((uchar)(bh->flags & BLOB_SAFE))) {
      printf("\n[IVM] GC: no memory for its heap\n");
      free(p);
      return NULL;
    }

    // the roots, by slot: the data's word \: arrays (from dataw), mem[],
    // the bss's word arrays. Strings, :char arrays, the atoms: not read
    // (the atoms' values by their chain, gc_roots). The host: the data's
    // words, mem[] up to the bss in one
    #ifdef SOFT_HEAP
      gc_static((word)(SOFT_BASE + bh->dataw - bh->data), gc_bss, GC_SLOTS);
      gc_static(gc_bssw, gc_bsse, GC_SLOTS);
    #else
      memset(region_owner, 0, sizeof region_owner);   // the last run's blocks
      region_hi = 0;
      if (bh->data) gc_static(bh->dataw, (word)((unsigned)loaded + bh->len), GC_SLOTS);
      gc_static((word)p->mem, (word)(p->mem + cells), GC_SLOTS);
      gc_static(gc_bssw, gc_bsse, GC_SLOTS);
    #endif
  #endif

  return p;
}



// TODO: make them zeropage cc65/oscar64

// ZP global (same layout as ProcessHead)
ProcessHead zp;

// recurse_stack — a linked list of malloc'd frames, one per R save
// still waiting for its call to return. TODO: future, this could
// double as where closures/objects that outlive their call live;
// that's why it's a linked list of individually malloc'd blocks and
// not a plain growing-down arena, even though an arena would be
// cheaper for straight recursion alone.
//
// R vec nn fsz (the save) pushes one, R vec|0x80 (the call) fills in
// resume and fp, the call's return (op_X: RECURSE_RET) pops it.
typedef struct ivm_rframe {
  struct ivm_rframe *prev;

  // ipc right after the R call: where the caller goes on.
  // NOT the frame's own FR_RET — that's "where this whole function
  // returns to" (restored below, for whenever that finally happens).
  uchar *resume;

  // the caller's fp (the frame itself, when recursing)
  uchar fp;

  // mem[] address this restores into.
  uchar dest;

  // words of the frame to restore
  uchar size;

  // its parameter count: the proxy's nn-1 staged args follow the frame
  uchar nn;

  // a region's (clo_call): its vf + 1 (0: none), the block it held then
  // (0: none, the frame's copy is in data). A closure's call: its frame
  // on (cfrom, to the region's end), the block's, after the region's
  uchar region;
  word owner;
  uchar cfrom;

  // the frame (size), then the proxy's staged args (nn-1)
  word data[1];
} ivm_rframe;

static ivm_rframe *recurse_stack;

#ifdef GC_ON
// gc_roots: everything that can hold a lisp value, besides the arguments in
// flight (gc_collect's):
// - the static ranges (gc_static): the image (the atoms' values), mem[]
//   (registers, frames, variables, consts), bss. The host: the soft
//   heap's [SOFT_BASE, its objects). Conservative: the image every byte
//   (an atom's car is at xxx01), mem[] and bss by slot
//
// A number (...0) is skipped here, no call (ivm-lib.asm's gcscan)
// - ACC
// - recurse_stack: the frames' saved words, a closure's block
// - region_owner: the regions' current blocks
// - the atoms' chain (x 38 intern): their values, the runtime-interned too
static void gc_roots(void) {
  ivm_rframe *rf;
  word a, i, n, p, w;
  uchar s, step;

  // gc_nwork (GC_BUDGET): the words looked at, a block's at once (the R
  // records' are most of a deep recursion's collection). A range: its
  // bytes (by slot it looks at half: not worth a division here)
  for (s = 0; s < gc_nstatic; s++) {
    step = gc_sstep[s];
    for (a = gc_slo[s]; (word)(a + 1) < gc_shi[s]; a += step) {
      w = gw(a);
      if (w & 1) mark_word(w);
    }
    #ifdef GC_BUDGET
    gc_nwork += (word)(gc_shi[s] - gc_slo[s]);
    #endif
  }
  mark_word(zp.acc);
  #ifdef GC_BUDGET
  gc_nwork += 1u + 256u;
  #endif

  for (rf = recurse_stack; rf; rf = rf->prev) {
    n = (word)(rf->size + (rf->cfrom ? rf->dest + rf->size - rf->cfrom : 0) +
               (rf->nn > 1 ? rf->nn - 1 : 0));
    for (i = 0; i < n; i++) if ((w = rf->data[i]) & 1) mark_word(w);
    mark_word(rf->owner);
    #ifdef GC_BUDGET
    gc_nwork += n + 1u;
    #endif
  }
  for (i = 0; i < region_hi; i++) if ((w = region_owner[i]) & 1) mark_word(w);

  if (gc_anchor)
    for (p = gw((word)(gc_anchor + 2)); p; p = gw((word)(p + 2)))
      mark_word(gw(p));
}
#endif

// recurse_new — push a record for R vec nn fsz: vec's frame at nfp,
// the proxy's at pfp. Out of memory: it stops (ivm_nomem).
//   hold  a value in flight (a closure's block), a root if it collects
//
// GC_ON: malloc's, none: a collection (the dead objects back to
// malloc: cc65's gc_malloc), again
static ivm_rframe *recurse_new(uchar nfp, uchar nn, uchar fsz, ivmvar hold) {
  ivm_rframe *rf;
  uchar n = nn > 1 ? nn - 1 : 0;
  word size = (word)(sizeof(ivm_rframe) + (fsz + n) * sizeof(word));

  #ifdef GC_ON
  rf = (ivm_rframe *)gc_malloc(size, hold, 0);
  #else
  (void)hold;
  rf = (ivm_rframe *)malloc(size);
  #endif
  if (!rf) ivm_nomem("an R record", 0, 0);
  rf->dest = nfp;
  rf->size = fsz;
  rf->nn = nn;
  rf->region = rf->cfrom = 0;
  rf->prev = recurse_stack;
  recurse_stack = rf;
  return rf;
}

#ifdef IVM_LISP

// CLOSURES (XY_CLOSURE): a region's owner (region_owner) is the block
// it holds now (0: none, a fresh one). Its block is the master copy:
// written back before another one comes in

// region d's frames: from base, n words
static void region_at(word d, uchar *base, uchar *n) {
  uchar *fpt = VADDR(zp.hdr.fp);

  *base = fpt[d & 0xff];
  *n = (uchar)(fpt[d >> 8] - *base);
}

// the region to its block b (out), or from it (in)
static void region_io(ivmvar b, uchar base, uchar n, uchar out) {
  ivmvar *q = LISP_PTR(b) + 1;
  uchar i;

  for (i = 0; i < n; i++)
    if (out) q[i] = zp.mem[base + i];
    else zp.mem[base + i] = q[i];
}

// recurse_return of a region's record: its block back to it, the one
// it held before in (1), or the frame's copy (0: the caller does). A
// closure's call: its frame in the block as before (it may run still:
// its own call's, the shared variables are the others)
static uchar region_back(ivm_rframe *rf) {
  uchar vf = (uchar)(rf->region - 1), i, n;
  ivmvar cur = region_owner[vf];

  if (cur) {
    region_io(cur, rf->dest, rf->size, 1);
    n = (uchar)(rf->dest + rf->size - rf->cfrom);
    for (i = 0; rf->cfrom && i < n; i++)
      (LISP_PTR(cur) + 1)[rf->cfrom - rf->dest + i] = rf->data[rf->size + i];
  }
  region_set(vf, rf->owner);
  if (!rf->owner) return 0;
  region_io(rf->owner, rf->dest, rf->size, 0);
  return 1;
}

#endif // IVM_LISP

// pop recurse_stack: restore its frame and the proxy's staged args,
// free it, and really resume —
// using plain malloc/free (not ivm_zalloc/ivm_free: that one's "soft
// heap" free() is a no-op today, wrong for something pushed and
// popped this often; this is VM-internal bookkeeping anyway, same as
// the blob loader's own mallocs).
static void recurse_return(void) {
  ivm_rframe *rf = recurse_stack;
  uchar i, pfp;

  if (!rf) { printf("\n[IVM] R: return with no recurse frame\n"); return; }

#ifdef IVM_LISP
  if (rf->region && region_back(rf)) ;
  else
#endif
    for (i = 0; i < rf->size; i++)
      zp.mem[rf->dest + i] = rf->data[i];
  if (rf->nn > 1) {
    pfp = VADDR(zp.hdr.fp)[(uchar)zp.hdr.pvec];
    for (i = 0; (uchar)(i + 1) < rf->nn; i++)
      zp.mem[pfp + FR_ACC + 1 + i] = rf->data[rf->size + i];
  }

  zp.ipc = rf->resume;
  zp.fp = rf->fp;

  recurse_stack = rf->prev;
  free(rf);
}

// call_stage — stage a self-tail/recurse call's args into nfp's real
// params, same as a normal call's own entry would. Shared by op_T
// and op_R.
//
//   nfp  the target frame (VADDR(zp.hdr.fp)[fi], already resolved)
//   nn   its parameter count
//
// Copies the proxy's (nn-1) earlier args in (the proxy vector, one
// constant for the whole program, comes from the blob header, not an
// operand), then ACC (the last one).
static void call_stage(uchar nfp, uchar nn) {
  uchar pfp, i;

  // nn <= 1 (0 or 1 params): nothing staged on the proxy either way —
  // with 1 param, that one param IS the last one, already in ACC.
  if (nn > 1) {
    pfp = VADDR(zp.hdr.fp)[(uchar)zp.hdr.pvec];
    for (i = 0; (uchar)(i + 1) < nn; i++)
      zp.mem[nfp + FR_ACC + 1 + i] = zp.mem[pfp + FR_ACC + 1 + i];
  }
  zp.mem[nfp + FR_ACC] = zp.acc;
}

// apply_stage — like call_stage, from apply's own proxy frame (pfp: a
// nested apply, or a tail call's staged args, must not share it)
static void apply_stage(uchar nfp, uchar nn, uchar pfp) {
  uchar i;

  for (i = 0; (uchar)(i + 1) < nn; i++)
    zp.mem[nfp + FR_ACC + 1 + i] = zp.mem[pfp + FR_ACC + 1 + i];
  zp.mem[nfp + FR_ACC] = zp.acc;
}

// call_enter — fp = nfp, jump to fidx's entry. Shared by op_T and op_R.
static void call_enter(uchar fi, uchar nfp) {
  word *callv = (word *)VADDR(zp.hdr.call);

  zp.fp = nfp;
  zp.ipc = VADDR(callv[fi]);
}

#ifdef IVM_LISP

// a closure's block, n frame words + d: an object the GC walks (GC_ON), 0:
// no room. The closure itself is a cons (vector . block)
static ivmvar clo_block(uchar n) {
  #ifdef GC_ON
    return gc_obj((uchar)(n + 1), GC_K_CLO);
  #else
    return ivm_zalloc((word)((n + 1) * sizeof(ivmvar)));
  #endif
}

// x 41 d: (vector . block), the region's block (a new one: its owner).
// Above any vector (CLO_MAXVEC): the host's soft heap starts lower
static ivmvar clo_make(uchar id, word d, ivmvar vec) {
  uchar vf = (uchar)d, base, n;
  ivmvar b = id == XY_CLOCOPY ? 0 : region_owner[vf];

  #ifdef SOFT_HEAP
    if (soft_top <= CLO_MAXVEC) soft_top = CLO_MAXVEC + 1;
  #endif
  if (!b) {
    region_at(d, &base, &n);
    b = clo_block(n);
    if (!b) ivm_nomem("a closure block", vec, 0);
    *LISP_PTR(b) = d;
    if (id == XY_CLOCOPY) region_io(b, base, n, 1);
    else region_set(vf, b);
  }
  return ivm_cons(vec, b);                 // b in flight: a GC root
}

// y 42 n f, y 43 n d (XY_APPLY, XY_RCALL): 0 a bad closure
static uchar clo_call(uchar id, word n, ivmvar f) {
  static uchar xret[] = { 'X' };      // a tail one's resume: return
  uchar nn = (uchar)(n & 0x7f), tail = (uchar)(n & Y_TAIL);
  uchar pfp = VADDR(zp.hdr.fp)[n >> 8], fi, nfp, base, sz, i;
  ivmvar b = 0;
  word d;
  ivm_rframe *rf;

  if (id == XY_RCALL) d = f;
  else if (f > CLO_MAXVEC) {             // a closure (a vector: 0..255)
    CHKL(f, 2 * sizeof(ivmvar));
    b = *LISP_PTR(f + sizeof(ivmvar));
    CHKL(b, sizeof(ivmvar));
    d = *LISP_PTR(b);
    f = *LISP_PTR(f);
  } else {

    // a vector: e, f
    fi = (uchar)f;
    nfp = VADDR(zp.hdr.fp)[fi];
    apply_stage(nfp, nn, pfp);
    if (!tail) {
      zp.mem[nfp + FR_PREV] = zp.fp;
      zp.mem[nfp + FR_RET] = VWORD(zp.ipc + 3);
    } else if (zp.fp != nfp) {
      zp.mem[nfp + FR_RET]  = zp.mem[zp.fp + FR_RET];
      zp.mem[nfp + FR_PREV] = zp.mem[zp.fp + FR_PREV];
    }
    call_enter(fi, nfp);
    return 1;
  }

  // the region saved (R's record): to its block, or the record
  fi = (uchar)(id == XY_RCALL ? d : f);
  region_at(d, &base, &sz);
  nfp = VADDR(zp.hdr.fp)[fi];
  rf = recurse_new(base, 1, (uchar)(sz + (b ? base + sz - nfp : 0)), b);
  if (!rf) return 0;
  rf->size = sz;
  rf->region = (uchar)((d & 0xff) + 1);
  rf->owner = region_owner[d & 0xff];
  if (rf->owner) region_io(rf->owner, base, sz, 1);
  else
    for (i = 0; i < sz; i++) rf->data[i] = zp.mem[base + i];

  // the closure's block in (its frame kept), or a fresh one
  if (b) {
    region_io(b, base, sz, 0);
    rf->cfrom = nfp;
    for (i = 0; i < (uchar)(base + sz - nfp); i++)
      rf->data[sz + i] = zp.mem[nfp + i];
  }
  region_set(d & 0xff, b);

  apply_stage(nfp, nn, pfp);
  rf->resume = tail ? xret : zp.ipc + 3;
  rf->fp = zp.fp;
  zp.mem[nfp + FR_RET] = RECURSE_RET;
  call_enter(fi, nfp);
  return 1;
}

#endif // IVM_LISP


// Highest frequency:
//   memcpy  memset   strlen strcmp
//   strncmp snprintf memcmp strchr
//   strcpy  strncpy  strdup memmove
//   strstr  strrchr  strcat strncat
//   strtol  atoi     strnlen

// strcmp (falls into) strncmp (falls into) memcmp
// strchr (falls into) memnchr
// strcpy (falls into) strncpy
// strdup
// strstr (falls into) strnstr
// strrchr
// strcat (falls into) strncat
// atoi strnlen

// Missing: (q)
//   memove  v
//   memset  w
//   strcpy  p
//   strcat  t
//   strchr  r
//   strstr  s - test... 
//   strdup  u
//   atoi    q
//
//   strcmp  $
//   strlen  `
//   strN... ...

// 5 args  - bsearch(key, base, num, size, compare)
// cc65 UI - draw_window(x, y, width, height, title)
//         - draw_sprite(x, y, sprite_id, palette, flip_flags)
//
// - strtoimax_l(nptr, endptr, base, loc) / Complex String Parsers: Some extended localized string parsing functions in POSIX or C23 use 5 to 7 arguments to pass locales and error states.
// - mmap(addr, length, prot, flags, fd, offset) (6 Arguments): A foundational POSIX system call used to map files or devices into memory.
// - sendto(sockfd, buf, len, flags, dest_addr, addrlen) (6 Arguments): The standard network socket function used to send UDP packets.
//
// Just pass a struct... lol

// TODO: rename to 2,3,4? lol
typedef word (*libfun_2)(word acc, word a);
typedef word (*libfun_3)(word acc, word a, word b);
typedef word (*libfun_4)(word acc, word a, word b, word c);


#define LIBRARY

#ifndef LIBRARYY

void*** library[16]= { 0,0,0,0,  0,0,0,0,  0,0,0,0,  0,0,0,0,  };

#else // LIBRARY

void* osfuns_N[]= {
  0,0,0,0,
  0,0,0,0,
  0,0,0,0,
  0,0,0,0,
};
// Just 0-15, no duplications
void** osfuns[]= { osfuns_N, osfuns_N, osfuns_N };


void* fsfuns_N[]= {
  0,0,0,0,
  0,0,0,0,
  0,0,0,0,
  0,0,0,0,
};
// Just 0-15, no duplications
void** fsfuns[]= { fsfuns_N, fsfuns_N, fsfuns_N };

void* winfuns_N[]= {
  0,0,0,0,
  0,0,0,0,
  0,0,0,0,
  0,0,0,0,
};
// Just 0-15, no duplications
void** windowfuns[]= { winfuns_N, winfuns_N, winfuns_N };


// "X<str><14><what>" (3 byte sequence)
// n: isalnum, a: isalpha, c: iscntrl,  d: isidigit
// g: isgraph, l: islower, p: isprint,  .: ispunct
// s: isspace, u: isupper, x: isxdigit, A: isascii
// b: isblank, h: hibit,   ...
int isWHAT(int c, int w) {
  switch(w) {
  // (+ 4 4 3 2) = 13
  case 'n': return isalnum(c);
  case 'a': return isalpha(c);
  case 'c': return iscntrl(c);
  case 'd': return isdigit(c);

  case 'g': return isgraph(c);
  case 'l': return islower(c);
  case 'p': return isprint(c);
  case '.': return ispunct(c);

  case 's': return isspace(c);
  case 'u': return isupper(c);
  case 'x': return isxdigit(c);
  case 'A': return isascii(c);

  case 'b': return isblank(c);
  case 'h': return c & 0x80? 1: 0; // hibit

  default:  return 0;
  }
};


#ifdef __CC65__

  #define BZERO

#else

  // linux
  #define STRNDUP

#endif



#ifndef MEMDUP
  #define MEMDUP

  void* memdup(void* p, word n) {
    char* r= NULL;

    if (!p || !n) return NULL;

    r= calloc(n, 1);
    if (r) memmove(r, p, n);
    return r;
  }

#endif // MEMDUP

#ifndef STRNDUP
  #define STRNDUP

  uchar* strndup(uchar* s, word n) {
    word l = s? strlen((char*)s): 0;
    word z = (n<l? n: l) + 1;

    return memdup(s, z==1? 0: z);
  }

#endif // STRNDUP

// just use mine, lol
void* ivm_bzero(void* p, word n) {
  return memset(p, 0, n);
}

word strprefix(char* a, char* b) {
  word n= 0;

  if (!a || !b) return 0;
  
  while(*a==*b && *a++ && *b++) ++n;
  
  return n;
}
  
uchar* ivm_memmem(uchar* a, uchar* b) {
  assert(!"TODO");
  return NULL;
  (void)a; (void)b;
}

void* strfuns_2[]= {
  ivm_bzero,   0,        strcpy,     strlen,
  strchr,      strrchr,  strstr,     strcmp,
  strcasecmp,  strcpy,   strcat,     strndup,
  strprefix,   isWHAT,   atoi,       0,
};
  
void* strfuns_3[]= {
  memset,      memmove,  strncpy,    0,
  0,           0,        ivm_memmem, strncmp,
  strncasecmp, strncpy,  strncat,    memdup,
  atoi,        strspn,   strcspn,    strpbrk,
};
  
// we dispatch on the NUBMER of ARGUMENTS! (max 32 funs!)
void** strfuns[]= { strfuns_2, strfuns_3, NULL };


void*** library[16]= {
  osfuns,      fsfuns,   windowfuns, strfuns,
  0,           0,        0,          0,
  0,           0,        0,          0,
  0,           0,        0,          0,
};

#endif // LIBRARYY

#if 1

word sys(uchar n, word acc, uchar* ipc) {
  word id = ipc[0];
  char fidx = id & 0x0f;
  char lib_idx = id >> 4;
  void **liblib, **libbase;
  
  if (n > 3) return (word)-1;
  
  liblib = (void*)(library[lib_idx]);
  if (!liblib) return (word)-1;
  
  libbase = (void**)(liblib[n-1]);
  if (!libbase || !libbase[fidx]) return (word)-1;

  switch(n) {
  case 1:  return ((libfun_2)libbase[fidx])(acc, ipc[1]);
  case 2:  return ((libfun_3)libbase[fidx])(acc, ipc[1], ipc[2]);
  case 3:  return ((libfun_4)libbase[fidx])(acc, ipc[1], ipc[2], ipc[3]);
  default: return (word)-1;
  }
}

#else
  
// n is number of args in addition to ACC
word sys(char n, word acc, char* ipc) {
  word id= ipc[0], a= ipc[1], b= ipc[2], c= ipc[3];
  libfun_2* libbase= library[id >> 4][n-1];
  char fidx= id & 0x0f;
  
  // error
  if (!libbase) n= -1;
     
  switch(n) {
  case 1:  return (*(libfun_2)(libbase[fidx])) (acc, a);
  case 2:  return (*(libfun_3)(libbase[fidx])) (acc, a, b);
  case 3:  return (*(libfun_4)(libbase[fidx])) (acc, a, b, c);
  default: return (word)-1;
  }
}

#endif

// No VM: JIT_6502 runs the JIT's code instead (run_loaded_blob), so
// run_ivm is not even there; NOIVM: to see the size difference
// (- 9396 5047) == 4349 bytes for JUST the VM!
#if defined(NOIVM) || defined(JIT_6502)

// the JIT's code still uses it (ivm-jit.c jit_puts)
ivmvar ivm_acc;

#ifdef NOIVM
ivmvar run_ivm(Process *p) {
  return 0;
  (void)p;
}
#endif

#else

#if defined(IVMASM) || defined(FIXED) || defined(JIT)

// Single ZP block for importzp (_name in asm). Process switch = save/restore.

#ifdef __CC65__
#pragma bss-name (push, "ZEROPAGE")
#endif

uchar *ivm_ipc;
uchar  ivm_fp;
ivmvar ivm_acc;
uchar  ivm_op;
uchar *ivm_memlo;
uchar *ivm_memhi;
ivmvar ivm_par;   // ASM stores PAR here before _opvmmul _opbsl ...
uchar *ivm_fptab; // frame_base[v]
word  *ivm_callv; // call vectors (abs on cc65 after relocate)
uchar  ivm_pvec;  // the proxy vector (T uses it; see h.pvec). A plain
                   // small index, same either way: no relocation.

#ifdef __CC65__
#pragma bss-name (pop)
#endif

#ifndef JIT // JIT: from ivm-lib.asm. Its * / % and \ ops: the asm VMs' too
// (_opvmmul _opvmdiv _opvmmod _opbsl)
void opputnum(void) { printf("%u", (unsigned)ivm_acc); }
#endif // !JIT
#endif

#if defined(IVMASM) || defined(FIXED)


// TODO: pivot in-place during loading
uchar slice_lo[256];
uchar slice_hi[256];
static ivmvar *live_mem;
static word live_n;

static void pivot(ivmvar *mem, word n) {
  word i;

  live_mem = mem;
  live_n = n > 256 ? 256 : n;
  for (i = 0; i < live_n; i++) {
    slice_lo[i] = (uchar)(mem[i] & 0xff);
    slice_hi[i] = (uchar)(mem[i] >> 8);
  }
  for (; i < 256; i++)
    slice_lo[i] = slice_hi[i] = 0;
  ivm_memlo = slice_lo;
  ivm_memhi = slice_hi;
}

// TODO: maybe not needed
static void unpivot(void) {
  word i;

  for (i = 0; i < live_n; i++)
    live_mem[i] = (ivmvar)slice_lo[i] | ((ivmvar)slice_hi[i] << 8);
}

// recurse_op/recurse_pop — op_R / return support for the 6502 asm
// interpreters (ivm-vm.asm, ivm-fixed.asm). Same job as op_R and
// recurse_return above, but mem[] here is slice_lo/slice_hi (byte
// planes, live during run_ivm_asm() — see pivot/unpivot) and
// fp/ipc/acc/fptab/callv/pvec are the ivm_* globals, not zp.*.
//
// Share ivm_rframe/recurse_stack with the plain interpreter: never
// both built into the same binary, so there's one real owner either
// way.
//
// recurse_op is JSR'd by op_R with ivm_ipc at its operands (Y folded
// in); it leaves ivm_ipc at what runs next. recurse_pop is JSR'd from
// op_X once it sees FR_RET == RECURSE_RET.

#define SLICE(a)     ((word)slice_lo[a] | ((word)slice_hi[a] << 8))
#define SLICE_SET(a, v) (slice_lo[a] = (uchar)(v), slice_hi[a] = (uchar)((v) >> 8))

void recurse_op(void) {
  uchar fi = ivm_ipc[0] & 0x3f;
  uchar nfp = ivm_fptab[fi];
  uchar pfp = ivm_fptab[ivm_pvec];
  uchar i;
  ivm_rframe *rf;

  // the save
  if (!(ivm_ipc[0] & 0x80)) {
    rf = recurse_new(nfp, ivm_ipc[1], ivm_ipc[2], 0);
    ivm_ipc += 3;
    if (!rf) return;
    for (i = 0; i < rf->size; i++)
      rf->data[i] = SLICE(nfp + i);
    for (i = 0; (uchar)(i + 1) < rf->nn; i++)
      rf->data[rf->size + i] = SLICE(pfp + FR_ACC + 1 + i);
    return;
  }

  // the call
  rf = recurse_stack;
  if (!rf) { printf("\n[IVM] R: call with no save\n"); return; }
  rf->resume = ivm_ipc + 1;
  rf->fp = ivm_fp;

  // the args: the earlier ones from the proxy, ACC last (call_stage);
  // |0x40: in its frame already
  for (i = 0; !(ivm_ipc[0] & 0x40) && (uchar)(i + 1) < rf->nn; i++) {
    slice_lo[nfp + FR_ACC + 1 + i] = slice_lo[pfp + FR_ACC + 1 + i];
    slice_hi[nfp + FR_ACC + 1 + i] = slice_hi[pfp + FR_ACC + 1 + i];
  }
  SLICE_SET(nfp + FR_ACC, ivm_acc);

  // this frame's own return now means "pop and restore", not a
  // bytecode address — see recurse_pop
  SLICE_SET(nfp + FR_RET, RECURSE_RET);

  ivm_fp  = nfp;
  ivm_ipc = (uchar *)(unsigned)ivm_callv[fi];
}

#ifdef IVM_LISP
// closures, as clo_call / region_back above over slice_lo slice_hi
static uchar slice_back(ivm_rframe *rf);
#endif

void recurse_pop(void) {
  ivm_rframe *rf = recurse_stack;
  uchar pfp = ivm_fptab[ivm_pvec];
  uchar i;

  if (!rf) { printf("\n[IVM] R: return with no recurse frame\n"); return; }

#ifdef IVM_LISP
  if (rf->region && slice_back(rf)) ;
  else
#endif
  for (i = 0; i < rf->size; i++)
    SLICE_SET(rf->dest + i, rf->data[i]);
  for (i = 0; (uchar)(i + 1) < rf->nn; i++)
    SLICE_SET(pfp + FR_ACC + 1 + i, rf->data[rf->size + i]);

  ivm_ipc = rf->resume;
  ivm_fp  = rf->fp;

  recurse_stack = rf->prev;
  free(rf);
}

#ifdef IVM_LISP

// CLOSURES (XY_CLOSURE) for the asm VMs: as clo_make / clo_call /
// region_back above, mem[] the slices, the registers the ivm_* globals.
// JSR'd by op_x op_y with ivm_ipc at the id; it leaves ivm_ipc at what
// runs next

// region d's frames: from base, n words
static void slice_at(word d, uchar *base, uchar *n) {
  *base = ivm_fptab[d & 0xff];
  *n = (uchar)(ivm_fptab[d >> 8] - *base);
}

// the region to its block b (out), or from it (in)
static void slice_io(ivmvar b, uchar base, uchar n, uchar out) {
  ivmvar *q = LISP_PTR(b) + 1;
  uchar i;

  for (i = 0; i < n; i++)
    if (out) q[i] = SLICE(base + i);
    else SLICE_SET(base + i, q[i]);
}

static uchar slice_back(ivm_rframe *rf) {
  uchar vf = (uchar)(rf->region - 1), i, n;
  ivmvar cur = region_owner[vf];

  if (cur) {
    slice_io(cur, rf->dest, rf->size, 1);
    n = (uchar)(rf->dest + rf->size - rf->cfrom);
    for (i = 0; rf->cfrom && i < n; i++)
      (LISP_PTR(cur) + 1)[rf->cfrom - rf->dest + i] = rf->data[rf->size + i];
  }
  region_set(vf, rf->owner);
  if (!rf->owner) return 0;
  slice_io(rf->owner, rf->dest, rf->size, 0);
  return 1;
}

void clo_op(void) {
  static uchar xret[] = { 'X' };      // a tail one's resume: return
  uchar id = ivm_ipc[0], fi, nfp, pfp, base, sz, nn, tail, i;
  word n, d;
  ivmvar f, b = 0, c;
  ivm_rframe *rf;

  // x 41 d / x 44 d: (vector block)
  if (id == XY_CLOSURE || id == XY_CLOCOPY) {
    d = SLICE(ivm_ipc[1]);
    ivm_ipc += 2;
    b = id == XY_CLOCOPY ? 0 : region_owner[d & 0xff];
    if (!b) {
      slice_at(d, &base, &sz);
      if (!(b = clo_block(sz))) ivm_nomem("a closure block", ivm_acc, 0);
      *LISP_PTR(b) = d;
      if (id == XY_CLOCOPY) slice_io(b, base, sz, 1);
      else region_set(d & 0xff, b);
    }
    ivm_acc = ivm_cons(ivm_acc, b);       // no room: it stops
    return;
  }

  // y 42 n f / y 43 n d
  n = SLICE(ivm_ipc[1]);
  f = SLICE(ivm_ipc[2]);
  nn = (uchar)(n & 0x7f);
  tail = (uchar)(n & Y_TAIL);
  pfp = ivm_fptab[n >> 8];
  if (id == XY_RCALL) d = f;
  else if (f > CLO_MAXVEC) {
    b = LISP_PTR(f)[1];
    d = *LISP_PTR(b);
    f = *LISP_PTR(f);
  } else {

    // a vector: e, f
    fi = (uchar)f;
    nfp = ivm_fptab[fi];
    for (i = 0; (uchar)(i + 1) < nn; i++)
      SLICE_SET(nfp + FR_ACC + 1 + i, SLICE(pfp + FR_ACC + 1 + i));
    SLICE_SET(nfp + FR_ACC, ivm_acc);
    if (!tail) {
      SLICE_SET(nfp + FR_PREV, ivm_fp);
      SLICE_SET(nfp + FR_RET, (word)(unsigned)(ivm_ipc + 3));
    } else if (ivm_fp != nfp) {
      SLICE_SET(nfp + FR_RET, SLICE(ivm_fp + FR_RET));
      SLICE_SET(nfp + FR_PREV, SLICE(ivm_fp + FR_PREV));
    }
    ivm_fp = nfp;
    ivm_ipc = (uchar *)(unsigned)ivm_callv[fi];
    return;
  }

  // the region saved (R's record): to its block, or the record
  fi = (uchar)(id == XY_RCALL ? d : f);
  slice_at(d, &base, &sz);
  nfp = ivm_fptab[fi];
  rf = recurse_new(base, 1, (uchar)(sz + (b ? base + sz - nfp : 0)), b);
  if (!rf) return;
  rf->size = sz;
  rf->region = (uchar)((d & 0xff) + 1);
  rf->owner = region_owner[d & 0xff];
  if (rf->owner) slice_io(rf->owner, base, sz, 1);
  else
    for (i = 0; i < sz; i++) rf->data[i] = SLICE(base + i);

  // the closure's block in (its frame kept), or a fresh one
  if (b) {
    slice_io(b, base, sz, 0);
    rf->cfrom = nfp;
    for (i = 0; i < (uchar)(base + sz - nfp); i++)
      rf->data[sz + i] = SLICE(nfp + i);
  }
  region_set(d & 0xff, b);

  for (i = 0; (uchar)(i + 1) < nn; i++)
    SLICE_SET(nfp + FR_ACC + 1 + i, SLICE(pfp + FR_ACC + 1 + i));
  SLICE_SET(nfp + FR_ACC, ivm_acc);
  rf->resume = tail ? xret : ivm_ipc + 3;
  rf->fp = ivm_fp;
  SLICE_SET(nfp + FR_RET, RECURSE_RET);
  ivm_fp = nfp;
  ivm_ipc = (uchar *)(unsigned)ivm_callv[fi];
}

#endif // IVM_LISP

extern ivmvar run_ivm_asm(void);


// TODO: add a run_ivm-for-a-while

ivmvar run_ivm(Process *p) {
  word cells;

  cells = p->h.hdr.memsz;
  if (!cells) cells = MAX_SLOTS;

  pivot(p->h.mem, cells);
  ivm_ipc = p->h.ipc;
  ivm_fp  = p->h.fp;
  ivm_acc = p->h.acc;
  ivm_pvec = (uchar)p->h.hdr.pvec;
  ivm_safe = (uchar)(p->h.hdr.flags & BLOB_SAFE);
  ivm_signed = (uchar)(p->h.hdr.flags & BLOB_SIGNED);
  #ifdef IVM_ABS
    // relocated absolute pointers
    ivm_fptab = (uchar *)(unsigned)p->h.hdr.fp;
    ivm_callv = (word *)(unsigned)p->h.hdr.call;
  #else
  {
    uchar *base = (uchar *)p->h.ipc - p->h.hdr.main;
    ivm_fptab = base + p->h.hdr.fp;
    ivm_callv = (word *)(base + p->h.hdr.call);
    // host: callv[] still relative offsets (16-bit); asm is for 6502
  }
  #endif

  ivm_acc = run_ivm_asm();

  p->h.ipc = ivm_ipc;
  p->h.fp  = ivm_fp;
  p->h.acc = ivm_acc;
  // no needed
  unpivot();
  return ivm_acc;
}

#else // !IVMASM




#ifdef IVM_PEVAL
// compile time calls (parse.c): ops left, 0 no limit. Ran out: ends at 0
static long ivm_steps;
#endif

// IVM_OPS (host, ptest-host): ops run, parse.c prints it after a run
#ifdef IVM_OPS
unsigned long ivm_nops;
#endif

// op_bsl_ab: the \ x ops with a slot (vv): ACC = ACC x vv, signed.
//
// Out of run_ivm on purpose. cc65 compiles all of run_ivm worse with
// this block in it (47b9d8f):
// - every op slower: bench-striped-struct +60%, loop-down +37%
// - op_add: pushax, jsr tosaddax, not an inline add
// - not the switch (an if-chain is as slow), not the locals (static too)
// A rare op's big code goes out here; the hot ops stay good.
static void op_bsl_ab(void) {
  int16_t a = (int16_t)zp.acc, b = (int16_t)zp.mem[zp.ipc[1]];
  switch (*zp.ipc) {
  case '<': zp.acc = a < b; break;
  case '>': zp.acc = a > b; break;
  case '}': zp.acc = (ivmvar)(a >> b); break;
  case '/': if (b) zp.acc = (ivmvar)(a / b); break;   // by 0: ACC kept
  case '%': if (b) zp.acc = (ivmvar)(a % b); break;   //   (as / %)
  case '*': zp.acc = (ivmvar)(a * b); break;
  // tagged (n << 1): * / % >>, the result tagged. Signed: BLOB_SIGNED
  case 'x': zp.acc = ivm_signed ? (ivmvar)((a >> 1) * b)
                                : (ivmvar)((zp.acc >> 1) * (ivmvar)b); break;
  case 'd': if (b) zp.acc = ivm_signed ? (ivmvar)(a / b << 1)
                                       : (ivmvar)(zp.acc / (ivmvar)b << 1); break;
  case 'm': if (b) zp.acc = ivm_signed ? (ivmvar)(a % b)
                                       : (ivmvar)(zp.acc % (ivmvar)b); break;
  case ']': zp.acc = ivm_signed ? (ivmvar)(a >> b & ~1)
                                : (ivmvar)(zp.acc >> b & ~1); break;
  }
}

ivmvar run_ivm(Process *p) {
  // - parameter ops use PAR then goto pnext
  // - zero-arg ops goto xnext
  //
  // ZP: memcpy Process head ↔ globals (ivm_hdr, ipc, fp, mem, acc)

  register uchar op; // register => zp on cc65: 2% faster!
  
  register uchar* tpc; // temporary pc (used by ij mn)
  
  // load process head → ZP global
  memcpy(&zp, &p->h, sizeof(zp));
  zp.mem = p->h.mem;   // (host: in the soft heap, not p->mem)
  ivm_safe = (uchar)(p->h.hdr.flags & BLOB_SAFE);
  ivm_signed = (uchar)(p->h.hdr.flags & BLOB_SIGNED);

  #ifdef IVM_ABS
    // pool only used if needed elsewhere
  #else
    g_loaded = (uchar *)p->h.ipc - p->h.hdr.main;
  #endif

  // Unified address space: consts were copied into mem[] by Nevm
  #define PAR (zp.mem[*zp.ipc])

  goto xnext;

  // Eat up one byte parameter from last op
 pnext:
  ++zp.ipc;

  // Next when no parameters
  // TODO: 26 x cmp beq ...
  //         net ++pc lda  jmp cmp/beq
  //   avg (+ 3  8    5    1   (* 13 4)) = 69c
  //   69c dispatch-overhead AT LEAST!

  // TODO: oscar64 gives strange error if this is changed to next!
  //   maybe thinking it's c++? LOL: std::next() ???


 xnext:
#ifdef IVM_PEVAL
  if (ivm_steps && !--ivm_steps) goto done;
#endif

  TRACE(p, zp.ipc);

  op = *zp.ipc++;

  COUNT(op);
#ifdef IVM_OPS
  ivm_nops++;
#endif
  
  // fused load 0..31 — before table (opcode itself is the slot)
  // TODO: maybe faster, but slows everything else down!
  // TODO: make it a label jump after test
  if (op < 32) {
    zp.acc = zp.mem[op];
    goto xnext;
  }

  // Dispatch, one of three:
  //   (default)   switch: cc65 makes a compare cascade (slow for late cases)
  //   USE_LABELS  ivm-jtable.c: goto *vt[op] (gcc/clang; unreliable on cc65)
  //   USE_BTABLE  ivm-btable.c: binary search with plain gotos (any compiler)
  // The label modes need the op labels: ZL(label, c) is "label:" there,
  // "case c:" in the switch.

#if defined(USE_LABELS)
  #include "ivm-jtable.c"
#elif defined(USE_BTABLE)
  #include "ivm-btable.c"
#endif

#if defined(USE_LABELS) || defined(USE_BTABLE)
  #define IVM_GOTO

  #define Z(c)
  #define ZL(label, c) label:
  #define L(label) label:
  

#else

  switch (op) {

  #define Z(c)         case (c):
  #define ZL(label, c) case (c):
  #define L(label)

#endif


ZL(op_sp,  ' ')              goto xnext;

// Quit: TODO: replace by syscall!
ZL(op_q,   'q')              goto done;

// ReturnQ= return 0  X= return acc;  ';'=return RETURN;
ZL(op_Q,   'Q')  zp.acc = 0; goto op_X;
ZL(op_semi,';')
    zp.acc = zp.mem[zp.fp + FR_VAL];
    // fall through
op_X:    Z('X')
    // main returns via X into _start's trailing q (no FP_MAIN test)

    // a real-recursion frame (op_R): its FR_RET means "pop
    // recurse_stack, restore, really return" instead of a bytecode
    // address
    if (zp.mem[zp.fp + FR_RET] == RECURSE_RET) {
      recurse_return();
      goto xnext;
    }

    zp.ipc = VADDR(zp.mem[zp.fp + FR_RET]);
    zp.fp = (uchar)zp.mem[zp.fp + FR_PREV];
    goto xnext;

// Local/parameters access 1..7, 8=last!
L(op_8)  Z('8')  zp.acc = zp.mem[zp.fp + FR_ACC]; goto xnext;
L(op_17) Z('1') Z('2') Z('3') Z('4') Z('5') Z('6') Z('7')
    zp.acc = zp.mem[zp.fp + FR_ACC + (op - '0')];
    goto xnext;

// Math ops
ZL(op_add, '+')  zp.acc += PAR; goto pnext;
ZL(op_sub, '-')  zp.acc -= PAR; goto pnext;
ZL(op_mul, '*')  zp.acc *= PAR; goto pnext;
ZL(op_div, '/')  if (PAR) zp.acc /= PAR; goto pnext;
ZL(op_mod, '%')  if (PAR) zp.acc %= PAR; goto pnext;
ZL(op_and, '&')  zp.acc &= PAR; goto pnext;
ZL(op_or,  '|')  zp.acc |= PAR; goto pnext;
ZL(op_xor, '^')  zp.acc ^= PAR; goto pnext;
ZL(op_shl, '{')  zp.acc <<= PAR; goto pnext;
ZL(op_shr, '}')  zp.acc >>= PAR; goto pnext;
//ZL(op_shlm,'...{')  zp.mem[*zp.ipc] <<= zp.acc; goto pnext;
//ZL(op_shrm,'...}')  zp.mem[*zp.ipc] >>= zp.acc; goto pnext;


// TODO: Global name address lookup (sys registry)

// Memory ops - slots
ZL(op_L,   'L')  zp.acc = PAR;             goto pnext;
ZL(op_S,   'S')  zp.mem[*zp.ipc] = zp.acc; goto pnext;
ZL(op_Z,   'Z')  zp.mem[*zp.ipc] = 0;      goto pnext;
ZL(op_Y,   'Y')  zp.mem[*zp.ipc] = 1;      goto pnext;
ZL(op_addr,'`')  zp.acc = IVM_ADR(zp.mem + *zp.ipc); goto pnext;

// C dest src: mem[dest] = mem[src]; ACC = value  (simple assign without L+S)
ZL(op_C,   'C')  {
                   uchar d = zp.ipc[0], s = zp.ipc[1];
                   zp.acc = zp.mem[d] = zp.mem[s];
                   zp.ipc += 2;
                 }
                 goto xnext;

// Memory ops - word raw using variable
// TODO: consider IVM host car(nil) cdr(nil) and setcar() setcdr()
// @ vv: lisp (-O peephole: car of a slot): nil's cell is fine, 0 too
#ifdef IVM_LISP
ZL(op_at,  '@')  CHKPL(PAR, sizeof(ivmvar)); zp.acc = *LISP_PTR(PAR); goto pnext;
#else
ZL(op_at,  '@')  CHKP(PAR, sizeof(ivmvar)); zp.acc = *IVM_PTR(PAR); goto pnext;
#endif
ZL(op_bang,'!')  CHKP(PAR, sizeof(ivmvar));
  #if defined(GC_STICKY) && defined(GC_ON)
  GC_STORE(PAR, zp.acc);                // the barrier (ivm-gc.c)
  #endif
  *IVM_PTR(PAR) = zp.acc; goto pnext;

#ifdef IVM_LISP

// D vv : acc = CDR(vv)
// d    : acc = CDR(acc)
ZL(op_D,   'D')  if (LISP_NOPTR(PAR)) { zp.acc = 0; goto pnext; }
                 CHKCONS(PAR);
                 CHKPL(PAR + sizeof(ivmvar), sizeof(ivmvar));
                 zp.acc = *LISP_PTR(PAR + sizeof(ivmvar));    goto pnext;
ZL(op_d,   'd')  if (LISP_NOPTR(zp.acc)) { zp.acc = 0; goto xnext; }
                 CHKCONS(zp.acc);
                 CHKPL(zp.acc + sizeof(ivmvar), sizeof(ivmvar));
                 zp.acc = *LISP_PTR(zp.acc + sizeof(ivmvar)); goto xnext;

// LISP OPS
// ========
// #  - fixnumber  : acc & 0b1111 1110 (reset lowest big)
// D  - cdr vv     : acc = RAM[mem[vv]+2]
//
// c  - cons aa    : acc = cons(v, acc) TODO: rcons? (acc, v)
// d  - cdr acc
// g  - consp      : 
// h  - (f)hintern :

// : 'nn - C...R  == acc -> x x x x x x -> acc
// -------------------------------------------
// 1 xxxxxx1  - Cxxx xxxR = 6 car/cdr
// 1 xxxxx1 0 - Cxxx xxR  = 5
// 1 xxxx1 00 - Cxxx xR
// 1 xxx1 000 - Cxxx R
// 1 xx1 0000 - CxxR
// 1 x1 00000 - CxR - redundant but not using vv
// 1 1 000000 - NOP (2 bytes)
//
// The steps run from the top bit down: 0 car, 1 cdr.
// Not a cons on the way: nil.
//   CAR  = 1 0 1 00000 = 0xA0
//   CDR  = 1 1 1 00000 = 0xE0
//   CADR = 1 1 0 1 0000 = 0xD0 (cdr, then car)

// : nn - various ops!
//
// 0 iii ####
//   ===
//   000 - extra ops test typeIF
//       0 = numberPIF oo
//       1 = symbolpIF oo
//       2 = stringpIF oo (not malloc:ed)
//      (3 = otherpIF  oo)
//       
//       4 = length
//       5 = singlep
//       6 = last
//       7 = copy-list

//       8 = nreverse 
//       9 = 
//      10 = member    vv - find acc in vv member-list
//      11 = assoc     vv - find acc in vv assoc-list

//      12 = GC (not common)
//      13 = equal
//      14 = tuple N ...
//      15 = list  N ...

// rcons butlast copy-tree

//   001 - add#(acc)
//   010 - shr#(acc)
//   011 - shl#(acc)
//
//   100 - nth#(acc)
//   101 - nthcdr#(acc)
//   110 - slot-get   :  acc = slot[acc+#];
//   111 - slot-set vv:  slot[ptr+#] = acc;
 

// : nn (: 7# vv) - ivm_colon(). add# (1+ 1-) here: no call
ZL(op_colon,':')
  if ((*zp.ipc & 0xf0) == 0x10) {
    uchar n = *zp.ipc & 0xf;
    zp.acc += n ? n : -1;
    goto pnext;
  }
  zp.acc = ivm_colon(*zp.ipc, zp.acc,
                     (*zp.ipc & 0xf0) == 0x70 ? zp.mem[zp.ipc[1]] : 0);
  #ifdef SOFT_HEAP
    if (ivm_bad) { ivm_bad = 0; goto badptr; }
  #endif
  if ((*zp.ipc & 0xf0) == 0x70) ++zp.ipc;    // slot-set: vv
  goto pnext;

// TODO: make it a cheap bump per fixed page allocator
ZL(op_c,   'c') zp.acc = ivm_cons(PAR, zp.acc); goto pnext;
// acc = rcons(zp.acc, PAR);
// TODO: GC lol

// Fix lisp number ...0 (#TIMED is "x 0 name")
ZL(op_fix,  '#')  zp.acc &= ~1;          goto xnext;

// g oo : jump forward oo if not a cons
ZL(op_g,   'g')  if ((zp.acc & 0b11) != 0b11)
                   zp.ipc += *zp.ipc;      goto pnext;

#endif // IVM_LISP

  
// We use a full 2 byte slot for single byte var, lol
ZL(op_l,   'l')  zp.acc = *(char*)(zp.mem+*zp.ipc); goto pnext;
ZL(op_s,   's')  zp.mem[*zp.ipc] = zp.acc & 0xff;   goto pnext;

#ifndef SOFT_HEAP
ZL(op_r,   'r')  zp.acc = *(uchar*)IVM_PTR(PAR); goto pnext;
ZL(op_w,   'w')  *(uchar*)IVM_PTR(PAR) = zp.acc; goto pnext;
#else
// host: true byte access (the 16-bit store above clobbered the next byte)
ZL(op_r,   'r')  CHKP(PAR, 1); zp.acc = soft_heap[PAR];        goto pnext;
ZL(op_w,   'w')  CHKP(PAR, 1); soft_heap[PAR] = (uchar)zp.acc; goto pnext;
#endif

// string (char) pointer walkers
#ifndef SOFT_HEAP
ZL(op_ri,  '\'') zp.acc = *(uchar*)(PAR++); goto pnext;
ZL(op_wi,  ',' ) *(uchar*)(PAR++) = zp.acc; goto pnext;
#else
ZL(op_ri,  '\'') CHKP(zp.mem[*zp.ipc], 1); zp.acc = soft_heap[zp.mem[*zp.ipc]++];        goto pnext;
ZL(op_wi,  ',' ) CHKP(zp.mem[*zp.ipc], 1); soft_heap[zp.mem[*zp.ipc]++] = (uchar)zp.acc; goto pnext;
#endif

// ( aa ii - word index read
ZL(op_idxl,'(')
    CHKP(PAR + sizeof(ivmvar) * zp.mem[zp.ipc[1]], sizeof(ivmvar));
    zp.acc = IVM_PTR(PAR)[zp.mem[zp.ipc[1]]];
    zp.ipc += 2; goto xnext; // 2 args
// ) aa ii - word index write
ZL(op_idxs,')')
    CHKP(PAR + sizeof(ivmvar) * zp.mem[zp.ipc[1]], sizeof(ivmvar));
    #if defined(GC_STICKY) && defined(GC_ON)
    GC_STORE(PAR + sizeof(ivmvar) * zp.mem[zp.ipc[1]], zp.acc);   // the barrier
    #endif
    IVM_PTR(PAR)[zp.mem[zp.ipc[1]]] = zp.acc;
    zp.ipc += 2; goto xnext; // 2 args

// [ aa ii - byte index read
ZL(op_bidxl,'[')
    CHKP(PAR + zp.mem[zp.ipc[1]], 1);
    zp.acc = ((uchar*)(IVM_PTR(PAR)))[zp.mem[zp.ipc[1]]];
    zp.ipc += 2; goto xnext; // 2 args
// ] aa ii - byte index write
ZL(op_bidxs,']')
    CHKP(PAR + zp.mem[zp.ipc[1]], 1);
    ((uchar*)(IVM_PTR(PAR)))[zp.mem[zp.ipc[1]]] = zp.acc;
    zp.ipc += 2; goto xnext; // 2 args

// a ll ii - striped word index read (an array of structs' field: the lo
// bytes at mem[ll], the hi bytes at mem[ll + 1]); b - the same, write.
// One body: op picks
ZL(op_sidxl,'a')
ZL(op_sidxs,'b') {
    static word i;                     // static: cc65 addresses it directly
    static uchar *h;
    i = zp.mem[zp.ipc[1]];
    CHKP(PAR + i, 1); CHKP(zp.mem[*zp.ipc + 1] + i, 1);
    h = (uchar *)IVM_PTR(zp.mem[*zp.ipc + 1] + i);   // the hi byte
    tpc = (uchar *)IVM_PTR(PAR + i);                 // the lo byte (zp)
    if (op == 'a') zp.acc = *tpc | (*h << 8);
    else { *tpc = (uchar)zp.acc; *h = (uchar)(zp.acc >> 8); }
    zp.ipc += 2; goto xnext; } // 2 args
 
// M: malloc: operand = slot of pointer var; ACC = size in bytes
// TODO: make them word aligned (as numbers),
//   up to programmer / type-system to keep safe
ZL(op_M,   'M') zp.acc = zp.mem[*zp.ipc] = ivm_zalloc(zp.acc); goto pnext;


// m ptr val - memset ACC bytes
// TODO: we need same for Word (?) consider o p operator
ZL(op_m,   'm')
  memset((uchar *)IVM_PTR(PAR), (uchar)zp.mem[zp.ipc[1]], zp.acc);
  zp.ipc += 2; goto xnext;

ZL(op_F,   'F') ivm_free(PAR); zp.mem[*zp.ipc] = 0;            goto pnext;

// TODO: fails on oscar64
#ifndef OSCAR64
ZL(op_I,   'I')  zp.acc = ++zp.mem[*zp.ipc]; goto pnext;
ZL(op_J,   'J')  zp.acc = --zp.mem[*zp.ipc]; goto pnext;
#else
ZL(op_I,   'I')  zp.acc = PAR + 1; PAR = zp.acc; goto pnext;
ZL(op_J,   'J')  zp.acc = PAR - 1; PAR = zp.acc; goto pnext; 
#endif

// Fails on oscar! same for 'I'
// ZL(op_J,   'J')  zp.acc = --zp.mem[*zp.ipc]; goto pnext; 

// byte (char) ++ --: hi byte stays 0
ZL(op_bi,  'i')  zp.acc = (uchar)(PAR + 1); PAR = zp.acc; goto pnext;
ZL(op_bj,  'j')  zp.acc = (uchar)(PAR - 1); PAR = zp.acc; goto pnext;
// word pointer ++ (int*): the target's word size
ZL(op_H,   'H')  zp.acc = PAR + sizeof(ivmvar); PAR = zp.acc; goto pnext;

// (not "acc = (mem[a] += mem[b])": cc65 makes that a pointer on its
// stack, 75 cycles more each, test-loop-for-lt)
ZL(op_U,   'U')  zp.acc = zp.mem[zp.ipc[0]] + zp.mem[zp.ipc[1]];
                 zp.mem[zp.ipc[0]] = zp.acc;
                                zp.ipc += 2; goto xnext; // two args

ZL(op_lt,  '<')  zp.acc = zp.acc < PAR;  goto pnext;

// \ x: extended ops (the table above), signed (the word as 16 bit; arm:
// ivm-jit.c). Not folded at compile
// time (a const is 16 bit: arm would load a negative one zero extended)
ZL(op_bsl, '\\')
  if (*zp.ipc == 'a') {
    if ((int16_t)zp.acc < 0) zp.acc = -zp.acc;
    goto pnext;
  }
  if (*zp.ipc == '-') {
    zp.acc = -zp.acc;
    goto pnext;
  }
  // \. a tagged value: even a number (>> 1; signed: BLOB_SIGNED), odd a
  // string
  if (*zp.ipc == '.') {
    if (zp.acc & 1)
    #ifdef SOFT_HEAP
      printf("%s", (char *)(soft_heap + (unsigned)zp.acc));
    #else
      printf("%s", (char *)(unsigned)zp.acc);
    #endif
    else if (ivm_signed) printf("%d", (int16_t)zp.acc >> 1);
    else                 printf("%u", (unsigned)(zp.acc >> 1));
    goto pnext;
  }
  // \< \> \} \/ \% \* \x \d \m \]: in op_bsl_ab
  op_bsl_ab();
  zp.ipc += 2;
  goto xnext;
ZL(op_eq,  '=')  zp.acc = zp.acc == PAR; goto pnext;
ZL(op_gt,  '>')  zp.acc = zp.acc > PAR;  goto pnext;

ZL(op_0,   '0')  zp.acc = 0;            goto xnext;
ZL(op_9,   '9')  zp.acc = 0xffff;       goto xnext;
ZL(op_not, '?')  zp.acc = !zp.acc;      goto xnext;
ZL(op_bnot,'~')  zp.acc = ~zp.acc;      goto xnext;

ZL(op_K,   'K')  zp.acc = getchar();    goto xnext;
ZL(op_E,   'E')  putchar(zp.acc);       goto xnext;
ZL(op_N,   'N')  putchar('\n');         goto xnext;
ZL(op_P,   'P')
  // TODO: one macro
  #ifdef SOFT_HEAP
    CHKP(zp.acc, 1);
    printf("%s", (char *)(soft_heap + (unsigned)zp.acc));
  #else
    printf("%s", (char *)(unsigned)zp.acc);
  #endif
  goto xnext;
ZL(op_O,   'O')  putchar(*zp.ipc);      goto pnext; // inline char
ZL(op_W,   'W')  printf("%u", PAR);     goto pnext;
ZL(op_dot, '.')  printf("%u", zp.acc);  goto xnext;
ZL(op_str, '"')  while (*zp.ipc) putchar(*zp.ipc++);
                                        goto pnext;


// B oo : back!
// G oo : acc >= (no hibit in X)
// _ oo : forward (unconditionally)
ZL(op_B,   'B')  zp.ipc -= *zp.ipc;        goto pnext;
ZL(op_G,   'G')  if ((int16_t)zp.acc > 0)
ZL(op__,   '_')    zp.ipc += *zp.ipc;      goto pnext;


// -- Loop ops (save 6 bytes per *counting* loop)

// - ivm test.c - 37% faster with FOR-ops
//       (/ 9844950 7211499.0) 37% faster (1.365173870231418)
// - ivm-vm.asm - 18% faster with FOR-ops
//       (/ 2893598 2449567.0) 18% faster (1.1812691794100754)

// A bb ii jj - swap word elements (t = a[i]; a[i] = a[j]; a[j] = t;),
// ACC = old a[i] (the t)
ZL(op_A,   'A') {
    ivmvar *b = IVM_PTR(PAR);
    word i = zp.mem[zp.ipc[1]], j = zp.mem[zp.ipc[2]];
    CHKP(PAR + sizeof(ivmvar) * i, sizeof(ivmvar)); CHKP(PAR + sizeof(ivmvar) * j, sizeof(ivmvar));
    #if defined(GC_STICKY) && defined(GC_ON)
    GC_STORE(PAR + sizeof(ivmvar) * i, b[j]);   // the barrier (ivm-gc.c)
    GC_STORE(PAR + sizeof(ivmvar) * j, b[i]);
    #endif
    zp.acc = b[i]; b[i] = b[j]; b[j] = zp.acc;
    zp.ipc += 3; goto xnext; } // 3 args

// TODO: a "U n" stepper that combines (needs another letter, 'v' is ==):
//     "Uiiss B<back> -> ?<ss><back>    === 5 b -> 3 b !
//     "Uiiss n<back> -> ?<ss><back>"   === 5 b -> 3 b


// loop: FOR i u end   (t: i <= u, u: i < u)
ZL(op_t,   't')  zp.acc = zp.mem[zp.ipc[0]];
                 if (zp.acc <= zp.mem[zp.ipc[1]]) {
                   zp.ipc += 3;               goto xnext; } // 3 args
                 zp.ipc += 2 + zp.ipc[2];     goto pnext; // skip
ZL(op_u,   'u')  zp.acc = zp.mem[zp.ipc[0]];
                 if (zp.acc < zp.mem[zp.ipc[1]]) {
                   zp.ipc += 3;               goto xnext; } // 3 args
                 zp.ipc += 2 + zp.ipc[2];     goto pnext; // skip
// if (a == k): v a #k skip, k an inline byte, the same layout as t / u
// (ACC = mem[a])
ZL(op_v,   'v')  zp.acc = zp.mem[zp.ipc[0]];
                 if (zp.acc == zp.ipc[1]) {
                   zp.ipc += 3;               goto xnext; } // 3 args
                 zp.ipc += 2 + zp.ipc[2];     goto pnext; // skip
// NEXT loop ++ (of a t or a u)
ZL(op_n,   'n')  tpc = zp.ipc - *zp.ipc + 1;
                 TRACE(p, tpc);
                 zp.acc = ++zp.mem[tpc[1]]; 
                 if (tpc[0] == 'u' ? zp.acc >= zp.mem[tpc[2]]
                                   : zp.acc >  zp.mem[tpc[2]])
                   goto pnext;                            // fall out
                 zp.ipc = tpc + 4;            goto xnext; // body
// NEXT loop --
// TODO: fuse into t (u) and n
//ZL(op_m,   'm')  tpc = zp.ipc - *zp.ipc + 1;
//                 zp.acc = --zp.mem[tpc[1]];
//                 if (!zp.acc)                 goto pnext; // done
//                 zp.ipc = tpc + 3;            goto xnext; // back

/*

Your design is remarkably cohesive—every piece solves a specific 6502
and single-pass BNF constraint without adding runtime bloat.

1. Flushing K Blocks Before back Overflows 255

Emitting a K block mid-switch whenever accumulated_bytes + (3 + 2 *
count) > 255 is a great single-pass compiler trick:

• Why it works seamlessly: Because all breaks inside the switch jump
  via J <break_const> (which gets overwritten at } with the final
  end-of-switch relocated address), flushing an intermediate K block
  mid-switch doesn't break control flow at all.

• How fall-through and misses work:
	• If a K block matches, it subtracts its 1-byte back offset
          and jumps backward into the preceding case body.
	• If it misses, it falls through straight into the next batch
          of case bodies—which starts with a G jump over those bodies
          to the next K block. Every single back delta stays strictly
          1 byte (<= 255), even in a 2 KB switch.

2. Using 255 (0xFF) as the Mode Sentinel: Dense Range vs. Sparse Pairs

Using a single byte (low / mode) where 0xFF means "sparse (const,
back) pairs" and any other value (0x00..0xFE) means "dense range
starting at low" unifies both dispatch strategies into one opcode with
zero extra opcode table slots:

• Dense Mode (low != 0xFF, size = 4 + count bytes):

   [OP_K] [low] [count] [break_const] ( [back_0] [back_1] ) ...
   
	• Cost: Only 1 byte per case (half the size of sparse mode!).
	• 6502 execution: Acc - low -> CMP count -> BCS miss -> TAY ->
          LDA (IP),Y gives back in O(1) (~18 cycles)!
	• For our 6502 disassembler (0..31): All 32 cases pack into
          just 36 bytes (4 + 32), fitting effortlessly inside a single
          while loop and dispatching in ~18 cycles instead of 30 if
          checks!

• Sparse Mode (low == 0xFF, size = 4 + 2 * count bytes):

   [OP_K] [0xFF] [count] [break_const] [c0] [back_0] [c1] [back_1] ...

	• Cost: 2 bytes per case, handling arbitrary non-contiguous
          constants (like 0x00, 0x20, 0x40, 0x4C, 0x60, 0x6C in the
          second disassembler switch).

	• 6502 execution: CMP (IP),Y / BEQ match / INY / INY / DEX /
          BNE at 16 cycles per entry.

3. One Tiny Edge Case to Watch (low == 0xFF as a Dense Start)

In practice, a dense range almost never starts at 255 (0xFF) because 255 + count would wrap an 8-bit unsigned byte anyway—so 0xFF is naturally an impossible start value for a multi-element dense range.
Are you going to make OP_K read the switch expression directly from the Accumulator (so switch (expr) just evaluates expr into Acc and jumps to OP_K), or pass a variable slot index?  

*/

// "kase low count back ..." (const implied = low+i!)
// "kase xFF count (const back) ..."
ZL(op_k,   'k')  {
  uchar* base = zp.ipc;

  word low   = *zp.ipc;
  word n     = *++zp.ipc;
    
  if (low != 0xff) {
    // Dense range [low, low + n - 1] => index lookup
    word a  = zp.acc - low ;
    word back;

    if (a >= n) { zp.ipc += n; goto xnext; }

    // in range [low, low+n] index lookup
    back = zp.ipc[a];

    // hole -> fall through!
    if (!back)  { zp.ipc += n; goto xnext; }

    // we got it, go back
    zp.ipc = base - back; goto xnext;

  } else {
    // Sparse: (const back)... => serial scan
    while (n--)
      if (zp.acc == *++zp.ipc) { zp.ipc = base - *++zp.ipc; goto xnext; }
      else zp.ipc++;

    // not found - already at next op!
    goto xnext;
  }
 }

// OS API caller "x <lib:4><fun:4> one" (y, z adds +1 and +1 running)

// library calls (ivm_libv): x id a / y id a b, the last argument in ACC
// x 0 name: #TIMED, nothing here (the JIT on the host sim times it)
// x 1 a: ACC = the clock, in unit a: ms, us (ivm_clock)
// x 2 a: a collection (XY_GC): ACC = the live cells
ZL(op_x,   'x')
                 if (zp.ipc[0] == XY_PTR) {
                   zp.acc = (word)(zp.acc + 2 * zp.mem[zp.ipc[1]]);
                   zp.ipc += 2; goto xnext;
                 }
                 if (zp.ipc[0] == XY_CLOCK) {
                   zp.acc = ivm_clock(zp.ipc[1]);
                   zp.ipc += 2; goto xnext;
                 }
                 if (zp.ipc[0] == XY_GC) {
                   #if defined(GC_ON) && defined(GC_STICKY)
                     // (gc 0): a minor one (a beat: little in flight),
                     // else a major one
                     gc_beat = 1;
                     gc_major = zp.acc != 0;
                     GCTRACE(gr_why = 'b');
                     gc_collect(0, 0);
                     gc_beat = 0;
                     gc_major = 0;
                     zp.acc = gc_nlive;
                   #elif defined(GC_ON) && defined(GC_STATS)
                     gc_collect(0, 0);
                     zp.acc = gc_nlive;
                   #elif defined(GC_ON)
                     gc_collect(0, 0);
                     zp.acc = 0;
                   #else
                     zp.acc = 0;
                   #endif
                   zp.ipc += 2; goto xnext;
                 }
                 #ifdef IVM_LISP
                 if (zp.ipc[0] >= XY_LISP) {
                   if (zp.ipc[0] == XY_CLOSURE || zp.ipc[0] == XY_CLOCOPY)
                     zp.acc = clo_make(zp.ipc[0], zp.mem[zp.ipc[1]], zp.acc);
                   else
                     zp.acc = ivm_lisp(zp.ipc[0], zp.mem[zp.ipc[1]], zp.acc);
                   #ifdef SOFT_HEAP
                     if (ivm_bad) { ivm_bad = 0; goto badptr; }
                   #endif
                   zp.ipc += 2; goto xnext;
                 }
                 #endif
                 if (zp.ipc[0])
                   zp.acc = ivm_lib(IVM_MEM, zp.ipc[0], zp.mem[zp.ipc[1]],
                                    zp.acc, 0);
                 zp.ipc += 2; goto xnext;

ZL(op_y,   'y')
                 #ifdef IVM_LISP
                 if (zp.ipc[0] >= XY_LISP) {          // XY_APPLY XY_RCALL
                   if (!clo_call(zp.ipc[0], zp.mem[zp.ipc[1]], zp.mem[zp.ipc[2]]))
                     #ifdef SOFT_HEAP
                       goto badptr;
                     #else
                       goto xnext;
                     #endif
                   goto xnext;
                 }
                 #endif
                 zp.acc = ivm_lib(IVM_MEM, zp.ipc[0], zp.mem[zp.ipc[1]],
                                  zp.mem[zp.ipc[2]], zp.acc);
                 zp.ipc += 3; goto xnext;

ZL(op_z,   'z')  zp.acc= sys(3, zp.acc, zp.ipc); zp.ipc+= 3; goto xnext;


// V dd ss zz: memmove, ACC = dd.  $ vv: strlen
ZL(op_V,   'V')  zp.acc = zp.mem[zp.ipc[0]];
                 memmove(IVM_MEM + zp.acc, IVM_MEM + zp.mem[zp.ipc[1]],
                         zp.mem[zp.ipc[2]]);
                 zp.ipc += 3; goto xnext;
ZL(op_dollar,'$') zp.acc = (word)strlen((char *)IVM_MEM + zp.mem[*zp.ipc]);
                 goto pnext;


// T nn vec — tailcall.
// Copies the proxy's earlier params into vec's real ones (call_stage).
// Jumps to vec's entry, reusing the current frame.
//
//   nn   parameter count of vec
//   vec  target function's vector
//
// ACC holds the last arg. The proxy vector isn't an operand: see
// call_stage.
//
// Never returns here: falls straight into vec's code.
//
// vec may be the live frame itself (self-tail) — that's the whole
// reason the earlier args were staged on the proxy and not written
// there directly. See recurse_vec in ivm-gen.c.
ZL(op_T,   'T')  {

        uchar nn = zp.ipc[0];
        uchar fi = zp.ipc[1];
        uchar nfp = VADDR(zp.hdr.fp)[fi];

        call_stage(nfp, nn);

        // propagate the return link if vec isn't the live frame
        if (zp.fp != nfp) {
          zp.mem[nfp + FR_RET]  = zp.mem[zp.fp + FR_RET];
          zp.mem[nfp + FR_PREV] = zp.mem[zp.fp + FR_PREV];
        }

        call_enter(fi, nfp);
        goto xnext;
      }

// R vec nn fsz — the save, at "f(" (see call_save in parse.c).
// Pushes vec's frame (fsz words) and the proxy's nn-1 staged args
// (an outer call's, foo(a, foo(b, c))) on recurse_stack.
//
//   vec  the function to be called
//   nn   its parameter count
//   fsz  how much of its frame: header + params + locals/temps live
//        across the call (see emit_recurse_save in ivm-gen.c)
//
// R vec|0x80 — the call, at \v: real recursion, or a nested call.
// Stages the args like T (call_stage, nn from the save's record).
// Calls vec for real: unlike T, this one comes back.
//
// R vec|0xC0 — the call, its args in vec's frame already (a plain
// call's): the save was another function's frame, one vec reaches
// (foo(x, g(y)), g calls foo).
//
// Never returns here directly: falls into vec's code. The real
// return comes back through recurse_return() at op_X, not to the
// next bytecode byte either — see RECURSE_RET.
//
// TODO: vec is a baked-in literal. A function pointer later would
// want it looked up through a couple of tables in memory instead of
// being a compile-time constant — which is pretty much what
// fptab/callv already are; might be enough to reuse as-is.
ZL(op_R,   'R')  {

        uchar fi = zp.ipc[0] & 0x3f;
        uchar nfp = VADDR(zp.hdr.fp)[fi];
        uchar pfp, i;
        ivm_rframe *rf;

        // the save
        if (!(zp.ipc[0] & 0x80)) {
          rf = recurse_new(nfp, zp.ipc[1], zp.ipc[2], 0);
          zp.ipc += 3;
          if (!rf) goto xnext;
          for (i = 0; i < rf->size; i++) rf->data[i] = zp.mem[nfp + i];
          if (rf->nn > 1) {
            pfp = VADDR(zp.hdr.fp)[(uchar)zp.hdr.pvec];
            for (i = 0; (uchar)(i + 1) < rf->nn; i++)
              rf->data[rf->size + i] = zp.mem[pfp + FR_ACC + 1 + i];
          }
          goto xnext;
        }

        // the call
        rf = recurse_stack;
        if (!rf) { printf("\n[IVM] R: call with no save\n"); goto xnext; }
        rf->resume = zp.ipc + 1;   // past vec — not FR_RET; see above
        rf->fp = zp.fp;

        // |0x40: its args are in its frame already (a plain call's)
        if (zp.ipc[0] & 0x40) zp.mem[nfp + FR_ACC] = zp.acc;
        else call_stage(nfp, rf->nn);

        // this frame's own return now means "pop and restore", not a
        // bytecode address — see recurse_return()
        zp.mem[nfp + FR_RET] = RECURSE_RET;

        call_enter(fi, nfp);
        goto xnext;
      }

// e nn pv vslot — APPLY: call the function whose vector is in mem[vslot],
// as T / R call a literal one. The earlier nn-1 args are staged on the
// apply's own proxy frame (vector pv: its frame from fp[], like T's pvec) (the grammar's \l), ACC is the last. Comes back like a
// plain call (JSR): the callee's frame is static, so (as for any plain
// call) not re-entrant: a recursive callee needs the R way.
ZL(op_e,   'e')  {

        uchar nn = zp.ipc[0];
        uchar fi = (uchar)(zp.mem[zp.ipc[2]] & 0x3f);
        uchar nfp = VADDR(zp.hdr.fp)[fi];
        word *callv = (word *)VADDR(zp.hdr.call);

        apply_stage(nfp, nn, VADDR(zp.hdr.fp)[zp.ipc[1]]);
        zp.mem[nfp + FR_PREV] = zp.fp;
        zp.mem[nfp + FR_RET] = VWORD(zp.ipc + 3);
        zp.fp = nfp;
        zp.ipc = VADDR(callv[fi]);
        goto xnext;
      }

// f nn pv vslot — tail APPLY: as e, but like T: no new link, the callee
// returns to our caller.
ZL(op_f,   'f')  {

        uchar nn = zp.ipc[0];
        uchar fi = (uchar)(zp.mem[zp.ipc[2]] & 0x3f);
        uchar nfp = VADDR(zp.hdr.fp)[fi];

        apply_stage(nfp, nn, VADDR(zp.hdr.fp)[zp.ipc[1]]);
        if (zp.fp != nfp) {
          zp.mem[nfp + FR_RET]  = zp.mem[zp.fp + FR_RET];
          zp.mem[nfp + FR_PREV] = zp.mem[zp.fp + FR_PREV];
        }
        call_enter(fi, nfp);
        goto xnext;
      }

ZL(op_DEL,  127) goto xnext;

  #ifndef IVM_GOTO
  default:
  #endif

#ifndef IVM_LISP
L(op_D) L(op_d) L(op_colon) L(op_c) L(op_g) L(op_fix)
#endif
L(op_unk)
L(op_hibit)
    if (op >= 0x80) {
      if (op < 0xc0) {
        if (!zp.acc)
          zp.ipc += op & 0x3f;
        goto xnext;
      }

      // vectorised JSR: 0xC0 + v, or IVM_CALLX v (ivm-walk.c)
      {
        uchar v = op & 0x3f;
        uchar nfp;
        word *callv = (word *)VADDR(zp.hdr.call);

        if (op == IVM_CALLX) v = *zp.ipc++;
        nfp = VADDR(zp.hdr.fp)[v];

        zp.mem[nfp + FR_PREV] = zp.fp;
        zp.mem[nfp + FR_RET] = VWORD(zp.ipc);
        zp.mem[nfp + FR_ACC] = zp.acc;
        zp.fp = nfp;
        zp.ipc = VADDR(callv[v]);
      }
      goto xnext;

    }
    printf("\n[IVM] unknown opcode 0x%02X '%c'\n", op, isprint(op) ? op : 0);

#undef Z

#ifndef IVM_GOTO
  } // switch
#endif

  goto done;   // unknown opcode falls out of the switch

#ifdef SOFT_HEAP
 badptr:
  {
    char why[80];

    // zp.ipc is one past the opcode here (operands not consumed yet)
    snprintf(why, sizeof(why), "op '%c' at blob offset %u: %s",
             isprint(op) ? op : '?', (unsigned)(zp.ipc - 1 - g_loaded),
             ivm_bad_n ? "bad soft-heap access" : "car / cdr of a non-object");
    ivm_panic(p, why, zp.ipc - 1);
  }
  // after the debugger: end the run (fall into done)
#endif

 done:

  // TODO: crashes on linux ./tpi-test-unix when -DUSE_LABELS
  //   ???

  // save ZP global → process head
  memcpy(&p->h, &zp, sizeof(zp));

  return zp.acc;

#undef PAR
}
#endif // !IVMASM

#endif // !IVMSIZE



// Print the stats line, then relocate. img is still blob-relative.
void blob_ready(const char *path, uchar *img) {
  // frames start at the lowest frame base: below it registers + globals
  BlobHeader *h = (BlobHeader *)img;
  word nf = (word)((h->con - h->call) / sizeof(word));
  uchar v = (uchar)h->constidx;

  while (nf--) if (img[h->fp + nf] < v) v = img[h->fp + nf];

  printf("--- ivm %s (%u bytes %u BC %u slots (%u var %u params %u const) %u bytes data) ---\n",
    path, h->len, h->main - h->code, h->memsz,
    v, h->constidx - v, h->memsz - h->constidx, h->data ? h->len - h->data : 0);
  relocate(img);
}

// Load whole IVM image (malloc). Caller frees blob_raw, not the image.
// Image = BlobHeader (magic "IVM\0", len, …) + body; one buffer, no global required.
uchar *blob_raw;     // what load_blob malloc-ed: free() this

uchar *load_blob(const char *path, int *out_len) {
  FILE *f = NULL;
  uchar *img = NULL;
  int n, cap;
  BlobHeader hdr;

  if (out_len) *out_len = 0;

  f = fopen(path, "rb");
  if (!f) {
    printf("cannot open %s\n", path);
    return NULL;
  }

  // read size from header without trusting a fixed MAX
  memset(&hdr, 0, sizeof(hdr));
  if ((int)fread(&hdr, 1, sizeof(hdr), f) != (int)sizeof(hdr)) {
    printf("short header %s\n", path);
    goto err;
  }

  // magic check
  if (hdr.magic[0] != 'I' || hdr.magic[1] != 'V'
    || hdr.magic[2] != 'M' || hdr.magic[3] != 0) {
    printf("load_blob: not an IVM file: %s (%02x%02x%02x%02x)\n",
      path, hdr.magic[0], hdr.magic[1], hdr.magic[2], hdr.magic[3]);
    goto err;
  }

  // constisten? TODO: what is cap?
  cap = (int)hdr.len;
  if (cap < (int)sizeof(BlobHeader)) {
    printf("bad IVM len %s\n", path);
    goto err;
  }

  // SAFE (lisp): a symbol in the data is xxx01, so the data starts at
  // a multiple of 4 (malloc gives any even address on cc65)
  blob_raw = (uchar *)malloc((unsigned)cap + 3);
  if (!blob_raw) {
    printf("malloc %d fail\n", cap);
    goto err;
  }
  img = blob_raw + ((0u - (unsigned)(size_t)(blob_raw + hdr.data)) & 3);
  memcpy(img, &hdr, sizeof(hdr));

  n = (int)fread(img + sizeof(hdr), 1, (unsigned)(cap - (int)sizeof(hdr)), f);
  if (n != cap - (int)sizeof(hdr)) {
    printf("short read %s\n", path);
    goto err;
  }

  if (out_len) *out_len = cap;
  blob_ready(path, img);

err:
  if (f) fclose(f);
    
  return img;
}

char save_blob(const char *path, uchar *img, int len) {
  FILE *f;

  f = fopen(path, "wb");
  if (!f) {
    printf("cannot write %s\n", path);
    return 0;
  }
  if ((int)fwrite(img, 1, (unsigned)len, f) != len) {
    printf("write failed %s\n", path);
    fclose(f);
    return 0;
  }
  fclose(f);
  printf("wrote %s (%d bytes)\n", path, len);
  return 1;
}

#ifdef JIT
#if defined(__SIM6502__) || defined(__SIM65C02__)
  #define JIT_DEFAULT_TARGET "sim6502"
#elif defined(__ATMOS__)
  #define JIT_DEFAULT_TARGET "atmos"
#else
  #define JIT_DEFAULT_TARGET "raw"
#endif

// hdr: 0 none, 1 sim65, 2 oric tap.  zptop: -z mem[] ends below this.
typedef struct { const char *name; uchar hdr; word zptop; word heapend; } JitTarget;

static const JitTarget jit_targets[4] = {
  { "sim6502", 1, 0xFA, 0xF000 },   // sim65: C stack $F000-$FF00 (ivm-lib)
  { "atmos",   2, 0xE2, 0x9800 },   // cc65 atmos ZP is $E2-$FB; HIRES at $9800
  { "raw",     0, 0xFA, 0x9800 },
  { "arm",     0, 0, 0 },           // aarch64 Linux ELF (ivm-lib-arm.asm)
};
#endif

#ifdef HOSTSIM
  #include "ivm-image.c"   // -o: an image for a target
#endif

#ifdef JIT_6502

// ---- -t -z -a -o support -------------------------------------------------
//
// -o image (all at fixed addresses, loads at jit_libbeg):
//   [hdr][ivm-lib: jit_libbeg..a cut[][mem[] image][strings][0 gap][JIT code]
//   -z: [hdr][ivm-lib][strings][0 gap][JIT code][mem[] image: zp copy source]
// Entry is jit_libbeg: the startup parts it needs (bss zeroed, -z copy of
// mem[] to zp), JSR the JIT code (ivmlib_entry), exit (sim65) / RTS (atmos).
// Heap: from the end of the image (page aligned) to the target's heapend.
// - pagealloc bumps up from the bottom
// - malloc bumps down from heapend

static const JitTarget *jit_tg;

static ivmvar *jit_memimg;          // -o: copy of mem[], strings relocated
static uchar  *jit_blob;            // the loaded blob (its real address)
static uchar  *jit_data;            // blob string section
static word    jit_membytes, jit_datalen, jit_imgmem, jit_imgdata;
static word    jit_bss_at, jit_bss_n;    // static arrays (-o / in place)
static uchar  *jit_libbeg;              // the image's lib: a startup part ..
static uchar  *jit_libend;              // .. a cut
static word    jit_libfloor;            // the startup's own call: memset (bss)
static word    jit_imgbytes, jit_imgend;   // mem[] image bytes; image end
static uchar   jit_kkeep;               // consts in mem[] (the code reads one)
static word    jit_cells;               // mem[] cells, consts too

static word    jit_heapend;             // the heap's end (the bss below it)
static word    jit_bss_w;               // the bss's word arrays (the GC's)

// the cut after lib address top (the highest routine called)
static uchar *jit_cut(word top) {
  static uchar *const cut[] = { ivmlib_cut0, ivmlib_cut1, ivmlib_cut2,
    ivmlib_cut3, ivmlib_cut4, ivmlib_cut5, ivmlib_cut6, ivmlib_cut7,
    ivmlib_end };
  uchar k;

  if (top < jit_libfloor) top = jit_libfloor;
  for (k = 0; k < 8 && top >= (word)(unsigned)cut[k]; k++) ;
  return cut[k];
}

// The lib the image has: up to the cut after the last routine the code
// calls (lc_libtop: the JIT notes each JSR into it). Its mem[]: no consts,
// unless the code read one (lc_kread). 1: more than the layout had, so lay
// out and compile again
static uchar jit_lib_more(void) {
  uchar *need = jit_cut(lc_libtop);

  if (lc_kread && !jit_kkeep) { jit_kkeep = 1; return 1; }

  if (need <= jit_libend) return 0;
  jit_libend = need;
  return 1;
}

// IVMLIB_GCPAGES: the bytes of ivm-lib.asm's _ivmlib_gcpages, cleared
// for a new heap: 16 =
// - 3: gcfirst gclast gccur (page numbers)
// - 1: gcnpg, the pages made (its [GC..@42] line)
// - 10: gcohead gcofree gcostart gcobase gcanchor (the objects: words)
// - 2: gcplive, the last collection's live cells (the line's c+1)
// ivm-lib.asm checks it (.assert): change both
#define IVMLIB_GCPAGES 16

// jit_gcroots: the lib's GC (ivm-lib.asm gcroots), a new heap: no pages
// yet, the roots it scans besides the zero page and the stack.
//   mem, memn    mem[] (-z: in the zero page: the lib scans only its
//                own zp, not this)
//   data, datan  the image's data: the atoms
//   arr, top     the static arrays: [arr, top), malloc's first top
//                (its blocks below arr: roots by name, not all)
static word jit_dataw;               // dataw - data: the data's words
static void jit_gcroots(word mem, word memn, word data, word datan,
                        word arr, word top) {
  memset(ivmlib_gcpages, 0, IVMLIB_GCPAGES);
  ivmlib_gcr1 = mem;
  ivmlib_gcr1n = memn;
  ivmlib_gcr2 = datan ? (word)(data + jit_dataw) : data;   // from dataw
  ivmlib_gcr2n = datan ? (word)(datan - jit_dataw) : 0;
  ivmlib_gcr3 = arr;
  ivmlib_gctop = top;
}

// Decide mem_base / out_org (and const view) before ivm_jit(). 0 = error.
static int jit_layout(Process *proc, uchar *base, word *mem_base, word *out_org) {
  BlobHeader *bh = &proc->h.hdr;
  word cells = bh->memsz ? bh->memsz : MAX_SLOTS;
  word i;
  // static arrays: const words from bss_end on (Nevm left them). Not
  // base: on cc65 the header is absolute already, base is 0 there
  word bss_end = (word)((unsigned)jit_blob + bh->len), bss_n = 0, bss_img;
  ivmvar *cm = proc->h.mem + bh->constidx;

  if (bh->constidx != 255) bss_n = bss_size(cm, bss_end);

  if (!jit_target) jit_target = JIT_DEFAULT_TARGET;
  jit_tg = NULL;
  for (i = 0; i < 3; i++)
    if (!strcmp(jit_targets[i].name, jit_target)) jit_tg = &jit_targets[i];
  if (!jit_tg) { printf("%%JIT: unknown target '%s'\n", jit_target); return 0; }
  if (strcmp(jit_target, JIT_DEFAULT_TARGET))
    printf("%%JIT: warning: target %s, but ivm-lib built for %s\n",
      jit_target, JIT_DEFAULT_TARGET);

  // mem[]: the consts are immediates, an image needs none (lc_kcut: unless
  // the code reads one). In process: all, the live mem[]
  #ifndef JIT_INMEM
  if (!jit_outfile) jit_kkeep = 1;
  #endif
  lc_kcut = (uchar)(jit_kkeep || bh->constidx >= cells ? 0xff : bh->constidx);
  jit_cells    = cells;
  jit_membytes = (word)((lc_kcut == 0xff ? cells : lc_kcut) * 2);
  jit_data     = base + bh->data;
  // the strings: from data to the blob's end (cc65: data is absolute)
  jit_datalen  = bh->data ?
    (word)((unsigned)jit_blob + bh->len - (unsigned)jit_data) : 0;
  jit_dataw    = (word)(bh->dataw - bh->data);
  // memory isn't 0 at load (sim65 2.18 fills it, zp too, with $FF): the
  // startup zeroes bss with memset (jit_image: which startup parts)
  jit_libfloor = bss_n ? rule_ref(LIB_MEMSET) : 0;
  if (!jit_libend) jit_libend = jit_cut(0);   // first the smallest lib

  // -z: the mem[] image goes after the code (its size: once compiled)
  jit_imgmem   = (word)(unsigned)jit_libend;
  jit_imgdata  = jit_force_zp ? jit_imgmem : (word)(jit_imgmem + jit_membytes);

  if (jit_force_zp) {
    if (!jit_zp) {
      if (jit_membytes > jit_tg->zptop) {
        printf("%%JIT: -z: mem[] %u bytes does not fit in zp\n", jit_membytes);
        return 0;
      }
      jit_zp = (word)(jit_tg->zptop - jit_membytes);
    }
    // JIT zp: arrayswap $FA/$FB, arrayindexing $FC/$FD, tmp1/tmp2 $FE/$FF
    if (jit_zp + jit_membytes > 0xFA) {
      printf("%%JIT: -z: mem[] $%02X+%u bytes overruns $FA\n", jit_zp, jit_membytes);
      return 0;
    }

    // lib zp: below ivmlib_zplo
    if (jit_zp < ivmlib_zplo) {
      printf("%%JIT: -z: mem[] at $%02X hits the lib's zp (below $%02X)\n",
        jit_zp, ivmlib_zplo);
      return 0;
    }

    *mem_base = jit_zp;
    printf("--- JIT: mem[] in zp $%02X-$%02X ---\n",
      jit_zp, jit_zp + jit_membytes - 1);
  }

#ifndef JIT_INMEM
  if (!jit_outfile) {
    // run in place: live mem[] (or zp copy of it), cc65 heap for 'M', the
    // static arrays page aligned before it
    word n;
    if (bss_n) {
      uchar *b = (uchar *)calloc(1, bss_n + 255);
      if (!b) { printf("%%JIT: static arrays: alloc fail %u\n", bss_n); return 0; }
      bss_move(cm, bss_end, (word)(((unsigned)b + 255) & ~255u));
    }
    n = (word)_heapmaxavail();
    if (n > 512) n -= 256;   // leave some for printf & co
    ivmlib_heap = (word)(unsigned)malloc(n);
    ivmlib_heapend = ivmlib_heap ? (word)((ivmlib_heap + n) & ~1) : 0;
    jit_gcroots(jit_force_zp ? jit_zp : (word)(unsigned)proc->h.mem,
      jit_membytes, (word)(unsigned)jit_data,
      jit_datalen, ivmlib_heapend, ivmlib_heapend);  // static arrays
                                      // (calloc'd): no roots
    // malloc bumps even blocks down from the end, pagealloc whole
    // pages up from here
    ivmlib_heap = (word)((ivmlib_heap + 0xFF) & ~0xFF);
    if (jit_force_zp)
      memcpy((void *)(unsigned)jit_zp, proc->h.mem, jit_membytes);
    else
      *mem_base = (word)(unsigned)proc->h.mem;
    if (jit_org) *out_org = jit_org;
    lc_initmem = 0;           // -rN runs again: _start must init
    return 1;
  }
#endif

  // -o: own copy of mem[]; string consts point into the loaded blob,
  // move them to the strings copy in the image (pool: strings first, 0, ints)
  free(jit_memimg);                          // (an earlier layout's)
  jit_memimg = (ivmvar *)malloc(cells * 2);     // (consts: JIT time)
  if (!jit_memimg) { printf("%%JIT: alloc fail\n"); return 0; }
  memcpy(jit_memimg, proc->h.mem, cells * 2);
  if (bh->constidx != 255)
    for (i = bh->constidx; i < cells && jit_memimg[i]; i++)
      if (jit_memimg[i] < bss_end)               // strings
        jit_memimg[i] += (ivmvar)(jit_imgdata - (word)(unsigned)jit_data);
  lc_constmem = jit_memimg;
  lc_initmem = jit_memimg;    // a fresh load: _start's inits go in here

  // static arrays: page aligned at the top, below the target's heapend:
  // not in the file, zeroed by the startup (ivmlib_init, opmemset)
  bss_img = (word)((jit_tg->heapend - bss_n) & 0xFF00);
  if (bss_n) bss_move(jit_memimg + bh->constidx, bss_end, bss_img);
  jit_bss_at = bss_img; jit_bss_n = bss_n;
  jit_heapend = bss_n ? bss_img : jit_tg->heapend;
  jit_bss_w = (word)(jit_heapend + (bss_n ? bh->bssw - bss_end : 0));
  if (bss_n) {
    ivmlib_bssp = (uchar)(bss_n >> 8);         // startup: memset X, Y
    ivmlib_bssr = (uchar)bss_n;
    opmemset_adr[0] = 0;                        // .. its last page
    opmemset_adr[1] = (uchar)((bss_img + bss_n) >> 8);
  }

  // -z: copied down from the last byte (operands: base - 1; jit_image)
  if (!jit_force_zp) *mem_base = jit_imgmem;
  ivmlib_zpdst = ivmlib_zpcdst = (uchar)(jit_zp - 1);

  *out_org = (word)(jit_imgdata + jit_datalen);
  if (jit_org) {
    if (jit_org < *out_org) {
      printf("%%JIT: -a %04X overlaps ivm-lib/mem/strings, min %04X\n",
        jit_org, *out_org);
      return 0;
    }
    *out_org = jit_org;
  }
  return 1;
}

// The image, once compiled. -z: its mem[] image after the code up to its
// last non-0 byte (init folding left the values), copied to zp at start,
// the rest of mem[] zeroed there; else all. The startup: from the first
// part it needs
static void jit_image(word org, word size) {
  uchar *m = (uchar *)jit_memimg;
  word n = jit_membytes;

  // -z copy: its bytes, from where; zeroed: the rest of the live mem[]
  // (main's frame too: its stores fold into the image, a 0 one is trimmed
  // off here; none: equal)
  if (jit_force_zp) while (n && !m[n - 1]) n--;
  else n = 0;
  jit_imgbytes  = jit_force_zp ? n : jit_membytes;
  ivmlib_zpsrc  = (word)(org + size - 1);
  ivmlib_zplen  = (uchar)n;
  ivmlib_zpcn   = (uchar)n;
  ivmlib_zpclen = jit_force_zp ? (uchar)jit_membytes : 0;
  jit_imgend    = (word)(org + size + n);

  // startup parts
  jit_libbeg = jit_bss_n ? ivmlib_init :
               ivmlib_zpclen > n ? ivmlib_zpclr :
               ivmlib_zplen ? ivmlib_zpinit : ivmlib_start;
}

// Write the -o image. Library vars are patched in place first, so the
// copied library bytes carry them.
static int jit_save(uchar *out, word size, word org) {
  FILE *f;
  word lib = (word)(unsigned)jit_libbeg;
  word end = jit_imgend;                      // first byte after image
  word gap = (word)(org - (jit_imgdata + jit_datalen));
  uchar h[17];
  uchar n = 0;

  ivmlib_entry   = org;
  ivmlib_heap    = (word)((end + 0xFF) & ~0xFF);   // page: no (zp),Y crossing
  ivmlib_heapend = jit_heapend;
  jit_gcroots(jit_force_zp ? jit_zp : jit_imgmem, jit_membytes,
    jit_imgdata, jit_datalen, jit_bss_w, jit_tg->heapend);
  if (ivmlib_heap >= ivmlib_heapend)
    printf("%%JIT: warning: no heap left ($%04X >= $%04X)\n",
      ivmlib_heap, ivmlib_heapend);

  if (jit_tg->hdr == 1) {               // sim65: "sim65" ver cpu sp load reset
    memcpy(h, "sim65", 5);
    h[5]  = 2;
    #ifdef __SIM65C02__
      h[6] = 1;
    #else
      h[6] = 0;
    #endif
    h[7]  = ivmlib_spzp;
    h[8]  = (uchar)lib; h[9]  = (uchar)(lib >> 8);   // load
    h[10] = (uchar)lib; h[11] = (uchar)(lib >> 8);   // reset = its start
    n = 12;
  } else if (jit_tg->hdr == 2) {        // oric tap, machine code, autorun
    h[0] = h[1] = h[2] = 0x16; h[3] = 0x24;
    h[4] = 0; h[5] = 0;
    h[6] = 0x80;                        // machine code
    h[7] = 0xC7;                        // autorun (at start address)
    h[8]  = (uchar)((end - 1) >> 8); h[9]  = (uchar)(end - 1);   // big endian
    h[10] = (uchar)(lib >> 8);       h[11] = (uchar)lib;
    h[12] = 0;
    h[13] = 'I'; h[14] = 'V'; h[15] = 'M'; h[16] = 0;
    n = 17;
  }

  f = fopen(jit_outfile, "wb");
  if (!f) { printf("cannot write %s\n", jit_outfile); return 0; }
  fwrite(h, 1, n, f);
  fwrite(jit_libbeg, 1, (unsigned)(jit_libend - jit_libbeg), f);
  if (!jit_force_zp) fwrite(jit_memimg, 1, jit_membytes, f);
  fwrite(jit_data, 1, jit_datalen, f);
  while (gap--) fputc(0, f);
  fwrite(out, 1, size, f);
  if (jit_force_zp) fwrite(jit_memimg, 1, jit_imgbytes, f);
  fclose(f);

  printf("--- JIT: wrote %s (%s) $%04X-$%04X, code $%04X, heap $%04X-$%04X ---\n",
    jit_outfile, jit_tg->name, lib, end - 1, org, ivmlib_heap, ivmlib_heapend);

  free(jit_memimg); jit_memimg = NULL;
  return 1;
}

#ifdef JIT_INMEM
// Run in place: the -o image after the lib, as 4 segments (mem image,
// strings, gap, JIT code; -z: the mem image last) where they are now;
// ivmlib_load copies them down
// to the image's lib end (ivmlib_dst) and starts it. No buffer (the heap may be full). Never
// returns.
static void jit_load(uchar *out, word size, word org) {
  word end = jit_imgend;
  word gap = (word)(org - (jit_imgdata + jit_datalen));
  uchar k = jit_force_zp ? 0 : 2;              // the mem image: first / last

  ivmlib_seg[k]     = (word)(unsigned)jit_data; ivmlib_seg[k + 1] = jit_datalen;
  ivmlib_seg[k + 2] = 0;                        ivmlib_seg[k + 3] = gap;
  ivmlib_seg[k + 4] = (word)(unsigned)out;      ivmlib_seg[k + 5] = size;
  k = jit_force_zp ? 6 : 0;
  ivmlib_seg[k]     = (word)(unsigned)jit_memimg; ivmlib_seg[k + 1] = jit_imgbytes;

  ivmlib_dst     = jit_imgmem;            // after the image's lib
  ivmlib_run     = (word)(unsigned)jit_libbeg;   // its startup
  ivmlib_entry   = org;
  ivmlib_heap    = (word)((end + 0xFF) & ~0xFF);   // page: no (zp),Y crossing
  ivmlib_heapend = jit_heapend;
  jit_gcroots(jit_force_zp ? jit_zp : jit_imgmem, jit_membytes,
    jit_imgdata, jit_datalen, jit_bss_w, jit_tg->heapend);
  printf("--- JIT: load $%04X-$%04X, code $%04X, heap $%04X-$%04X ---\n",
    jit_imgmem, end - 1, org, ivmlib_heap, ivmlib_heapend);
  printf("\n--- RUN IVM ---\n");
  __asm__ ("jmp %v", ivmlib_load);
}
#endif

word jit_compile(Process* proc) {
  BlobHeader *bh = &proc->h.hdr;

  word code_len;
  uchar ncall = 0;
  word *vec_bc;      // each vector's code offset (ncall of them: heap)
  word *map;
  uchar *out;
  word out_max = 8192;
  word out_org;
  word mem_base = (word)(unsigned)proc->h.mem; // slots already allocated
  word jit_size;
  int i;
  
  uchar *base = NULL;
  uchar *code;
  uchar *frame_base;
  word *callv;

  // TODO: I guess we can Why would this be differnt for CC65?
  #ifdef __CC65__
    base = (uchar *)proc->h.ipc - bh->main;
  #endif

  code = base + bh->code;
  frame_base = base + bh->fp;
  callv = (word *)(base + bh->call);

  code_len = (bh->data > bh->code) ? (bh->data - bh->code) : (bh->len - bh->code);

  // call table size from section gap
  ncall = (uchar)((bh->con - bh->call) / sizeof(word));
  if (ncall > IVM_XVEC) ncall = IVM_XVEC;
  vec_bc = (word *)malloc(ncall ? ncall * sizeof(word) : 1);
  if (!vec_bc) return 0;

  // diagnostic
  #if 0
    printf("--- hdr: call=%u con=%u fp=%u code=%u ncall=%u ---\n",
      (unsigned)bh->call, (unsigned)bh->con, (unsigned)bh->fp,
      (unsigned)bh->code, ncall);
   #endif

  for (i = 0; i < ncall; i++)
    vec_bc[i] = callv[i] - bh->code;

  // the code buffer: what the heap has left (up to 8K), 1K kept for the
  // mem[] image, stdio, the map's names
  map = (word *)calloc(code_len ? code_len : 1, sizeof(word));
  if (map) {
    word n = (word)_heapmaxavail();
    n = n > 1024 + 512 ? (word)(n - 1024) : 512;
    if (out_max > n) out_max = n;
  }
  out = (uchar *)malloc(out_max);
  out_org = (word)(unsigned)out;
  if (!map || !out) {

    printf("--- JIT: alloc fail (map %u, code %u bytes) ---\n",
      (unsigned)(code_len * 2), (unsigned)out_max);
    free(map); free(out); free(vec_bc);
    return 0;

  } else {

    printf("--- JIT: code_len=%u ncall=%u memsz=%u ---\n",
      (unsigned)code_len, ncall, (unsigned)bh->memsz);

    lc_main_bc = (word)(bh->main - bh->code);
    lc_main_at = 0;
    lc_constidx = (uchar)bh->constidx;
    lc_constmem = proc->h.mem;

    // lay out, compile; again if the code calls more of the lib than the
    // image had (only an image has a cut: -o, in place)
    jit_libend = 0;
    jit_kkeep = 0;
    do {
      mem_base = 0;
      if (!jit_layout(proc, base, &mem_base, &out_org)) {
        free(map); free(out); free(vec_bc);
        return 0;
      }
      printf("--- JIT: mem[] at $%04X ---\n", mem_base);

      lc_signed = (uchar)(proc->h.hdr.flags & BLOB_SIGNED);
      jit_size = ivm_jit(code, code_len, out, out_max, map, code_len,
        mem_base, out_org, vec_bc, frame_base, ncall, (uchar)bh->pvec);
    #ifndef JIT_INMEM
      if (!jit_outfile) break;
    #endif
    } while (jit_size && jit_lib_more());

    if (jit_size) {

      // main address was noted during codegen
      if (lc_main_at && lc_jmp_at + 1 < jit_size) {
        word main_addr = (word)(out_org + lc_main_at);
        out[lc_jmp_at]     = (uchar)(main_addr & 0xff);
        out[lc_jmp_at + 1] = (uchar)(main_addr >> 8);
        printf("--- entry -> main at 0x%04X ---\n", main_addr);
      }

    #ifdef VERBOSE
      // hexdump
      printf("--- HEXDUMP (%u bytes) ---\n", (unsigned)jit_size);
      {
        word k;
        for (k = 0; k < jit_size; k++) {
          if ((k & 15) == 0) printf("%04X  ", (unsigned)(out_org + k));
          printf("%02X ", out[k]);
          if ((k & 15) == 15 || k + 1 == jit_size) printf("\n");
        }
      }

      // disasm
      printf("--- DISASM ---\n");
      disasm((char *)out, (char *)(out + jit_size), 2);
    #endif VERBOSE
      
      printf("\n--- JIT: emitted %u bytes (BC: %u) of 6502 at org 0x%04X ---\n\n",
        jit_size, code_len, out_org);

      // the image's ends, its startup
    #ifndef JIT_INMEM
      if (jit_outfile)
    #endif
      jit_image(out_org, jit_size);

    #ifdef MEMMAP
      // the -o / in place (sim65) image: always there with JIT_INMEM (-j
      // too), else only with -o
      #ifdef JIT_INMEM
      if (1) {
      #else
      if (jit_outfile) {
      #endif
        word heap = (word)((jit_imgend + 0xFF) & ~0xFF);
        mm_area(MM_SLOTS, mem_base, jit_membytes);
        mm_area(MM_LIB, (word)(unsigned)jit_libbeg,
                (word)(jit_libend - jit_libbeg));
        if (jit_force_zp)                       // -z: the zp copy's source
          mm_area(MM_IMG, (word)(jit_imgend - jit_imgbytes), jit_imgbytes);
        mm_area(MM_DATA, jit_imgdata, jit_datalen);
        mm_area(MM_BSS, jit_bss_at, jit_bss_n);
        mm_area(MM_CODE, out_org, jit_size);
        mm_area(MM_HEAP, heap, (word)(jit_heapend - heap));
        mm_print((uchar)jit_cells);
      }
    #endif
      if (jit_outfile) jit_save(out, jit_size, out_org);
    #ifdef JIT_INMEM
      else if (runs) jit_load(out, jit_size, out_org);   // -j: just JIT
    #endif

      // keep generated code buffer; return its address as entry
      free(map); free(vec_bc);
      return (word)(unsigned)out;

    } else {

      printf("--- JIT: compilation failed ---\n");
      free(map);
      free(out);
      free(vec_bc);
      return 0;

    }
  }
}
#endif // JIT


static int run_loaded_blob(uchar *img, int len) {
  static word ret; // static so can access in 6502 asm
  static word addr;
  #ifdef JIT_6502
    static word heap0;
  #endif
  Process *proc;

  #ifdef HOSTSIM
    // host: JIT + run in cpu6502.c (sim_run_blob in ivm-jit.c). img is still
    // blob-relative here: relocate() only patches on 6502 (IVM_ABS)
    // -o: an image for the target (ivm-image.c), not run here
    if (jit_outfile) {
      printf("--- JIT compiling IVM (blob %d) for %s ---\n", len,
        jit_target ? jit_target : "sim6502");
      return host_image(img, jit_target, (uchar)jit_force_zp, (uchar)jit_zp,
                        jit_org, jit_outfile) ? 0 : 1;
    }
    printf("--- JIT (SIM) compiling IVM (blob %d) ---\n", len);
    while (runs) {
      runs--;
      ret = sim_run_blob(img, (uchar)jit_force_zp, (uchar)jit_zp, jit_org);
      printf("acc = %u\n", ret);
    }
    return 0;
  #endif

  proc = Nevm(img);
  if (!proc) return -1;

  #ifdef JIT_6502
    printf("--- JIT compiling IVM (blob %d) ---\n", len);
    jit_blob = img;
    addr = jit_compile(proc);
    if (!addr) return -1;
    printf("--- JIT: entry at $%04X ---\n", (unsigned)addr);
    heap0 = ivmlib_heap;  // -rN: every run gets the heap from the start
  #else
  {
    #ifdef IVM_ABS
      unsigned code = proc->h.hdr.code;   // relocated: absolute
    #else
      unsigned code = (unsigned)(size_t)(img + proc->h.hdr.code);
    #endif
    printf("--- code at $%04X mem[] at $%04X ---\n",
      code, (unsigned)(size_t)proc->h.mem);
  }
  #endif

  while (runs) {
    runs--;
    printf("\n--- RUN IVM (blob %d) ---\n", len);

  #ifdef JIT_6502
      // NOTE: mem[] is not reset between runs
      ivmlib_heap = heap0;
      // call the generated 6502 code at addr (JMP + vector table)
      // result returns in A/X (cc65 ACC style)
    __asm__ ("lda %v", addr);
    __asm__ ("ldx %v+1", addr);
    __asm__ ("jsr callax");
    __asm__ ("sta %v", ret);
    __asm__ ("stx %v+1", ret);
  #else
    ret = run_ivm(proc);
    #ifdef GC_VERBOSE
      gc_summary();                       // the GC's share of the run
    #endif
  #endif

    printf("\n--- END ---\n");
    printf("acc = %u\n\n", ret);

  #ifndef JIT_6502
    if (runs) {          // fresh mem[] for the next run
      free(proc);
      if (!(proc = Nevm(img))) return -1;
    }
  #endif
  }

  free(proc);

  return ret;
  (void)addr;
}

int run_file(char* filename) {
  int len;
  int r;
#ifdef OSCAR64
  // oscar64's emulator can't open files: the blob is built in
  static uchar img[] = {
    #embed "oscar.ivm"
  };
  len = sizeof(img);
  blob_ready(filename, img);
#else
  uchar *img= load_blob(filename, &len);
  
  if (!img) return -1;
  TIMING_SKIP("load", tclk);
#endif
    
#ifdef MEMMAP
  mm_ivm = filename;
#endif
#ifdef HOSTSIM
  arm_ivm = filename;                   // -tarm: its NAME.sym (types)
#endif
  r = run_loaded_blob(img, len);
  TIMING_TOTAL();
#ifndef OSCAR64
  free(blob_raw);
#endif

  #ifdef COUNTOPS
    printf("countops: %ld\n", countops);
    REPORT_COUNTS();
    return 1;
  #endif

  return r;
}


#ifndef MAIN

static const char usage[] =
  "Usage: ivm [options] file.ivm\n"
  " -rN     run N times, decimal (default 1, -r0: load only)\n"
#ifdef JIT
  " -j      JIT only, don't run (same as -r0)\n"
  " -z[XX]  mem in zero page (default below $FE, or start $XX)\n"
  " -aXXXX  code at hex address XXXX (implies -r0)\n"
  " -oFILE  save image to FILE (implies -r0)\n"
  " -tNAME  target: sim6502 atmos raw arm\n"
#endif
#ifdef HOSTSIM
  " -Or[N]  arm: the hottest slots in registers (N of them, default 16)\n"
  " -Oz     arm: the smallest: no output buffer, no cons inline\n"
  " -Ob     arm: the output buffer (the default; after -Oz: on again)\n"
  " -G      arm: the GC's summary at exit (a program that conses)\n"
  " -Cb     arm: cons by a bump, no GC (what cons costs; no closures)\n"
  " -Ci[N]  arm: cons inline where a site's weight is N up (20; 0 all)\n"
  " -Co     arm: cons by the lib's _opcons (no inline, x27 x28 slots)\n"
#endif
#ifdef HOST
  " -T      CPU us per stage, and the compile total (or env TIMING)\n"
#endif
  ;

#ifdef OSCAR64
int main(void) {
  int argc = 2;
  const char *av[] = {"ivm", #FILENAME, NULL}; // #embed'ed in run_file
  const char **argv = av;
#else
int main(int argc, char** argv) {
#endif
  char *s, *file = NULL;

  // NULL: 00 00 at $00-$01, a NULL pointer reads 0 (as the JIT's
  // images do: ivm-lib.asm _ivmlib_start). 6502 builds only. cc65:
  // $02-$03 too, nil's cdr (sim6502.cfg: its zp from $05). $04:
  // ivm-lib.asm's zp04, its low byte always 0 (cons, the print loop:
  // (zp04),Y); sim65 doesn't zero what it doesn't load
#if defined(__CC65__) || defined(OSCAR64)
  *(uchar *)0 = 0;
  *(uchar *)1 = 0;
#endif
#ifdef __CC65__
  *(uchar *)2 = 0;
  *(uchar *)3 = 0;
  *(uchar *)4 = 0;
#endif

  printf("ivm started.. doing args..\n");

  // options before or after the file
  while (--argc > 0 && (s = (char *)*++argv) != NULL)
    if (*s != '-') file = s;
    else switch (s[1]) {
    case 'r': runs = (word)strtoul(s + 2, NULL, 10); break;
    #ifdef JIT
      case 'j': runs = 0; break;
      case 'z': jit_force_zp = 1; jit_zp = (word)strtoul(s + 2, NULL, 16); break;
      case 'a': jit_org = (word)strtoul(s + 2, NULL, 16); break;
      case 'o': jit_outfile = s + 2; break;
      case 't': jit_target = s + 2; break;
    #endif
    #ifdef HOST
      case 'T': timing_on = 1; break;     // CPU us per stage
    #endif
    #ifdef HOSTSIM
      case 'O': if (s[2] == 'r')                  // -tarm: slots in registers
                  arm_nregs = s[3] ? atoi(s + 3) : ARM_NREG;
                else if (s[2] == 'z') arm_outbuf = arm_consi = 0;  // smallest
                else if (s[2] == 'b') arm_outbuf = 1;   // the output buffer
                else goto xusage;
                break;
      case 'G': arm_gcsum = 1; break;             // -tarm: the GC's summary
      case 'C': if (s[2] == 'b') arm_consb = 1;   // -tarm: cons by a bump
                else if (s[2] == 'i') {               // -tarm: inline from
                  arm_consi = 1;                      //   weight N (0: all)
                  arm_consw = atof(s + 3);
                } else if (s[2] == 'o') arm_consi = 0;  // -tarm: _opcons
                else goto xusage;
                break;
    #endif
    default: goto xusage;
    }

  printf("ivm args done\n");
  TIMING_INIT();

  #ifdef JIT_6502
    // code built for another address/file can't run here
    if (jit_org || jit_outfile) runs = 0;
  #endif

  if (file) return run_file(file);
 xusage:

  printf("%s", usage);

  return 1;
  (void)argc;
}
#endif // MAIN
