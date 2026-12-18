# CALLS-DESIGN: calls, frames, saves

The design of the IVM's calls: which ops call, what each does to which
frame, the cases a compiler has to emit, and where it should go. Kept
current: a change to a call op, or to this plan, updates this file.

Started 2026-12-10, from test-lisp-apply-recurse.l (a function called
again through apply while it runs: its frame overwritten).


## Terms

Frames are static: one per function, at fp[vec] (the blob's fp
table, looked up, never an operand). A call into a frame that is still
in use (live) overwrites it, unless someone saves it first.

```
S   source frame: the caller's (fp when the op runs)
T   target frame: the callee's (fp[vec])
O   outer frame: an outer call's, its staged args live while an
    inner call runs: foo(a, g(b)) when g reaches foo
P   tail proxy (pvec, in the header): T's and R's staged args
A   apply proxy (pv, an operand now): e f y's staged args
```

Live: a frame is live while its function is on the call chain (it
called something that has not returned yet).

fsz: how many cells of a frame to save, from its base: header,
params, the locals live at the call (compile time: next_slot - base,
trimmed). Below 128: bit 7 is free for a flag.

Listing notation (ivm-print.c): `(05)` is a call 0xC0|5, `<0d>` a
short load (0..31), `L2d` `S16` a load / store of a slot, `T0103` op
T with its operand bytes in hex.


## The ops now

1: does it, 0: doesn't, -: not applicable.

```
                     target        args into T            link T (RET PREV)    save at the op       restore at X
op                   lit slot  ACC  P->T A->T inplace     new  copy  record    T  O  P  region      (record)
0xC0|vec              1   0     1    0    0    1          1    0     0         0  0  0  0           0
T nn vec              1   0     1    1    0    0          0    1*    0         0  0  0  0           0
R vec nn fsz (save)   -   -     -    -    -    -          -    -     -         1# 1# 1  0           -
R vec|0x80            1   0     1    1    0    0          0    0     1         0  0  0  0           1
R vec|0xC0            1   0     1    0    0    1          0    0     1         0  0  0  0           1
e nn pv vslot         0   1     1    0    1    0          1    0     0         0  0  0  0           0
f nn pv vslot         0   1     1    0    1    0          0    1*    0         0  0  0  0           0
y 42 n f: a vector    0   1     as e, or f (Y_TAIL in n)
y 42 n f: a closure   0   1     1    0    1    0          1    0     1         0  0  0  1           1
y 43 n d (region)     1   0     1    0    1    0          1    0     1         0  0  0  1           1
```

- `*` copy: only if S != T (a self tail keeps its own link)
- `#` one of the two: R's vec is T (self, foo(a, foo(b, c))) or O (an
  outer call's function that the inner callee reaches); fsz cells
- P saved: the nn-1 staged args, with the frame
- region: a closure's frames (its function and the ones nested in
  it), swapped with its heap block, back on return
- record: T.RET = RECURSE_RET, so X pops the record: the restore and
  the resume. "record" and "restore at X" are one thing

What the table says:

- tail is T against R: T never links back, never saves. f is "T from a
  slot", y 42 with Y_TAIL the same
- the target is one bit: a literal vec, or a slot. e / f differ from R
  / T only there (and in staging from A, not P)
- y 42 is one op deciding at run time: a vector in the slot (0..255)
  makes it e / f; a closure (a heap pointer, > CLO_MAXVEC) a region
  swap and the record
- y 43 is an R: a literal target, saves (a region, not a frame), comes
  back through the record
- e and f are R and T without the save: right only when T is not live


## Why e and f work (and when not)

They rely on two things:

1. the callee is not live: nothing on the call chain is running it.
   True for what they are used for now: mapcar, fold, twice over leaf
   functions (sq, inc, add)
2. its frame does not overlap the caller's: the packing (gen_fneed,
   the call graph: an apply calls every taken function)

They fail when (1) does not hold. So e is an optimization of R (no
save: T known not live), f of T from a slot. A callee that may be live
needs the R form: save T, return through the record.


## The cases

Each: the source (C if C has it, Lisp), what is emitted now (./parse.x
-c, -O0: -O runs pure calls at compile time), what is suggested (see
"Suggested encoding").

C and Pascal have no apply, no closures: only cases 1-5.

### 1. A plain call

```
int sq(int x) { return x * x; }       (defun sq (x) (* x x))
... sq(3) ...                          ... (sq 3) ...
```

Now: the args stored into T's params, the last in ACC, then `(vec)`:

```
L2f (00)                               C: main's sq(3)
L44 (04)                               Lisp
```

Suggested: unchanged, `0xC0|vec`, 1 byte. Only vectors 0..63.

### 2. A self tail call

```
int cnt(int n, int acc) {              (defun cnt (n acc)
  if (n == 0) return acc;                (if (= n 0) acc
  return cnt(n - 1, acc + 1);              (cnt (1- n) (1+ acc))))
}
```

Now: T. Args straight into its own params when safe (rdirect: nn 1,
nothing staged), else staged on P:

```
<08> -2e S08 <07> +2e T0101            C: n-1 into n, ACC acc+1, T nn=1 vec=1
<18> :10 :10 S18 <17> :12 T0103        Lisp
```

Suggested: `T m vec nn`, m = args in place.

### 3. Self recursion (not tail)

```
int depth(int n) {                     (defun depth (n)
  if (n == 0) return 0;                  (if (= n 0) 0
  return 1 + depth(n - 1);                 (+ 1 (depth (1- n)))))
}
```

Now: R's save (T == S, live), then R's call:

```
R020104 <0c> -2e R82 +2e               C: save vec 2, nn 1, fsz 4; call
R040104 <1c> :10 :10 R84 +41           Lisp
```

Suggested: `R m vec nn fsz`, m = save T, args in place. One op, not
two (the save and the call are always a pair, nothing between them
but the args).

### 4. Nested, the same function

```
int add(int a, int b) {
  if (a == 0) return b;
  return add(a - 1, add(b, 0) + 1);
}
```

Now: the outer call's first arg staged on P, the inner call R (saves
add's frame and P's staged arg), the outer a T:

```
<11> -2e S16 R03020f <10> S16 L2d R83 +2e T0203
       |     |        |              |        T: outer, tail, nn 2
       |     |        |              R83: inner call
       |     |        inner's b, 0 staged on P
       |     save vec 3, nn 2, fsz 15 (P's staged a-1 with it)
       outer's a-1 staged on P (slot 16)
```

Suggested: `R m vec nn fsz`, m = save T + P, args from P.

### 5. Nested, an outer frame (O)

```
int g(int y) { return y + 1; }
int foo(int a, int b) {
  if (a == 0) return b;
  return foo(a - 1, g(b));
}
```

g does not reach foo: a plain call, no save:

```
L24 -2e S16 L23 (05) T0206             a-1 staged on P, g(b) plain, T
```

If g reached foo (calls it, or something that does), foo's frame (O)
holds the staged args while g runs: R's save of O (parse.c
call_save, rsave 2), then g's call returns through the record.

Suggested: `R m vec nn fsz` with m = save O: the saved frame isn't
the target's. Needs O's vec as an operand too (open: see below).

### 6. Apply, not tail (Lisp)

```
(defun map1 (f l) (if l (cons (f (car l)) (map1 f (cdr l)))))
```

Now: y 42 (clo_all; e without closures), its n in a const slot, f in
a slot:

```
L20 :a0 y2a4221                        (f (car l)): y 42 n=[42] f=[21]
```

Suggested: `R m slot nn`, m = target from a slot, args from A, no
save (T not live). The e case.

### 7. Apply, tail (Lisp)

```
(defun app2 (f x) (f x))
```

Now: y 42 with Y_TAIL in n (f without closures):

```
L26 y2a4327
```

Suggested: `T m slot nn`, m = target from a slot, args from A.

### 8. A closure, made and called (Lisp)

```
(defun adder (k) (lambda (x) (+ x k)))
(defun use (n) (let ((a (adder n))) (funcall a 1)))
```

Now: adder makes (vector . block) with x 41; use calls adder's region
fresh (y 43), then applies the closure (y 42, a closure in the slot:
its region swapped in):

```
L44 x2945                              adder: x 41 d=[45] (the closure)
L33 y2b4245 S34 L41 y2a4334            use: y 43 adder's region, then
                                       y 42 the closure (tail)
```

Suggested: `R m vec nn` with m = region (y 43); `R/T m slot nn` for
the apply, the closure found at run time as now.

### 9. Re-entry through apply (the bug)

```
(defun s (f n)
  (if (= n 0) 0
    (+ (f f (- n 1)) 1)))
... (s #'s 3) ...
```

Now: y 42, no save: s's live frame overwritten by s. The VMs hang,
zsim arm-Or give wrong values (test-lisp-apply-recurse.l):

```
L39 S04 L38 -41 y2a4139 +41            f staged on A (slot 04), y 42
```

Suggested: `R m slot nn fsz`, m = target from a slot, args from A,
save T if live (see question 1).

### 10. Mutual recursion through apply

```
(defun a (f n) (if (= n 0) 0 (+ (f f (- n 1)) (* n 10))))
(defun b (g n) (if (= n 0) 0 (+ (a g (- n 1)) (+ n 1000))))
... (a #'b 4) ...
```

a's frame is live when b calls a directly: b's (a g ..) is a plain
call (case 1) into a live frame. No forward calls exist (Lisp, C):
only an apply can close such a cycle.

Suggested: either b's call to a becomes case 3's R (save a's frame:
the compiler knows b reaches a, through the call graph), or a's apply
saves S. Both need the whole program's call graph (gen_reach), so a
second compile (question 2).


## Suggested encoding

Draft, not decided. Two call ops and the 1 byte call:

```
(vec)                 0xC0|vec: plain call, args in place, vec 0..63
T m target nn         tail: no link back, no save
R m target nn [fsz]   comes back; fsz only with a save
```

m, the mode byte:

```
bits   name     meaning
0-1    ARGS     00 in place, 01 from P, 10 from A
2      SLOT     target is a slot (its value: a vector or a closure)
3      SAVE     R: save the frame (T, or O with OUTER) + P's staged,
                return through the record
4      OUTER    the saved frame is O, not T (case 5)
5      REGION   R: the target's region (closures, y 43)
6      LIVE     with SLOT + SAVE: save only if T is live (run time)
```

Freed: e, f, y 42, y 43 (and R's two forms become one). Letters are
the user's call (MEMORY: op letters, ask first).

Open:

- O's vec for OUTER: an operand, or the record of the outer call
- A from the header (one apply proxy, as pvec) instead of an operand
- fsz bit 7 as a flag (fsz < 128)


## The vector space

```
0..63     named functions: called by name, the 1 byte 0xC0|vec
128..     lambdas, inner functions, closures: called only through a
          slot (R/T with SLOT), so no 1 byte form needed
```

flet's functions are called directly by name inside their outer one
(test-lisp-nested-defun.l): in 0..63, or a 2 byte direct call.


## Where frames go (-O, gen_pack)

- slots 0..31 have the 1 byte load (`<nn>`): the hot ones belong
  there. The proxies (P, A) are stored to and read by the VM, never
  by a load op: their bands go last, above the frames (2026-12-10:
  test-big-man-or-boy 179 -> 174 bytes, SAFE 202 -> 191)
- frames are never split, values never interleaved: a frame's cells
  stay contiguous (fp relative, an R save copies the span)
- an R save can reach past its frame's end: its size is counted at
  the call (`R vec nn fsz`), and a proxy made later at the frame's end
  can take the frame's freed temps' cells (test-lisp-safe-eval.l: ev
  17 cells, its R saves 20). So a proxy made at a frame's end stays
  right after that frame (gen_pack: placed)


## Open questions

1. Re-entry through apply (case 9): how to know T is live.
   - (a) at run time: the apply walks the FR_PREV chain from fp; T on
     it: save T (fsz from a frame size table in the image: a byte per
     vector), return through the record. Every apply pays the walk
     (the call depth); only a re-entry pays the save. No compiler
     knowledge needed, exact
   - (b) at compile time: the call graph (gen_reach) says which
     functions can be re-entered through an apply (reachable from a
     taken one); their applies get SAVE. Known only after the whole
     program: a second compile (as regions, clo_redo). No run time
     cost where it's not needed; saves even when T happens not to be
     live
2. Mutual recursion through apply (case 10): R at the re-entering
   direct call (b -> a), or SAVE of S at the apply (in a)?
3. One op with a mode byte for all of them, or keep T / R and the
   1 byte call apart (as drafted)?


## Calls past 64: the 0xFF prefix (2026-12-10)

The problem: vectors are given out at declaration, MAX_VECTORS 64, the
call is 0xC0|vec (6 bits). -O drops the unreached functions
(gen_drop_unused) and gen_vec_compact (patch, not merged yet)
renumbers the live ones and removes their table entries and X stubs,
but only in the image: while compiling, 64 is still the limit. So a
library can't be compiled in and stripped when unused.

The plan: like the slots (picked late: hot ones into 0..31 after
gen_pack), a call is compiled long and shrunk in the final format.

- while compiling every call is `0xFF vec`, vec the extended slot
  operand: a byte < 0xF0 is the vec, 0xF0..0xFF: low nibble is the
  hi byte, a lo byte follows (4096). One decoder for both
- gen_vec_compact already visits every call and squeezes: it renumbers
  and shrinks there, `0xFF v` -> `0xC0|new`, DEL the prefix. Only
  deletes, which gen_squeeze does; no inserts
- order (build_blob): drop -> count the live (sizes the call table,
  before the consts: the loader's reloc walk runs on into them) ->
  gen_pack + slot remap -> gen_vec_compact (renumber, shrink) ->
  gen_optimize. The peephole only sees final calls
- numbered by call sites: the most called get the 63 short codes
- final format: 0xC0..0xFE short (vec 0..62), 0xFF long. 0xFF is no
  longer vec 63. 6502: fail if more than 63 live, unless the asm VM
  gets the long op (vec*2 in Y: 128 vectors at most). arm64 VM and
  JIT: the long op, bigger
- one helper, call_vec(a): the vec of a call or none, for everything
  before compaction that looks at calls (fold_call/pe, purity,
  gen_drop_unused, gen_pack's reach/fneed, CSE's kill at a call,
  about 28 0xC0 tests now). ivm_oplen knows the prefix
- R, T, e, f, closures get full byte operands (prefixed ops) when
  reimplemented: compaction rewrites those too
- #'f: a vector in the const pool. A flag per const (like
  const_is_reloc) marks it, compaction remaps it. Then nothing bails
  (today: fn_taken, apply, closures leave the vectors as they are)
- per-vector tables (vectors, frame_base, fneed, fouter, ...: ~10)
  can't be 4096 fixed arrays on cc65: dynamic, grown at declaration

Cheaper, also on cc65, no image change: a vector given at the first
call or reference, not the declaration. Never named functions take
none; called only from dead code still do. func_begin sets
frame_base[vec] at the definition: entry and frame wait on the symbol.

Mostly lisp gets this big; arm should go bigger. The main reason:
libraries compiled in, stripped when unused.

### Done, the simple version (2026-12-18)

test-fun-many-vectors (200 functions in a call tree) runs on ivm asm
fix zsim jit zit arm arm-Or. What differs from the plan above:

- the long call is `0xFF nn`, nn one byte < 240 (IVM_XVEC, ivm-blob.c),
  not the 0xF0..0xFF nibble value yet. 240 functions at most in an
  image (build_blob fails past it)
- compiled long only past 62: `0xC0|v` for v < 63, `0xFF v` else. The
  compaction keeps the order (numbers only go down): `0xFF v` -> one
  byte when v drops below 63, a DEL, never an insert. So every test's
  image is as before. Not yet: the most called get the short codes
  (that one needs inserts)
- host: MAX_VECTORS 255 (a uchar, 0xff none); vectors as words (more
  while compiling, as slot_t) is the next step. 6502 builds: 64 as
  before, only 0..62 called (63: a proxy), one byte calls: no change
- R T e f, #'f: 6 bits, the first 64 functions only (VEC6_CHECK in
  ivm-gen.c fails past them) until they are reformed
- one helper: CALL_VEC(a) (ivm-gen.c), IVM_CALL_VEC(p) (ivm-walk.c,
  the JITs), ivm_oplen(0xFF) = 2
- VMs: ivm.c op_hibit reads nn. ivm-vm.asm, ivm-fixed.asm: subvecx,
  its own copy of the call (callv + 256 for nn >= 128: Y = nn * 2).
  The short call pays cpx/beq: asm +0.5% on test-dispatch-fun
- JITs (6502, arm): the call sites read nn; their vector tables
  (vec_bc, aj_vec, mm_fn) IVM_XVEC big. Later they can go past 240
  (the nibble value: 4095 in principle), the interpreters need not
- MAX_SYMBOLS: 4000 on the host (symi_t: a word), 250 on the 6502
