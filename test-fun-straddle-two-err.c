// test-fun-straddle-two-err.c - a call nested in the args of two
// different functions' calls, reaching both: an error (no .ivm).
// ./pc-test-err test-fun-straddle-two-err.c
//
// foo(x, bar(y, g(x))), g calls foo and bar: x is staged in foo's
// frame, y in bar's, and g's own calls would overwrite both. R saves
// one frame around a call, not two: reported, not silently wrong.
// Each line marked ERR must be reported, no other.
//
// Fine: one of them first, via a variable.

#include <stdio.h>

int x, y, t;

int foo(int a, int b) { return a + b; }
int bar(int a, int b) { return a * b; }
int g(int a) { return foo(a, a) + bar(a, a); }

int main() {
  x = 1; y = 2;
  putnl(foo(x, bar(y, g(x))));                       // ERR
  t = g(x);
  putnl(foo(x, bar(y, t)));
  return 0;
}
