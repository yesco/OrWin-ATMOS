// test-fun-tail.c — tailcall (T nn findex): gcd is self-tail; fib is a loop
//
// return gcd(...); self-call emits T nn vec (same arg setup as a normal call).
// gcd: self-tail. fib: iterative (no T) as a control.

#include <stdio.h>

// Classic Euclidean algorithm — the recursive form is a pure tail call:
//   return gcd(b, a % b);
int gcd(int a, int b) {
  if (b == 0)
    return a;
  return gcd(b, a % b);
}

// Iterative Fibonacci — no tailcall; shows a loop stays a loop.
int fibiter(int n, int a, int b) {
  int r = a + b;
  if (n == 0) return r;
  return fibiter(n - 1, b, r);
}

int fib(int i) {
  if (i == 0) return 0;
  if (i == 1) return 1;
  return fibiter(i - 1, 0, 1);
}

// Thin wrapper: tail to another function (not self)
int gcd_of_pair(int x, int y) {
  return gcd(x, y);
}

int main(void) {
  putz("gcd:\t\t1 6 12\n\t\t");
  putn(gcd(35, 14));
  putn(gcd(48, 18));
  putnl(gcd(60, 12));

  putz("gcd_of_pair:\t7\n\t\t");
  putnl(gcd_of_pair(21, 14));

  putz("fib:\t\t0 1 2 3 5 8 89 987 4181 10946\n\t\t");
  putn(fib(0));
  putn(fib(1));
  putn(fib(2));
  putn(fib(3));
  putn(fib(4));
  putn(fib(5));
  putn(fib(10));
  putn(fib(15));
  putn(fib(18));
  putnl(fib(20));

  return 0;
}
