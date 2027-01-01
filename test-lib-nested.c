// test-lib-nested.c - library calls (x y) nested in each other's args
//
// An x / y takes its args from slots, the last one ACC: an inner call's
// result must land in a slot (or ACC) before the outer one loads them.
// No R frame staging (as a user function call's) is involved.
//
// - the inner call as the first arg (a slot)
// - the inner call as the last arg (ACC)
// - three deep, a compare of two calls
//
// Prints: 0 0 3 1 (a line each)

#include <stdio.h>
#include <string.h>

char a[8], b[8];

int main() {
  strcpy(a, "hello");
  strcpy(b, "xhello");

  // inner first, inner last
  putn(strcmp(strchr(b, 'h'), a));
  putchar(10);
  putn(strcmp(a, strchr(b, 'h')));
  putchar(10);

  // three deep: strlen("llo")
  putn(strlen(strchr(strchr(b, 'e'), 'l')));
  putchar(10);

  // both args calls: strchr(a, 'l') - strchr(a, 'e') == 1
  putn(strchr(a, 'l') - strchr(a, 'e'));
  putchar(10);
  return 0;
}
