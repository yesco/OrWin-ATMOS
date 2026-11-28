// test-fun-tail.c — tailcall (T nn findex): gcd is self-tail; fib is a loop
//
// return f(...); emits T (args staged in the fixed proxy band), not call+X.
// gcd exercises self-tail. fib is iterative on purpose (no T) as a control.

#include <stdio.h>

// Classic Euclidean algorithm — the recursive form is a pure tail call:
//   return gcd(b, a % b);
int gcd(int a, int b) {
  if (b == 0)
    return a;
  return gcd(b, a % b);
}

// Iterative Fibonacci — no tailcall; shows a loop stays a loop.
int fib(int n) {
  int a, b, c, i;
  if (n <= 1)
    return n;
  a = 0;
  b = 1;
  i = 2;
  while (i <= n) {
    c = a + b;
    a = b;
    b = c;
    i = i + 1;
  }
  return b;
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

  putz("fib:\t\t0 1 1 5 55\n\t\t");
  putn(fib(0));
  putn(fib(1));
  putn(fib(2));
  putn(fib(5));
  putnl(fib(10));

  return 0;
}
