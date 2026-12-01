// test-call-nested-err.c - a call in a call's args, both staging into
// one frame: an error (no .ivm). ./pc-test-err test-call-nested-err.c
//
// The args but the last are stored in the callee's frame before the
// call (a self call: on the tail proxy). f(a, f(b, c)): the inner call
// stores b over a, the outer one then runs with b (ack(2, 3) gave 6,
// not 9). Each line marked ERR must be reported, no other.
//
// Without -O (as here, the baseline) a call on consts is a call too:
// foo(1, foo(2, 3)) is an error. With -O it is folded (run while
// compiling: test-fun-nested-call-bug prints 10), no call left.
//
// Fine: another function inside (its own frame), the nested call as
// the first arg (it runs before any arg is stored), a variable.

#include <stdio.h>

int x, y, z, t;

int foo(int a, int b) { return a + b; }
int g(int a, int b) { return a * b; }

int ack(int m, int n) {
  if (m == 0) return n + 1;
  if (n == 0) return ack(m - 1, 1);
  return ack(m - 1, ack(m, n - 1));                  // ERR
}

int main() {
  x = 1; y = 2; z = 3;
  putnl(foo(x, foo(y, z)));                          // ERR
  putnl(foo(1, foo(2, 3)));                          // ERR
  putnl(foo(g(x, y), z));
  putnl(foo(foo(x, y), z));
  putnl(foo(x, g(y, z)));
  t = foo(y, z);
  putnl(foo(x, t));
  putnl(ack(2, 3));
  return 0;
}
