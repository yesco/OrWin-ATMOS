// test-fun-recurse-const.c — test-fun-recurse.c with const args: meant
// to be optimized. factorial and fib are pure, so -O runs every call
// at compile time and the image only prints the results (no R left).
// -O0 (pc-O0) still runs R. test-fun-recurse.c: the same with loop
// variables, R on every backend.
//
// factorial and fib are the non-tail counterparts of gcd/fibiter in
// test-fun-tail.c.
//
// Both use the result of their own recursive call for something else
// (multiply it, add two of them) rather than returning it as-is, so
// it's never "return f(...);" alone: T (self-tail) doesn't apply —
// this needs a real call frame per recursion level, allocated and
// freed by R.

#include <stdio.h>

// n! — the recursive call's result is multiplied, not returned
// as-is: not a tail call.
int factorial(int n) {
  if (n <= 1) return 1;
  return n * factorial(n - 1);
}

// Naive Fibonacci — two recursive calls, added together: not a tail
// call either, and (unlike fibiter in test-fun-tail.c) one call's
// frame genuinely nests inside the other's own argument evaluation.
int fib(int n) {
  if (n <= 1) return n;
  return fib(n - 1) + fib(n - 2);
}

int main(void) {
  putz("factorial:\t1 1 2 6 24 120 5040\n\t\t");
  putn(factorial(0));
  putn(factorial(1));
  putn(factorial(2));
  putn(factorial(3));
  putn(factorial(4));
  putn(factorial(5));
  putnl(factorial(7));

  putz("fib:\t\t0 1 1 2 3 5 8 55 610\n\t\t");
  putn(fib(0));
  putn(fib(1));
  putn(fib(2));
  putn(fib(3));
  putn(fib(4));
  putn(fib(5));
  putn(fib(6));
  putn(fib(10));
  putnl(fib(15));

  return 0;
}
