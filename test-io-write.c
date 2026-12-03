// test-io-write.c - IO cost: write(stdout, buf, n), a buffer at a time
//
// The same 45 char line, 100 times: 4,500 chars through write (ours:
// x 23, the fd faked: only stdout; sim65 one write a call). The same
// line as test-io-putz.c (through putz: its length found by its 0).
//
// cc65 oscar64 clang: stdout is a FILE * there (write wants an fd):
// a putchar loop, under #ifndef __MC65__ (our compiler skips it).
// Not fwrite: oscar64's prints nothing, clang.s (clang-mini.c) has
// none.
//
// Variables, not consts: -O would run it at compile time otherwise.
//
// Prints: 100 lines "The quick brown fox jumps over the lazy dog."

#include <stdio.h>
#ifndef __MC65__
static int write_out(const char *b, int n) {
  int i;
  for (i = 0; i < n; i++) putchar(b[i]);
  return n;
}
#define write(f, b, n) write_out((b), (n))
#endif

int n, len;

int main() {
  int i;
  n = 100; len = 45;
  for (i = 0; i < n; i++)
    write(stdout, "The quick brown fox jumps over the lazy dog.\n", len);
  return 0;
}
