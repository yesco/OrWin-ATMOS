// test-fun-recurse.c — real recursion (opcode R): factorial and fib
// are the non-tail counterparts of gcd/fibiter in test-fun-tail.c.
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

// Loop variables as args: -O can't run these at compile time, so
// every backend really runs R. test-fun-recurse-const.c: the same with
// const args, meant to be optimized away.
int main(void) {
  int i;

  putz("factorial:\t1 1 2 6 24 120 5040\n\t\t");
  for (i = 0; i < 5; i++) putn(factorial(i));
  putn(factorial(i));
  putnl(factorial(i + 2));

  putz("fib:\t\t0 1 1 2 3 5 8 55 610\n\t\t");
  for (i = 0; i <= 6; i++) putn(fib(i));
  for (i = 10; i < 15; i += 5) putn(fib(i));
  putnl(fib(i));

  return 0;
}
