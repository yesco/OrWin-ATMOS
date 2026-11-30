// test-big-calls.c - nested calls, not recursive: 15 calls a turn
//
// A test-big-*: ptest runs it on the native backends only. f1 calls f2
// twice, f2 f3 twice, f3 f4 twice: small functions with locals. Static
// frames: a call saves nothing (C saves its callee-saved registers).
// No call in another call's args (./pc's proxy frame), n a global (no
// peval).

#include <stdio.h>

int n;

int f4(int a) {
  int t;
  t = a * 3 + 1;
  return t & 1023;
}

int f3(int a, int b) {
  int x, y;
  x = f4(a);
  y = f4(b);
  return x + y;
}

int f2(int a) {
  int u, v, w;
  w = a + 1;
  u = f3(a, w);
  v = f3(u, a);
  return u ^ v;
}

int f1(int a) {
  int p, q, w;
  p = f2(a);
  w = p + a;
  q = f2(w);
  return (p + q) & 65535;
}

int main() {
  int r, k, s, x;

  n = 5000;
  s = 0;
  for (r = 0; r < n; r++) {
    for (k = 0; k < 1000; k++) {
      x = f1(k);
      s = (s + x) & 65535;
    }
  }
  putz("calls: "); putnl(s);
  return 0;
}
