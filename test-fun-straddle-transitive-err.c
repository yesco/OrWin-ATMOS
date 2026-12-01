// test-fun-straddle-transitive-err.c - a call nested in two different
// functions' calls, reaching both only through another function: an
// error (no .ivm).
// sh pc-test-err test-fun-straddle-transitive-err.c
//
// f(x, g(y, h(z))), h calls k, k calls f and g: x is staged in f's
// frame, y in g's, and h's calls (through k) would overwrite both.
// reaches() follows h -> k -> f, g: two frames to save, R saves one.
// Each line marked ERR must be reported, no other.
//
// Fine: h first, via a variable.

#include <stdio.h>

int x, y, z, t;

int f(int a, int b) { return a + b; }
int g(int a, int b) { return a * b; }
int k(int a) { return f(a, a) + g(a, a); }
int h(int a) { return k(a) + 1; }

int main() {
  x = 1; y = 2; z = 3;
  putnl(f(x, g(y, h(z))));                           // ERR
  t = h(z);
  putnl(f(x, g(y, t)));
  return 0;
}
