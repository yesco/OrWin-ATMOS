// test-io-putchar.c - IO cost: putchar, one char at a time
//
// 64 lines of 63 letters (A..Z round and round): 4,096 putchar calls,
// each one a call into the lib (ours: _opputchar, on sim65 pvio +
// write). Nearly all the run is that: the cost of a char out.
//
// Variables, not consts: -O would run it at compile time otherwise.
//
// Prints: 64 lines, ABCD...Z ABC... (63 a line)

#include <stdio.h>

int lines, cols;

int main() {
  int i, j, c;
  lines = 64; cols = 63;
  c = 'A';
  for (i = 0; i < lines; i++) {
    for (j = 0; j < cols; j++) {
      putchar(c);
      c++;
      if (c > 'Z') c = 'A';
    }
    putchar('\n');
  }
  return 0;
}
