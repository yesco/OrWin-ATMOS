// test-big-fib.c - fib(n) by real recursion (native only)
//
// A test-big-*: ptest runs it on the native backends only. Calls and
// returns: two recursive calls a level (R on the VM: its frame saved).
// n a global: ./pc runs a call on consts while compiling (peval).

#include <stdio.h>

int n;

int fib(int n) {
  if (n < 2) return n;
  return fib(n - 1) + fib(n - 2);
}

int main() {
  n = 35;
  putz("fib(35): "); putnl(fib(n));
  return 0;
}
