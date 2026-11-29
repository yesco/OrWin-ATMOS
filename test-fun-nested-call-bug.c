// test-fun-nested-call-bug.c — known bug: nested calls to the same
// function, used as each other's arguments, corrupt each other's
// params.
//
// Every call to a function shares its ONE frame (no call stack: see
// Functions in the man doc, "no recursion" — the same limitation,
// just reached through ordinary argument nesting instead of a
// function calling itself in its own body). An argument that isn't
// the last one is stored into the callee's frame as soon as it's
// evaluated; a LATER argument's own nested call to that same function
// overwrites it before the outer call ever runs.
//
// foo(a, b) = a + b. Real C: foo(1, foo(2, foo(3, 4)))
//   = foo(1, foo(2, 7)) = foo(1, 9) = 10.
// Here: 'a' is written three times (3, then 2, then 1 — innermost
// call last out, outermost intended last but written first) before
// any of the three calls actually runs, so every one of them adds
// its 'b' to whichever 'a' is left: 3. Wrong, deterministic, no hang:
// foo(3,4)=7, "foo(2,7)"=3+7=10, "foo(1,10)"=3+10=13.
//
// ivm-jit.c's JIT_TAIL_PHA #ifdef (an alternative T calling
// convention, pushing args on the real stack instead of a shared
// frame) sidesteps this aliasing by construction — currently wired
// up for self-tail calls only. Using it for every call, not just
// self-tail ones, is the kind of thing that would fix this.

#include <stdio.h>

int foo(int a, int b) {
  return a + b;
}

int main(void) {
  putz("nested:\t\t10\n\t\t");
  putnl(foo(1, foo(2, foo(3, 4))));
  return 0;
}
