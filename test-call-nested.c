// test-call-nested.c - a call in a call's args, both staging into
// one frame (was test-call-nested-err.c: these were errors)
//
// The args but the last are stored in the callee's frame before the
// call (a self call: on the tail proxy). f(a, f(b, c)): the inner call
// stored b over a, the outer one then ran with b (ack(2, 3) gave 6,
// not 9). Now the inner call is R's pair: the save at "f(" keeps
// the outer call's staged args, the call's return puts them back.
//
// Without -O (the baseline) a call on consts is a call too:
// foo(1, foo(2, 3)). With -O it is folded (run while compiling), no
// call left.
//
// Always fine: another function inside (its own frame), the nested
// call as the first arg (it runs before any arg is stored), a
// variable.
//
// Prints, one per line: 6 6 5 6 7 6 9

#include <stdio.h>

int x, y, z, t;

int foo(int a, int b) { return a + b; }
int g(int a, int b) { return a * b; }

int ack(int m, int n) {
  if (m == 0) return n + 1;
  if (n == 0) return ack(m - 1, 1);
  return ack(m - 1, ack(m, n - 1));
}

int main() {
  x = 1; y = 2; z = 3;
  putnl(foo(x, foo(y, z)));        
  putnl(foo(1, foo(2, 3)));        
  putnl(foo(g(x, y), z));
  putnl(foo(foo(x, y), z));
  putnl(foo(x, g(y, z)));
  t = foo(y, z);
  putnl(foo(x, t));
  putnl(ack(2, 3));
  return 0;
}
