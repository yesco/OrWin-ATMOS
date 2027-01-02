# MeteoriC-65 C / Lisp / SQL / Haskell Manual

<!-- toc -->

- [Introduction](#introduction)
  - [Context and features](#context-and-features)
  - [Goals](#goals)
  - [Non-goals](#non-goals)
- [What MeteoriC-65 supports](#what-meteoric-65-supports)
- [The compiler](#the-compiler)
- [Program structure](#program-structure)
  - [Preprocessor](#preprocessor)
- [Types](#types)
- [Variables and declarations](#variables-and-declarations)
- [Expressions](#expressions)
  - [Operators](#operators)
  - [Precedence: left to right, never "up"](#precedence-left-to-right-never-up)
  - [Assignment forms](#assignment-forms)
- [Statements](#statements)
- [Functions](#functions)
  - [Recursion](#recursion)
- [Arrays](#arrays)
- [Pointers and strings](#pointers-and-strings)
- [Structs](#structs)
  - [Definition and variables](#definition-and-variables)
  - [Fields](#fields)
  - [Arrays of structs](#arrays-of-structs)
  - [`__striped` and `-S`](#__striped-and--s)
- [Input and output](#input-and-output)
- [Errors](#errors)
- [Efficiency](#efficiency)
  - [Increment, assign](#increment-assign)
  - [Multiply, divide](#multiply-divide)
  - [Arrays, pointers, structs (reads; writes cost about the same)](#arrays-pointers-structs-reads-writes-cost-about-the-same)
  - [Branches](#branches)
  - [Loops](#loops)
  - [Loop forms, measured (test-loop-*.c)](#loop-forms-measured-test-loop-c)
  - [memset loops](#memset-loops)
  - [Calls](#calls)
  - [Leaf functions](#leaf-functions)
  - [Recursion (op `R`)](#recursion-op-r)
  - [Tail calls](#tail-calls)
- [Binary size: the runtime library](#binary-size-the-runtime-library)
  - [What a feature costs](#what-a-feature-costs)
  - [Tips](#tips)
- [Pascal (`p.bnf`)](#pascal-pbnf)
  - [A program](#a-program)
  - [Types](#types-1)
  - [Statements and expressions](#statements-and-expressions)
  - [Silent differences to Pascal](#silent-differences-to-pascal)
  - [Errors](#errors-1)
  - [Pascal forms, A to Z](#pascal-forms-a-to-z)
  - [Pascal: what is done, what is not](#pascal-what-is-done-what-is-not)
- [Lisp (`l.bnf`)](#lisp-lbnf)
  - ["The Lisp Dialect" by Gemini](#the-lisp-dialect-by-gemini)
  - [A program](#a-program-1)
  - [Values and types](#values-and-types)
  - [Control](#control)
  - [Variables, assignment](#variables-assignment)
  - [Functions](#functions-1)
  - [Functions as values](#functions-as-values)
  - [Lists](#lists)
  - [Memory, input, output](#memory-input-output)
  - [Silent differences to Common Lisp](#silent-differences-to-common-lisp)
  - [SAFE: tagged values (`-DSAFE`)](#safe-tagged-values--dsafe)
  - [Errors](#errors-2)
  - [GC: garbage collection](#gc-garbage-collection)
  - [Performance: MeteoriC vs SBCL and ECL](#performance-meteoric-vs-sbcl-and-ecl)
  - [All forms, A to Z](#all-forms-a-to-z)
- [SQL (`sql.bnf`)](#sql-sqlbnf)
  - [Overview](#overview)
  - [A program](#a-program-2)
  - [FROM sources](#from-sources)
  - [SELECT list](#select-list)
  - [WHERE](#where)
  - [Full table aggregates](#full-table-aggregates)
  - [Expressions](#expressions-1)
  - [PREPARE / EXECUTE](#prepare--execute)
  - [.timer on](#timer-on)
  - [EXISTS and IN subqueries](#exists-and-in-subqueries)
  - [Values and tagging](#values-and-tagging)
  - [How a query is compiled](#how-a-query-is-compiled)
  - [Limits and silent differences](#limits-and-silent-differences)
  - [Running](#running)
  - [SQL: what is done, what is not](#sql-what-is-done-what-is-not)
- [Haskell (`hs.bnf`)](#haskell-hsbnf)
  - [Overview](#overview-1)
  - [A program](#a-program-3)
  - [Layout](#layout)
  - [Functions and calls](#functions-and-calls)
  - [Expressions](#expressions-2)
  - [Lists and case](#lists-and-case)
  - [Input and output](#input-and-output-1)
  - [How it is compiled](#how-it-is-compiled)
  - [Limits and silent differences](#limits-and-silent-differences-1)
  - [Running](#running-1)
  - [Haskell: what is done, what is not](#haskell-what-is-done-what-is-not)
- [Optimizations](#optimizations)
  - [ARM register allocation (`-Or`, ptest's `arm-Or`)](#arm-register-allocation--or-ptests-arm-or)
  - [ARM GC summary (`-G`)](#arm-gc-summary--g)
  - [Unused functions optimizations (`gen_drop_unused`, under `-O`)](#unused-functions-optimizations-gen_drop_unused-under--o)
- [Deviations from standard C](#deviations-from-standard-c)
- [Not supported: a summary](#not-supported-a-summary)

<!-- /toc -->

## Introduction

MeteoriC-65 is, at its core, a generic BNF syntax-driven
interpreter-compiler: it interprets a BNF grammar against a source
file, and the grammar's rules emit portable bytecode (`.ivm`) as they
match. The language is whatever the grammar describes:

- `c.bnf`: a limited, but growing, subset of C (most of this manual)
- `l.bnf`: a small, statically typed Lisp (see [Lisp](#lisp-lbnf))
- `p.bnf`: a small Pascal (see [Pascal](#pascal-pbnf))
- `b.bnf`: a small BCPL (TODO: document)
- `sql.bnf`: a tiny single-table CSV / generate_series SQL compiler (see [SQL](#sql-sqlbnf))


It is part of the OrWin-ATMOS project, where it's used to run several
cooperative programs at the same time on a virtual machine (VM). This
is similar to the `UCSD-Pascal` system, however creating smaller
bytecode programs, and with a faster virtual machine that interprets
them. It mainly focusses on a small virtual machine (IVM) for the 6502
(sim65, Oric Atmos): a bytecode VM and a 6502 JIT generating native
code rivalling `oscar64`, and leaving `cc65` in the dust. However, the
C language is not complete, it has many limitations, and some features
may never be supported. Like `oscar64` it rejects standard ABI, as for
6502 that doesn't make sense anyway, and performs some partial
evaulation (function folding), and call-stack analysis.  In addition
it also generates native `arm64` binaries that often beat `clang -O2`
both in size and speed! The VM is small enough to run on the 6502
itself, however it's growing... Limited variants of the compiler can
be run on 6502 but it's severly memory-limited.

Currently, it probably generates the smallest binaries for simple
programs, with minimal overhead. The code generated for the supported
C-subset is more efficient than `CC65` nearing `oscar64` in
performance. It performs limited peep-hole optimizations on byte-code
and has optimized fused operators for fast loops. The JIT outputs
variants that optimizes the generated 6502 code both in size and
speed.

The way it functions: `parse` with the grammar `c.bnf` turns a C file
into an `.ivm` bytecode image. The design, from the `parse.c` header:
a tiny declarative grammar both *recognises* the source and *emits*
the bytecode in the same rules, matched by an iterative backtracking
engine. It's written iteratively, thus isn't a call-recursive descent
parser implementation: it interprets the BNF rules. It could be said
to be "a direct descendant of META II, or TMG": no AST, no separate
IR, no register allocator, just "match this pattern, drop these
bytes". The grammar *is* the compiler: a new idiom (a loop form, a
fused op) is one more line in `c.bnf`, a new language is one more
`.bnf` file. The bytecode does not depend on the language: a `.ivm`
from C, Lisp or Pascal runs on the same backends.

The bytecode (`ivm.c`, `ivm-vm.md` implementation notes) is for an
ACCumulator machine with ASCII readable opcodes (`L` load, `S` store,
`+`, `I` increment, ...), a register for every variable (up to 254
slots: globals, frames, constants), a static compressed stack (FORTRAN
style: each function's frame is fixed memory, frames of functions
never active together share it), call vectors, and loop ops for the
improving interpretation speed and minimizing code of/for common
counting loops.

| backend     | what                                | command               |
| ----------- | ----------------------------------- | --------------------- |
| `ivm`       | the VM in C (cc65 build, sim65)     | `./ivm prog`          |
| `ivm-asm`   | the VM in 6502 assembler            | `./ivm-asm prog`      |
| `ivm-jit`   | a 6502 JIT: bytecode to native code | `./ivm-jit prog [-z]` |
| `jit`       | gen native code and run on a 6502   | `./jit prog ...       |
| `jit-arm`   | gen native arm64 code and run       | `./jit-arm prog ...   |
| `ivm-count` | virtual machine with "profiling"    | `./ivm-count prog ... |
| `ivm-trace` | virtual machine with tracing of ops | `./ivm-trace prog ... |

The same `.ivm` file runs on all of them. The JIT variants generate
actual binary 6502 machine code that is executed directly, it is saved
as a stand-alone program, effectively making it a native
compiler. It's now, working for generating `.sim`-files for `sim65`,
and `.tap`-files for `ORIC ATMOS`, as well as have `arm64` native
compilation.  A live script `./oric -live test-byte-sieve-array.c` to
be compiled and run interactively from the unix terminal. This relies
on an installation of the `Phosphoric` excellent emulator. The code
can be patched (question is asked), to allow it to take live user
input; both CTRL and FUNC input (using ALT) works directly.


### Context and features

- The compiler either runs on the host (gcc / clang), or on the 6502
  (compiled by `cc65`). 
- Small: the cc65 build of `parse` is about 38 KB; programs are bytecode
  (a statement is a few bytes), the JIT makes 6502 code at load.
- Several Errors are reported and skipped, for the whole file in one run.
- Actual execution speed comes from the specialized optimizing
  grammar: common idioms (counting loops, `memset` loops, `x++`,
  compare-and-branch, array indexing, struct fields) have their own
  ops; the JIT turns them into tight 6502 code (`LDY i / LDA a,Y`).


### Goals

- Small code first (the compiler, the VM, the programs), then speed.
- Multi-language compilatio: Rules, templates, the grammar (data) rather than C code.
- A useful C subset for small 6502 programs: unsigned ints, chars, arrays,
  pointers, structs, functions, the usual statements.
- Standard compliant as much as possible. Restricted to be safe.
- Recursion is possibly, and (self) Tail-recursion optimization is guaranteed,
- Errors, not silent surprises: what does not compile is reported.
- Simple optimizations as early as possible. Get's you far!


### Non-goals

- NO: Full ANSI C, or compiling existing C programs unchanged.
- NO: Dynamic call stack. Recursion works, but by copying a frame out to the
  heap ([Recursion](#recursion)): slow, not reentrant.
- NO: `long` (accepted, a word: a warning), floating point, signed arithmetic.
- NO: Full standard library.
- NO: Classic optimizing compiler (AST, IR, register allocation).

It is not a complete C compiler: a statement that matches no rule is
reported as an error (file, line, a caret), parsing goes on with the
next statement, and no `.ivm` is written. So most things that are not
supported simply do not compile. The dangerous cases are the few that
compile but do something other than C would: they are marked **NOTE
(silent)** below. In general it is intended that they would be
detected and disallowed/give error. Report any differences of
incorrect code execution.

This manual describes the language from a programmer's view: what
works, what does not (but that with a rewrite can can work), and what
is cheap or expensive on each backend. Every example is checked by a
file in [`Tests/Compiler/`](Tests/Compiler/) (`man-*.c`, run
[`./run.sh`](Tests/Compiler/run.sh) there): what works compiles and
gives what gcc gives, what does not is a reported error.

---


## What MeteoriC-65 supports

The C subset at a glance (the Lisp: [Lisp](#lisp-lbnf)).

| area         |                                                                                                                                                                                              |
| ------------ | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| types        | `word` `unsigned int` (16 bit), `char` `unsigned char` (8 bit), `void`, pointers, `struct`, for convenience `int` `short` `unsigned` `signed` but comparisions may not agree, TODO: warnings |
| declarations | globals, locals, several per line, initializers, `const`, `static`, `register`                                                                                                               |
| expressions  | `+ - * / % & ^ \|` `<< >>`, compares (as values too), `!` `&&` `\|\|` `?:`, casts, calls anywhere, `sizeof`, negative literals                                                               |
| assignment   | `=` `+=` `-=` `*=` `/=` `%=` `&=` `\|=` `^=` `<<=` `>>=` `++` `--`                                                                                                                           |
| statements   | `if` / `else`, `while`, `for` (up, down, `<` `<=`, `++i` `i += n` steps, parts left out), `break` `continue`, blocks, `return`                                                               |
| functions    | parameters (`int a[]` is `int *a`), `int` / `char` / pointer results, calls in expressions and as arguments                                                                                  |
| arrays       | `char` and `int` arrays, initializers (`{...}`, `"..."`, size from the initializer), `sizeof`, any index expression                                                                          |
| pointers     | `char*` `word*` `struct *` `int*` `*p` `*p++` `p[i]` `p++` `p += n`, strings, `malloc` / `free` / `memset`                                                                                   |
| structs      | fields `s.f` `p->f`, initializers, pointers, chains (`a.next->v`, `ps[i]->x`, `mk()->x`), arrays of pointers, arrays of structs (SoA, `__striped`)                                           |
| output       | `printf` (text, one number, a string), `putchar` `puts` `fputs` `getchar` `putz` `putn`                                                                                                      |
| preprocessor | `#define` (numbers, strings), simple: `#ifdef` `#ifndef` `#if` `#else` `#endif`, `__MC65__`                                                                                                  |
| tools        | error recovery, `-O` (packing, peephole), `-S` (striping), `-v` (bytecode per statement)                                                                                                     |

---



## The compiler

On host (does "more" optimizations, and more verbose output):

    ./pc prog          builds parse.x and runs parse.x
                       `(clang -DRUN -DVERBOSE -DSYMS)` and runs
                       `parse.x -O -v c.bnf prog.c`

    parse.x [-v ...] [-O] [-Ow] [-S] c.bnf prog.c

    ./mc prog.c        the same, the grammar from the extension:
                       .c c.bnf, .l l.bnf, .p p.bnf (./pc ./lc ./tc
                       in one); prog alone: its one .c / .l / .p

On simulated 6502:

    ./parse prog       builds parse.sim (cc65) and runs it in sim65:
                       `parse.sim -v c.bnf prog.c`

Both write `prog.ivm`; a `-DRUN` build also runs it (on the VM in C).


| flag  | effect                                                                                                             |
| ----- | ------------------------------------------------------------------------------------------------------------------ |
| `-O`  | optimize: packs variables (registers 0..31, globals, frames by call graph), peephole                               |
| `-Ow` | page align the arrays of 256 bytes or more (oscar64's `-Ox`): no page crossing indexing them, the `.ivm` bigger    |
| `-S`  | stripe all arrays of structs (faster on the JIT, slower on the VMs: see [`__striped` and `-S`](#__striped-and--s)) |
| `-v`  | `-v -v` shows each statement's source and bytecode (`GEN:`), `-v -v -v` traces the rules                           |

The compiler predefines `__MC65__` (the `.ivm` version) and
`__TARGET_6502__` (1), so a file can be compiled with gcc too:

```c
#ifndef __MC65__
#define __striped          /* our keyword, gcc does not know it */
#endif
```

All the `test-*.c` files and [`Tests/Compiler/man-*.c`](Tests/Compiler/) are written that
way: gcc's output is the reference (except where `int` size shows, see [Types](#types)).

---



## Program structure

- Functions and global declarations at the top, `main` is the entry.
- Comments: `/* */` and `//`.
- `#include` lines are skipped (there is a small fixed library, see [Input and output](#input-and-output)).
- A function must be **defined before it is called**: there are no
  prototypes.

**NOTE:** no prototypes; order the functions callee first.

```c
int f(int a);                 /* error: cannot parse */
int main(void) { return f(1); }
int f(int a) { return a + 1; }
```

### Preprocessor

```c
#define SIZE 8                 /* numbers */
#define MASK 0x0f
#define GREETING "hello"       /* strings */

#ifdef __MC65__                /* our compiler, or gcc */
  #define TARGET 6502
#else
  #define TARGET 0
#endif

#if 0
  anything, also nested #if ... #endif
#endif

char buf[SIZE];

int main(void) {
  int x;
  x = 255 & MASK;              /* 15 */
  puts(GREETING);
  printf("%d\n", TARGET);      /* 6502 */
  printf("%d\n", __TARGET_6502__);
  return 0;
}
```

|                                     |                                             |
| ----------------------------------- | ------------------------------------------- |
| `#define NAME number` / `"string"`  | a constant (a `const`, no storage)          |
| `#ifdef` `#ifndef` `#else` `#endif` | nested ones too                             |
| `#if 0` `#if 1`                     | a number                                    |
| `__MC65__` `__TARGET_6502__`        | predefined                                  |
| `#pragma timed "name"`              | cycle marks (the JIT on the host simulator) |
| other `#` lines (`#include`)        | skipped                                     |

Examples: [`man-pp.c`](Tests/Compiler/man-pp.c).

**NOTE:** `#define` takes one number or string (no expressions, no
arguments: use a `const int`, a function).

**NOTE (silent):** `#if NAME` is always true (only a number is
evaluated): use `#ifdef`.  *TODO: evaluate a name.*

---



## Types

| type                           | size   | notes                                 |
| ------------------------------ | ------ | ------------------------------------- |
| `word`, `unsigned int`, `int`  | 16 bit | all arithmetic is **unsigned** 16 bit |
| `char`, `unsigned char`        | 8 bit  | **unsigned**: 0..255, wraps           |
| `void`                         |        | function results / params             |
| `char *`, `int *` (any `T *`)  | 16 bit |                                       |
| `struct NAME`, `struct NAME *` | slots  | see [Structs](#structs)               |

`sizeof(char)` is 1, `sizeof(int)` and any pointer 2. `sizeof(struct
pt)`, `sizeof(p)` of a struct variable and `sizeof(a)` of an array of
structs (plain or `__striped`) are their size in bytes: 2 per field.

**NOTE (silent):** for now `int` is an alias of the word: `unsigned
int`, 16 bits (arm: 64). This may change: a signed `int` later (then
perhaps a warning where it stays unsigned, the 6502). Compares are
unsigned, `%d` prints unsigned, and a negative literal is all its bits.

The one exception: a compare with a literal `0` on the right (`x < 0`
`x <= 0` `x > 0` `x >= 0`) is signed, with a warning `using SIGNED
compare`:

```c
int x;

x = -1;                  /* all bits: 65535 */
if (x < 0) ...           /* true: signed (a warning) */
if (x < 1) ...           /* never true: unsigned, x is 65535 */
printf("%d\n", x);       /* prints 65535 */
x = 300 * 300;           /* 24464 (90000 & 0xffff) */
if ((int)x < (int)1) ... /* true: signed, (int) on a compare */
```

A compare with an `(int)` cast on either side is signed (the signed
ops, no warning): `(int)a < (int)b`, `(int)a < b`, `a < (int)b`. It
is how to ask for C's `int` compare. Or test the top bit: `if (x &
0x8000)`.

`short` is an `int`, `signed` and `unsigned` alone are `int` too (all
the same 16 bits, unsigned).

**NOTE:** not supported: `float`/`double`, `typedef struct`, `enum`,
`union`, 2D arrays (`int m[3][3]`). `typedef T name;` works (a
`char`, a word, a pointer to them: the name is a variable of an alias
type, a slot each). `long` (and `unsigned long`, `long long`
...) is a word, with a warning: 16 bits on the 6502 (arm: 64). `void*`
is a `char*`. A number over 65535: its low 16 bits, a warning.

Examples: [`man-types.c`](Tests/Compiler/man-types.c), errors: [`man-decl-err.c`](Tests/Compiler/man-decl-err.c).

---



## Variables and declarations

```c
int a, b;                 /* several in one */
int c = 5, d = 6;         /* with initializers */
const int K = 7;          /* a named constant: no storage */
register int r;           /* a global with -O: one of the 32 register slots
                             (gcc does not allow register at the top) */
static int s;             /* accepted */
```

- Globals start at 0.
- Locals live in their function's frame. Frames are fixed memory (no
  stack, see [Functions](#functions)), so a local keeps its value between calls; do not rely
  on it, but `static` locals work for that reason.
- Locals: an initializer may be any expression: `int x = f(2) + 1;`.
- Declarations may come after statements in a block.

**NOTE:** a global initializer must be known when compiling: a
constant expression (numbers, strings, `#define` / `const`, casts, even
a call the compiler can run), another global's name (its value at the
start), an array's name. Not a computation on a variable, not input:

```c
int g = 5;                    /* ok */
int h = 2 + 3;                /* ok: 5 */
int k = two * 4 + 1;          /* ok: a const */
char *code = (char *)0x500;   /* ok */
int *q = w;                   /* ok: the array's address */
int m = g + 1;                /* error: global / static initializer: a constant only */
int c = getchar();            /* error: the same */
```

**NOTE:** writing to a constant (variable) is an error, also the name
of an array or a static struct (it is the address), as well as a
#defined name:

```c
#define N 3
const int two = 2;
int w[4], v[4];
N = 4;     two = 3;     two++;     w = v;     /* error: const modified */
```

Examples: [`man-decl.c`](Tests/Compiler/man-decl.c), errors: [`man-decl-err.c`](Tests/Compiler/man-decl-err.c).

---



## Expressions


### Operators

| works                                    |                                                                |
| ---------------------------------------- | -------------------------------------------------------------- |
| `+ - * / % & ^ \|` `<< >>`               | binary                                                         |
| `< <= > >= == !=`                        | give 0 / 1, also as values: `x = a < b;`                       |
| `!x`                                     | binds tight: `!a + 1` is `(!a) + 1`                            |
| `(char)x` `(char *)p` `(int *)p`         | casts                                                          |
| `f(a, b)`                                | calls, also in expressions and as arguments: `add(f(1), f(2))` |
| `sizeof(T)` `sizeof(a)`                  | see [Types](#types), [Arrays](#arrays)                         |
| `0x1f` `0b101` `017` `0o17` `'a'` `'\n'` | literals (`017` and `0o17`: octal, as in C)                    |
| `-5` `-0x10`                             | negative literals (all bits: `-1` is 65535)                    |
| `a && b` `a \|\| b` `c ? a : b`          | as in C                                                        |

**NOTE:** not supported in expressions: unary minus (`-x`: write
`0 - x`), `~x` (write `x ^ 0xffff`),
assignments (`b = (a = 3)`, `a = b = 3`), `x++` / `--x` inside an
expression, `*(p + 1)` (write `p[1]`), `&x` of a plain variable.


### Precedence: left to right, never "up"

The precedence levels are strictly adhered to, but restricted to what
is only very efficient in a `train of operators` manipulating the
transformed value.  An expression is read **left to right**, and after
an operator only an operator of the **same or a lower** level may
follow. A tighter one after a looser one is an error (`precedence
higher: use ( )`, the caret after it); it never allows
to express a semanticially errorious calculation. So result is always
correct. This optimizes efficiency, and exceptions can be made using
parenthesized expressions, or using an explicitly defined temp
variable (equivalant).

The levels, tightest first:

| level | operators                                                                    |
| ----- | ---------------------------------------------------------------------------- |
| 0     | the operands: `!x` `*p` `(char)x` `sizeof(T)` `f(a)` `a[i]` `p->f` `( ... )` |
| 1     | `* / %`                                                                      |
| 2     | `+ -`                                                                        |
| 3     | `<< >>`                                                                      |
| 4     | `< <= > >=`                                                                  |
| 5     | `== !=`                                                                      |
| 6     | `&`                                                                          |
| 7     | `^`                                                                          |
| 8     | `\|`                                                                         |
| 9     | `&&`                                                                         |
| 10    | `^^` (not C: logical xor, 0 / 1)                                             |
| 11    | `\|\|`                                                                       |
| 12    | `c ? a : b`                                                                  |

Level 0 always binds tightest: `!a + 1` is `(!a) + 1`, `*p * 2` is
`(*p) * 2`. `++` and `--` are not operators here but statements ([Assignment forms](#assignment-forms)).

Levels 9 to 12 are as in C. Each side of `&&` `||` is a whole expression of
levels 1 to 8, and `&&` binds before `||`:

- `a < b + 1 && c > 0 || d` is `((a < b + 1) && (c > 0)) || d`
- `a || b && c` is `a || (b && c)`
- `a + 1 < b ? x : y` tests the whole compare

So C's precedence holds wherever the expression parses.


#### The exception: a term right of `+ -`

After `+` or `-` the right side may be a term: an operand and its
`* / %` (level 1). `a + b * c` is `a + (b * c)`: the left side goes to
a temp, the term is computed, then added (the one place a temp is
made for precedence). `a + b` alone stays one op. `<< >> & ^ |` have no
such exception.


#### The exception: arithmetic right of a compare

After a compare (`< <= > >=`) or `==` `!=`, the right side may be an
arithmetic chain (levels 1 to 3: `* / % + - << >>`). This is so common
(`i < n - 1`, `x + w > y + h`) that it is allowed: it's what C means.

The chain on the right follows the same rule itself: left to right, the
same or a looser level. It stops at the next compare or `==` `!=`, which
then applies to the whole compare:

| expression          |                                                            |
| ------------------- | ---------------------------------------------------------- |
| `a * b + c`         | ok: `+` is looser than `*`                                 |
| `a - b - c`         | ok: same level, left to right                              |
| `a + 1 < b`         | ok                                                         |
| `a < b + 1`         | ok: arithmetic right of a compare                          |
| `a + 3 < b * 2 - 1` | ok: `(a + 3) < ((b * 2) - 1)`                              |
| `a == f(b) << 1`    | ok                                                         |
| `a < b + 1 == c`    | ok: `(a < (b + 1)) == c`                                   |
| `(a & b) == c`      | ok                                                         |
| `a + b * c`         | ok: `a + (b * c)`, a term right of `+` (a temp)            |
| `a < b + c * 2`     | ok: `a < (b + (c * 2))`                                    |
| `a * b << c + 1`    | **error**: `+` after `<<`                                  |
| `a == b + 1 < c`    | **error**: `<` after `+` (the right side: arithmetic only) |
| `a == b < c`        | **error**: `<` after `==`                                  |
| `a & b + 1`         | **error**: `+` after `&` (no exception for `& ^ \|`)       |
| `a & b == c`        | **error** (in C this is `a & (b == c)`, rarely meant)      |
| `a & 3 == 0`        | **error**: the classic C trap, it's `a & (3 == 0)`: 0      |

Rewrite with parentheses, or reorder so the tighter part comes first:

```c
x = 35 + 7 * 4;          /* error */
x = 35 + (7 * 4);        /* 63 */
x = 7 * 4 + 35;          /* 63, the same code */
if (a < b + c * 2) ...   /* error */
if (a < b + (c * 2)) ... /* ok */
if ((a & 3) == 0) ...    /* not a & 3 == 0 */
```

Cost: the left side is kept while the right side is computed. A plain
variable needs no temp: `a < b + 1` is as small as `b + 1 > a`. Anything
else on the left goes into a temp first: `a + 3 < b + 2` is a few bytes
more, still less than a rewrite by hand.

Parentheses make it correct, and we can sometimes reorder calculations
to avoid using extra temps: `35 + (d * a)`, `(d * a) + 35` and `d * a
+ 35` compile to the same bytecode.


### Assignment forms

| works                                                    |                 |
| -------------------------------------------------------- | --------------- |
| `x = E;`                                                 |                 |
| `x++;` `x--;` `++x;` `--x;`                              | statements only |
| `x += E;` `x -= E;` `x *= E;` ... `x >>= E;`            |                 |
| `a[i] = E;` `p[i] = E;` `*p = E;` `s.f = E;` `p->f = E;` |                 |
| `a[i]++;` `--a[i];` `a[i] += E;` `a[i] -= E;`            | the index in a temp: read, add, write back |
| `*p++ = E;`                                              | the store, then `p` steps |

`x++` and `x--` are the cheapest: one op (`I x`, `J x`), 2 bytes. Use
them rather than `x += 1`: half the cycles on every backend ([Increment, assign](#increment-assign)):

| statement                  | bytecode | ivm | ivm-asm | JIT |
| -------------------------- | -------: | --: | ------: | --: |
| `x++;` (also `x = x + 1;`) |      2 B | 325 |      80 |  10 |
| `x += 1;`                  |      6 B | 536 |     196 |  21 |
| `x += 2;`                  |      2 B | 255 |      83 |  15 |
| `x += d;`                  |      3 B | 479 |     112 |  22 |

**NOTE:** on array elements `= ++ -- += -=` (statements), not `*= /=
...`: write `a[i] = a[i] * 2;` (struct fields: see [Structs](#structs)).

Examples: [`man-expr.c`](Tests/Compiler/man-expr.c), errors: [`man-expr-err.c`](Tests/Compiler/man-expr-err.c).

---


## Statements

| works                                                                    |                                 |
| ------------------------------------------------------------------------ | ------------------------------- |
| `if (E) S` `if (E) S else S` `else if`                                   |                                 |
| `while (E) S`                                                            |                                 |
| `for (i = A; i < B; i++) S`                                              | also `<=`, a var or const limit |
| `for (i = N; i; i--)` `for (i = N; i > 0; i--)` `for (i = N; i-- > 0; )` | counting down                   |
| `for (i = A; i < B; i += d)` `-=` `*=` `/=` `%=` `<<=` `>>=`              | a step: a variable or a number  |
| `for (i = A; i < B; t /= 10)` `t++` `t += d` ...                         | a step on another variable      |
| `for (i = A; i < B; ++i)` `--i`                                          | as `i++` `i--`                  |
| `for (; E; )` `for (;;)` `for (; E; i++)`                                | parts left out                  |
| `break;` `continue;`                                                     | the innermost loop              |
| `{ ... }`                                                                | blocks, nested                  |
| `return E;` `return;`                                                    |                                 |

**NOTE:** not supported: `do ... while`, `switch`, `goto` and labels,
a step that is not `i++` `++i` `i--` `--i` `v op= n` (`i = i + 1`, `i
+= 2 * k`), a comma in the init (`for (i = 0, s = 0; ...)`: set `s`
before the loop, the counted loop keeps its fused op). Such a `for` is
the error `for (...): not a form this C has ...`, at the end of its
header. `for (int i = 0; ...)` works.

**NOTE (silent):** compares are unsigned, so a loop counting down past
its bound does not stop: `for (i = 20; i > 1; i -= 3)` goes 2, then
65535. Against 0 it's fine (`i > 0` is a signed compare, a warning).
Step to exactly the bound, or test before the step.

```c
for (i = 0; i < n; i++) if (a[i] == x) break;     /* ok */
```

Examples: [`man-stmt.c`](Tests/Compiler/man-stmt.c), errors: [`man-stmt-err.c`](Tests/Compiler/man-stmt-err.c).

---


## Functions

```c
int add(int a, int b) { return a + b; }
void hello(void) { puts("hi"); }
struct pt *mk(int x) { ... return p; }      /* a pointer result */
```

- Parameters and results are `int`, `char` or pointers. A parameter
  `int a[]` is `int *a` (as in C).
- Calls work as statements, in expressions and as arguments.
- Each function has a fixed frame: its parameters and locals at fixed
  slots (with `-O` frames of functions never active at the same time
  share memory). With `-O`, functions never called from `main` are
  dropped (body → `X` stub, frame slots freed; the vector table entry
  remains). See [Unused functions](#unused-functions-gen_drop_unused-under--o).

### Recursion

A function may call itself. Each function still has one fixed frame:
a recursive call saves it to the heap first and puts it back when the
call returns (op `R`, [see below](#recursion-op-r)).

```c
int fact(int n) { if (n <= 1) return 1; return n * fact(n - 1); }
int fib(int n)  { if (n <= 1) return n; return fib(n - 1) + fib(n - 2); }
```

A call nested in the arguments of another call to the same function
works the same way:

```c
int foo(int a, int b) { return a + b; }
int ack(int m, int n) {
  if (m == 0) return n + 1;
  if (n == 0) return ack(m - 1, 1);
  return ack(m - 1, ack(m, n - 1));
}
foo(x, foo(y, foo(z, w)));      /* x + y + z + w */
```

A **self-tail call**, `return f(...);` where the call is the whole
statement and `f` is the function being compiled, is cheaper: a jump
reusing the frame in place (op `T`), no heap, any depth:

```c
int gcd(int a, int b) {
  if (b == 0) return a;
  return gcd(b, a % b);         /* self-tail: a loop under the hood */
}
```

A call nested in the args of a call to a function it reaches (calls,
or calls something that calls) works too: the compiler sees `g`'s code
(callees are compiled first) and saves `foo`'s frame around `g`:

```c
int g(int a) { return foo(a, a); }
foo(x, g(y));                   /* warning: nested call ... slow */
```

**Don't nest calls when you can avoid it: it's safer and faster.**
Every nested call that needs a frame saved gets a warning (it works,
but it's a `malloc`, a copy out and a copy back). A variable costs
nothing:

```c
t = g(y);
foo(x, t);                      /* no save, no warning */
foo(g(y), x);                   /* fine too: g runs before any arg is staged */
```

Limitations:

- Two different frames to save around one call is an error:
  `foo(x, bar(y, g(z)))` where `g` calls both `foo` and `bar`
  ([`test-fun-straddle-two-err.c`](test-fun-straddle-two-err.c)).
- Mutual recursion can't be written: no prototypes.
- Slow: each level is a `malloc` and a `free` in the VM, and copies
  the frame (header, params, locals so far) out and back. fib on the
  VM: about 35x cc65 ([`test-fun-recurse.c`](test-fun-recurse.c)).
- The depth is limited by the heap ("[IVM] R: out of memory").
- The 6502 JIT doesn't do `R` yet: recursion that isn't folded at
  compile time gives wrong results there. With constant args `-O`
  usually runs it at compile time
  ([`test-fun-recurse-const.c`](test-fun-recurse-const.c)).

See [`test-fun-recurse.c`](test-fun-recurse.c),
[`test-fun-nested-recurse.c`](test-fun-nested-recurse.c),
[`test-fun-straddle-indirect.c`](test-fun-straddle-indirect.c),
[`test-call-nested.c`](test-call-nested.c) and
[`test-fun-tail.c`](test-fun-tail.c), and [Tail calls](#tail-calls)
for `T`'s cost on each backend.

Examples: [`man-func.c`](Tests/Compiler/man-func.c), errors: [`man-stmt-err.c`](Tests/Compiler/man-stmt-err.c).

---


## Arrays

```c
char buf[80];                 /* zeroed */
int w[10];
int t[] = {1, 2, 3};          /* the size from the initializer */
int z[4] = {1, 2};            /* the rest 0 */
char msg[] = "hello";
#define N 16
int q[N];                     /* a #define or const size */
```

- Arrays are **static**, also inside a function: zeroed (or initialized)
  once, at load, not on each call.
- Initializers: constants only. The values go straight into the
  program's data, so a big table costs no constant slots.
- An initializer in a function needs `static` (it's set once): `static
  int w[2] = {5, 0};`. Without it: an error.
- `sizeof(a)` is the size in bytes.
- An array name is its address: pass it to an `int *` / `char *`
  parameter, assign it to a pointer.
- Indexing: `a[i]`, `a[i + 1]`, `a[3]`, both reading and writing.
- Layout (`-O`): the `char` arrays first, the word arrays after. The
  GC (lisp) scans only the word arrays: `char` bytes hold no values.
  Each array at an even address; `-Ow`: page aligned when 256 bytes
  or more.

**NOTE (silent):** a local array without an initializer keeps its
contents between calls too (C: they're undefined):

```c
int f(void) { int w[2]; w[0] = w[0] + 1; return w[0]; }
/* 1, 2, 3, ... */
```

**NOTE:** 2D arrays are not supported; index by hand: `m[r * COLS + c]`.

Examples: [`man-array.c`](Tests/Compiler/man-array.c), errors: [`man-decl-err.c`](Tests/Compiler/man-decl-err.c).

---


## Pointers and strings

```c
char *s; int *p; int n;
s = "hello";                 /* a string literal */
p = w;                       /* an array */
n = *p;  *p = 5;             /* int * reads / writes words, char * bytes */
n = p[3];  p[i] = 7;
p++;  p += 2;                /* int *: moves 2 bytes per element */
while (*s) s++;              /* a string walk */
c = *s++;                    /* char * */
p = malloc(10);  free(p);    /* the size in bytes */
memset(buf, 0, 80);
if (p == 0) ...
```

Pointer arithmetic counts elements, as in C: `w + 1` is `&w[1]` for an
`int` array too, the same for `p - n`, `p++` `p--` `p += n`:

```c
sw(w, w + 1);       /* swaps w[0] w[1] */
q = w + n;          /* &w[n] */
```

**NOTE:** `&` works only on arrays and static structs (where it is the
name itself): `&x` of a variable is an error. `*(p + i)`: write `p[i]`.

**NOTE:** a NULL pointer reads 0: the image's startup writes 0s to
`$00`-`$03` (sim65 loads with `$FF` everywhere). The lisp ops use it:
car and cdr of nil (0) read nil, no test. A write through NULL breaks
that.

Examples: [`man-pointer.c`](Tests/Compiler/man-pointer.c), errors: [`man-decl-err.c`](Tests/Compiler/man-decl-err.c).

---


## Structs


### Definition and variables

```c
struct pt { int x; int y; };
struct node { int v; struct node *next; };   /* a pointer to itself: ok */

struct pt p;              /* static, zeroed */
struct pt g = {5, 6};     /* constants, the rest 0 */
struct pt *q;
```

- A struct is declared at the top (not inside a function).
- Every field takes a cell (`sizeof(ivmvar)`: 2 bytes on the 6502, 8 on
  arm64). A `char` field is a byte as in C
  (`v.c = 300;` reads back 44). In a struct variable or through a
  pointer it is its cell, read with `(` as the other fields, a store
  `& 255` first. In an array of structs (plain or `__striped`) it is
  its field's byte plane, the byte ops `[ ]`
  ([`test-struct-char.c`](test-struct-char.c)).
- A struct variable is static (like an array): its name is its address,
  so `q = &p;` `q = p;` and `move(&p, 3)` all work.
- Different structs may have fields with the same name.
- **NOTE:** no struct pointer arithmetic: `p++` `p + n` `p[i]` on a
  `struct pt *` are errors (they used to step 2 bytes, not the struct).
  Use an array of structs `a[i].x`, or of pointers `ps[i]->x`
  ([`man-struct-err.c`](Tests/Compiler/man-struct-err.c)).

**NOTE:** not supported: `struct s x, y;` (one variable per declaration),
`struct s { ... } x;` (declare the struct, then the variable), struct
definitions inside a function, struct assignment `a = b` (an error),
structs by value as parameters / results (pass pointers), nested struct
values (a pointer field is fine), `union`.


### Fields

```c
p.x = 3;          n = p.y;         p.x++;     p.x += 5;
q->x = 3;         n = q->y;        q->x++;    q->x += 5;
```

Chains work for loads and stores, after any pointer: a field, an array
element, a call:

```c
a.next->v = 7;
n = q->next->next->v;
ps[i]->x = 5;            /* struct pt *ps[4]: an array of pointers */
n = mk(6)->x;            /* a function returning struct pt * */
```


### Arrays of structs

```c
struct pt a[16];
a[i].x = 5;   n = a[i].y;   a[i].x += 2;   a[2].y++;
```

An array of structs is stored **SoA** (structure of arrays): all the `x`
of the elements in a row, then all the `y`. `a[i].x` is then just
"element i of the x array": exactly as fast as an int array.

- Static only (bss, zeroed), at most 254 elements, no initializer.
- The index: a variable or a constant for everything above; an expression
  (`a[i + 1].x`) for loads and `=` only (`a[i + 1].x += 2` is an error:
  as for plain arrays).

**NOTE:** because of SoA, `a` alone has no meaning: no pointer to the
array or to an element, `a[i]` without a field, `a.x` (no index), passing
`a` to a `struct pt *`: all errors (in C layout they would be wrong
silently).

```c
q = a;  q = &a[1];  n = a.x;  n = a[1];  a[2] = n;    /* errors */
```

For a list of structs to pass around, use an array of pointers
(`struct pt *ps[N]`, each one `malloc`ed): 10.2.


### `__striped` and `-S`

```c
__striped struct pt a[32];
```

A striped array also splits each field into its low bytes and its high
bytes. On the JIT an element is then
`LDY i / LDA lo,Y / LDX hi,Y`. `parse -S` stripes every array of structs.
It is not the default, because the interpreters get slower:

[`test-bench-striped-struct.c`](test-bench-striped-struct.c) (32 particles, 200 rounds), sim65 cycles:

|           | plain   | striped |
| --------- | ------- | ------- |
| JIT `-z`  | 2.90 M  | 1.43 M  |
| `ivm-asm` | 12.78 M | 13.67 M |
| `ivm`     | 32.14 M | 42.39 M |
| bytecode  | 204 B   | 214 B   |

Use `-S` / `__striped` when the program runs on the JIT. On arm64 a
striped array is bytes too (a `char` array in the `.sym`), an element
two byte loads / stores.

Examples: [`man-struct.c`](Tests/Compiler/man-struct.c), [`test-struct.c`](test-struct.c), errors:
[`test-struct-err.c`](test-struct-err.c).

---


## Input and output

| works                                                       |                                                                          |
| ----------------------------------------------------------- | ------------------------------------------------------------------------ |
| `putchar(c)` `putchar('\n')`                                |                                                                          |
| `puts("text")` `puts(s)`                                    | with a newline                                                           |
| `fputs("text", stdout)` `fputs(s, stdout)` `fflush(stdout)` |                                                                          |
| `printf("text")`                                            | any text, escapes, no `%`                                                |
| `printf("%d", E)` `printf("%u", E)`                         | also `"%d "` `"%d\n"` (the same for `%u`)                                |
| `printf("%s", s)`                                           |                                                                          |
| `printf("%u%u%u", a, b, c)`                                 | three numbers                                                            |
| `c = getchar();`                                            |                                                                          |
| `putz(s)` `putn(E)` `putnl(E)` `nl()`                       | non C: a string, a number and a space, a number and a newline, a newline |
| `_putc(c)` `_puts(s)`                                       | raxiss's conio.h: `putchar`, `puts` without the newline                  |

`%d` and `%u` both print unsigned (3).

**NOTE (silent):** any other `printf` prints its format text literally,
then the number:

```c
printf("a=%d\n", a);      /* prints  a=%d\n5  */
printf("%c", c);          /* prints  %c65     */
printf("%d %d\n", a, b);  /* error */
```

Split it: `printf("a="); printf("%d\n", a);` and use `putchar(c)` for a
character. There is no `%x`, `%c`, no widths.

Memory at an address (raxiss's `types.h`, and the BASIC words):

- `peek(a)`: the byte at address `a`
- `poke(a, v)`: `v` (its low byte) to address `a`
- `deek(a)`: the word at `a` (little endian)
- `doke(a, v)`: `v` to `a` as a word
- `MEMPTR(a)`: `a` as a byte pointer (`uint8_t *`)

The types `uint8_t` `int8_t` are `unsigned char` `char`, `uint16_t`
`int16_t` are `int`. Examples: [`test-peekpoke.c`](test-peekpoke.c).

Examples: [`man-io.c`](Tests/Compiler/man-io.c). The silent cases of this manual:
[`man-quirks.c`](Tests/Compiler/man-quirks.c).

---


## Errors

- An error in a statement, declaration or function is reported
  (`file:line: error: ...`, the line, a caret) and skipped (to its `;`,
  or over its `{ }` block); parsing goes on, all errors of a file in one
  run, no `.ivm`.
- `cannot parse (identifier not defined: x)`: an undeclared name, or a
  construct not in the grammar. The name shown is sometimes a keyword
  (`if`, `printf`): the statement as a whole did not match any
  rule; check it against the tables above.
- `for (...): not a form this C has (...), or its body does not parse`:
  the `for`'s header is none of the forms in [Statements](#statements)
  (a comma in the init or the test). A body that does not parse
  is also `cannot parse`, its caret in the body.
- `precedence higher: use ( )`: a tighter operator after a looser one,
  `a << b + 1` (the caret after the `+`): write `a << (b + 1)`, see
  [Precedence](#precedence-left-to-right-never-up) (`s + i * 10` is
  fine: a term right of `+`).
- `const modified`: a write to a `#define`, `const`, an array's or
  static struct's name (4).
- `global / static initializer: a constant only` (4).

---


## Efficiency

Measured with sim65: each statement in a loop of 1000 rounds, the
difference to the empty loop, per execution. `BC` the bytecode bytes, `JIT`
the 6502 bytes the JIT makes (with `-z`: variables in zero page), then the
cycles on `ivm` (the C VM, cc65), `ivm-asm` and the JIT. Variables are
ints, locals.

The loop itself: an empty `for (k = 0; k < 1000; k++)` costs 695 / 132 /
22 cycles per round (`ivm` / `ivm-asm` / JIT).


### Increment, assign

| statement                |    BC | JIT | ivm | asm |     jit |
|                          | bytes |bytes| cyc | cyc |     cyc |
| ------------------------ | ----: | --: | --: | --: | ------: |
| `x++;` (= `x = x + 1;`)  |     2 |   6 | 325 |  80 |      10 |
| `x += 1;`                |     6 |  14 | 536 | 196 |      21 |
| `x += 2;`                |     2 |  11 | 255 |  83 |      15 |
| `x += d;`                |     3 |  13 | 479 | 112 |      22 |
| `x = x + d;`             |     6 |  14 | 536 | 196 |      24 |
| `c++;` (`unsigned char`) |     2 |   2 | 244 |  74 |       6 |
| `x = 0;`                 |     2 |   6 | 163 |  57 |       8 |
| `x = 5;` / `x = a;`      | 5 / 3 |   8 | 464 |  95 | 10 / 12 |

- Write `x++`, not `x += 1` (half the cycles everywhere).
- `x += d` beats `x = x + d`.
- `x = 0` is the cheapest store.
- A `char` (`unsigned char`) counter is the cheapest on the JIT.


### Multiply, divide

| statement     |  BC | JIT |  ivm | asm | jit |
| ------------- | --: | --: | ---: | --: | --: |
| `x = a * 2;`  |   5 |  13 |  713 | 471 |  23 |
| `x = a << 1;` |   5 |  13 |  512 | 188 |  23 |
| `x = a * 8;`  |   7 |  21 |  713 | 472 |  40 |
| `x = a << 3;` |   5 |  21 |  536 | 218 |  40 |
| `x = a * 3;`  |   5 |  19 |  717 | 475 | 156 |
| `x = a / 4;`  |   7 |  18 | 1068 | 771 |  33 |
| `x = a >> 2;` |   5 |  18 |  521 | 202 |  33 |
| `x = a % 8;`  |   7 |  10 | 1054 | 764 |  13 |
| `x = a & 7;`  |   5 |  12 |  558 | 183 |  17 |

- The JIT turns `*` `/` `%` by a power of 2 into shifts / ANDs itself; the
  VMs do not: write `<<` `>>` `&` and all backends are fast.
- Any other multiply is a library call on the JIT (156 cycles).


### Arrays, pointers, structs (reads; writes cost about the same)

| statement                         |  BC | JIT |  ivm | asm | jit |
| --------------------------------- | --: | --: | ---: | --: | --: |
| `n = b[i];` (char array)          |   5 |  19 |  530 | 169 |  27 |
| `n = w[i];` (int array)           |   5 |  33 |  461 | 181 |  56 |
| `n = w[3];` (const index)         |   5 |  10 |  461 | 181 |  14 |
| `n = p[i];` (int *)               |   5 |  33 |  461 | 181 |  58 |
| `n = p[3];`                       |   5 |  12 |  461 | 181 |  23 |
| `n = *p;`                         |   4 |  12 |  369 | 142 |  23 |
| `n = s.x;` (static struct)        |   5 |  10 |  461 | 181 |  14 |
| `n = q->x;`                       |   5 |  12 |  461 | 181 |  23 |
| `n = sa[i].x;` (array of structs) |   5 |  33 |  461 | 181 |  56 |
| `n = st[i].x;` (`__striped`)      |   9 |  12 |  692 | 202 |  18 |
| `sa[i].x += a;`                   |   8 |  48 |  745 | 313 |  91 |
| `st[i].x += a;` (`__striped`)     |  12 |  28 | 1087 | 351 |  50 |

- On the JIT a `char` array with a variable index is twice as fast as an
  `int` array: use `char` where the values fit.
- A constant index, a static struct's field: an absolute address, the
  cheapest.
- `q->x` through a pointer costs about the same as a const index on the
  VMs and 23 cycles on the JIT.
- `__striped` makes `a[i].f` three times faster on the JIT and slower on
  `ivm` ([`__striped` and `-S`](#__striped-and--s)).


### Branches

| statement          |  BC | JIT |  ivm | asm | jit |
| ------------------ | --: | --: | ---: | --: | --: |
| `if (a < d) x++;`  |   6 |  16 |  400 | 144 |  16 |
| `if (a > d) x++;`  |   6 |  16 |  681 | 220 |  24 |
| `if (0 < a) x++;`  |   6 |  16 |  681 | 220 |  22 |
| `if (a) x++;`      |   6 |  24 |  692 | 212 |  35 |
| `if (!a) x++;`     |   7 |  32 |  543 | 226 |  37 |
| `if (a == d) x++;` |   8 |  36 |  727 | 247 |  31 |
| `if (a != 0) x++;` |   9 |  44 | 1151 | 318 |  49 |
| `if (a & 1) x++;`  |   8 |  28 |  979 | 281 |  39 |

(the cycles include the `x++` when it runs: it does for `>`, `0 <`,
`a`, `!=`, `& 1` here)

- `<` `<=` `>` `>=` between two simple values (variables, constants) are
  one compare-and-branch op: the cheapest test (`a < d` and `a > d` cost
  the same; the `>` row includes its `x++`).
- `if (a)` (35 with its `x++`) and `if (!a)` (37 without) cost more than
  `if (0 < a)` (22 with its `x++`) on the JIT.
- Avoid `!= 0`: write `if (0 < a)` (unsigned, so it is the same test):
  about half the cost on every backend.


### Loops

| loop (body `n++`)                                                    |  BC | JIT |  ivm |  asm | jit |
| -------------------------------------------------------------------- | --: | --: | ---: | ---: | --: |
| `for (k = 0; k < 1000; k++)`                                         |  +0 |  +0 |   +0 |   +0 |  +0 |
| `for (k = 0; k <= 999; k++)`                                         |  +0 |  +0 |   +0 |   +0 |  +0 |
| `for (k = 0; k < lim; k++)` (var limit)                              |  +3 |  +0 |   +1 |   +0 |  +2 |
| `while (k < 1000) { ...; k++; }`                                     |  +2 |  +4 | +139 | +127 |  -1 |
| `for (k = 1000; k; k--)`                                             |  +5 | +10 | +242 | +156 | +17 |
| `for (k = 1000; k-- > 0; )`                                          | +10 | +35 | +146 | +137 | +12 |
| `while (k + 1 <= 1000) { ...; k++; }` (no loop op; body `s = s + k`) |  +5 | +12 | +509 | +252 | +16 |

(per round, compared to the first form)

- Without the fused loop ops (a test the loop ops don't know, last
  row) the plain `for` is 1.4x (ivm) to 1.8x (asm) faster.
- On the JIT the `while` form can be faster: its `n` costs up to 6
  cycles more than `I` `B` (body `s = s + i`). To improve.

- The counting `for (i = A; i < B; i++)` / `<=` is one fused loop op:
  `u` for `<`, `t` for `<=` (the same op twice: test, body, `n`: i++ and
  back), so `<` and `<=` cost the same, a constant or a variable limit:

      for (k = 0; k < 1000; k++) n++;     Z k  u k 1000 end  I n  n back
      for (k = 0; k <= 999; k++) n++;     Z k  t k 999 end   I n  n back

  The cheapest loop on every backend: prefer it to `while`, and to
  counting down.


### Loop forms, measured (test-loop-*.c)

The same work, 10000 rounds of `s = s + i` (`n++` in the two count
ones), in each loop form: `./ptest 'loop-*'` tracks them. Cycles per
round (2026-11, `s = s + i` is one `U` op, the JIT keeps i in A/X):

- zsim: the JIT's image on sim65, mem[] in zero page (`-z`)
- jit: the same JIT on the host's 6502 sim, mem[] not in zero page

| test          |  ivm | asm | fix | zsim | jit | cc65 | oscar | loop                        |
| ------------- | ---: | --: | --: | ---: | --: | ---: | ----: | --------------------------- |
| `for-lt`      | 1095 | 239 | 213 |   39 |  48 |   82 |    33 | `for (i = 0; i < N; i++)`   |
| `for-le`      | 1095 | 239 | 213 |   39 |  48 |   82 |    35 | `i <= 9999`                 |
| `for-le-expr` | 1095 | 239 | 213 |   45 |  55 |   82 |    35 | `i <= N - 1`                |
| `for-var`     | 1095 | 239 | 213 |   43 |  53 |   86 |    33 | `i < n`                     |
| `for-acc`     | 1095 | 239 | 213 |   39 |  48 |   82 |    29 | body `s = i + s`            |
| `for-pluseq`  | 1095 | 239 | 213 |   40 |  48 |   82 |    33 | body `s += i`               |
| `while`       | 1233 | 367 | 277 |   39 |  48 |   80 |    33 | `while (i < N) {...; i++;}` |
| `while-expr`  | 1604 | 490 | 396 |   59 |  67 |  101 |    54 | `while (i + 1 <= N)`        |
| `down`        | 1059 | 348 | 268 |   45 |  55 |   75 |    30 | `for (i = N; i; i--)`       |
| `postdec`     | 1153 | 368 | 291 |   53 |  62 |   87 |    52 | `for (i = N; i-- > 0; )`    |
| `count`       | 1015 | 206 | 183 |   27 |  31 |   91 |   0.5 | `for (...) n++`             |
| `while-count` | 1153 | 335 | 249 |   28 |  31 |   89 |   0.5 | `while (...) {n++; i++;}`   |

- Interpreters: the fused `for` (`u` ... `n`) is the fastest form on
  asm / fix, 2x faster than a loop the loop ops don't know
  (`while-expr`). `while` is 50% slower: its step is two ops.
- `s = s + i` and `s = i + s` are one `U` op now (as `s += i`): asm
  24% faster than before, fix 20%, the C ivm 4%. (The C `U` was
  `acc = (mem[a] += mem[b])`: cc65 made that 75 cycles slower.)
- JIT: the loop test always leaves `i` in A/X (it used to only when
  the body started with `i`): `for` is now as fast as `while`.
- JIT: `U s i` doesn't use the `i` in A/X: 2 cycles more than the old
  `<i> + s S s` (for-acc, while, down). To improve.
- JIT: `<=` costs nothing more than `<`. A limit in a slot does: 4
  more as a variable, 6 as `N - 1` (computed at run time, a temp).
- oscar: 0.5 for the count loops: it computes `n++` N times at
  compile time.

### memset loops

A loop that sets a whole array is recognized and becomes one `memset` op:

```c
for (i = 0; i < n; i++) b[i] = v;    /* char array: any v */
for (i = 0; i < n; i++) w[i] = 0;    /* int array: 0 (or -1) */
memset(b, v, n);
```

On the JIT a constant size of 1..256 is an inline `STA (p),Y` loop, a
larger one calls the library. The cycles for the whole loop:

| loop                                 |    ivm | ivm-asm |    JIT |
| ------------------------------------ | -----: | ------: | -----: |
| `b[i] = 0`, 200 bytes (memset)       |  4.9 k |   5.7 k |  4.5 k |
| `b[i] = i`, 200 bytes (a loop)       |  232 k |    61 k |   12 k |
| `b[i] = 7`, 1000 bytes (memset)      | 11.3 k |  14.5 k | 11.3 k |
| `b[i] = i`, 1000 bytes (a loop)      | 1144 k |   289 k |   50 k |
| `w[i] = 0`, 200 ints (memset)        |  7.0 k |   8.3 k |  5.3 k |
| `w[i] = 5`, 200 ints (a loop: not 0) |  234 k |    67 k |   19 k |

Up to 100 times faster on `ivm`: write clearing / filling loops exactly in
this form.


### Calls

| statement                         |  BC | JIT |  ivm | asm | jit |
| --------------------------------- | --: | --: | ---: | --: | --: |
| `n = f(a);` (`f` returns `a + 1`) |   4 |  11 | 1372 | 484 |  38 |

A call is cheap in bytecode; on the VMs it costs about two loop rounds.

### Leaf functions

A leaf calls no function: keep the hot ones that way. A small leaf
called from a loop is often faster than the same code written into the
caller.

- With `-O` frames are packed by the call tree: a callee's frame sits
  below its caller's. Every leaf starts at the same bottom cells, so
  all leaves share those slot numbers.
- `arm-Or` gives registers per slot number, scored over the whole
  program (see
  [ARM register allocation](#arm-register-allocation--or-ptests-arm-or)).
  The shared leaf cells add up every leaf's uses: they are the most
  likely to get a register.
- A function that calls others has its own cells, higher up. Its
  variables compete alone.

So:

- Put the inner loop in a leaf: no call of your own functions inside
  it. The library (`printf`, `putchar`, `memset` ...) is not a call
  here: it has no frame.
- A call added to a leaf moves its frame up: all of its variables
  lose their place, not only the loop's.
- Self tail calls (`T`) are jumps, not calls: a function whose only
  calls are self tail calls is still a leaf.

### Recursion (op `R`)

A recursive call, or one nested in the args of another call to the
same function, is two ops:

```
R vec nn fsz    at "f(": save f's frame (fsz slots) and the args the
                outer call has staged on the proxy (nn-1)
...             the args, staged on the proxy (as for T)
R vec|$80       the call: proxy -> params, ACC last; its return puts
                the frame and the proxy's args back
R vec|$C0       the same, vec's args in its frame (a plain call's): the
                save was another function's, one vec reaches
```

The parser pairs them: saves nest, each call takes the latest. 6 bytes
a call site (a plain call is 1). Backends:

- `ivm`, `asm`, `fix`: a malloc'd record per level (`recurse_stack`)
- `arm`: the saved slots on the native stack
- 6502 JIT: not yet

### Tail calls

A self-tail call (see [Functions](#functions)) compiles to `T nn vec
pvec`: the earlier arguments (already evaluated, since a later one may
still need an old parameter's value) are copied from a shared proxy
frame into the real ones, then it's a jump to the function's own
entry — no new call frame, so no stack growth no matter how deep.
Every backend implements it now (`ivm`, `asm`, `fix`, and the JIT, which
turns it into a native `JMP` instead of `JSR`: true tail-call
elimination on the 6502 itself, not just in the bytecode).

[`test-fun-tail-loop.c`](test-fun-tail-loop.c) (self-tail, one `int`
param) vs [`test-fun-tail-loop-norec.c`](test-fun-tail-loop-norec.c)
(a plain `while`), same work, counting 65535 down to 0 —
`./ptest 'fun-tail-loop*'`:

| backend | tail-rec cycles | loop cycles | Δ / round | tail-rec bytes | loop bytes |
| ------- | --------------: | ----------: | --------: | -------------: | ---------: |
| ivm     |      79,489,367 |  65,858,599 |  +208 cyc |             74 |         69 |
| asm     |      25,437,210 |  19,343,108 |   +93 cyc |             74 |         69 |
| fix     |      21,965,142 |  17,507,089 |   +68 cyc |             74 |         69 |
| jit     |       2,688,819 |   2,951,477 |    -4 cyc |             98 |        106 |
| zsim    |       2,232,102 |   2,560,298 |    -5 cyc |            305 |        314 |

- Interpreters pay a modest fixed cost per `T` (the copy, FR_ACC
  store, dispatch via `FIXIPC` + the `fptab`/`callv` lookups) on top of
  what a plain decrement/compare/branch loop already costs.
- The JIT goes the other way: `T` is a hair *cheaper* than the loop.
  With one param there's nothing to copy, so it's just "store AX; JMP"
  — no loop-condition branch to re-test, no back-edge. Surprising
  until you remember the JIT turns both forms into straight-line native
  code; the tail call just happens to need less of it.
- Bytes mirror that split: on the interpreters, the loop form is
  *more* compact (69 vs 74: `T`'s 3 operand bytes cost more than the
  loop's own back-jump) — the looping itself is just a few bytes of
  data for them either way. On the JIT it flips: the loop is now the
  *bigger* one (106 vs 98, 314 vs 305) — the unrolled `T` has nothing
  to unroll with one param, while the loop's native compare/branch costs
  a few bytes more than `T`'s single parameter store. With more self-tail
  parameters that unrolled copy grows (one `LDA`/`STA` pair per param),
  so the JIT's byte edge over looping shrinks and eventually reverses.
- `cc65`/`oscar64` both `FAILED` on the tail-rec version: real stack
  recursion, no TCO, 65535 native frames blow the stack.

---


## Binary size: the runtime library

A compiled program (`-o`: a `.sim` / `.tap` image) is the JIT's 6502
code, its data, and the parts of the runtime library (`ivm-lib.asm`) it
uses. Not the whole library: only what the code calls, and what those
need.

How (host compiler, `./mklib`, `ivm-image.c`):

- The library is cut into units: a routine, plus what it falls into or
  branches into (those must stay together). Its variables are units of
  their own.
- An image gets the startup it needs, then only the units its code
  calls (and what they call or read), packed one after another and
  relocated.
- `./jit` (MEMMAP) shows the library part of an image: each routine,
  its address, its bytes.

Where it applies:

- 6502 images made by the host compiler: `-tsim6502`, `-tatmos`.
- Not yet: `-tarm` (its library is still taken up to a "cut", a tier),
  and images the 6502 build of the compiler writes itself (`ivm.c`:
  cuts too).


### What a feature costs

Bytes on sim65 (the Atmos where it differs). What you use, what it
brings into the image:

| you use                       |   bytes | what comes with it                                                                                         |
| ----------------------------- | ------: | ---------------------------------------------------------------------------------------------------------- |
| nothing (the startup)         |      18 | Atmos 14; + 12 `-z` mem image, + 13 its zeroing, + 9 static arrays (and memset)                            |
| `putchar`, `getchar`          | 44 / 66 | putchar 24, its write frame 20 (getchar 22 more); Atmos: ROM, putchar 31, getchar 19                       |
| `puts`, a string literal      |     108 | the string write 60, puts / `"` 48 (share their return); no putchar. Atmos 85: putchar 31, puts 34, `"` 20 |
| printing a number             |     171 | putnum 63 + the string write and puts (its return). Atmos 116: putnum 51, puts 34, putchar 31              |
| `*` (not a power of 2)        |      44 | mul                                                                                                        |
| `/` or `%` (not a power of 2) |      70 | div and mod: always both (mod falls into div)                                                              |
| `malloc`                      |      95 | malloc 74, memset 17, the heap's 4                                                                         |
| `free`                        |       1 | (it does nothing: the heap only grows)                                                                     |
| `strlen`                      |      34 | strlen 28, the argument block 6                                                                            |
| `strcmp`, `strncmp`, `memcmp` |     127 | all three (one falls into the next), the argument code 64                                                  |
| `strcpy`, `strncpy`           |     135 | both, the argument code 65                                                                                 |
| `strchr`, `memchr`            |     115 | both, the argument code 64                                                                                 |
| `memmove`                     |     151 | move 97, the argument code 54                                                                              |
| `clock()`, `(clock)`          |      70 | clock (its / 1000; us: its low 16 bits); Atmos 46 (TIMER3 * 10, ms only)                                   |
| a lisp cons (`.l`)            |         | the JIT's own routine + malloc                                                                             |


### Tips

- `*` `/` `%` by a power of 2 are shifts / ANDs: no library (see
  Efficiency). Any other: 44 (`*`) or 70 (`/` `%`) bytes, once.
- Printing a number brings the string printing too: they share code.
- A static array brings memset (17 bytes) and its zeroing at the start.
- The library's loops would land across a page boundary (+1 cycle a
  turn): the compiler pads in front of them, a few bytes. It says so:
  `%Info: lib: PAD 9 bytes before _opputnum ...`, and a `(PAD ...)`
  line in MEMMAP. Built with `-DLIB_NOPAGEPAD`: no pads (TODO.md "Lib
  units" has the numbers).
- Where the JIT's own code lands moves a program's cycles by 1-2% (its
  loops' branches across a page).


## Pascal (`p.bnf`)

The same engine with a Pascal grammar: `p.bnf` turns a `.p` file into
the same `.ivm` bytecode, on all the backends. A limited, but growing,
subset of Pascal, compiled like the C subset: unsigned 16 bit words,
fixed frames, no run-time types. What is there, and the common Pascal
words that are not (yet): [Pascal forms, A to Z](#pascal-forms-a-to-z),
and the checklist after it.

    ./tc prog          builds parse.x, runs parse.x -O -v p.bnf prog.p
    ./mc prog.p        the same
    parse.x [-O] [-v ...] p.bnf prog.p

`./ptest NAME.p` runs a `test-NAME.p` on all backends. The byte sieve
([`test-byte-sieve-prime.p`](test-byte-sieve-prime.p)) is as fast as
its C version, in fewer bytes:

| sieve                     | bytecode |    VM ops | zsim cycles |
| ------------------------- | -------: | --------: | ----------: |
| `test-byte-sieve-prime.c` |     92 B | 1,166,673 |  13,336,864 |
| `test-byte-sieve-prime.p` |     74 B | 1,166,716 |  12,416,978 |

The old grammar, `tpi.bnf` (TinyPascal), is still there but outdated:
it was written before a rule's use became `$E`, and parses nothing.

Examples (each line's output is checked, [`./run.sh`](Tests/Compiler/run.sh) in
[`Tests/Compiler/`](Tests/Compiler/)):

- [`man-pascal.p`](Tests/Compiler/man-pascal.p): the examples of this section
- [`man-pascal-quirks.p`](Tests/Compiler/man-pascal-quirks.p): the silent differences to Free Pascal
- [`man-pascal-err.p`](Tests/Compiler/man-pascal-err.p): what is rejected (records, `case`, `var` parameters ...)
- the ptest tests [`test-pascal.p`](test-pascal.p), [`test-byte-sieve-prime.p`](test-byte-sieve-prime.p), [`test-pointers.p`](test-pointers.p)


### A program

```pascal
program demo;

const
  N = 5;

var
  i, total: integer;
  c: char;
  squares: array[0..N] of integer;

function fac(n: integer): integer;
begin
  if n <= 1 then fac := 1 else fac := n * fac(n - 1)
end;

procedure say(s: integer; c: char);
begin
  write(s); write(c); writeln
end;

begin
  writeln(fac(5));                     { 120 }
  say(42, '!');                        { 42! }
  for i := 0 to N do squares[i] := i * i;
  writeln(squares[N]);                 { 25 }
  writeln('it''s ', 'done')            { it's done }
end.
```

- `program NAME;` and `uses ...;` are skipped. The program's
  `begin ... end.` is its `main`.
- `const`, `var`, `procedure`, `function` in any order, any number of
  times; a name is **defined before it is used** (no `forward`).
- A function's result: assign its name (`fac := 1`). Its name in an
  expression is a call, with or without `( )` (in itself: a recursion).
- Comments: `{ }`, `(* *)`, `//`. Keywords in any case.


### Types

| Pascal                                 | here                                         |
| -------------------------------------- | -------------------------------------------- |
| `integer` `word` `cardinal` `smallint` | 16 bit, **unsigned** (`integer` too)         |
| `boolean`                              | 16 bit: `true` 1, `false` 0, prints 1 / 0    |
| `char` `byte`                          | 8 bit                                        |
| `^integer` `^char` ...                 | pointers: `p^`, `new(p)`                     |
| `array[lo..hi] of T`                   | `hi + 1` elements, `a[i]` at `i` (see below) |
| `array of boolean` / `char` / `byte`   | bytes                                        |

- Several names, one type: `a, b, c: integer;`.
- An array starts at 0: `lo` is not subtracted, `array[1..9]` has 10
  elements, the first unused. No bounds checks.
- **NOTE:** `write(a[i])` of a `boolean` / `byte` array prints the
  character (they are bytes, as `char`); `write(ord(a[i]))` the number.
- **NOTE (silent):** `integer` is unsigned: `0 - 1` is 65535, compares
  are unsigned (as C, see [Types](#types)).


### Statements and expressions

| works                                                               |                                                                                |
| ------------------------------------------------------------------- | ------------------------------------------------------------------------------ |
| `x := E` `a[i] := E` `p^ := E`                                      |                                                                                |
| `begin ... end`                                                     | `;` between statements, an extra one is fine                                   |
| `if E then S` `if E then S else S`                                  |                                                                                |
| `while E do S` `repeat ... until E`                                 |                                                                                |
| `for i := A to B do S` `for i := A downto B do S`                   | `downto 0` stops (no wrap)                                                     |
| `break` `continue` `exit` `exit(v)`                                 | `exit(v)`: return `v` (as FreePascal); plain `exit` in a function: 0           |
| `write(...)` `writeln(...)` `writeln`                               | strings `'...'` (`''` a quote) or `"..."`, numbers, chars, a char array's text |
| `read(c)`                                                           | one char                                                                       |
| `inc(x)` `inc(x, n)` `dec(x)` `dec(x, n)`                           |                                                                                |
| `new(p)` `dispose(p)` `getmem(p, n)` `freemem(p)` `setlength(p, n)` | `dispose` `freemem`: nothing (no free)                                         |
| `poke(a, v)` `doke(a, v)` `peek(a)` `deek(a)`                       | memory, not Pascal                                                             |
| `* div mod and shl shr`, `+ - or xor`, `= <> < <= > >=`             | three levels, left to right                                                    |
| `not` `-` `( )`, `true` `false` `nil`                               | `not`: logical (0 / 1)                                                         |
| `chr` `ord` `succ` `pred` `odd` `sqr` `sizeof`                      |                                                                                |

- **Precedence:** left to right, as in C, and only where that gives
  Pascal's result: after an operator only one of the same or a looser
  level. `a + b * c` is an error, write `a + (b * c)`. After a compare
  an arithmetic chain is fine: `i < n - 1`.
- `and` `or` `xor` are bitwise: logical on booleans (compares give 1).
- `/` is `div` (no reals).
- `for i := 0 to n do a[i] := v` is a `memset` (one op), as in C; also
  with `true` / `false`. `while` / `if` with a simple compare (`k <=
  SIZE`) is one compare-and-branch op (`t` / `u`).


### Silent differences to Pascal

Each of these compiles and runs, and prints another value than Free
Pascal ([`man-pascal-quirks.p`](Tests/Compiler/man-pascal-quirks.p)):

| ours                               | value |         fpc |                                |
| ---------------------------------- | ----: | ----------: | ------------------------------ |
| `0 - 1`                            | 65535 |          -1 | unsigned 16 bit                |
| `-1 < 1`                           |     0 |        TRUE | unsigned compare               |
| `300 * 300`                        | 24464 |       90000 | wraps                          |
| `not 5`                            |     0 |          -6 | `not` is logical               |
| `7 / 2`                            |     3 |         3.5 | `/` is `div`                   |
| `writeln(true, ' ', 3 > 4)`        |   1 0 |  TRUE FALSE | booleans are numbers           |
| `f := 5; exit` (in function `f`)   |     0 |           5 | plain `exit`: 0, use `exit(v)` |
| `a[0]` of `array[1..3]`            | works | range error | starts at 0, no bounds checks  |
| `write(b[i])`, `b` a boolean array |  char |        TRUE | bytes: use `ord(b[i])`         |
| `chr(300)`                         |   `,` | range error | cut to a byte                  |


### Errors

Pascal stops at the **first** error (C goes on with the next
statement). The message names the line and the furthest point reached:

    ERROR: undefined function: case
    REJECT:
    prog.p:4: begin case i of 1: writeln(1) end end.
    prog.p:4:       ^

What is rejected today, each one checked:
[`man-pascal-err.p`](Tests/Compiler/man-pascal-err.p).


### Pascal forms, A to Z

`no` marks common Pascal (Turbo / Free Pascal) words that are not here
(yet).

| name                                             |     | notes                                              |
| ------------------------------------------------ | --- | -------------------------------------------------- |
| `+` `-` `*`                                      | yes | wraps, unsigned                                    |
| `/`                                              | yes | `div` (no reals)                                   |
| `=` `<>` `<` `<=` `>` `>=`                       | yes | unsigned, give 1 / 0                               |
| `^` (`p^`, `^T`)                                 | yes | `^integer` `^word` ... `^char` `^byte`             |
| `abs`                                            | no  | unsigned: nothing to do                            |
| `and` `or` `xor`                                 | yes | bitwise (booleans: logical)                        |
| `arctan` `cos` `exp` `ln` `sin` `sqrt`           | no  | no reals                                           |
| `array [lo..hi] of T`                            | yes | `hi + 1` elements from 0; `packed` ignored         |
| `assign` `close` `reset` `rewrite`               | no  | no files                                           |
| `begin` `end`                                    | yes |                                                    |
| `boolean`                                        | yes | 16 bit, an array of them: bytes                    |
| `break` `continue`                               | yes |                                                    |
| `byte` `char`                                    | yes | 8 bit                                              |
| `cardinal` `integer` `smallint` `word`           | yes | 16 bit, unsigned                                   |
| `case`                                           | no  | `if ... else if`                                   |
| `chr` `ord`                                      | yes | `chr`: the low byte                                |
| `concat` `copy` `delete` `insert` `length` `pos` | no  | no `string`                                        |
| `const`                                          | yes | constant expressions                               |
| `dec` `inc`                                      | yes | `inc(x)` `inc(x, n)`                               |
| `dispose` `freemem`                              | yes | nothing (no free)                                  |
| `div` `mod`                                      | yes |                                                    |
| `downto` `to` `for`                              | yes | the `for` loop ops                                 |
| `eof` `eoln` `readln`                            | no  | `read(c)`                                          |
| `exit`                                           | yes | `exit(v)` returns `v`; plain `exit` 0              |
| `false` `true` `nil`                             | yes | 0 1 0                                              |
| `forward`                                        | no  | define before use                                  |
| `function` `procedure`                           | yes | top level only, value parameters                   |
| `getmem` `new` `setlength`                       | yes | `new(p)`: 2 bytes (1 for `^char`)                  |
| `goto` `label`                                   | no  |                                                    |
| `halt`                                           | no  | `exit` in the program                              |
| `hi` `lo`                                        | no  | `x shr 8`, `x and 255`                             |
| `if` `then` `else`                               | yes | a simple compare: one op                           |
| `in`, `set of`                                   | no  |                                                    |
| `longint` `int64` `real` `single`                | no  | 16 bit only                                        |
| `max` `min`                                      | no  | `if`                                               |
| `not`                                            | yes | logical: 0 / 1                                     |
| `odd` `pred` `succ` `sqr`                        | yes |                                                    |
| `peek` `poke` `deek` `doke`                      | yes | not Pascal: memory                                 |
| `program` `uses`                                 | yes | skipped                                            |
| `random` `randomize`                             | no  |                                                    |
| `read`                                           | yes | `read(c)`: one char                                |
| `record`                                         | no  | TODO (C has structs)                               |
| `repeat` `until`                                 | yes |                                                    |
| `shl` `shr`                                      | yes |                                                    |
| `sizeof`                                         | yes | 2, 1 for a `char`                                  |
| `str` `val` `upcase`                             | no  |                                                    |
| `string`                                         | no  | `array[..] of char`, 0 ended                       |
| `type`                                           | no  | the types in place                                 |
| `var` (declarations)                             | yes | lists: `a, b: integer`                             |
| `var` (parameters)                               | no  | pass a pointer                                     |
| `while` `do`                                     | yes | a simple compare: one op                           |
| `with`                                           | no  |                                                    |
| `write` `writeln`                                | yes | strings, numbers, chars, a char array; no `:width` |


### Pascal: what is done, what is not

Program, declarations:

- [x] `program`, `uses` (skipped), `begin ... end.` as main
- [x] `const` (constant expressions)
- [x] `var`: lists, `integer` `word` `cardinal` `smallint` `boolean` `char` `byte`, pointers, arrays
- [x] `procedure`, `function`, parameters (lists, by type), local `var`s
- [x] comments `{ }` `(* *)` `//`
- [ ] `record` (C: structs, arrays of structs)
- [ ] `var` (by reference) parameters
- [ ] nested procedures (see the Lisp TODO: static lexical functions)
- [ ] `forward`
- [ ] `string`, typed constants (initialized arrays: C has them)
- [ ] enumerations, sets, subranges as types, `type` declarations
- [ ] `real`, signed `integer`, `longint`

Statements:

- [x] `:=` `if` `while` `repeat` `for to / downto` `break` `continue` `exit`
- [x] `write` `writeln`, `read(c)`, `inc` `dec`, `new` `getmem` ...
- [ ] `case` (C: no `switch` either)
- [ ] `with`, `goto`
- [ ] field widths: `write(x:5)`
- [ ] `readln`, reading numbers

The compiler around it:

- [x] the same ops as `c.bnf`: compare-and-branch, the `for` loop ops, `memset` loops
- [x] `-O`: frame packing, peephole
- [x] recursion (`R`)
- [x] `ptest`: `test-*.p` on all backends
- [ ] self tail calls (`T`): `f := f(n - 1)` is a plain recursion
- [ ] error recovery: Pascal stops at the first error (C goes on)
- [x] assigning another function's name is an error ([`test-wrong.p`](test-wrong.p): rejected)

---


## Lisp (`l.bnf`)

The same engine with another grammar: `l.bnf` turns a `.l` file into
the same `.ivm` bytecode as C, and it runs on the same backends (`ivm`,
`ivm-asm`, the JITs). It looks like Common Lisp, but it is compiled
like the C subset: fixed frames, unsigned 16 bit words, no run-time
types. Think "C with Lisp syntax, and cons cells".

    ./lc prog          builds parse.x, runs parse.x -O -v l.bnf prog.l
    parse.x [-O] [-v ...] l.bnf prog.l

`./ptest NAME.l` runs a `test-NAME.l` on all backends, and on SBCL /
ECL when installed (through [`cl-prelude.lisp`](cl-prelude.lisp): what
our Lisp means, in Common Lisp).

**NOTE:** a limited, but growing, subset of Lisp. What is there is
listed in [All forms, A to Z](#all-forms-a-to-z), with the common Lisp
functions that are not (yet).

Examples (each line's output is checked, [`./run.sh`](Tests/Compiler/run.sh) in
[`Tests/Compiler/`](Tests/Compiler/)):

- [`man-lisp-basic.l`](Tests/Compiler/man-lisp-basic.l): top level, numbers, control, strings, output
- [`man-lisp-list.l`](Tests/Compiler/man-lisp-list.l): cons cells and lists
- [`man-lisp-apply.l`](Tests/Compiler/man-lisp-apply.l): functions as values, `mapcar` written by hand
- [`man-lisp-quirks.l`](Tests/Compiler/man-lisp-quirks.l): the silent differences to Common Lisp
- [`man-lisp-err.l`](Tests/Compiler/man-lisp-err.l): what is rejected (lambda, quoted lists, symbols ...)


### "The Lisp Dialect" by Gemini

`l.bnf` compiles a systems-oriented, lexically-scoped Lisp-1.5 hybrid
— closest to **Pre-Scheme**, **ThinLisp**, or **ZIL**, with Common
Lisp syntax on top of the same static-frame IVM backend as C.

How it compares to other Lisps:

- **Lisp-1 / Lisp-2 hybrid (Lisp 1.5):** Common Lisp forms (`defun`,
    `flet`, `labels`, `funcall`, `#'name`) work alongside Lisp-1
    rules: a bare function name evaluates to its call vector, and a
    variable in operator position (`(f x)`) applies directly without
    `funcall`.
- **Two runtime modes:**
  - **raw: untagged):** values are raw 16-bit unsigned words (`0` is
      `nil`, `1` is `t`), like Pre-Scheme or C in S-expressions. No
      runtime tags or type predicates (`consp`, `numberp`), zero
      overhead on arithmetic, pointers, and `aref`.
  - **Should be default: `-DSAFE` (tagged):** low-bit tags (`xxxx0`
      15-bit numbers, `xxx01` symbols, `xxx11` conses) restore dynamic
      Lisp behavior — runtime type predicates, `intern`, `oblist`,
      quoted lists, and generic `print` (see [SAFE: tagged
      values](#safe-tagged-values--dsafe)).
- **Lexical closures, static frames:** unlike early microcomputer
    Lisps (dynamically scoped), `lambda`, `flet`, `labels`, and nested
    `defun` are lexically scoped. Escaping closures copy the enclosing
    frame region to the heap; plain calls use fixed static frames (`op
    T` for tail loops, `op R` for recursion).
- **No macros:** memory is static, cons from the heap, or
    region-copied on closure capture. Instead of `defmacro`, the
    grammar pattern-matches high-level idioms directly into single VM
    ops (`memset` loops, `c[ad]{2,4}r` chains, constant `nth`/`nthcdr`
    `0..15`).  - **Native C peer:** shares the IVM image, heap, and
    calling conventions with `c.bnf` — `:char*` strings,
    `peek`/`poke`/`deek`/`doke`, and typed C printers (`putz`, `puts`,
    `putn`) work directly without an FFI layer.

In the broader taxonomy of Lisp dialects, this language occupies a
niche alongside historical systems Lisps such as **Lisp 1.5**, **ZIL
(Zork Implementation Language)**, **Pre-Scheme**, and **ThinLisp**.

#### 2. Comparison with Other Lisp Dialects

| **Feature**                | **OrWin-ATMOS Lisp (`l.bnf`)**                                              | **Common Lisp**                         | **Scheme**                    | **Embedded Lisps (uLisp, PicoLisp)** | **Systems Lisps (Pre-Scheme, ThinLisp)** |
| -------------------------- | --------------------------------------------------------------------------- | --------------------------------------- | ----------------------------- | ------------------------------------ | ---------------------------------------- |
| **Syntax & Forms**         | CL-flavored (`defun`, `dotimes`, `setf`, `c..r`) with Scheme nested `defun` | Full ANSI standard                      | Minimalist core               | CL/Scheme subsets                    | Restricted CL/Scheme subsets             |
| **Type System**            | Optional C-like hints (`:char`, `:char*`, `:word*`) + optional `SAFE` tags  | Dynamic with optional type declarations | Strictly dynamic              | Strictly dynamic                     | Statically typed (inferred or declared)  |
| **Low-Level Access**       | First-class (`peek`, `poke`, `deek`, `doke`, `aref`, C-strings)             | FFI / implementation-specific           | FFI / implementation-specific | Basic `peek`/`poke` primitives       | Direct C/memory mapping                  |
| **Execution Model**        | Ahead-of-time native compiler (`l.bnf` -> IVM -> 6502/ARM)                  | Native compiler / bytecode              | Native compiler / bytecode    | Tree-walking interpreter             | Compiles directly to C or native         |
| **Tail Call Optimization** | Guaranteed in tail positions (self-calls compile to loops)                  | Implementation-dependent                | Mandatory                     | Supported                            | Mandatory                                |
| **Memory Management**      | Manual / static allocation / region copy; mark-sweep GC (host VM)           | Generational / tracing GC               | Tracing GC                    | Mark-and-sweep GC                    | Manual / region-based (no GC)            |

---

#### 3. Design Philosophy and Trade-offs

* **C Interoperability by Construction:** Because `l.bnf` targets the
      exact same IVM intermediate representation as the C compiler
      (`c.bnf`), Lisp code interoperates seamlessly with C functions,
      `:char*` null-terminated strings, and raw memory buffers without
      a foreign function interface (FFI) layer. Both typed C-style
      output routines (`putz`, `puts`, `putn`) and generic Lisp
      printers (`prin1`, `princ`) are provided.

* **Grammar-Driven Idiom Optimization:** Instead of relying on a heavy
      multi-pass optimizing backend, the BNF grammar directly
      translates common high-level Lisp idioms into specialized
      low-level instructions. For example, array-clearing `dotimes`
      loops lower directly to `memset`, nested `c[ad]{2,4}r` chains
      fold into single bit-encoded opcodes, and constant-index
      `nth`/`nthcdr` calls (`0..15`) compile into direct offset
      operations.

* **Deterministic Single-Pass Compilation:** By omitting `defmacro`
      and reader macros, the language trades arbitrary compile-time
      metaprogramming for fast, predictable, single-pass native
      compilation suitable for self-hosted and resource-constrained
      environments.


### A program

```lisp
(defconstant N 10)
(defvar total 0)

(defun fac (n)
  (if (<= n 1) 1 (* n (fac (1- n)))))

(defun main ()
  (dotimes (i N) (incf total (fac 3)))
  (print total))                       ; 60
```

- `(defun main () ...)` is the program. It exits 0 at its end;
  `(exit n)` ends the program from any depth, `n` the exit code.
- Top level: `defun` `defvar` `defparameter` `defconstant` `defarray`.
  Nothing else (no expressions at the top).
- A function or a variable must be **defined before it is used**, as
  in C. So no mutual recursion (`a` calls `b` calls `a`): there are no
  prototypes / `declare`.
- Names: letters, digits, `_`. No `-` `?` `*` in names: `my_fun`, not
  `my-fun`.
- Comments: `;` to the end of the line. No `#| ... |#`.


### Values and types

Every value is one 16 bit word, unsigned:

- numbers: 0 .. 65535. `(- 0 1)` is 65535, `(* 300 300)` is 24464
  (wraps). A literal over 65535 is an error. Compares are unsigned.
- `nil` is 0 (and `'()`), `t` is 1. Anything not 0 is true.
- characters: `'a'` (C style) is the number 97.
- strings: `"text"` is the address of the bytes (0 terminated).
- a cons cell: 2 words, car and cdr, its address ends in binary `11`.
  `cons` takes them from a heap; a garbage collector takes them back
  (the host VM, [GC](#gc-garbage-collection)).

The types are **static**, declared, as in C, not dynamic: there is no
type tag at run time, so nothing dispatches on the type of a value. A
value is just a word; only the declaration (or the literal's form)
says what it is:

| declaration | the slot is                    |
| ----------- | ------------------------------ |
| `x` (none)  | a word: number, list, address  |
| `:word x`   | the same                       |
| `:char c`   | a byte (a parameter, an array) |
| `:char* s`  | a string: `princ` prints text  |
| `:word* v`  | a pointer to words: `aref`     |

The types are advisory: parsed (so a program shares its code with C
and Common Lisp), used where they are cheap and needed: an array's
element size, `princ` of a `:char*`, and a `:char` variable's stores
(`let`, `setq`: `s`, its byte as `00yy`: 300 is 44). Nothing checks
them. A `:char` parameter is not cut: given a word (300) it is that
word (the argument is stored by the call, as any). Haskell's types
(hs.bnf) the same.

On a parameter, a `defvar`, a `let` binding, a `defarray`:

```lisp
(defvar :char* greeting "hello")      ; a string
(defarray :char buf 4)                ; 4 bytes
(defarray primes '(2 3 5 7 11))       ; 5 words

(defun say (:char* s :char c)
  (princ s) (putchar c) (terpri))

(defun main ()
  (princ greeting) (terpri)           ; hello
  (say "hi" '!'))                     ; hi!
```

So `print` / `princ` can not look at a value to see what it is:

```lisp
(defvar s "hello")                    ; a word (no :char*)
(princ s)                             ; prints the address, a number
(print (list 1 2))                    ; prints the cell's address, not (1 2)
(print t)                             ; 1, not T
```

To print a list, walk it (see `show` in
[`man-lisp-list.l`](Tests/Compiler/man-lisp-list.l)).

**NOTE (silent):** `car` / `cdr` of a number is not caught on the 6502:
it reads memory at that address. The host VM (`./lc`) stops with
`[IVM CHECK] car / cdr of a non-cons`. `car` / `cdr` of `nil` is `nil`.

**TODO: safe numbers, cons ...:** tagged values (a number can never be
taken for a cons), then the type tests `consp` `atom` `numberp`
`listp`, `print` of a list as `(1 2)`, `car` of a number an error, and
`setf` of `car` / `cdr` of `nil` checked (today it writes over `nil`
itself, at address 0).

**TODO: atoms:** symbols (`'foo`, `symbolp`, symbol names and
`print`), and quoted lists as values (`'(1 2 3)`: today only as a
`defarray`'s initializer).


### Control

All forms have a value (an `if` without else, `when` that is false:
0):

```lisp
(if c a b)  (when c a ...)  (unless c a ...)
(cond (c1 a ...) (c2 b ...) (t z))
(and a b ...)  (or a b ...)  (not x)  (null x)
(progn a b ...)
(let ((x 1) (y x)) ...)               ; y: the x around the let
(let* ((x 1) (y (+ x 1))) ...)        ; y sees this x
(let ((:char c 65)) ...)              ; a type on a binding
(while c body ...)                    ; not in CL; the value 0
(dotimes (i n) body ...)              ; the value 0
(dolist (x list) body ...)            ; the value 0
```

- `let` and `let*` as Common Lisp's: `(let ((x 2) (y x)) y)` is the
  outer x, `let*`'s y sees the x before it. `(let ((x (+ x 1))) ..)`
  reads the outer x (each name hidden till its value is stored).
  The same in the REPL (repl.l).
- A binding needs a value: `(let ((x 0)) ...)`, not `(let (x) ...)`.
- `dotimes` filling an array is a `memset` (one op):
  `(dotimes (i n) (setf (aref buf i) 0))`, see [memset loops](#memset-loops).
- No `loop`, `do`, `case`, `block` / `return` / `return-from`. Use
  `while`, `cond`, a tail call.


### Variables, assignment

```lisp
(setq x 5)               (setf x 5)
(setf (aref a i) v)      (setf (car l) v)   (setf (cdr l) v)
(incf x)  (incf x n)     (decf x)  (decf x n)
(push v l)               (pop l)            ; l a variable
```

- `setq` takes one pair: `(setq a 1 b 2)` is an error.
- `incf` `decf` `push` `pop`: on a variable only (not on `(car l)`).


### Functions

```lisp
(defun gcd (a b)
  (cond ((= b 0) a)
        (t (gcd b (mod a b)))))       ; a tail call: a loop
```

- Parameters: words, or typed (`:char c`, `:char* s`, `:word* v`).
  Fixed count: no `&optional` `&rest` `&key`.
- The value of a function is its last form.
- Tail position (the last form, through `if` `cond` `when` `unless`
  `progn` `let`): a self call there is a jump (op `T`), any depth, no
  stack. See [Tail calls](#tail-calls).
- Other recursion works as in C ([Recursion](#recursion)): a frame
  copied out to the heap around the call (op `R`).
- Nested functions: a `defun` in a `defun` (seen in the rest of its
  body, as Scheme's `define`), `(flet ((f (x) ..) (g ..)) body..)` and
  `labels` (each function sees itself and the ones before it, not yet a
  later one: no mutual recursion), `(lambda (x) ..)` and
  `#'(lambda ..)` (its vector, as
  `#'name`). The outer function's variables are its slots, read and
  set in place. As a value, one that reads them is a closure: its
  vector and a heap copy of the outermost function's frames, swapped
  in when it is called, its changes kept
  ([`test-lisp-closure.l`](test-lisp-closure.l),
  [`test-lisp-man-or-boy.l`](test-lisp-man-or-boy.l))
  ([`test-lisp-nested-defun.l`](test-lisp-nested-defun.l),
  [`test-lisp-lambda.l`](test-lisp-lambda.l),
  [`test-lisp-labels.l`](test-lisp-labels.l)). Not re-entrant: the
  outer one may not run again while the inner one is in use. Its code
  goes before the outer one's (a callee before its caller). TODO:
  a later function in `labels` (mutual recursion). Closures run on
  every backend (man or boy, the 6502 JIT: k = 6, its stack).


### Functions as values

`#'name` is a `defun`'s vector (a constant); the name alone too (not
CL: a variable of that name comes first), and a `lambda`. A variable
holding one is called like a function, or by `funcall`:

```lisp
(defun sq (x) (* x x))
(defun twice (f x) (f (f x)))

(defun main ()
  (print (funcall #'sq 4))            ; 16
  (let ((g #'sq))
    (print (g 5)))                    ; 25
  (print (twice #'sq 3)))             ; 81
```

There is no built-in `mapcar`, `apply`, `reduce`: they are a few lines
each, and fast (in [`man-lisp-apply.l`](Tests/Compiler/man-lisp-apply.l)):

```lisp
(defun mapcar (f xs)
  (if (null xs)
      nil
      (cons (f (car xs)) (mapcar f (cdr xs)))))

(defun fold (f acc xs)
  (if (null xs) acc (fold f (f acc (car xs)) (cdr xs))))
```

Limits:

- Only a `defun` is a function value. `car` `cdr` `+` `print` `1+` ...
  are forms of the grammar, compiled inline to an op or two: not
  functions, they have no vector. `#'car` is an error. Wrap one in a
  `defun`:

  ```lisp
  (mapcar #'car l)                    ; error
  (defun car1 (x) (car x))
  (mapcar #'car1 l)                   ; ok
  ```

- `#'f` in a `defvar` is an error; in a `let` it's fine.
- An apply in the arguments of another apply works: the args staged
  on the proxy before a call among the later ones go to temps, copied
  to the proxy right before the call
  ([`test-lisp-apply-nested.l`](test-lisp-apply-nested.l)). Without
  such a call the args are staged directly, as before.

- `(funcall #'name ...)` of a `defun` is a direct call, as `(name
  ...)`: inside `name` itself too (recursion is `R`, a self tail call
  `T`). Only a function in a variable is an apply.
- **NOTE (hangs):** an applied function is a plain call, not
  re-entrant: it must not be applied (or called) again, through
  others, while it runs. Its static frame is overwritten. TODO: a run
  time check in `e`, save a live frame as `R` does (TODO.md):

  ```lisp
  (defun app (g n) (g n))
  (defun fr (n)
    (if (= n 0) 0 (+ 1 (app #'fr (1- n)))))   ; (fr 3) hangs
  ```
- `(f args)` with `f` a variable: a variable shadows nothing, a
  `defun` of that name is called first.


### Lists

```lisp
(let ((l (list 1 2 3 4)))
  (car l)  (cdr l)  (cadr l)  (cdddr l)   ; c[ad]r, 2 to 4 letters
  (nth 2 l)  (nthcdr 3 l)  (length l)
  (member 3 l)  (assoc 2 al)  (equal a b)  (eq a b)
  (cons 0 l)  (rplaca l 42)  (rplacd l nil))
```

- `car` `cdr` and `nth` `nthcdr` with a constant index 0..15 are one
  op (`:`), inline. A variable index, `length` `member` `assoc`
  `equal`: calls into the Lisp library.
- `eq` compares the words: the same number, the same cell. `equal`
  walks trees. There's no `eql` (it would be `eq`).
- `(cons a b)` with `b` not a list is a pair: `(cdr (cons 1 2))` is 2.
  There is no `'(1 . 2)` syntax.
- `member` `assoc` compare with `eq`.


### Memory, input, output

| form                      |                                                                                                            |
| ------------------------- | ---------------------------------------------------------------------------------------------------------- |
| `(print x)`               | the number, a newline                                                                                      |
| `(print "text")`          | the text, a newline                                                                                        |
| `(prin1 x)`               | the number                                                                                                 |
| `(princ x)`               | the number; text for a `:char*` / `:char` array, or `"text"`                                               |
| `(terpri)`                | a newline                                                                                                  |
| `(putchar c)` `(getchar)` | as C                                                                                                       |
| `(aref a i)`              | an element (`:char` arrays: a byte)                                                                        |
| `(strlen s)`              | as C                                                                                                       |
| `(peek a)` `(poke a v)`   | a byte at address `a`                                                                                      |
| `(deek a)` `(doke a v)`   | a word at address `a`                                                                                      |
| `(exit n)` `(exit)`       | the program ends, `n` (0) its code                                                                         |
| `(clock)`                 | ms, 16 bits (SAFE 15): only a difference means anything                                                    |
| `(gc x)`                  | a collection now (x 0 minor: none yet, a major; else major): the live cons cells after it (0: no GC there) |

`print` is not Common Lisp's: no leading newline, no quotes, no space
after the value. `prin1` `princ`: nothing after it. No `format`.


### Silent differences to Common Lisp

Each of these compiles and runs, and gives another value than SBCL
([`man-lisp-quirks.l`](Tests/Compiler/man-lisp-quirks.l)):

| ours                      |   value |  SBCL |                                                                                |
| ------------------------- | ------: | ----: | ------------------------------------------------------------------------------ |
| `(- 0 1)`                 |   65535 |    -1 | unsigned 16 bit                                                                |
| `(- 7)`                   |   65529 |    -7 |                                                                                |
| `(* 300 300)`             |   24464 | 90000 | wraps                                                                          |
| `(< (- 0 1) 1)`           |       0 |     T | unsigned compare (6502; arm: T); `(s< (- 0 1) 1)` is 1                         |
| `(print t)` `(print nil)` |     1 0 | T NIL |                                                                                |
| `(print (list 1 2))`      | address | (1 2) | no types at run time                                                           |
| `((lambda (:char c) c) 300)` |     300 |    44 | a `:char` parameter is not cut: types are advisory (a let is: 44) ([`test-lisp-char.l`](test-lisp-char.l)) |
| `(car 5)`                 |  memory | error | the host VM catches it                                                         |


### SAFE: tagged values (`-DSAFE`)

`parse.x -DSAFE l.bnf prog.l` (or a line `;; parse.x -DSAFE` in the
source, for `./lc` `./mc` `./mclc`: that line's options are added to
parse.x's, any of them; the first such line): the same grammar, `#if
SAFE` parts on. A value says what it is, in its low bits:

`./mclc foo.l`: compiled -DSAFE -O, run on the host VM, the output
only (no dumps, no `[GC]` lines); diffed with foo.l.out or foo.out,
none: saved as foo.out.

```
bits    what
------  ------------------------------------------------
xxxx0   a number, n << 1: 0..32767 (15 bits); arm: signed, 63 bits
xxx01   a symbol: car its value, cdr the next symbol
xxx11   a cons
0       nil (the number 0 too)
1       t (a symbol)
```

- The compares give 0 / 1: nil / t, no code. `+ - mod logand logior
  logxor` work on the tagged words as they are; `* / >> 1+ 1-` and the
  I/O untag / tag around.
- Type tests: `numberp` `consp` `atom` `symbolp` (`(numberp nil)` is
  t, nil is 0).
- Symbols: `'foo` (one object per name, case sensitive: `'Foo` is
  another), `'|a b|` and `'a\ b` (any chars), `(intern "foo")`,
  `(symbol-name s)`. Quoted lists `'(a 1 (b c))`, `(quote x)`: consed
  at run time.
- `print` `prin1` `princ` print any value: `(a 1 (b . c))`, `t`. The
  typed ones, no dispatch, as C's: `putz` (a string) `puts` (and a
  newline) `putn` (a number and a space) `putnl` (and a newline) `nl`,
  `putd` (a number, signed: the others are unsigned on the 6502).
  These are in every Lisp here, SAFE or not, and on SBCL / ECL
  (cl-prelude.lisp).
- `<` `>` `<=` `>=` are unsigned on the 16 bit VMs (the 6502: a
  negative is bigger than any positive) and signed on arm (64 bits,
  free there). `s<` `s<=` `s>` `s>=` are signed everywhere:
  `(s< (- 0 1) 1)` is 1 on the 6502 too.
- `(readline buf n)`: a line into `buf`, its length; the end: -1.
- Not in SAFE: `:char` variables (words), shifts by a variable.

**NOTE:** intern, print and readline (`x 38..40`): the host VM
(`./lc`), the 6502 JIT (ivm-lib.asm) and arm (ivm-lib-arm.asm: its
symbols car cdr 8 bytes, len +16, name +17, laid out by the image). Not in
the 6502 VMs yet (TODO.md, Lisp SAFE).

[`./mclisp`](mclisp) is a Lisp REPL written in it:
[`read.l`](read.l) (the reader) and [`repl.l`](repl.l) (eval and
apply, McCarthy's LISP 1.5 page as its header).

    $ ./mclisp
    > (defun fac (n) (if (= n 0) 1 (* n (fac (- n 1)))))
    fac
    > (fac 7)
    5040

- Special forms: quote if lambda (closures) defun define defvar
  defconstant defarray cond progn let let* setq setf incf decf while
  dotimes dolist when unless and or list.
- Primitives: car cdr cons atom eq null not + - * / mod < > <= >= =
  /= 1+ 1- zerop numberp symbolp consp cadr cddr caar rplaca rplacd
  length assoc member equal aref print princ prin1 terpri nl putchar
  putz puts putn putnl putd s< s> s<= s>= getchar exit. `(oblist)`:
  all the symbols.
- A list goes on over lines; `'c'` is a char's code; `"text"` reads as
  its address, a number (no strings yet): print princ show it as text,
  putz puts any number.
- `./mclisp FILE`: FILE's lines as the input. A program, then its run:

      (cat test-byte-sieve-array.l; echo '(main)') | ./mclisp

  (the sieve: 4 s on the host VM, 27 s on sim65)
- Each closure call conses its bindings. On the host VM the GC takes
  them back: (fib 18) is 9 collections (`./mclisp -v`: each prints its
  `[GC]` block, `GC_VERBOSE`; without -v none). `-tarm`: no GC yet,
  a big heap (test-lisp-GOL-sparse-R-pm.l's `(run)`, 200 generations:
  1.8 s); `-tsim6502`: (fib 15) runs out. A loop of primitives conses
  nothing.
- Test: `./mclisp test-repl.in | diff - test-repl.out` (`-thost`
  `-tsim6502` too).

**Compiled in:** `./mclisp foo.l bar.l` compiles foo.l and bar.l
into the REPL (-DSAFE): each `defun` is callable from the prompt, at
compiled speed; only the user facing level is interpreted. foo.l's
`main` is `foo-main` (the script renames it: `(defun main` ->
`(defun foo-main`), `(foo-main)` runs it; one file: `(main)` too.
A file can't call `(main)` at its top level (only defun defvar
defconstant defarray there: an error), the REPL's prompt does.

    $ ./mclisp test-fun-recurse.l
    > (fib 15)
    610
    > (define sq (lambda (x) (* x x)))
    sq
    > (sq (fib 10))
    3025

The sieve: `echo '(main)' | ./mclisp test-byte-sieve-array.l` 0.17 s
(interpreted 4.2 s), on sim65 2.5 s (27 s). How: ./mclisp writes
TMP/mclisp-bind.l, `binds` gives each function's symbol a code (30200
+ i), `callc` calls function j (up to 4 args). A name in foo.l that
read.l / repl.l use too is an error (pos line mem ev ...). Test:
`./mclisp test-fun-recurse.l test-repl-compiled.in | diff -
test-repl-compiled.out`.

Where it runs, `-tTARGET` (as `ivm-jit.x` `jit-arm.x`), none: arm on
an arm machine, else host: `-tarm` repl.l JIT compiled for arm (the
sieve interpreted: 0.23 s, the host VM 4.2 s; 64 bits, signed);
`-thost` the host VM (16 bits; `-v` its ops and `[GC]` lines too);
`-tsim6502` the 6502 JIT's image on sim65 (27 s); `-tatmos` writes
`TMP/mclisp.tap` for the Oric (22K: not run). The old `-arm` `-6502`
`-atmos` still work.

**ptest:** a named .l test (`./ptest NAME`) ends with its
interpreted rows: `mclisp` (our REPL, JIT compiled for arm; CPU us
less its start, and how many times arm-Or's), `sbcl-i` (SBCL's
sb-eval), `ecl-i` (ECL's bytecodes); and `safe`: compiled -DSAFE (fib
+5% ops, the sieve 2.2x). The sieve (test-byte-sieve-array.l):
mclisp 227 ms, ecl-i 193 ms, sbcl-i 7.0 s; arm-Or (compiled) 1.2 ms.



### Errors

Lisp stops at the **first** error (C goes on with the next
statement). The message is usually:

    ERROR: undefined function: print
    REJECT:
    prog.l:2:   (print (funcall (lambda (x) (1+ x)) 1)))
    prog.l:2:                      ^

The name is the form whose arguments did not match: here `print`, as
`lambda` is not known. The caret is the furthest point it got to.


### GC: garbage collection

A mark-sweep collector, non-moving: [`ivm-gc.c`](ivm-gc.c), its design
[`GC-DESIGN.md`](GC-DESIGN.md). Today on the host VM (`./lc`,
`parse.x`); the 6502 VMs, the 6502 JIT and arm are next. There it's
still "out of memory", exit 255.

- Nothing moves: a pointer can be in any word (a register, a frame,
  the generated code).
- Conservative: a word that looks like a pointer to a cell or an
  object keeps it. Not a SAFE image (no tags, a number can look like
  a pointer): it may keep some garbage, never frees a live one.
- Conses: 256 byte pages of 60 cells, from the heap's top down. Each
  page its own free list and bump: a cons is taken from the page in
  use, then the next one (locality).
- Objects (closure blocks): from the bottom up, a free list, reused
  by the same size (a closure's block is the same size each call).
- When: a cons or a block with no room. One collection; still none:
  out of memory.

Each collection prints the heap (`GC_VERBOSE`, on for now;
`-DGC_QUIET` off; at run time `-q`, e.g. `./mclisp` but `-v`, none), [`test-big-man-or-boy.l`](test-big-man-or-boy.l):

    [GC] collection 298, not SAFE: conservative, live at most
    [GC] conses:  1080 in 18 pages: 1035 handed out, 45 never
    [GC]          handed out: 390 live, 645 garbage, 0 free
    [GC] objects: 697 (11849 words): 294 live, 403 garbage, 0 free
    [GC] heap:    32768 bytes: static 130, objects 28005, pages 4608, between 25
    [GC] time:    0.104 ms, GC 13.542 ms of 175.709 ms cpu: 7.71%

The time: `clock()` (cpu) around the mark and the sweep, the printing
not counted. Without `GC_VERBOSE` (cc65's `./ivm`, the 6502 JIT's
images) a collection is one line, inline: `[GCms27o3/120c+1/3@42]`:
its time in ms, the objects live / all, the cons cells live against
the last collection's (+1 more, -3 fewer) / live, the pages (60 cells
each; arm: 252, no objects yet: o0/0). arm's is `[GCus..]`: its time
in us (a collection there is well under 1 ms). The
ms: `x 1` (`clock()`, `(clock)`), sim65's cycle counter / 1000
(`../cc65`'s sim65; the pkg's 2.18 has none: 0ms), the Atmos's 10 ms
ticks. The run's end: `[GC] total: 299 collections, GC ... :
7.59%`. ptest cuts the `[GC]` lines out of a run's output.

#### How much heap: a budget that grows

The cons pages have a budget: a collection when it's used up, then
the budget doubled (`GC_GROW` 2) when the collection cost too much
for the work the program did since the last one. Starts at 1 page
(`GC_START`; 0: no budget, all the heap).

- The cost: the words the mark looked at, the roots (the R records
  too) and 2 per live cell or block.
- The work: the conses made since the last collection.
- It grows when the conses are fewer than `GC_K` (4) per word.

`GC_K` is Go's `GOGC` (100: 1, a heap twice the live data) with the
roots counted too: a tiny live set still costs (the roots), so the
budget doesn't stay at a page. Not the sweep: it grows with the
budget, as the conses do.

The host VM's 32K heap, best of 3, `-DGC_K=`:

| test       | GC_K    | collections | GC % | longest pause | pages at end |
| ---------- | ------- | ----------: | ---: | ------------: | -----------: |
| gc1        | all (0) |           2 | 1.85 |      0.034 ms |          127 |
| gc1        | 1       |          45 | 5.67 |      0.007 ms |            8 |
| gc1        | 2       |          24 | 4.34 |      0.009 ms |           16 |
| gc1        | 4       |          14 | 3.37 |      0.013 ms |           32 |
| gc1        | 8       |          10 | 2.90 |      0.023 ms |           64 |
| gc1        | 16      |           8 | 2.54 |      0.030 ms |          127 |
| churn      | all (0) |          25 | 2.69 |      0.062 ms |          127 |
| churn      | 4       |          31 | 3.04 |      0.062 ms |          127 |
| man-or-boy | all (0) |         299 | 6.59 |      0.114 ms |           18 |
| man-or-boy | 4       |         303 | 6.67 |      0.137 ms |           18 |

churn: [`test-lisp-gc-churn.l`](test-lisp-gc-churn.l), 200 numbers
kept, copied, reversed and merge sorted 60 times (~120,000 conses).
gc1: [`test-gc1.l`](test-gc1.l), 20,000 conses, 10 kept.

- `GC_K` 4: the GC 3 - 4% of the time, gc1 in 32 pages, not 127.
- All the heap (no budget) is the fastest: the fewest collections.
  But it takes all of it, also for 10 live cells: on the 6502 the
  heap shares the RAM with the R records (`malloc`), the stack.
- The first rule tried, "more than half of it live", failed both
  ways: gc1 stayed at 1 page (499 collections, 29%), churn at 64
  pages (4.9%). A small live set is no reason for a small heap when
  each collection's roots cost the same.
- man-or-boy: its closure blocks take 28K of the 32K, most of its
  collections are for them (the cons budget doesn't matter). 65% of
  its GC time is the R records: 512 calls deep, ~3,200 words a
  collection, mostly numbers.
- The pauses hardly grow with the heap. The mark visits only the live
  cells (and the roots): garbage is never touched. The sweep visits
  each page's handed out cells, a bit test each: 127 pages 0.057 ms,
  64 pages 0.045 ms. A copying GC (Cheney) skips the sweep too, but
  moves the cells: we can't (untyped words).

#### Writing programs for it

What a program does decides what the GC costs: a collection costs
the roots and the live data, never the garbage.

| the program                        | conses           | the GC                                            |
| ---------------------------------- | ---------------- | ------------------------------------------------- |
| a loop, a tail call                | none             | nothing to do                                     |
| recursion (not a tail call)        | none             | each level an R record: roots, scanned every time |
| a list built, used, dropped        | one a cell       | cheap: the dropped cells are never looked at      |
| a big list kept all the run        | once             | marked every collection: its size is the cost     |
| a closure made each call (`#'b`)   | a block + a cons | blocks of one size, reused                        |
| a closure returned (`make-adder`)  | a block + a cons | the same: the GC can't tell it from a passed one  |
| no conses at all (C style, arrays) | none             | never runs                                        |

- Loops and tail calls are free: a self tail call is a loop (`op T`),
  no frame saved.
- Deep recursion makes every collection slower: each level's frame is
  saved (an R record, `op R`) and scanned. man-or-boy, 512 deep: 65%
  of its GC time.
- Build a list at its tail (`rplacd` on the last cell) or `push` then
  reverse it: both a cell an element, the reverse's cells garbage.
- A function's frame is static: its variables keep their last values
  after it returns, till it runs again. A big list in one is live
  (conservative roots). `(setq l nil)` when done with it, if the
  function won't run again for long.
- Not SAFE: a number can look like a cons. Rarely, garbage is kept;
  never a live cell freed. `-DSAFE` (tagged values): exact.
- Out of memory: the live data doesn't fit (32K on the host): exit
  255, the `[GC]` statistics printed first.
- Only the host VM collects yet (`./lc`, `parse.x`, `./mclisp`). The
  6502 VMs, the 6502 JIT, arm: out of memory, exit 255.

#### SBCL and ECL

SBCL: a generational copying GC, a nursery of 53 MB
(`bytes-consed-between-gcs`) in a 1 GB heap. Our tests never fill it:
no collection at all. Made small, as ours: the test compiled,
`(setf (sb-ext:bytes-consed-between-gcs) N)`, the GCs counted by
`sb-ext:*after-gc-hooks*`, `sb-ext:*gc-run-time*` of
`get-internal-run-time`:

| test       | nursery | GCs |  GC ms | run ms | GC % |
| ---------- | ------: | --: | -----: | -----: | ---: |
| churn      |    32 K |  19 |  55.75 |  69.87 | 79.8 |
| churn      |   256 K |   5 |  14.07 |  20.70 | 68.0 |
| churn      |     2 M |   1 |   2.79 |   7.45 | 37.5 |
| churn      |    53 M |   0 |      0 |   3.90 |    0 |
| man-or-boy |    32 K | 163 | 441.32 | 548.86 | 80.4 |
| man-or-boy |   256 K |  55 | 142.36 | 196.68 | 72.4 |
| man-or-boy |     2 M |   9 |  25.39 |  52.15 | 48.7 |
| man-or-boy |    53 M |   0 |      0 |  29.92 |    0 |

A collection costs SBCL ~2.5 ms however little is live: it scans its
own roots and the heap's page tables, sized for 1 GB.

ECL: Boehm's GC (mark-sweep, conservative, as ours), `GC_PRINT_STATS=1`.
Its heap starts at ~11 MB, most of it ECL itself (live). man-or-boy:
8 collections in main, 184 ms of 300 ms (23 ms each: it marks ECL's
own 6 MB every time). `GC_INITIAL_HEAP_SIZE` small: 28, 625 ms of
692. churn: 1 collection, 25 ms; gc1: none.

The pause is the live set: ours is a few hundred cells, theirs
megabytes of the system itself.

### Performance: MeteoriC vs SBCL and ECL

The byte sieve, 10000 rounds of 8191 flags
([`test-big-byte-sieve.l`](test-big-byte-sieve.l), and
[`test-big-byte-sieve-typed.l`](test-big-byte-sieve-typed.l): the same,
its variables `:word`). aarch64 (Termux), us per run, `./ptest`:

| backend                | untyped .l |  typed .l |                                                  |
| ---------------------- | ---------: | --------: | ------------------------------------------------ |
| ours, `arm-Or` (JIT)   |    523,369 |   525,910 | slots in registers                               |
| ours, `arm` (JIT)      |  1,400,186 | 1,398,703 | slots in memory                                  |
| SBCL 2.6.11            |    886,013 |   661,365 | `(speed 3) (safety 0) (debug 0)`                 |
| ECL                    |  6,449,507 | 1,551,252 | the same declaims, through C                     |
| clang -O (the C sieve) |            |   678,331 | [`test-big-byte-sieve.c`](test-big-byte-sieve.c) |

We're fastest, but it isn't quite a fair fight: our Lisp is a C with
Lisp syntax. A word is a word: no type tags, no generic arithmetic,
no bounds or argument count checks, no dispatch on a value's type.
`(+ a b)` is an add, 16 bit, wrapping. Errors are caught by the host
VM at best ([Silent differences](#silent-differences-to-common-lisp)).
That's what compiling optimally means here; a Common Lisp has to keep
its promises.

To be fair, [`cl-prelude.lisp`](cl-prelude.lisp) gives SBCL and ECL
everything they can use:

- `(speed 3) (safety 0) (debug 0)`: SBCL's switch for "no checks".
  Declarations are trusted, not checked; no bounds checks. `(safety 1)`
  costs +20% (0.65 -> 0.78 s, `(safety 3)` the same)
- `:word` `:char` on a let or param: `(unsigned-byte 16)` / `8`
  declared, fixnum arithmetic, not generic: untyped 886 -> typed 661 ms
  on SBCL, 6.4 -> 1.6 s on ECL. Our compiler doesn't care (a variable
  is a word anyway)
- `defarray`: its type declaimed, on SBCL a `defglobal` (no thread
  local lookup); each `defun` that uses it binds a local to it
- `(dotimes (i n) (setf (aref a i) c))`: becomes `(fill a c :end n)`

What remains: SBCL's fixnums are tagged (an index is shifted on each
`aref`), and an untyped variable is generic arithmetic.

#### Knobs, one at a time

Each variant is the sieve on SBCL. Its user s are a median of 3, and
"change" is against the prelude before these knobs (0.91 s):

| variant                                          |    s | change |                  |
| ------------------------------------------------ | ---: | -----: | ---------------- |
| the prelude before (global array, dotimes init)  | 0.91 |        |                  |
| + the size in the array type, `(8191)`           | 0.91 |     0% | same             |
| + `(integer 0 32768)`, not `(unsigned-byte 16)`  | 0.91 |     0% | same             |
| + `(= x 1)`, not our truth test                  | 0.89 |    -2% | same (noise)     |
| + `do` with its own `k`, not a `setf` of a let's | 0.88 |    -3% | same (noise)     |
| + the array in a local                           | 0.77 |   -15% | better           |
| + `fill` for the init loop                       | 0.76 |   -16% | better           |
| + both                                           | 0.66 |   -27% | better           |
| + both, as the prelude does it now               | 0.65 |   -29% | better (in use)  |
| + `(compile-file ... :block-compile t)`          | 0.66 |   -27% | same as without  |
| + `(safety 1)` (or 3), all knobs on              | 0.78 |   -14% | the checks: +20% |
| a sieve written for SBCL, all local              | 0.60 |   -34% | the reference    |

Why a local array matters, though it's all compiled: in C a global
array's address is fixed at link time. Two instructions (`adrp` +
`add`, any size of array) build it once, before the loop; clang also
makes the init loop a `memset` (our `fill`). A Lisp global is a variable that holds
a pointer to the array, and it may be set to another one. SBCL doesn't
move loads out of loops (and can't tell that `(setf (aref flags k) 0)`
doesn't overwrite the variable), so each `aref` loads it again, two
loads in a row. A local sits in a register:

    global flags                       local flags
    L0: LDR R0, ='FLAGS  ; symbol          LDR R1, ='FLAGS  ; once
        LDR R0, [R0,#1]  ; its value       LDR R1, [R1,#1]
        ADD TMP, R0, k                 L0: ADD TMP, R1, k
        STRB WZR, [TMP]  ; a[k] = 0        STRB WZR, [TMP]
        ADD k, k, p                        ADD k, k, p
        CMP / BLE L0                       CMP / BLE L0


### All forms, A to Z

`no` marks common Lisp functions that are not here (yet). Many are a
`defun` away: write them (as `mapcar` above).

| name                           |     | notes                                                  |
| ------------------------------ | --- | ------------------------------------------------------ |
| `#'name`                       | yes | a `defun` only                                         |
| `&optional` `&rest` `&key`     | no  | fixed parameter count                                  |
| `'()`                          | yes | `nil`                                                  |
| `'(1 2 3)`                     | no  | only in `defarray`, TODO: atoms                        |
| `'x` (a symbol)                | no  | TODO: atoms; `'a'` is a character                      |
| `*`                            | yes | any number of operands, wraps                          |
| `+`                            | yes | any number of operands                                 |
| `-`                            | yes | any number; `(- x)` is `0 - x`                         |
| `/`                            | yes | two operands, unsigned, truncates                      |
| `/=`                           | yes | two operands                                           |
| `1+` `1-`                      | yes |                                                        |
| `<` `>` `<=` `>=` `=`          | yes | two operands, unsigned (arm: signed); `s<` .. signed   |
| `<<` `>>`                      | yes | not CL (`ash`): a shift                                |
| `abs`                          | no  | unsigned: nothing to do                                |
| `and`                          | yes |                                                        |
| `append`                       | no  | a `defun` (see `test-lisp.l`)                          |
| `apply`                        | no  | `funcall`, or `(f args)`                               |
| `aref`                         | yes | arrays, `:char*` `:word*`; `setf`                      |
| `assoc`                        | yes | `eq`                                                   |
| `atom` `consp` `listp`         | no  | TODO: safe numbers / cons                              |
| `block` `return` `return-from` | no  |                                                        |
| `car` `cdr`                    | yes | of `nil`: `nil`; not a function value                  |
| `c[ad]{2,4}r`                  | yes | `caar` .. `cddddr`                                     |
| `case` `typecase`              | no  | `cond`                                                 |
| `cond`                         | yes |                                                        |
| `clock`                        | no  | `(clock)`: ms, not CL's `get-internal-run-time`        |
| `gc`                           | no  | `(gc x)`: a collection now, the live cells             |
| `cons`                         | yes | a GC on the host VM, not yet the 6502 / arm            |
| `decf` `incf`                  | yes | a variable                                             |
| `defarray`                     | yes | not CL: `(defarray [:char] a N)`, `(defarray a '(..))` |
| `defconstant`                  | yes | an expression of constants                             |
| `defmacro`                     | no  |                                                        |
| `defparameter` `defvar`        | yes | a value required                                       |
| `defstruct`                    | no  |                                                        |
| `defun`                        | yes | top level only, define before use                      |
| `deek` `doke` `peek` `poke`    | yes | not CL: memory                                         |
| `do` `loop`                    | no  | `while` `dotimes` `dolist`                             |
| `dolist` `dotimes`             | yes | the value 0                                            |
| `eq`                           | yes | the same word                                          |
| `eql`                          | no  | `eq`                                                   |
| `equal`                        | yes |                                                        |
| `evenp` `oddp`                 | no  | `(logand x 1)`                                         |
| `exit`                         | yes | from any depth                                         |
| `first` `second` `rest` `last` | no  | `car` `cadr` `cdr`                                     |
| `flet` `labels`                | yes | static (no closures); `labels`: not a later function   |
| `lambda`                       | yes | closures (a heap copy of the frames), else its vector  |
| `format`                       | no  | `princ` `prin1` `terpri`                               |
| `funcall`                      | yes | a variable: apply; `#'name`: a direct call             |
| `getchar` `putchar`            | yes | not CL                                                 |
| `if`                           | yes |                                                        |
| `length`                       | yes |                                                        |
| `let` `let*`                   | yes | as CL                                                  |
| `list`                         | yes |                                                        |
| `logand` `logior` `logxor`     | yes | any number of operands                                 |
| `lognot`                       | no  | `(logxor x 65535)`                                     |
| `mapc` `mapcar` `reduce`       | no  | a `defun` (see above)                                  |
| `max` `min`                    | no  | `(if (< a b) b a)`                                     |
| `member`                       | yes | `eq`                                                   |
| `minusp` `plusp`               | no  | unsigned                                               |
| `mod`                          | yes | two operands                                           |
| `not` `null`                   | yes |                                                        |
| `nth` `nthcdr`                 | yes | a constant 0..15: one op                               |
| `numberp` `symbolp`            | no  | TODO: safe numbers, atoms                              |
| `or`                           | yes |                                                        |
| `pop` `push`                   | yes | a variable                                             |
| `prin1` `princ` `print`        | yes | numbers, strings: see the table above                  |
| `progn`                        | yes |                                                        |
| `quote`                        | no  | `'()` only                                             |
| `read`                         | no  | `getchar`                                              |
| `remove` `reverse` `nreverse`  | no  | a `defun` (`rev` in `man-lisp-list.l`)                 |
| `rplaca` `rplacd`              | yes | its value: the cell                                    |
| `setf`                         | yes | a variable, `aref` `car` `cdr`                         |
| `setq`                         | yes | one pair                                               |
| `strlen`                       | yes | not CL                                                 |
| `t` `nil`                      | yes | 1 and 0                                                |
| `terpri`                       | yes |                                                        |
| `unless` `when`                | yes |                                                        |
| `values`                       | no  |                                                        |
| `while`                        | yes | not CL                                                 |
| `zerop`                        | yes |                                                        |

---



## SQL (`sql.bnf`)

`sql.bnf` is a native front end that turns a small subset of SQL into
the same IVM bytecode the C, Pascal and Lisp grammars emit. One query
is one tight loop over rows: open a CSV (or an integer range), read
columns, test WHERE (a false test `continue`s the row), print the
SELECT list. Nested-loop control (`\( \~ \/ \)`), code reordering
(`` `m `c `i ``, from Lisp nested functions), and compile-time constant
folding already existed; the SQL grammar is mostly those pieces wired
together — about 40 lines of rules plus a few runtime helpers
(`csv_open` / `csv_read`).

Syntax follows DuckDB-style file sources: the file name, then
`t(col [type], ...)` names the columns (no header row required).
Integer ranges use `int(from, to[, step])` (both ends inclusive, like
`generate_series`).

### Overview

| area       | what works                                                                                                                 |
| ---------- | -------------------------------------------------------------------------------------------------------------------------- |
| statements | plain `select ...`, `prepare name(params) as select ...`, `execute name(args)` or `name(args)`, `.timer on` / `.timer off` |
| FROM       | `'file.csv'`, `'file.csv.gz'`, `''` / `'-'` (stdin), `int(from, to[, step]) alias`                                         |
| SELECT     | expressions, string literals, `length(...)`, `abs(...)`, unary `-`, `as alias` (alias dropped; no header)                  |
| WHERE      | `and` `or` `not`, parentheses, `= <> < > <= >=` (numbers signed; strings via `strcmp`)                                     |
| aggregates | `count(*)` `count(x)` `sum` `avg` `min` `max`: one row for the whole table (no `GROUP BY`)                                 |
| subqueries | `exists (select ...)`, `x in (select e ...)`, `not exists` / `not in` (dependent, outer names in place)                    |
| output     | TAB-separated values, one line per matching row (DuckDB `.mode tabs`)                                                      |
| backends   | same `.ivm` → `ivm`, `ivm-jit`, `jit-arm` (`arm-Or` is the fast path for heavy filters)                                    |

Not supported yet: multi-table joins, `GROUP BY` / aggregates, `ORDER BY`,
`LIMIT`, views, updates, multi-column `IN` lists, independent scalar
subqueries as first-class values, or writing results anywhere but print
(callbacks / iterators are sketched in `SQL.md`).

### A program

A `.sql` file is a sequence of statements in an implicit `main`:

```sql
-- plain query: runs in main
select a, b from 'data.csv' t(a, b, c) where a = 3 and b <> c;

-- expressions, length, aliases (alias name is ignored)
select a + 3 as x, length(b), 7 + length(b) * 2
  from 'data.csv' t(a, b);

-- string compares and length
select a, b from 'data.csv' t(a, b)
  where b = 'apa' and length(b) < 5;

-- integer range (both ends in; optional step)
select i, i * i from int(1, 10, 2) i where i > 3 or not i = 1;

-- prepared query: becomes a named function
prepare heavy(k) as
  select i, (i * i) % 9973, i % 7 + i % 11 * 3
    from int(1, k * k) i
    where (i * i + i * 3) % 9973 = 17
      and i % 7 <> 3
      and (i % 1000 > 500 or i % 13 = 0);
heavy(4000);
```

Comments: `--` line comments (grammar `#=` lines). `//` is not a
comment: it is DuckDB's integer division.

### FROM sources

**CSV file**

```sql
from 'path.csv' t(col1 [type], col2, ...)
from 'path.csv.gz' t(...)   -- host: gzip -dc in parallel
from '' t(...)              -- or '-' : stdin
```

- `csv_open` (trap `x 26`) opens the file once before the loop; a later
  call closes the previous handle and restarts at line 1.
- Each column is one `csv_read` (`x 18`). Types (`int`, `text`, …) are
  accepted for DuckDB compatibility but ignored: the value tag decides
  number vs string.
- First column: EOF ends the loop; EOL on the first read is an empty
  line → `continue`. Later columns: EOL/EOF zero that column and break
  out of the column block; remaining columns stay 0. Extra fields on
  the line are drained to EOL.

**Integer range**

```sql
from int(from, to) i
from int(from, to, step) i
```

Both ends inclusive; default step is 1. `from` / `to` / `step` are
expressions evaluated once before the loop (so `int(1, k * k)` with a
parameter works past the 16-bit constant limit). The loop variable is
a normal name in the same scope as columns.

**No FROM**

A select without `from` runs the select list once (one “row”).

### SELECT list

Each item is printed with `\.` (number: signed shift; string: pointer).
Items are separated by TAB (`0x09`); a newline ends the row.

- A bare name or constant with no operator after it loads its slot.
- A string literal is printed with `P`.
- Otherwise the expression rule `E` evaluates into ACC.
- `as name` is parsed and dropped (no header row).

### WHERE

```sql
where <or-expr>
```

- **or**: each `and`-group is a block. First true group breaks to the
  select; all false → continue the row loop.
- **and**: tests in order; first false continues the row (or the
  enclosing or/not block).
- **not**: true → continue outer (false for the row); false → fall
  through.
- Parentheses group freely.

Order of tests matters for speed: the first false skips the rest of
that row. Prefer selective, cheap tests first (e.g. `int = const`
before string `strcmp` or heavy arithmetic). There are no side effects
in a test, so any order is semantically the same.

### Full table aggregates

```sql
select count(*), sum(i), avg(i), min(i), max(i) from int(1, 99) i;
-- 99  4950  50  1  99
select count(*), sum(b), avg(b) from 'data.csv' t(a, b) where a <> 'x';
select count(*), sum(3);              -- no from: one row, 1  3
```

One row out, after the whole table is read. No `GROUP BY` yet.

- `count(*)` the rows; `count(x)` the same (there are no NULLs)
- `sum(x)` the sum of x
- `avg(x)` `sum // count`: an integer, truncated (DuckDB's is a
  double; ptest compares with `trunc(avg(x))::BIGINT`)
- `min(x)` `max(x)` the smallest, the largest
- `x` any expression; `where` filters the rows first
- `as name` is parsed and dropped, as for any item

Limits:

- Each aggregate is a whole select item: `sum(a) // count(*)` or
  `sum(a) + 1` don't parse yet.
- Don't mix them with plain items (`select a, count(*)`): with no
  `GROUP BY` that is an error in SQL. Here it prints `a` each row.
- No rows: every aggregate is 0 (DuckDB: NULL; `count` 0).
- Sums are words: 16 bit on the 6502 and the VMs (wraps past 16383),
  64 bit on arm.

How it is compiled: each aggregate has a slot of its own and code in
three places.

```
        Z sum                      ; before the loop: zeroed
  TOP:  .. the row, where ..
        L x  + sum  S sum          ; in the loop: added
        B TOP
        L sum  \.  O tab / N      ; after the loop: printed
```

- `count` adds 2 (a tagged 1) a row.
- `avg` keeps a sum and a count, prints `sum \d count`.
- `min` / `max` keep a count too: the first row's value is taken,
  then only one that is smaller (larger).
- The three blocks are held while the select list is parsed and put
  in around the loop: `` \`b `` `` \`a `` cut a block for before /
  after it, `` \`B `` `` \`A `` insert them (parse.c, held blocks
  with a kind). The select's own block (`` \`j ``) is the in-loop
  part, as for any query.

Test: `test-sql-aggr.sql`.

### Expressions

Operators (select list and WHERE), left-to-right within precedence:

| tighter | `* / %` then `+ -` |
| looser  | comparisons live in WHERE tests, not in `E` |

- Values are **tagged**: even = number (`n << 1`), odd = string pointer.
- `+ - %` work on the tagged form directly.
- `*` is `\x`: `(a >> 1) * b` (avoids `4ab` overflow when `a` is even).
- `/` is `\d`: `(a / b) << 1`; `%` is `\m` (signed tagged ops).
- `//` is the same as `/` (DuckDB's integer division; both truncate
  toward zero).
- `length(s)`: `strlen` of a string, 0 for a number; `length('lit')` works.
- `abs(x)`, unary `-x` (`\a`, `\-`). Negative numeric literals are not
  folded into 16-bit constants; `-3` is unary minus at run time.
- Compares with a string literal use `strcmp` (`x 10`) after checking
  the column is odd (a number column vs `'str'` is false). Numeric
  compares are signed (`\<` `\>`).

### PREPARE / EXECUTE

```sql
prepare name(p1, p2, ...) as select ... ;
execute name(a1, a2, ...);
name(a1, a2, ...);          -- same as execute
```

- `prepare` becomes a nested function (same machinery as Lisp `defun`):
  parameters are names visible in the query like columns; the function
  body is the compiled query loop.
- Each call opens its file again (same as a plain select). Useful for
  repeating a filter with different bounds without re-parsing.
- A plain `select` without prepare lives in `main`.

### .timer on

```sql
.timer on
select i from int(1, 4) i;
odd(7);
.timer off
```

- DuckDB's dot command: after it, each statement prints its time after
  its rows, `Run Time (us): N`. A `prepare` gets one too (as DuckDB's;
  its code runs elsewhere, so ~0). `.timer off`: no more.
- Its own clock, inside the program: no process start, no compile.
  `x 1 1` (the clock in us) before the statement, again after it, the
  difference printed.
- The clock: arm the generic timer (64 bit, no wrap); sim65 its cycle
  counter (1 MHz: us, 16 bits, wraps after 65 ms); the host VM its cpu
  time. The Atmos: ms (us is a TODO).
- ptest compares these lines as `Run Time` (each run differs), and
  shows the times per backend, DuckDB's next to ours. Test:
  `test-sql-timer.sql`.

### EXISTS and IN subqueries

```sql
where not exists (
  select j from int(2, i - 1) j where i % j = 0
)

where x in (select e from ... )     -- desugars to exists (... and e = x)
where not in (...)
```

- Implemented as a **static nested function** with no parameters: outer
  names are the outer frame’s slots, read in place (cheap, like Lisp
  lexical capture of slots).
- `exists`: returns 1 at the first matching inner row, else 0.
- `in`: same function; the inner select’s “print” is replaced by
  `e = outer_x` and return 1.
- Dependent only. Independent scalar subqueries / sets are still TODO
  (hoist once, or build a dynamic set).
- Scope: a subquery's (and a prepare's) from names are its own, an
  outer name of the same name hidden. The compiler reads the from
  first (two passes: `` \`> `` `` \`< ``), then the select.

Example (primes):

```sql
prepare primes(n) as
  select i from int(2, n) i
  where not exists (
    select j from int(2, i - 1) j where i % j = 0
  );
primes(30);
```

### Values and tagging

| tag / sentinel | meaning                                                  |
| -------------- | -------------------------------------------------------- |
| even word      | number `n << 1`                                          |
| odd word       | string (NUL-terminated, valid for the current line only) |
| EOL            | −3 (word width: 16-bit `0xfffd`, arm 64-bit)             |
| EOF            | −1                                                       |

Constants in WHERE are doubled at compile time (`\=!`). On the 16-bit
IVM, numbers are effectively −16384..16383; on arm JIT they are full
signed 64-bit. Printing uses the signed path on arm.

### How a query is compiled

Sketch of the emitted loop for a file source:

```
        x 26 'file'              ; csv_open
  TOP:  x 18 c1                  ; col 1
        ; EOF → break, EOL → continue
        x 18 ck                  ; cols 2.. in a block
        ; EOL/EOF → zero ck, break block
  DRAIN to EOL
  TEST  where (false → continue)
        select list (code cut at parse and inserted here)
  NEXT  Z c1 .. Z cn             ; clear cols
        B TOP
```

The select list is parsed first, cut (`` `m `c ``), then spliced after
WHERE so the same expression trees are not re-parsed for the loop body.
`or` / `not` use the same block / continue / break ops as nested loops
in C and Lisp.

### Limits and silent differences

- Loop body (WHERE + SELECT + next) must fit in a one-byte relative
  jump (< 255 bytes). Very long select lists can fail with “jump too far”.
- Single table / single generator only; no joins.
- String vs string column compares currently compare addresses (TODO).
- Column types in `t(...)` are ignored.
- `.gz` needs a host with `gzip`; 6502/sim65 has `csv_read` but no gzip;
  Atmos has no filesystem.
- Each `execute` re-opens its file (no persistent cursor yet).
- Result destination is print only (see `SQL.md` for planned callbacks /
  generators / `exists`-style early exit as a return value).

### Running

```text
./sql test-sql              # convenience wrapper
./parse-sql.x -O sql.bnf test-sql.sql
# then any backend, e.g.:
./jit-arm.x -Or test-sql.ivm
```

Tests live next to the other compiler tests (`test-sql*.sql`,
`test-big-sql-*.sql`) and are compared against DuckDB where noted in
`SQL.md`. On arm-Or, filter-heavy integer loops often beat DuckDB’s
single-thread `generate_series` path; file queries are dominated by
CSV/gzip IO on both sides.

### SQL: what is done, what is not

| feature                                                    | status       |
| ---------------------------------------------------------- | ------------ |
| `SELECT` expressions, literals, `length`, `abs`, unary `-` | yes          |
| `FROM 'csv' t(cols)` / `.gz` / stdin                       | yes (host)   |
| `FROM int(from,to[,step])`                                 | yes          |
| `WHERE` and/or/not, compares, string `=`                   | yes          |
| `PREPARE` / `EXECUTE` / bare call                          | yes          |
| `.timer on` / `off` (a statement's us)                     | yes          |
| `EXISTS` / `IN` (dependent)                                | yes          |
| multi-table join                                           | no           |
| `count` `sum` `avg` `min` `max` (one row, whole items)     | yes          |
| `GROUP BY`, `ORDER BY`, `LIMIT`                            | no           |
| `CREATE VIEW`                                              | no           |
| independent scalar subquery / set                          | no (planned) |
| result callback / iterator / non-print sink                | no (planned) |
| `UPDATE` / DDL                                             | no           |

Design notes, timing vs DuckDB, and the TODO list for optimizers and
result sinks live in [`SQL.md`](SQL.md).

---


## Haskell (`hs.bnf`)

`hs.bnf` compiles a subset of Haskell to the same IVM bytecode as
the C, Pascal, Lisp and SQL grammars. It is the Lisp front end's
machinery with Haskell's syntax: l.bnf SAFE's tagged values,
static frames with R for recursion and T for tail calls, cons
cells and the GC. A pre-pass (`hs-pre.awk`) turns the layout
(indentation) into `{ ; }` first. Every backend runs the result
(ivm, asm, fix, zsim, jit, zit, arm), with no VM changes.

The design, the implementation choices rule by rule, and the plans
(thunks, `data`): [`HASKELL.md`](HASKELL.md).

### Overview

- functions: `f x y = e`, guards `| c = e | otherwise = e`, one
  equation each
- calls: `f x (g y) z`, `f $ e`, saturated, by the callee's
  parameter count
- recursion: R (not a tail call), T (a self tail call: a loop)
- expressions: `if then else`, `let {..} in`, `case`, the
  operators at Haskell's levels
- lists: `[]`, `x : xs`, `[a, b, c]`, case on `[]` / `(x:xs)`, `_`
- do: statements in a row, `let` in a do
- IO: `putStr` `putStrLn` of a literal, `print n`,
  `forM_ [a .. b] $ \i -> ..`
- values: Int (15 bit, signed), Bool (0 / 1), lists
- strict: every argument is evaluated before the call
- types: none checked, the signatures are dropped (GHC can check
  the same file)

### A program

A `.hs` file is valid Haskell (GHC runs the same file):

```haskell
-- test-fun-recurse.hs
import Control.Monad (forM_)

fac :: Int -> Int
fac n = if n <= 1 then 1 else n * fac (n - 1)

fib :: Int -> Int
fib n
  | n <= 1    = n
  | otherwise = fib (n - 1) + fib (n - 2)

putn :: Int -> IO ()
putn x = putStr (show x ++ " ")

main :: IO ()
main = do
  putStr "factorial:\t1 1 2 6 24 120 5040\n\t\t"
  forM_ [0 .. 5] $ \i -> putn (fac i)
  print (fac 7)
```

- `main = ...` is the program; it exits 0
- type signatures, `import` and `module` lines are dropped by the
  pre-pass
- comments: `--` and `{- -}`
- names may have `'` after their first char (`x'`)

### Layout

`hs-pre.awk` writes the layout as braces, line for line (an
error's `foo.pp:LINE` is the source's line):

```
main = do                      main = do{
  let x = 3                      let { x = 3 }
  print (x + 1)          ->    ;   print (x + 1) } ;
```

- `do` `of` `where` `let` open a block at the next token's column
- a line at a block's column starts an item (`;`), a line left of
  it closes the block (`}`)
- `in` closes a `let` on its line
- each top level declaration ends with `;`
- explicit `{ ; }` in the source work too

### Functions and calls

A call is a function's name and its arguments, each an atom: a
name, a number, `( e )`, `[ .. ]`, or `$ e` as the last one.

- The callee's parameter count decides which argument is the last:
  it stays in ACC, the others go to the callee's parameter slots
  (as a C call)
- Too few arguments (a partial application) or too many: a parse
  error, never a wrong call
- `f g x` is f of two arguments, never `f (g x)`
- A call alone in tail position (the function's value, a branch of
  if / case / a guard) is a tail call: T when it calls itself (a
  loop, no stack)
- Not alone (`n * fac (n - 1)`): R, the frame saved and restored
  (as Lisp's recursion)

### Expressions

Haskell's precedence, tightest first:

```
level  operators                      notes
10     application f x
7      * `quot` `rem` `div` `mod`     div mod truncate (a warning)
6      + -
5      :                              right associative
4      == /= < <= > >=                not chained
3      &&                             short circuit
2      ||                             short circuit
```

- `(-x)`, `(- 3)`: negation
- `if c then a else b`, `let { x = e ; y = e } in body`
- `True` `False` `otherwise`

### Lists and case

```haskell
sumL :: [Int] -> Int
sumL xs = case xs of
  [] -> 0
  (y:ys) -> y + sumL ys

evens :: [Int] -> [Int]
evens xs = case xs of
  [] -> []
  (y:ys)
    | y `rem` 2 == 0 -> y : evens ys
    | otherwise      -> evens ys
```

- `case` on a list: `[]` and `(x:xs)`, in either order, `_` for a
  name not used
- an alternative's body: `-> e`, or guards `| c -> e`
- a list literal `[1, 2, 3]` is consed at run time, from its end
- the cons cells are the Lisp's: the GC collects them

### Input and output

These are patterns the grammar matches as a whole (as SQL's
forms), not functions:

```
putStr "text"                  the text
putStrLn "text"                the text, a newline
putStr (show e)                a number
putStr (show e ++ " ")         a number, a space (C's putn)
putStrLn (show e)              a number, a newline
print e                        a number, a newline
forM_ [a .. b] $ \i -> body    a loop, i from a to b (both in)
forM_ [a, b .. c] $ \k -> body a loop, k from a by b - a, to c
foldM (f x) z [a .. b]         z, then f x acc i for each i
runST $ do ..                  the block (ST: one state thread)
newArray (0, n) True / False   a Bool array, n + 1 bytes
readArray a i                  a[i], a Bool
writeArray a i v               a[i] = v
```

An STUArray (a Bool array in the ST monad) is a byte array,
updated in place. `forM_ [0 .. n] $ \i -> writeArray a i True` is
a memset. The byte-sieve in Haskell:
[`test-byte-sieve-prime.hs`](test-byte-sieve-prime.hs).

### How it is compiled

```
foo.hs --hs-pre.awk--> foo.pp --parse.x hs.bnf--> foo.ivm
```

- values: a number `n << 1` (even), `[]` 0, a cons `...11`, a Bool
  0 / 1 (the compares' result as it is)
- the operators: the left operand in ACC, a simple right one used
  in place, else the left goes to a temp (as SQL's)
- `#arity` (a grammar flag, parse.c): calls by the parameter
  count, the `\l` `\e` directives (HASKELL.md, "parse.c: #arity")
- case: the scrutinee in a temp, a null test, car / cdr into the
  pattern's names
- `#typed` (a grammar flag, BLOB_TYPED in the image): the types
  say a car / cdr only ever gets a cons or `[]`, so the JITs skip
  SAFE's tests on them (arm: a number or `t`, an error each); a
  car / cdr is the nil test and the load. No type inference: the
  signatures are dropped (hs-pre.awk), the program is trusted to
  type-check (GHC checks the same file: ptest's ghc). Lisp,
  untyped, keeps the tests: the same list sieve is 12% slower in
  l.bnf (test-big-lisp-sieve-strict.l)

```
len xs n = case xs of            <04> S07 zj11 >L1
  (_:ys) -> len ys (n + 1)       @07 S05 D07 S06 S04 <03> +0e
  [] -> n                        T0100 X
                                 L1: <03> X
```

### Limits and silent differences

- define before use: a function is called only after its
  definition (`main` last); two functions calling each other
  can't be written yet
- one definition a name: no overloading (nor in Haskell, by
  arity)
- the compiler runs on the host only (`#arity`, as Lisp's
  `-DSAFE`, is read from the grammar's text)
- types aren't checked (`#typed`): a program GHC rejects may
  compile; a car of a number (it can't happen in typed code) reads
  memory instead of stopping on an error
- Int is 15 bits (-16384..16383); no Integer, no Double
- compares and `show` / `print` as Lisp's: unsigned on the 16 bit
  VMs (the 6502): a negative is bigger than any positive, `-1 < 0`
  is False, `print (-1)` is 32767; a sum past 16383 still compares
  right. On arm (64 bits) signed. Signed everywhere: ``a `slt` b``
  `sle` `sgt` `sge` and `putd n`, from
  [`MeteoriC.hs`](MeteoriC.hs) (`import MeteoriC (slt, putd)`: a
  real module, so GHC runs the same file)
- `div` `mod` truncate (C's): negative operands give another
  result than Haskell's floor. A warning at each use; `quot` `rem`
  are exact
- `print` / `show` know numbers only: a list or a Bool prints
  garbage or nothing. Print a list with a function (a case and
  `putn`), a Bool as `if b then 1 else 0`
- a case alternative's guards, none true: 0 (Haskell: the next
  alternative)
- `f x || y` in tail position: a parse error, write `(f x) || y`
- non-tail recursion deeper than 62 hangs on the 6502 JIT (its
  hardware stack); the VMs and arm are fine. Use an accumulator
- an arity error's message names the furthest failure, often not
  the call ("undefined function: print")

### Running

```text
./mc test-fun-recurse.hs          # compile, run on the host VM
./ptest fun-recurse.hs            # every backend
./ptest '*.hs'                    # every Haskell test
```

On an aarch64 host ptest also runs each `.hs` on GHC (the `ghc`
row: `ghc -O2`, native), the reference for the output and for
arm-Or's time.

Tests:

- `test-fun-recurse.hs`: the same output as its `.c` and `.l`
- `test-hs-ops.hs`
- `test-hs-list.hs`
- `test-hs-st-bind.hs`, `test-hs-st-bind-shadow.hs`: `x <- e`
- `test-hs-st-array.hs`: newArray, readArray, writeArray, foldM
- `test-hs-signed.hs`: `slt` `sle` `sgt` `sge` `putd`
- `test-byte-sieve-prime.hs`: the byte-sieve, as its `.c`
- `test-hs-sieve-strict.hs` (to 255), `test-big-hs-sieve-strict.hs`:
  the classical list sieve (each prime filters the rest), strict;
  the big one at the byte-sieve's size, 10 rounds, arm only (the
  list is 54.6 KB live: too big for the 16 bit IVM). Its filter
  recurses an element a level: too deep for the 6502 JIT; the
  `-limitedrecur` ones (tail calls, the list reversed) run there
- `test-hs-sieve.hs`, `test-big-hs-sieve.hs`: the same as the lazy
  one-liner (``[x | x <- xs, x `mod` p /= 0]``): they fail until
  list comprehensions and lazy tails are in (GHC runs them)

### Haskell: what is done, what is not

Done:

| feature                                    | status |
| ------------------------------------------ | ------ |
| functions, guards, saturated calls, `$`    | yes    |
| R / T: recursion, self tail calls          | yes    |
| `if` `let..in` `case` (lists), `_`         | yes    |
| operators at Haskell's levels, `&&` `\|\|` | yes    |
| lists: `[]` `:` `[a, b]`, the GC           | yes    |
| do blocks, `let` in do, `x <- e`           | yes    |
| ST: `runST` STUArray of Bool, `foldM`      | yes    |
| IO: literals, numbers, `forM_` ranges      | yes    |
| layout (indentation)                       | yes    |

Near (a grammar or pre-pass change, HASKELL.md "Next"):

- several equations, patterns in them: the pre-pass merges them
  into a case
- `where`: the pre-pass moves it in front, as a let
- functions as values, map / filter / foldr: l.bnf's apply (`e`
  `f` `y 42`)
- a Prelude in Haskell, as `cl-prelude.lisp`
- `show` / `print` of lists and Bools: a lib routine beside prin1
- a case alternative's guards, none true: on to the next
  alternative (a jump)
- arity errors that say so: a message from `\e`
- `div` `mod` with floor: a lib routine, or two \ ops
- nested patterns: the pre-pass, as nested cases
- `data`, constructors: needs a type tester (objects)
- functions in any order, mutual recursion: declarations made by
  the pre-pass (a prototype form in the grammar)
- lazy list tails (`[1 ..]`, `take`, `iterate`): a thunk object
  (HASKELL.md)

Hard, or slow on this machine:

- full laziness
  - why: a thunk per argument, a test at every use, 16 bit memory;
    a thunk's code runs in static frames, it can't re-enter
  - instead: strict, lazy list tails only; loops (`forM_`)
- partial application of an unknown function
  - why: an arity test and a heap object at every such call
  - instead: saturated calls, a lambda
- type inference, type classes
  - why: big C code, never on the 6502
  - instead: GHC checks the file; Eq Ord Show by the value's tag
- return type polymorphism (`read`, `mempty`)
  - why: needs the types
  - instead: one function per type
- user monads, `>>=`
  - why: higher order and dictionaries
  - instead: IO as statements, state passed by hand
- `String` as `[Char]`
  - why: a cons per char, 4 bytes each
  - instead: string literals; char arrays (later)
- deep recursion, not tail calls
  - why: R saves a frame a level; the 6502 JIT stops at 62
  - instead: an accumulator (T, a loop)
- Integer, Double
  - why: 16 bit words
  - instead: Int; scaled integers
- shared infinite structures (`fibs = 0 : 1 : zipWith ..`)
  - why: thunks kept alive, the memory grows
  - instead: an accumulator loop

---


## Optimizations

**Byte code generation:**

- Call Tree analyzis reuses stack-slots
- Peephole: minimize jump sizes from 2-3 bytes to 1 byte
- Peephole: one byte loading op for registers/most frequent vars
- Peephole: advanced (LOL) reuse of remaining ACC value of previous
  operation; may use associativey to reuse.
- Const eliminiation if they are not used
- Function elimination if they are not called (see below)
- Minimize allocated static memory area
- CSR: Common Subexpression Reuse (from temps); subexpressions inside the
  same function calculating the same thing are reused if they are stored
  in ACC or in a temp variable slot.

**What each one does, where it runs, what it saves:**

Measured on the 43 test programs (all .ivm together: 18697 bytes with
none of them, 17514 with all) and on `test-opts.c` (cycles on
`./ivm-asm`, the loops of its cases).

- Value numbering (ivm-gen.c `vn_temp`, while emitting; always on,
  `-DIVM_NO_VN`: off). The same chain computed again into a temp
  (`a[j + 1]` twice) becomes a load of the first temp. -40 bytes
  (0.2%), test-opts 0.3% faster.
- `&x` and value numbering. A store through a pointer may then hit a
  variable's slot. The grammar warns (`\"%Warning..."` in rule L); if
  value numbering kept a slot over such a store, parse.c compiles
  again without that.
- CSE and array swap (`IVM_CSE`: `gen_deadload`, `gen_swap`, bytecode
  passes; host only). A dead load is dropped; `t = a[i]; a[i] = a[j];
  a[j] = t` becomes one `A` op. -35 bytes (0.2%), 0.1% faster.
- `-O` (`IVM_OPT`: host only, `./pc`; `./parse` on the 6502 has no -O).
  Together:
  - layout: `register` vars in slots 0..31, globals 32..95, frames
    from 96;
  - frames packed by the call tree (`gen_pack`): functions that are
    never active at the same time share cells;
  - peephole (`gen_peephole`, then `gen_squeeze` removes the DEL
    fillers and fixes the jumps): `L xx` -> `xx` (one byte load),
    `? G rr` -> zjp (one byte jump), `S x L x` -> `S x`, `0 X` -> `Q`,
    dead code after a return / an always taken jump, constant branches.

  -1108 bytes (5.9%); byte-sieve-array 5.8% smaller and 4.7% faster,
  test-ifeq 14% smaller; test-opts 0.5% faster. Layout and packing
  alone make the code bigger (globals move above 31): the peephole's
  one byte loads are what pays.
- Not optimizations, but in the same pass: unused constants are not
  in the .ivm, and a DEL (FIXIPC) every 124 bytes of straight code
  for `ivm-fix`. This simlplifies interpretation saving about 4-5c
  for every opcode executed.

The sizes of this in the 6502 parse.sim (cc65): -O 3.6 KB (not
built, `-DIVM_OPT`), value numbering 2.1 KB, CSE 3.5 KB (not built,
`-DIVM_CSE`).

**JIT compilation:**

- Const propagation; all constants are put in code in place instead
  of loading
- Const reordering of operations.
- Loops compile highly efficient

- Array lookup/setting; addopts to size of indexing variable, size of
  array, constant index, constant pointer/array, setting constant value.

### ARM register allocation (`-Or`, ptest's `arm-Or`)

The hottest 16 slots live in ARM registers, for the whole program.
`ivm-jit.x -Or` uses all 16, `-OrN` the first N. Plain `arm` has
none: every slot is a load / store on `x19` (mem[]).

Why whole program is safe: slot numbers are already placed by the
call tree (frames live at the same time don't overlap). So a register
per slot number is as safe as the memory slot, nothing is saved around
a call.

**Scoring** (pass 0, `arm_score`):

- Every load and store of a slot, in any form, adds 20^loop depth x
  its function's weight.
- Loop depth: from the backward jumps (`arm_scan`). Everything between
  a jump back and its target is one deeper (at most 7). So a loop's
  variable, its limit and its body all score as loop code.
- A function's weight: 1 + the sum of its call sites, each its
  caller's weight x 20^depth of the call. From `main` down, 8 rounds
  (recursion: capped at 1e15).
- So a call inside a double loop multiplies the callee by 400.

**Allocation** (`arm_pick`, before pass 1):

- Greedy: the best scored slot gets the next register, 16 rounds.
- The registers, in order: x21-x28, x13-x17, x5-x7. Not used: x0-x4
  and x8-x12 (the lib's), x19 (mem[]), x20 (the cons routine).
- Not mapped:
  - a slot whose address is taken (`` ` ``): it must stay in mem[]
  - a number constant: already an immediate. Only if it's built
    (`movz`) inside a loop (a score of 20 up), then loaded once.
- `_start` loads the registers' start values (the slot's initial
  value, a const's value), then calls `main`.

**Code** (pass 1):

- A mapped slot is used in place, as an operand: `add x0, x0, x21`,
  `cmp x0, x22`, `ldr x0, [x23, x21, lsl #3]`.
- `I J H U` add to the register itself. The `n` loop step is
  `add x0, x21, #1; mov x21, x0; cmp`, no memory access.
- `R` saves and restores its frame through the same helpers
  (`arm_rsave`), so the registers holding that frame come back after
  the call.
- A loop head is aligned to 16 bytes (nops, run once on the way in).
  Then a loop's speed doesn't depend on where it lands. Without
  registers (plain `arm`) the loops wait on memory: aligning showed
  nothing there.


### ARM GC summary (`-G`)

`jit-arm.x -tarm -G` (with `-Or` or not): a program that conses
prints its GC's summary at exit, after its own output, as the
host's (ivm-gc.c gc_summary):

```
[GC] total:   29 collections, GC 16.508 ms of 309.309 ms run: 5.33%
[GC] pause:   1.152 ms the longest
[GC] pages:   4096, budget 4096
[GC] conses:  18284250
```

The times are the clock's since `_opgcinit` (the run, not its CPU).
The counts add up at each collection, no cost a cons. A program
that never conses prints nothing.

### Unused functions optimizations (`gen_drop_unused`, under `-O`)

Because frames are a static FORTRAN-style stack and there are no
forward calls, the call graph is a DAG (but for self-recursion: a
function calling itself). From `main` (or
the program entry) the compiler marks every reachable function; the
rest are unused.

What is removed and what is not:

|                   | removed                                                        | kept                            |
| ----------------- | -------------------------------------------------------------- | ------------------------------- |
| **bytecode body** | yes — replaced by a single `X` (return) stub                   | —                               |
| **frame slots**   | yes — packing does not reserve cells for them (`func_live`)    | —                               |
| **call vector**   | no — the vector table still has one entry per defined function | the slot points at the `X` stub |
| **symbol / name** | no (debug / `.sym` may still list it)                          | —                               |

So a large library of helpers that the program never calls costs almost
nothing in code size or `memsz`: their bodies and frames go away. The
vector table still has one word per defined function (nulled to the
stub, not deleted). That is intentional and cheap; compacting the
table would require renumbering every call site.

Example (`test-fun-unused.c`): `fat_dead` with many locals, and a
`dead_mid` → `dead_leaf` chain, never called from `main`. After `-O`
the dump shows three one-byte `X` bodies, their `frame` bases all
share the dummy cell, and `memsz` stays at the live frames only
(`used_leaf`, `used_mid`, `main`). Interpreters and the JIT all run
that image; a true zero-length body (no stub) collapses several
vectors onto the next live entry and breaks the JIT.

Requires `-O` (`IVM_OPT`). Without `-O`, unused functions stay in the
image in full.

## Deviations from standard C

What compiles, but is not what the C standard (or the usual compiler)
does. What does not compile is in the next section. Most are the
manual's **NOTE (silent)** cases, collected; many are checked by
[`man-quirks.c`](Tests/Compiler/man-quirks.c).

Numbers:

| C                                     | MeteoriC-65                                       |
| ------------------------------------- | ------------------------------------------------- |
| `int` is at least 16 bit, signed      | for now the word, **unsigned**, 16 bit (`short` `signed`: the same; may change) |
| `char` signed or not (the platform's) | unsigned: 0..255                                  |
| signed compares                       | unsigned, except `x OP 0` (a warning), `(int)a < b` |
| `printf("%d", -1)` prints `-1`        | `65535`: `%d` is `%u`                             |
| `-1` a negative number                | all its bits: 65535                               |
| `300 * 300` overflows `int` (UB)      | wraps: 24464                                      |
| `x / 0` is undefined                  | no trap: a value, the program goes on             |

Memory, layout:

| C                                                 | MeteoriC-65                                                                                                                                                  |
| ------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| a `char` field is a byte, packed next to the next | every field takes a cell (`sizeof(ivmvar)`): 2 bytes on the 6502, 8 on arm64; a `char` is its low byte                                                       |
| `sizeof(struct { char a; char b; })` is 2         | 4 (2 per field, the 6502's cell)                                                                                                                             |
| an array of structs: one element after the other  | SoA: all `x`, then all `y` (`&a[i]`, `a` as a pointer: errors)                                                                                               |
| `__striped`, `-S`                                 | not C: each field's low and high bytes apart too. A `char` field: one byte op, as a `char` array (no overhead; its high plane unused)                        |
| a local array with an initializer: set every call | an error without `static`: arrays are static, set once                                                                                                       |
| locals are on a stack, fresh each call            | a fixed frame: a local array keeps its contents between calls                                                                                                |
| a struct variable's name is the struct            | its address: `q = p;` works (C: an error); `p = q;` is an error (TODO: a memcpy, op `V`)                                                                     |
| `*NULL` is undefined (a crash)                    | reads 0 (`$00`-`$03` are 0); a write there breaks `NULL` and nil                                                                                             |
| re-entrant functions (a stack)                    | static frames; recursion is `R` (the frame copied to the heap around the call). An interrupt would call its handler the `R` way (as an apply), then it works |

The language, the preprocessor:

| C                                     | MeteoriC-65                                                                               |
| ------------------------------------- | ----------------------------------------------------------------------------------------- |
| C precedence (`a + b * c`)            | left to right, and only where that gives C's result: `a + b * c` is an error (not silent) |
| prototypes, any order                 | define before use (prototypes: an error)                                                  |
| `#include <stdio.h>` reads the header | skipped: a fixed library                                                                  |
| `#if NAME`: NAME's value              | always true (silent): use `#ifdef`                                                        |
| `printf` with any format              | a few forms; any other prints its format text, then the number                            |


---


## Not supported: a summary

|                                                                   | instead                      |
| ----------------------------------------------------------------- | ---------------------------- |
| nested calls needing two frames saved: `foo(x, bar(y, g(z)))`     | `t = g(z);` first (error)    |
| prototypes                                                        | define callee first          |
| `float` `typedef struct` `enum` `union` (`long`: a word, a warning) |                            |
| unary `-` on variables, `~`                                       | `0 - x`, `x ^ 0xffff`        |
| signed compares (but `x OP 0` is signed: a warning) / printing    | `(int)a < (int)b`, `x & 0x8000` |
| `a + b * c` (tighter after looser; `a < b + 1` is fine)           | `a + (b * c)` or `b * c + a` |
| assignment inside expressions                                     | separate statements          |
| `a[i]++` `a[i] += n` (`op=` on an element)                        | `a[i] = a[i] + n;`           |
| `*(p + i)`                                                        | `p[i]`                       |
| `&x` of a variable (ivm and jit, but not ivm-asm                  | an array of 1                |
| `do` `switch` `goto`                                              | `while`, `if` ... `else if`  |
| 2D arrays / complex (pointer) types                               | `m[r * COLS + c]`            |
| `#define` expressions / macros                                    | `const int`, functions       |
| TODO: ???? `#if NAME` (always true (for functions): silent)       | `#ifdef NAME`                |
| `printf` beyond the listed forms (silent)                         | split, `putchar`             |
| `struct s x, y;` `struct s {..} x;` struct copies, by-value       | one per line, pointers       |
| struct pointer arithmetic: `p++` `p + n` `p[i]` on a `struct T *` | `a[i].f`, `ps[i]->f`         |
