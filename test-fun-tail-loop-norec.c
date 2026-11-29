// test-fun-tail-loop-norec.c - same work as test-fun-tail-loop.c (countdown
// 65535->0), as a plain loop instead of self-tail recursion: the only
// difference between the two files is tail recursion vs iteration, so
// (its cycles - this one's) / 65535 is T's per-round cost on each backend:
// ./ptest 'fun-tail-loop*'

#include <stdio.h>

int countdown(int n) {
  while (n != 0) n = n - 1;
  return n;
}

int main(void) {
  putz("tail-loop:\t0\n\t\t");
  putnl(countdown(65535));
  return 0;
}
