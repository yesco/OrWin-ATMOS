// test-fun-tail.c — tailcall (T nn findex): gcd is self-tail; fib is a loop
//
// return gcd(...); self-call emits T nn vec (same arg setup as a normal call).
// gcd: self-tail. fib: iterative (no T) as a control.
//
// Variables, not consts: -O would run the calls at compile time
// otherwise (then no T runs at all). gcd(35, 14) is 7 (the text said 1).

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

int n0, n1, n2, n3, n4, n5, n10, n12, n14, n15, n18, n20, n21, n35, n48, n60;

int main(void) {
  n0 = 0; n1 = 1; n2 = 2; n3 = 3; n4 = 4; n5 = 5; n10 = 10; n12 = 12;
  n14 = 14; n15 = 15; n18 = 18; n20 = 20; n21 = 21; n35 = 35; n48 = 48;
  n60 = 60;
  putz("gcd:\t\t7 6 12\n\t\t");
  putn(gcd(n35, n14));
  putn(gcd(n48, n18));
  putnl(gcd(n60, n12));

  putz("gcd_of_pair:\t7\n\t\t");
  putnl(gcd_of_pair(n21, n14));

  putz("fib:\t\t0 1 2 3 5 8 89 987 4181 10946\n\t\t");
  putn(fib(n0));
  putn(fib(n1));
  putn(fib(n2));
  putn(fib(n3));
  putn(fib(n4));
  putn(fib(n5));
  putn(fib(n10));
  putn(fib(n15));
  putn(fib(n18));
  putnl(fib(n20));

  return 0;
}
