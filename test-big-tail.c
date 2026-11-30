// test-big-tail.c - a tail call loop, 400 x 50000 turns (native only)
//
// A test-big-*: ptest runs it on the native backends only. walk calls
// itself last (T): a jump. Its x an LCG step: no closed form for clang
// to fold. m a global: ./pc runs a call on consts while compiling
// (peval); 16 bit consts: 400 x 50000, not 20000000.

#include <stdio.h>

int m;

int walk(int n, int x) {
  if (n == 0) return x;
  return walk(n - 1, (x * 75 + 74) & 65535);
}

int main() {
  int r, x;

  m = 50000; x = 4711;
  for (r = 0; r < 400; r++) x = walk(m, x);
  putz("walk: "); putnl(x);
  return 0;
}
