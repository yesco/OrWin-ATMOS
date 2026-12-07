// test-exit.c - exit(n): the program ends from any depth, n its exit code
//
// - deep: 5 calls down, then exit(7): the putn after it never runs
//
// Expected output at each line.

#include <stdio.h>
#include <stdlib.h>

int deep(int n) {
  if (n == 0) {
    putnl(1);                            // 1
    exit(7);
  }
  deep(n - 1);
  putnl(99);
  return 0;
}

int main() {
  putnl(0);                              // 0
  deep(5);
  putnl(97);
  return 0;
}
