// test-big-collatz.c - the longest Collatz chain below 65000, 10 times (native only)
//
// A test-big-*: ptest runs it on the native backends only. Values past
// 16 bits, below 2^31 (clang's int too). 65000: the bytecode's consts
// are 16 bit (100000 would be 34464).
// Division, multiply, & and a data dependent loop.

#include <stdio.h>

int main() {
  int r, n, x, steps, best, bestn;

  for (r = 0; r < 10; r++) {
  best = 0; bestn = 0;
  for (n = 1; n < 65000; n++) {
    x = n; steps = 0;
    while (x != 1) {
      if (x & 1) x = 3 * x + 1; else x = x / 2;
      steps++;
    }
    if (steps > best) { best = steps; bestn = n; }
  }
  }
  putz("longest: "); putn(bestn); putz("steps: "); putnl(best);
  return 0;
}
