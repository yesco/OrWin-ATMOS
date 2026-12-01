// test-fun-nested-recurse.c - a call nested in the args of another
// call to the same function (op R, both forms)
//
// The args but the last are staged before the call. foo(a, foo(b, c)):
// the inner call's would overwrite the outer's a. Now the inner call
// is R's pair:
// - "R vec nn fsz" at foo(: saves foo's frame and the proxy's staged
//   args
// - its args go on the proxy
// - "R vec|0x80" calls, the return puts both back
//
// Variables, not consts: -O would run foo at compile time otherwise.
//
// Prints:
//   nested:	6 10 10 10 115 9 21
//   		6 10 10 10 115 9 21

#include <stdio.h>

int x, y, z, w;

int foo(int a, int b) { return a + b; }
int h(int a, int b, int c) { return a * 100 + (b * 10) + c; }

int ack(int m, int n) {
  if (m == 0) return n + 1;
  if (n == 0) return ack(m - 1, 1);
  return ack(m - 1, ack(m, n - 1));
}

// nested inside a function: its own frame isn't foo's
int k(int n) { return foo(n, foo(n, foo(n, n))) + n; }

int main() {
  x = 1; y = 2; z = 3; w = 4;
  putz("nested:\t6 10 10 10 115 9 21\n\t\t");
  putn(foo(x, foo(y, z)));
  putn(foo(x, foo(y, foo(z, w))));
  putn(foo(foo(x, foo(y, z)), w));
  putn(foo(foo(x, y), foo(z, w)));
  putn(h(x, h(0, x, y) / 10, h(0, 0, w) + x));
  putn(ack(y, z));
  putn(k(w + 0) + x);
  putchar('\n');
  return 0;
}
