// test-fun-recurse-two.c - the smallest real recursion with two params
//
// R with nn = 2: f(a + 1, b - 1) + 1 is not a tail call (the + 1
// after it), so its frame (a, b) is saved and its first arg staged.
// Small enough to read the JIT's code for R (RECURSE.md compares
// the 6502 JIT's two ways to do it, cc65 and oscar64).
//
// n a global: ./pc would run the call on consts while compiling.
//
// Prints:
//   f(0, 5):	10
//   		10

#include <stdio.h>

int n;

int f(int a, int b) {
  if (b == 0) return a;
  return f(a + 1, b - 1) + 1;
}

int main() {
  n = 5;
  putz("f(0, 5):\t10\n\t\t");
  putn(f(0, n));
  putchar('\n');
  return 0;
}
