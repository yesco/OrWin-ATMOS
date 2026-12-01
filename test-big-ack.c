// test-big-ack.c - Ackermann by real, nested recursion (native only)
//
// A test-big-*: ptest runs it on the native backends only. The
// benchmark for nested recursive calls: ack(m - 1, ack(m, n - 1)) is
// R's save (the frame, and the proxy's staged m - 1), the inner call,
// then the outer one. test-big-fib: plain recursion.
//
// ack(3, 9) = 4093: about 11.2M calls, 4095 deep.
// n a global: ./pc runs a call on consts while compiling (peval).

#include <stdio.h>

int n;

int ack(int m, int n) {
  if (m == 0) return n + 1;
  if (n == 0) return ack(m - 1, 1);
  return ack(m - 1, ack(m, n - 1));
}

int main() {
  n = 9;
  putz("ack(3, 9): "); putnl(ack(3, n));
  return 0;
}
