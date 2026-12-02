// test-io-puts.c - IO cost: puts, a string and a newline
//
// The same 45 char line, 100 times: 4,500 chars out through puts (ours:
// the string op, the lib's _opputs: one _opputchar a char). Compare
// test-io-putchar.c and test-io-putz.c (the newline in the string).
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
    puts("The quick brown fox jumps over the lazy dog.");
  return 0;
}
