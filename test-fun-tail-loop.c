// test-fun-tail-loop.c - self-tail recursion countdown 65535->0: compare
// against test-fun-tail-loop-norec.c (the same work as a plain loop) on
// every backend, now that T (op_T) is ported everywhere: ./ptest 'fun-tail-loop*'
//
// One param, one self-tail call per round — about as cheap as a T gets,
// so this is close to T's per-round floor cost vs a plain loop's.

#include <stdio.h>

int countdown(int n) {
  if (n == 0) return n;
  return countdown(n - 1);
}

int main(void) {
  putz("tail-loop:\t0\n\t\t");
  putnl(countdown(65535));
  return 0;
}
