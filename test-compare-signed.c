// test-compare-signed.c - compares with 0 are signed, the others unsigned
//
// Plain C: gcc -w -Wno-error=implicit-function-declaration \
//   -D'putz(s)=fputs(s,stdout)' test-compare-signed.c putn.c && ./a.out
// is the reference; the IVM VM and the JIT must print exactly the same.
// Each case: its name and the values C gives, then (indented) what we got:
//   u < <= > >=:    0 0 1 1
//                   0 0 1 1
//
// Our compares are unsigned (one word type: int and unsigned are both 'w').
// Only a compare with a literal 0 is signed (c.bnf warns "using SIGNED compare"):
//   x < 0     x >u 0x7fff
//   x >= 0    x <u 0x8000
//   x > 0     x - 1 <u 0x7fff
//   x <= 0    x - 1 >u 0x7ffe
//
// - u: unsigned values >= 32768: stay unsigned
// - int vs 0: -32768 -1 0 1 32767, as a value, in if, while, for
// - while (j >= 0 && ...): the insertion sort loop (raxiss's 14)
//
// Not tested: unsigned x < 0 (C: always 0, ours: signed), int vs int
// with negatives (ours: unsigned).
// Values fit 16 bits (gcc int is 32 bit, ours 16).

#include <stdio.h>

int v[] = {-32768, -1, 0, 1, 32767};
int a[] = {9, 7, 5, 3};

int main(void) {
  unsigned int p, q;
  int x, i, j, n;

  // --- unsigned: values >= 32768 -------------------------------------------
  putz("u < <= > >=:\t0 0 1 1\n\t\t");
  p = 40000;
  q = 1000;
  putn(p < q);
  putn(p <= q);
  putn(p > q);
  putn(p >= q); putz("\n");

  putz("u big:\t\t1 1 0 0\n\t\t");
  p = 32768;
  q = 65535;
  putn(p < q);
  putn(p <= q);
  putn(p > q);
  putn(p >= q); putz("\n");

  putz("u if:\t\t0 1\n\t\t");
  p = 40000;
  q = 1000;
  if (p < q) putz("1 "); else putz("0 ");
  if (q < p) putz("1\n"); else putz("0\n");

  putz("u while:\t5\n\t\t");
  p = 40000;
  n = 0;
  while (p < 40005) { p++; n++; }
  putn(n); putz("\n");

  putz("u for:\t\t5\n\t\t");
  n = 0;
  for (p = 65530; p < 65535; p++) n++;
  putn(n); putz("\n");

  // --- int against 0: signed -----------------------------------------------
  putz("x < 0:\t\t1 1 0 0 0\n\t\t");
  for (i = 0; i < 5; i++) { x = v[i]; putn(x < 0); }
  putz("\n");

  putz("x <= 0:\t\t1 1 1 0 0\n\t\t");
  for (i = 0; i < 5; i++) { x = v[i]; putn(x <= 0); }
  putz("\n");

  putz("x > 0:\t\t0 0 0 1 1\n\t\t");
  for (i = 0; i < 5; i++) { x = v[i]; putn(x > 0); }
  putz("\n");

  putz("x >= 0:\t\t0 0 1 1 1\n\t\t");
  for (i = 0; i < 5; i++) { x = v[i]; putn(x >= 0); }
  putz("\n");

  putz("if x < 0:\t1 1 0 0 0\n\t\t");
  for (i = 0; i < 5; i++) {
    x = v[i];
    if (x < 0) putz("1 "); else putz("0 ");
  }
  putz("\n");

  putz("if x <= 0:\t1 1 1 0 0\n\t\t");
  for (i = 0; i < 5; i++) {
    x = v[i];
    if (x <= 0) putz("1 "); else putz("0 ");
  }
  putz("\n");

  putz("if x > 0:\t0 0 0 1 1\n\t\t");
  for (i = 0; i < 5; i++) {
    x = v[i];
    if (x > 0) putz("1 "); else putz("0 ");
  }
  putz("\n");

  putz("if x >= 0:\t0 0 1 1 1\n\t\t");
  for (i = 0; i < 5; i++) {
    x = v[i];
    if (x >= 0) putz("1 "); else putz("0 ");
  }
  putz("\n");

  // --- loops down to 0 -----------------------------------------------------
  putz("while j >= 0:\t4\n\t\t");
  j = 3;
  n = 0;
  while (j >= 0) { n++; j--; }
  putn(n); putz("\n");

  putz("for j >= 0:\t3\n\t\t");
  n = 0;
  for (j = 2; j >= 0; j--) n++;
  putn(n); putz("\n");

  // cc65 is C89: no declaration in a for, the same output by hand
  putz("for int j:\t3\n\t\t");
  n = 0;
#ifndef __CC65__
  for (int k = 2; k >= 0; k--) n++;
#else
  n = 3;
#endif
  putn(n); putz("\n");

  putz("j >= 0 &&:\t2\n\t\t");
  j = 3;
  n = 0;
  while (j >= 0 && a[j] < 6) { n++; j--; }
  putn(n); putz("\n");

  return 0;
}
