// test-fun-straddle-chain-err.c - a call nested in two different
// functions' calls, reaching the outer one through the inner one: an
// error (no .ivm).
// sh pc-test-err test-fun-straddle-chain-err.c
//
// f(x, g(y, h(z))), h calls g, g calls f: x is staged in f's frame,
// y in g's. h never calls f itself, but its g does: h reaches both,
// two frames to save, R saves one.
// Each line marked ERR must be reported, no other.
//
// Fine: h first, via a variable.

#include <stdio.h>

int x, y, z, t;

int f(int a, int b) { return a + b; }
int g(int a, int b) { return f(a, b) * 2; }
int h(int a) { return g(a, a) + 1; }

int main() {
  x = 1; y = 2; z = 3;
  putnl(f(x, g(y, h(z))));                           // ERR
  t = h(z);
  putnl(f(x, g(y, t)));
  return 0;
}
