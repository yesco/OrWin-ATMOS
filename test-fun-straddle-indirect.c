// test-fun-straddle-indirect.c - a call between another call's staged
// args that reaches the same function through another one
//
// foo(x, g(y)), g calls foo: x is staged in foo's frame (its a), then
// g runs, and its own plain call foo(a, a) staged over it. The outer
// foo ran with g's a: 2 + 4 = 6, not 1 + 4 = 5. Silent.
//
// Now call_save sees g reaches foo (reaches(): g's code, compiled
// first; h -> g -> foo too) and saves foo's frame around the call to
// g: R foo nn fsz ... R g|0xC0. A warning: it works, but is slow.
//
// Fine without any of that: g first (it runs before any arg is
// staged), or via a variable.
//
// Prints:
//   indirect:	5 5 5 6
//   		5 5 5 6

#include <stdio.h>

int x, y, t;

int foo(int a, int b) { return a + b; }
int g(int a) { return foo(a, a); }
int h(int a) { return g(a) + 1; }

int main() {
  x = 1; y = 2;
  putz("indirect:\t5 5 5 6\n\t\t");
  putn(foo(x, g(y)));
  putn(foo(g(y), x));
  t = g(y);
  putn(foo(x, t));
  putn(foo(x, h(y)));                     // two deep: h, g, foo
  putchar('\n');
  return 0;
}
