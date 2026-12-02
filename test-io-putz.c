// test-io-putz.c - IO cost: putz, a string at a time
//
// The same 45 char line, 100 times: 4,500 chars out through putz (ours:
// the string op, the lib's _opputs: one _opputchar a char). Compare
// test-io-putchar.c (a call a char from C) and test-io-puts.c.
//
// Variables, not consts: -O would run it at compile time otherwise.
//
// Prints: 100 lines "The quick brown fox jumps over the lazy dog."

#include <stdio.h>

int n;

int main() {
  int i;
  n = 100;
  for (i = 0; i < n; i++)
    putz("The quick brown fox jumps over the lazy dog.\n");
  return 0;
}
