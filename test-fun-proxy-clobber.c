// test-fun-proxy-clobber.c - a self call's staged arg, clobbered by
// another function's own calls (the proxy is shared)
//
// KNOWN BUG (to fix): every backend prints 707 710 (0e51062). The
// fix (in the works, RECURSE.md): R is an APPLY with its own args, T
// owns the proxy; a self T whose args call something reaching @TAIL
// (a T anywhere) gets T's buffer saved around that call.
//
// f(a + 1, g(b, 2), n - 1) in f: a + 1 is staged in the proxy (f
// calls itself, its frame is live), then g runs. g never reaches f,
// so nothing is saved - but g's own self call (T, 2 args) stages
// into the same proxy: f gets g's value for a. Every backend (it is
// the bytecode). Silent: wrong numbers.
//
// Push-style args (on the stack, not in one shared proxy) can't do
// this: see RECURSE.INSTRUCTION.
//
// n counts down in the last arg (ACC, not the proxy): it ends even
// when a is wrong.
//
// Prints:
//   clobber:	307 310
//   		307 310

#include <stdio.h>

int a0, b0, n0;

// g: a self tail call with 2 args (stages into the proxy)
int g(int a, int b) {
  if (b == 0) return a;
  return g(a + 1, b - 1);
}

// tail call
int ft(int a, int b, int n) {
  if (n == 0) return a * 100 + b;
  return ft(a + 1, g(b, 2), n - 1);
}

// real recursion (R)
int fr(int a, int b, int n) {
  if (n == 0) return a * 100 + b;
  return fr(a + 1, g(b, 2), n - 1) + 1;
}

int main() {
  a0 = 0; b0 = 1; n0 = 3;
  putz("clobber:\t307 310\n\t\t");
  putn(ft(a0, b0, n0));
  putn(fr(a0, b0, n0));
  putchar('\n');
  return 0;
}
