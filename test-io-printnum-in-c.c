// test-io-printnum-in-c.c - IO cost: a print-number written in C
// (the user's own, as raxiss's samples do), through C's % and /
//
// The same 600 numbers as test-io-putn.c (30000..30599, 10 a line),
// printed by a C putint as raxiss's samples do (sort-helper.h
// _putint): v % 10 and v / 10 a digit, a putchar a digit. Two divisions
// a digit (ours: _opmod, _opdiv, 16 rounds each), 3,000 digits: the
// cost of the general division (see RECURSE.md "Why printing is
// slow").
//
// Variables, not consts: -O would run it at compile time otherwise.
//
// Prints: 60 lines "30000 30001 ... 30009 " .. "30590 ... 30599 "

#include <stdio.h>

char buf[6];
int base, count;

void putint(int v) {
  int k;
  k = 0;
  while (v != 0) {
    buf[k] = '0' + (v % 10);
    v = v / 10;
    k++;
  }
  while (k > 0) {
    k--;
    putchar(buf[k]);
  }
  putchar(' ');
}

int main() {
  int i, k;
  base = 30000; count = 600;
  k = 0;
  for (i = 0; i < count; i++) {
    putint(base + i);
    k++;
    if (k == 10) { putchar('\n'); k = 0; }
  }
  return 0;
}
