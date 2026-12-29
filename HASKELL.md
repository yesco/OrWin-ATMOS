# HASKELL.md - Haskell on the IVM (hs.bnf, ./mc FOO.hs)

A Haskell subset compiled by the grammar engine (parse.c), as l.bnf
does Lisp: hs-pre.awk turns the layout into { ; }, hs.bnf emits the
IVM's bytecode. Every backend runs it (ivm asm fix zsim jit zit arm):
no VM changes.

Started 2026-12-23. This file: the design (agreed and open), what
works, what's next. A design change, once agreed, goes in here.


## Feasibility: the short answer

Yes, a subset. It is l.bnf with ML syntax: a strict, untyped core
maps onto what exists (the SAFE tags, R / T, closures, the GC). Three
parts of Haskell are expensive on the IVM:

- laziness
- currying through unknown functions
- type inference / type classes

```
Haskell                    IVM / grammar
-------------------------  ----------------------------------
f x y (known f, saturated) a call 0xC0|vec, the last arg in ACC
self tail call             T (a loop)
non-tail recursion         R (frame saved on recurse_stack)
\x -> ..., where, let      l.bnf lambda / flet / labels
closures                   y 42 / y 43, region copy (XY_CLOSURE)
x:xs, [], head, tail       cons, : ops, car/cdr of nil = nil
Int, ==, <, + ...          SAFE tagged words; < > l.bnf's (below)
if, guards | c = e         ?G jumps (if / cond)
case on [] / (x:xs)        null test + car / cdr
show, print                \. (print tagged), prin1
GC                         ivm-gc.c mark-sweep cons pages
```


## Decisions (Jonas, 2026-12-23)

- Strict, except lazy list tails (later). Explicit closures
  otherwise
- A thunk is a typed object: the planned type discriminator (a type
  byte, objects >= 64; Jonas: & 32 for a thunk). See "Thunks" below
- Unknown functions: only saturated calls for now. Partial
  application of an unknown function: TODO
- Untyped: correct semantics, or an error / a warning (as c.bnf's
  precedence errors). Dynamic Eq / Show on the tags
- Strings: later. For now our atomic strings (literals: print only)
- The layout: a pre-pass, hs-pre.awk
- Files: .hs (Haskell's own: GHC / MicroHs run the same file)


## What works now

```
./mc test-fun-recurse.hs       compile and run (host VM)
./ptest 'hs-*' fun-recurse.hs  every backend
```

- Top level: `name params = body`, or guards
  `name params | c = e | otherwise = e`. One equation a function
- `main = do ...` (its value dropped, exit 0)
- Calls by arity: `f x (g y) z`, `f $ x`. The callee's parameter
  count decides the last argument (parse.c #arity). Too few or too
  many arguments: no match (an error)
- Tail calls: a call alone in tail position (no operator after it)
  is T for itself (a loop)
- Operators, Haskell's precedence: `* quot rem div mod` over `+ -`
  over `:` over compares over `&&` over `||`. Compares not chained
- `if then else`, `let {..} in`, `case xs of [] -> .. ; (y:ys) -> ..`
  in either order, `_`, guards in an alternative
- do blocks: statements, `let` (seen to the block's end)
- Lists: `[]`, `x : xs`, `[a, b, c]`
- IO: `putStr "lit"`, `putStrLn "lit"`, `print n`,
  `putStr (show n ++ " ")`, `putStrLn (show n)`,
  `forM_ [a .. b] $ \i -> body` (a loop)
- Ints: 15 bit (tagged: -16384..16383). Compares and show / print
  as l.bnf's: unsigned on the 16 bit VMs (6502), signed on arm (64
  bits, free there). Signed everywhere: ``a `slt` b`` `sle` `sgt`
  `sge`, `putd n` (MeteoriC.hs: `import MeteoriC (slt, putd)`, for
  GHC; the pre-pass drops the import)
- ST arrays: `runST $ do`, `newArray (0, n) True / False`,
  `readArray`, `writeArray` (Bool: a byte), `forM_ [a, b .. c]`,
  `foldM (f x) z [a .. b]` (STUArray, below)
- Dropped by the pre-pass: type signatures, `import`, `module`

Tests (the same .out as their .c / .l, or their own):

```
test-fun-recurse.hs          fac fib (R), as the .c .l
test-hs-ops.hs               precedence, quot rem, compares, && ||
test-hs-list.hs              [], :, case, R / T over lists, guards
test-hs-sieve-strict.hs      the list sieve, strict, to 255 (53):
                             drops is filter (6502 JIT: too deep)
test-big-hs-sieve-strict.hs  the same, 3..16383 x 10 (arm, GHC)
test-*-limitedrecur.hs       drops tail calls only, the list
                             reversed (twice the conses): the 6502
test-hs-sieve.hs             the lazy one-liner, to 255: fails
test-big-hs-sieve.hs         the same, 2..16383 x 10: fails
test-hs-st-bind.hs           x <- e in a do
test-hs-st-bind-shadow.hs    x <- f x: the earlier x
test-hs-st-array.hs          newArray readArray writeArray foldM
test-hs-signed.hs            slt sle sgt sge putd (MeteoriC.hs)
test-byte-sieve-prime.hs     the byte-sieve, as the .c: 1899
test-big-byte-sieve.hs       the same, 10000 rounds (arm, GHC)
test-*-inlined.hs            step inlined by hand: the reference
```

### The sieves

Haskell's classical sieve is not the byte-sieve's algorithm:

```
sieve (p:xs) = p : sieve [x | x <- xs, x `mod` p /= 0]
```

Each prime filters the rest: trial division, where the byte-sieve
crosses out (O'Neill, "The Genuine Sieve of Eratosthenes"). The
same count (1899 odd primes to 16383), another amount of work, so
its own names (test-hs-sieve*, not test-byte-sieve-array.hs):

```
odd 3..N    primes  mod tests  conses     peak live (strict)
N = 16383     1899  1,826,526  1,820,234  54,600 B
N =  2047      308     49,151     48,436   6,816 B
N =   255       53      1,511      1,437     840 B
```

- strict (what compiles today): the whole list is live while a
  prime filters it. 54.6 KB at 16383: no room in the 16 bit IVM
  (64 KB in all, the host VM's heap 32 KB). So two sizes: 255
  everywhere, 16383 x 10 as a test-big (arm, GHC)
- 255, not 2047: to 2047 it is right on zsim but 325 M cycles
  (5 minutes on a 1 MHz Oric), the host JITs time out (30 s), and
  the asm VMs (ivm-asm ivm-fix) run out of conses: they still have
  ivm.c's block cons, no GC (TODO.md NEXTGC; the JIT's images have
  the 6502 GC, ivm-lib.asm: zsim was right).
  The GC dominates there: each collection marks the whole live
  list (6.8 KB), about 6,600 cycles a test. To 255: 1.69 M zsim
  cycles, every backend
- lazy (the one-liner): a chain of filters, a closure each (p and
  the stream it reads), one a prime: 1899 at the end. A number
  flows through the chain: the live memory is the chain, not the
  list. On the IVM: l.bnf's closures copy a frame region each,
  1899 of them too big; a thunk with only its free names would fit
  (Thunks, below)
- the round loop's `n < 0` guard: GHC is lazy, a count passed on
  and never read is never computed (only the last round ran). The
  guard reads it each round; for us (strict) it costs a compare
- the byte-sieve's own algorithm in Haskell: an array (STUArray in
  the ST monad, or accumArray). Updating in place needs the array
  to have one reference (uniqueness, or the ST monad's discipline):
  an analysis we don't have. TODO, with mutable arrays


Measured: "Costs" below.


Measured (2026-12-25, ./ptest 'hs-sieve*' 'big-hs-sieve*'):

```
test                       zsim cyc  arm-Or us     B   ghc us
hs-sieve-strict.hs           fails       626  3,114   10,130
  -limitedrecur          1,686,033       641  3,258   10,355
big-hs-sieve-strict.hs           -   351,682  3,410   83,173
  -limitedrecur                  -   515,309  3,586   68,592
big-hs-sieve.hs (lazy)           -         -      -   97,346
```

GHC's startup is about 12 ms (an empty main). On the big one,
10 rounds, GHC is 4.2 x arm-Or (the reversing one: 7.5 x).

jit-arm -G (the GC's summary at exit), the big one:

```
                    collections  GC ms  run ms    GC %   conses
big-hs-sieve-strict          29   16.5   309.3    5.33   18.3 M
  -limitedrecur             204   43.4   470.7    9.22   36.5 M
```

GHC (+RTS -s): 131 MB allocated, 328 KB live at most, 25
collections, 4 ms GC, 68 ms computing. A bigger start heap doesn't
help us (GC_START 1 / 4096 / 65535 pages: 0.33 s user each): the
cost is computing, the cons op (a lib call), `rem`, the calls.

jit-arm -Cb (cons by a bump, no GC): 403 ms, slower than the GC's
353: the kernel zeroing fresh pages (sys) outweighs the 5% GC.

### arm: the drops loop, a log

big-hs-sieve-strict's time is in drops (the filter). One fix at a
time, each a row (./ptest big-hs-sieve-strict.hs: user + sys, -T
three digits; a new row's before is measured the same day):

```
date        commit   change                  arm-Or us     B  ins
2026-12-25  28c8628  start                     352,855 3,474   50
2026-12-26  dda099d  #typed car / cdr          324,383 3,410
                     ? zj -> cbnz              315,810 3,394
                     L x S x peephole          310,070 3,378   41
2026-12-26 (-T, the machine ~10% slower this day):
            f203b47  before                    344,217 3,378   41
            dcf281a  known non-nil, = 0 cbnz   339,405 3,354   38
                     ldp: car and cdr in one   336,635 3,338   33
2026-12-26 (-T, a quiet machine: 2 pairs, new / old alternating):
            dcf281a  before                    318,653 3,338   33
            f0c8a40  R save: live slots only   301,920 3,322   29
2026-12-29 (one binary, its run timed: user + sys, the best of 3):
            f0c8a40  before                    330,000 3,338   29
            6274c9b  cons inline (-Ci, opt-in) 260,000 3,602   29
            (next)   the default: hot inline   230,000 3,642   29
```

ins: drops' arm instructions a step. All of them: -12.1%, then
-2.2% and -5.3% on the day's machine, -152 B, 50 -> 29
instructions.

- #typed (hs.bnf, BLOB_TYPED): a car / cdr only ever sees a cons
  or nil (the types), so arm_lisp_steps drops the number / t
  tests. The types are known without inferring them: the program
  type-checks (GHC), hs.bnf trusts that (the signatures dropped).
  Lisp keeps the tests: test-big-lisp-sieve-strict.l, the same
  sieve in l.bnf, arm-Or 350,833 us (sbcl 584,859)
- `? zj` (case's [] test: S t ??G) was cmp, cset, cbz: one cbnz
- `L x S x`: a tail call's unchanged parameter loaded and stored
  back, a missing gen_peephole rule (all languages: ptest-host 69
  tests smaller)
- ptest-host: -limitedrecur 521,688 -> 477,091 us (-136 B)
- known non-nil (aj_nn): the cbnz's target, reached by it only,
  knows the slot it tested isn't nil: that slot's car / cdr there
  lose their cbz (hs.bnf; plain Lisp too, not SAFE's)
- `= 0` then a zero jump: cbz / cbnz, no cmp (x `rem` p == 0)
- `@w S a D w S b`, w known non-nil, all in registers: one
  ldp xa, xb, [xw] for the six (a case's (x:ys))
- R save (a self call's): only the slots read after the call,
  the 6502's r_live / r_call_end reused on arm. drops saved 6
  registers (3 stp + 3 ldp), now only x (one str + one ldr)

- cons inline (-Ci, 6274c9b): no call, 98.4% of the conses
  - x27: a mark word's free cells; x28: its cell 0
  - _opconsw refills them
  - the lisp twin -16%
  - details: GC-DESIGN.md "Speed log"
- the default (next):
  - a site weighing 20 up (ARM_CONSW, -CiN): inline
  - other sites: bl _opconsi
  - -Co: the old lib call
  - against -Co: -26% (user + sys, the best of 3)

Left: thunks' env asks r_live's question too: which slots are
read.

## Implementation in detail

Three pieces, each doing as little as it can:

```
foo.hs --hs-pre.awk--> foo.pp --parse.x hs.bnf--> foo.ivm
         layout { ; }            grammar + #arity
```

./mc runs both (EXT-pre.awk, then EXT.bnf), as for .b. ptest's
LANGS has `"hs": ("mc", "-hs")`: its TMP copy is test-NAME-hs, its
.out the shared test-NAME.out (or test-NAME.hs.out).


### 1. The pre-pass: hs-pre.awk

Why a pre-pass: the grammar engine reads characters, it has no
columns. Layout is the only part of Haskell's syntax that needs
them, so it becomes explicit braces first (legal Haskell: the
Report's own desugaring). Line for line, so an error's
foo.pp:LINE is the source's line.

The state: a stack of blocks, each its column and its keyword.
The top level is a block at column 1.

For each line (blank and comment-only lines: as they are):

1. A type signature (`name ::` at column 1), `import`, `module`:
   dropped, an empty line kept
2. A block opened on an earlier line, its column unknown yet: this
   line's first token sets it
3. Left of the innermost block's column: close it (` }` at the end
   of the last line kept), again while left of the next one
4. At the block's column: a new item. In a block: `; ` before the
   line. At the top level: ` ;` after the last line kept (each
   declaration ends with ;, what rule P wants)
5. The line's tokens (scan): strings, chars and `--` comments
   copied as they are. A word:
   - `do` `of` `where` `let`: `{ ` after it, a new block. Its
     column: the next token's on this line, or (none) the next
     line's. A source `{` after the keyword: no layout for it
   - `in` with a `let` block innermost: `} in`, the block closed
   - `_`: `_1` `_2` ... (below)

At the end: every block closed, ` ;` after the last line.

```
main = do                      main = do{
  let x = 3                      let { x = 3 }
  print (x + 1)          ->    ;   print (x + 1) } ;
```

The wildcard: `_` is a name of its own, each one new. The grammar
declares a pattern's names with `\+`; two `_` in one pattern would
be one name declared twice, so the pre-pass numbers them.

Simplified, compared to the Report:

- parse-error(t): the Report closes a block where the parser fails
  (`let x = 1 in` on one line, `(case x of ...)` closed by the `)`).
  Here only `in` does it
- a line starting with an operator at the block's column (rare) is
  a new item here, a continuation in the Report
- tabs: to the next multiple of 8, as the Report


### 2. parse.c: #arity

l.bnf's calls are `(f a b)`: the `)` says which argument is the
last. Haskell's `f a b` has no `)`, and the last argument is
special in the IVM: it stays in ACC, the others are stored in the
callee's parameter slots (`\l`). So a grammar line `#arity`
(bnf2bin.c bnf_arity, host only: BNF_TEXT) changes three
directives. Under `#ifdef BNF_TEXT`: the cc65 parse.sim is the same
code as before.

`\l` (after each argument, rule Z):

```
np = frame_nparams[callee]
arg_i >= np         no match (an argument too many)
arg_i + 1 >= np     the last: stays in ACC
else                S to its parameter slot (as before)
```

`\e` (rule Z's end): `arg_i != np` is no match. A partial
application, or an argument too few, fails to parse (an error, not
a wrong call).

`\a\i` (a variable, match_ident): never a function's value cell.
`\f` declares a variable named as the function (Pascal's `f := x`
returns x). Inside `fac`, `n * fac (n - 1)` read `fac` as that
variable: `n * fac`, then `(n - 1)` left over. With #arity a name
whose variable is a function's ret_slot is not a variable.

The callee is known at \l and \e: rule F matched it (\h\i), so
it's stack[sp - 1].func_vec. A variable callee (0xff: apply)
keeps l.bnf's rule (a `)` next): unused by hs.bnf so far.

How a grammar uses it: one line `#arity` in the .bnf (as `#tagged`
`#signed`): a switch for the whole grammar, not a directive in a
rule. No rule can turn it off or on.

Host only. bnf2bin.c reads a grammar's text under BNF_TEXT (the
host's parse.x: `#if` lines, `#=` comments, these flags). The
6502's parse.sim has no text reader: it loads c.bnf.bin, a
ready-built rule table, and the flags aren't in the .bin. So the
#arity code is under `#ifdef BNF_TEXT` (cc65 compiles the same code
as before), and hs.bnf, as l.bnf SAFE (#tagged), compiles on the
host only. On the 6502 it would need the flags in the .bin's
header (a byte).

No overloading: a name is one function, one parameter count
(frame_nparams[vec], set by params_end at \r). A second
definition of the name is an error. Haskell has no overloading by
arity either: a function's equations all take the same number of
arguments; its overloading is type classes.

How it reads, with Z = `$X\l\<|\x24 $E\l\e|\e`:

```
f 1 (g 2) 3      X 1: \l stores it    X (g 2): \l stores it
                 X 3: \l, the last    X ;: fails   \e: 3 = np
```

Every argument is an atom (X): `f g x` can never be read as
`f (g x)`. `$ e` is the last argument, the whole expression after
it.


### 3. hs.bnf: values

l.bnf SAFE's representation, by the grammar's flags:

```
#tagged    \d numbers n << 1 (a number literal 3 is the const 6)
#signed    BLOB_SIGNED: the \ ops (\< \> \x \d \m \.) signed
#arity     above
```

```
Int     n << 1, even, -16384..16383
[]      0 (nil)
x : xs  a cons (c op, ...11): car x, cdr xs
Bool    0 / 1, raw: what the compares leave in ACC
string  a literal only, inline (the " op)
```

Bool is raw 0 / 1 because `if` and guards test with `?G` (jump
when 0): the compares' result is used as it is, no tag work. The
price: True (1) is odd, so a Bool printed by `\.` reads as a
string at address 1 (see Limitations).


### 4. hs.bnf: functions and main

```
P=\fmain\`m\o\{\r = $E\}\z[Q]\`i\o;\<
|\o\f\`m\{$A\r$B\}\z[X]\`i\o;\<
```

As l.bnf's defun: `\f` the name (a vector, a frame), `\{ \}` its
scope, A its parameters (`\p`, each a word), `\r` the parameters'
end (params_end: the last one goes to FR_ACC), `\z` the frame's
size, `\`m \`i` the code mark (nested functions go before it).
main: its value is not returned, `Q` (exit 0).

A body (B) is `= $R` or guards (G):

```
G=\|otherwise = $R
|\| $E[?G\x] = $R[\y]\<
|[0X]
```

Each guard: its test, `?G` over its body to the next guard. The
body is in tail position (R): it returns. No guard true: returns 0
(GHC: an exception; TODO an error exit).


### 5. Tail position (R) and tail calls

R is an expression whose value is returned. `if` and `case` in R
put R in their branches: each branch returns, no jump to an end.

A call alone in R is `[\vX]`: \v sees the X after it. A self call
there is T (call_save: `tail`), a jump to the entry: a loop. Any
other call is a call and an X.

"Alone": hs.bnf can't backtrack out of a rule that matched (it is
a PEG). `f x + 1` must not take `f x` as R's call and fail at
`+`. So R's call alt ends with a look ahead, `\;c` (fail if the
next char is c), for every operator's first char:

```
|\h\i$Z \;+\;-\;*\;/\;=\;<\;>\;:\;&\;.\;!\;^\;`[\vX]
```

`|` is not in the list: a guard after a tail call starts with
`|`. So `f x || y` in tail position is an error (no match), not
wrong code: write `(f x) || y`. The ws gap before the look ahead
skips a `--` comment, so `f x -- note` is still a tail call.

```
len xs n = case xs of            0003  zj11 >0015 @07 S05 D07 S06
  (_:ys) -> len ys (n + 1)             S04 <03> +0e T0100 X
  [] -> n                        0015  <03> X
```

`T0100`: len's self tail call, ys staged (`S04`), n + 1 in ACC.

Non-tail self calls are R (call_save: the frame saved on the
recurse stack, restored at its X):

```
sumL xs = case xs of             0007  @04 S05 D04 S06 R000107
  [] -> 0                              <06> R80 +05 X
  (y:ys) -> y + sumL ys
```


### 6. Expressions: the operators

The precedence ladder, one rule a level, loosest first. Each is
`X=$Y$x`: the left operand (Y) in ACC, then x's operator and its
right operand.

```
E   if let case do, else O
O   ||                       N   &&
C   == /= < <= > >= (not chained)
L   :  (right: L calls itself)
S   + -                      M   * quot rem div mod
F   application, the builtins
X   an atom: a simple q, ( E ), (- M), [ .. ], a 0-ary call
```

The right operand, two ways (as sql.bnf's):

- simple (q: a variable, a number, [] True False otherwise) with
  no tighter operator after it (`\;` look ahead): used in place,
  `+ slot`. `n - 1` is `-fd` (fd: the const 2)
- anything else: ACC to a temp (`[S\j]`), the right into ACC,
  the op on the temp. \j drops the temp when the left was a plain
  load (its slot is used). Not commutative (- quot rem div mod):
  the right to a second temp, the left loaded back

Compares with the right in ACC are swapped: a < b with b in ACC is
`\> a`. `<=` is `\> ?` (not greater).

`&&` `||` jump (short circuit):

```
a && b     a ?G[F] b _[E] F: 0 E:
a || b     a G[E] b E:
```

`div` `mod` emit `\d` `\m` (C's truncation) and a warning: Haskell
floors (they differ on negative operands). `quot` `rem` are exact.


### 7. Application and the builtins (F)

F is tried before X. Its alts, in order: the builtins (literal
patterns), then `\h\i$Z[\v]` (a call of a known function), then X.

```
putStrLn ""                   N
putStrLn "text"               " text \0 N
putStrLn (show e)             e \. N
putStr "text"                 " text \0
putStr (show e ++ " ")        e \. O ' '
putStr (show e)               e \.
print atom                    atom \. N
forM_ [a .. b] $ \i -> body   a loop (below)
```

These are patterns, not functions: `putStr (show x ++ " ")`
matches as a whole, as sql.bnf matches its forms. `show` and `++`
alone don't exist (yet). Writing tests this way keeps them valid
Haskell (GHC runs the same file).

`putStrLn ""` has its own alt: `\u` (a string's body) fails on an
empty one.

forM_ is l.bnf SAFE's dotimes with a start:

```
main = do                 <0a> S05 <0b> S06 <05> S07
  forM_ [1 .. 3] $ \i ->  L:  <07> \>06 G0e >X     i > b: out
    print (i * a)             <07> \x04 \. N       the body
                              <07> :12 S07 B L     i + 1 (tagged)
                          X:  0
```

`:12` is op `:` add# 2: + 1 on a tagged number. The bounds are
evaluated once, before the loop.


### 8. let, do and the slots

```
V=\'w\+ = $E[S\1]$v           let's bindings: declare, store
D=do {\{$d\}                   a do block: a scope
d=}[]|; \<|let {\{$V$d\}|$E\w\<
```

`\w` frees a statement's temps (next_slot back to where the rule's
iteration began). The first version had `let {$V\<` in d and a \w
in V: the let's own variables were freed with the temps, the next
statement reused their slots (test-hs-ops.hs printed 12 for
1 + 2 * 3). Now a let in a do opens a scope of its own and the rest
of the block is parsed inside it (`$d`, not `\<`): \w in that inner
d frees only what came after the let.


### 9. case on lists

The scrutinee is in ACC (R / E: `case $E of {$K`); K's alt stores
it to a temp. Two alts, by which pattern comes first, the same for
the tail form (k: `$R`, no jump to an end):

```
[] first:      S t ??G[C]  nil-body _[E]
               C: L t car S x  L t cdr S xs  cons-body  E:
(x:xs) first:  S t ?G[N]  L t car S x  L t cdr S xs
               cons-body _[E]  N: nil-body  E:
```

`??G` jumps when ACC != 0 (a cons), `?G` when 0 ([]). car is
`:a0` (the : op's C..R form), cdr `d`. In the listing the
peephole makes `zj` (a zero test and jump) and `@04 D04` (car /
cdr of a slot) of them.

The pattern's names are declared (`\+`) in a scope of their own
(`\{ \}`) around their body.

An alternative's body is `-> e` or guards (h, tail j): a false
guard jumps to the next one, none true gives 0 (GHC: falls through
to the next alternative; TODO).

The captures count every result in the alt, `$E` too: in the []
first alt the temp is 1, the [] body 2, x xs 3 4. The first
version numbered them 1 2 3 and stored into slot 0.


### 10. Grammar pitfalls met

Kept here: the next rules will meet them too.

- `[` `]` in a pattern are a production: `\[\]` matches `[]`. A
  bare `[]` in rule q was an empty production, it matched every
  operand as nil
- `$` is a rule call, `\$` a directive: a literal $ is `\x24`
- captures: per alt, every `$X` and `\t \j \+ \i \d` result counts
- a rule that matched is not backtracked into (PEG): order alts
  long first, and use `\;` look aheads where a shorter match would
  stop too early (the tail call)
- `\"W:text"` warns once per source place (div, mod)


## Costs

What each Haskell form costs, about (bytecode bytes, after -O; the
6502 JIT's code is 3.4 to 6.2 times the .ivm, zsim's B/ivm in the
tests below):

```
form                    code                       bytes
x + 1                   L x  + c                     2-4
x + y * z               L y \x z +x                  5-7
f a b (known)           a S p1  b  (vv)              5+
self tail call          staging  T nn vec pv         4+
self call, not tail     R vec nn fsz ... R80         7+
[] / (x:xs) case        S t zj  @t S x D t S xs     11
x : xs                  S t  xs  c t                 4+
[a, b, c]               3 x (S t) 0 3 x (c t)       15
forM_ loop              setup 10, a round 10        20
```

Per call R saves the frame on the recurse stack (malloc'd, on the
VMs) and restores it at X: recursion over a list is R per element,
an accumulator (T) is a jump. Prefer the accumulator form (`go n
acc`), as in C.

Measured, the same program in three languages (zsim cycles, 6502
bytes):

```
test-fun-recurse    zsim cyc   bytes
.c                   219,249     735
.l                   241,613     715
.hs                  303,914     984
```

The .hs calls putn (a function), the .l has putn inline.

Every backend, the new tests (./ptest 'hs-*' fun-recurse.hs):

```
test               ivm cyc     zsim      jit      zit  arm-Or us
hs-ops.hs          392,612   23,567    3,574    3,377        550
hs-list.hs       2,655,162   65,536   32,096   25,976        584
fun-recurse.hs  21,040,642  303,914  312,757  288,206        545
```

(hs-list's 65,536 is real: 49 elements are 65,123, about 413 a
element.)


## Limitations (now)

Errors, not wrong code:

- Define before use: a call finds its callee in the symbol table
  (\h\i) and its arity in frame_nparams, both made at the
  callee's \f .. \r. `main` first, or two functions calling each
  other (even / odd): "undefined function". Workaround: order the
  file callees first. Mutual recursion: no workaround yet (a
  forward declaration, below)
- One equation a function, its parameters plain names. A second
  `f ...` line, or a pattern (`f 0 = 1`, `f (x:xs) = ..`): a parse
  error. Workaround: one equation with a case. TODO, below
- No `where` (TODO)
- No higher order: a function as a value, map / filter / foldr with
  a function argument. A parameter can't be called
- Partial application, a call with an argument too many or too
  few: no match. The message is the furthest failure, often
  misleading ("undefined function: print" for `print (f 1)` with f
  of two). TODO: "f takes 2 arguments"
- `f x || y` in tail position: write `(f x) || y`
- Anything not listed in "What works now": a parse error

Wrong without an error (to fix):

- `print` / `show` know numbers only. A list prints garbage or
  nothing, a Bool nothing (True, 1, is odd: read as a string at
  address 1). Workaround: print a list with a function (putList in
  test-hs-list.hs), a Bool through `if b then 1 else 0`
- `div` `mod` truncate (C's), Haskell's floor: they differ when an
  operand is negative. A warning at each use; `quot` `rem` are
  exact
- No guard true: 0 (GHC: the next equation / alternative, or an
  exception)
- Int wraps at 15 bits (GHC: 64)
- A negative compares as big on the 16 bit VMs (6502): `-1 < 0`
  is False, `print (-1)` prints 32767 (unsigned, as l.bnf: a sum
  past 16383, the byte-sieve's `i + p`, still compares right).
  arm: signed, right. Signed: `slt` .. `putd` (MeteoriC.hs)

Limits of the machine:

- Non-tail recursion past 62 deep hangs on the 6502 JIT (the
  hardware stack, no check: test-lisp-recurse-deep.l). Haskell
  recurses over lists more than C: `sum [1 .. 100]` written as
  `x + sum xs` is too deep there. The VMs and arm are fine.
  Workaround: an accumulator (a tail call: T, no stack)
- Int is 15 bits; no Integer, no Double
- No type classes, no `data` yet


## STUArray: the byte-sieve in Haskell (2026-12-25)

### Why

The list sieves (test-hs-sieve*) are Haskell's classic but another
algorithm: 1.83 M `rem` tests and 3.6 M conses a round where the
byte-sieve crosses out about 17 K times. GHC too is 50 x our C
there: the algorithm, not the language. The byte-sieve's own
algorithm in Haskell is a mutable unboxed array (STUArray) in the
ST monad (ST: a state thread; runST's type keeps the array from
escaping).

### The program: test-byte-sieve-prime.hs

As test-byte-sieve-prime.c (the .p .b .4th): the array allocated
once, 10 rounds on it. GHC checks the same file (`primes: 1899`).

```haskell
-- cross out i's prime's odd multiples, count it
step :: STUArray s Int Bool -> Int -> Int -> Int -> ST s Int
step flags n c i = do
  f <- readArray flags i
  if f
    then do
      let p = i + i + 3
      forM_ [i + p, i + p + p .. n] $ \k ->
        writeArray flags k False
      return (c + 1)
    else return c

-- one round on the flags: all True, the primes counted
sieve :: STUArray s Int Bool -> Int -> ST s Int
sieve flags n = do
  forM_ [0 .. n] $ \i -> writeArray flags i True
  foldM (step flags n) 0 [0 .. n]
```

`rounds` (a self tail call: T) calls `sieve` k times, `primes k =
runST $ do` makes the array once. No STRef: foldM's accumulator is
the count. The array is passed to functions: a word, a pointer;
ST's type says nothing else holds it.

### The mapping

```
Haskell                          IVM
-------------------------------  ---------------------------------
x <- e  (in a do)                e  S x   (\`- \`=: e sees the
                                 earlier x)
runST $ e                        e
newArray (0, n) False            n :21 :11  M p   (zeroed)
newArray (0, n) True             the same, then m p 1 (memset)
readArray a i                    i :21 S t  [a t   (a Bool: 0 / 1)
writeArray a i v                 i :21 S t  v  ]a t
forM_ [0 .. n] .. writeArray     m a v   (a memset)
  a i True / False
forM_ [a, b .. c] $ \k -> e      step = b - a; k = a; while
                                 k <= c: e, U k step
foldM z [a .. b] $ \c i -> e     c = z; i = a; while i <= b:
                                 c = e, i + 1; the value c
```

`foldM (f x) z [a .. b]`: hs-pre.awk eta-expands it into the
lambda form (`\fold'c fold'i -> f x fold'c fold'i`), the bounds
before the body: a call needs all its arguments.

### Performance (10 rounds, 2026-12-25)

```
test (10 rounds)        zsim cyc     B   arm-Or us      B
byte-sieve-array.c    11,582,423   540       1,180    953
byte-sieve-prime.c    13,336,869   621       1,118  1,065
byte-sieve-array.l    14,500,609   616       1,522  1,113
byte-sieve-prime.hs   29,967,133   966       1,539  1,738
  -inlined            25,625,847   935       1,391  1,682
```

B: the image (zsim: the 6502's .sim; arm-Or: the executable).
zsim .hs: 2.25 x the .c's malloc variant. A 10 round arm-Or run is
too short to time well (1,925 / 1,539 us on two runs). GHC:
14,093 us a run (992,656 B), nearly all its startup. 10000
rounds (test-big-byte-sieve, native only):

```
test-big-byte-sieve          ms         B   vs .c
.c  arm-Or                 518.7       937  1.00 x
.c  clang -O               678.0     5,552  1.31 x
.l  arm-Or                 523.2     1,081  1.01 x
.l  sbcl                   889.0    29,504  1.71 x
.hs arm-Or                 844.2     1,706  1.63 x
.hs arm-Or, -inlined       743.8     1,650  1.43 x
.hs GHC -O2              3,048.8   992,376  5.88 x
```

B: the executable (clang: its ELF; sbcl: its .fasl,
prelude + test; GHC: stripped).

GHC is slower here (its foldM over a list and the stride forM_
not fused into loops? a Bool STUArray bit-packed? not checked);
on the list sieve, allocation and closures, it is 4.2 x faster
than us.

`foldM (step flags n)` calls step for each element, 81,910 calls
(three arguments into step's frame, the call, its entry). Inlined
by hand (test-byte-sieve-prime-inlined.hs, test-big-byte-sieve-
inlined.hs: the references for an inliner): zsim -14% (25.6 M),
arm-Or -12%. Most of the gap to the .l is elsewhere: its inner
loop is 10 ops to the .l's 11. Next: the JIT's code for the two
inner loops side by side (6502, arm), cycles per iteration.

### Open

- inline step (above)
- the array's memory: M, never freed (one array a program here).
  A runST allocating per call needs its F (rule T: runST's
  statements, the F paired with the M) and a real free in ivm-lib
  (free is a no-op there and on the host soft heap)
- GHC's Bool STUArray is bits (packed); ours bytes: the same
  results, 8 x the memory
- an Int array: a word array, the loop's word memset (none yet)


## Next, easiest first

0. Inline a function called from one place (STUArray above:
   foldM's step), the byte-sieve near the .l
1. More equations a function, the pre-pass merges them into a case:

       f [] = a                f a1 = case a1 of { [] -> a
       f (x:xs) = b      ->    ; (x:xs) -> b }

   One argument first; several: nested cases (patterns that are
   plain names: no case)
2. `where`: its bindings before the body. Code marks (\`m \`c \`i)
   move the code, but the names must be declared first: the
   pre-pass moves the where block in front as a let (guards: the let
   around all of them)
3. Higher order: a function as a value (\v, as l.bnf's #'f) and a
   saturated call of a variable (apply, e / f / y 42). Then a
   Prelude in Haskell itself (map filter foldr foldl zip take ++
   length reverse), as cl-prelude.lisp
4. `show` / `print` of a list and a Bool: Haskell's [1,2,3],
   True / False (a lib routine beside prin1, or the Prelude)
5. Lazy list tails (thunks, below): `[1 ..]`, `take`, `iterate`,
   `zip xs (tail xs)`
6. `data`: constructors (below)
7. Nested patterns: `f (Just (x:_))`. A match compiler, or the
   pre-pass desugars them into nested cases (TODO)
8. Partial application of an unknown function: a PAP object (the
   eval / apply model). TODO
9. `div` / `mod` with floor semantics (a lib routine, or the \ ops)
10. Define before use: Haskell's order is free. The pre-pass knows
    every top level name and its parameter count (the first
    equation's): it could emit declarations first. The grammar has
    no prototype form for a function yet (c.bnf's \q is a struct's).
    A design question for Jonas


## Thunks (lazy list tails)

A thunk is an object (the type discriminator):

```
type byte    THUNK (& 32 set, >= 64)
code         the vector to run (no arguments)
env          its closure's region (as y 42), or 0
value        once forced
```

Forcing: test the tag (an object, THUNK), run it, write the value
in, mark it forced. Every use of a tail then needs "forced yet?":
cdr becomes cdr + a test.

Different thunk types? One type, with its state in the type byte:

- unevaluated
- being evaluated (a black hole): forcing it again is a loop
  (`xs = 1 : tail xs`). On the IVM it matters more: a thunk's code
  runs in static frames, forcing one inside itself would overwrite
  them
- evaluated: the value inside (an indirection). A name that still
  holds the thunk reads it from there

So one type, three states (2 bits). A second type only if the code
can't fit: an evaluated thunk could also be replaced where it's
read (the cons's cdr), but a copy of it in a variable still needs
the indirection.

The cost to check: l.bnf's closures copy the whole region of the
outermost function's frames. Per thunk that is too big: a thunk
needs only the names it reads. Open: a small env (only the free
names) for thunks.


## data (constructors)

What a constructor needs:

- a tag, unique, to test in case (`case m of Just x -> ..`)
- its fields (n words)
- a name to print (show, dynamic)

An atom (a symbol) as the tag gives all three: unique, its name for
show, no numbering to keep. Running numbers would be smaller (a
byte), but show then needs a table. Proposal: the atom, in the
object's first word after the type byte; fields after it. A
nullary constructor (Nothing, True ...) is the atom alone (no
object).

Needs from the VM: "is this an object of type T" and "its tag" (a
tester, Jonas: a function that returns the type, or checks a
pointer's type).


## Reference compiler: GHC (ptest's ghc)

GHC 9.12.2 (Termux's package) runs the same .hs files: they are
valid Haskell. All three tests' outputs are GHC's, byte for byte
(their .out files were written by hand first, then checked).

ptest's `ghc` row (a .hs, on an aarch64 host, as clang for a .c):

```
ghc -O2 -optl-s -v0 -outputdir T.ghc.o -o T.ghc.x T.hs
```

- native, timed as clang (bench, us), cached in TMP/*.ref while the
  source and ghc don't change
- static: GHC links its own libraries (base, the RTS) in by
  default; `-static` changes nothing. A fully static binary
  (`-optl-static`) fails: Termux has no static libc (the same as
  clang.s, which uses clang-mini.c)
- size: the stripped executable, about 1 MB (the RTS: a GC, a
  scheduler): no use as a size reference, only for its time and
  its output
- the comparison it is for: arm-Or (our JIT's aarch64 code) against
  GHC's native code, the same program

MicroHs (small, its runtime in C) would be a second one; not
needed while GHC is there.
