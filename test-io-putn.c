// test-io-putn.c - IO cost: putn, numbers out
//
// 600 numbers, 30000..30599 (5 digits), 10 a line: putn (ours: the
// lib's _opputnum: one loop a digit gives the quotient and the
// remainder of / 10; cc65 oscar64 clang: putn.c, % 10 and / 10). The
// same numbers as test-io-printnum-in-c.c, through the C division there.
//
// Variables, not consts: -O would run it at compile time otherwise.
//
// Prints: 60 lines "30000 30001 ... 30009 " .. "30590 ... 30599 "

#include <stdio.h>

int base, count;

int main() {
  int i, k;
  base = 30000; count = 600;
  k = 0;
  for (i = 0; i < count; i++) {
    putn(base + i);
    k++;
    if (k == 10) { putchar('\n'); k = 0; }
  }
  return 0;
}
