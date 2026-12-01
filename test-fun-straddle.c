// test-fun-straddle.c - a call between another call's staged args (-O)
//
// foo(x, g(y, z)): x is stored in foo's frame (its arg a), then g runs,
// then foo. foo and g don't call each other, so -O packed their frames
// onto the same cells: g's staged a was foo's a. It printed 8 (foo(2,
// 6)), not 7. Now (call_check) a frame whose args stay staged across
// another call gets its own cells.
//
// Prints:
//   straddle:	7 10 11 16
//   		7 10 11 16

#include <stdio.h>

int x, y, z;

int foo(int a, int b) { return a + b; }
int g(int a, int b) { return a * b; }
int h(int a, int b, int c) { return a + b + c; }

int main() {
  x = 1; y = 2; z = 3;
  putz("straddle:\t7 10 11 16\n\t\t");
  putn(foo(x, g(y, z)));
  putn(foo(x, g(y, z) + z));
  putn(h(x, y, g(y, 4)));
  putn(h(g(x, y), g(y, z), g(2, 4)));
  putchar('\n');
  return 0;
}
