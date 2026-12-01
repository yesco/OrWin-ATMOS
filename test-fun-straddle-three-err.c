// test-fun-straddle-three-err.c - a call nested three deep in three
// different functions' calls, reaching all of them: an error (no .ivm).
// sh pc-test-err test-fun-straddle-three-err.c
//
// f(x, g(y, k(z, h(z)))), h calls f, g and k: x is staged in f's
// frame, y in g's, z in k's; h's calls would overwrite all three.
// Three frames to save, R saves one.
// Each line marked ERR must be reported, no other.
//
// Fine: h first, via a variable.

#include <stdio.h>

int x, y, z, t;

int f(int a, int b) { return a + b; }
int g(int a, int b) { return a * b; }
int k(int a, int b) { return a - b; }
int h(int a) { return f(a, 1) + g(a, 2) + k(a, 3); }

int main() {
  x = 1; y = 2; z = 5;
  putnl(f(x, g(y, k(z, h(z)))));                     // ERR
  t = h(z);
  putnl(f(x, g(y, k(z, t))));
  return 0;
}
