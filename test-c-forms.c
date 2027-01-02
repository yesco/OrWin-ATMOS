// test-c-forms.c - C forms raxiss's samples need (2027-01-01)
//
// - a term right of + -: a + b * c is a + (b * c) (C's precedence, a temp)
// - names that start with a type: interval longest words character
//   returned (not int erval = ...)
// - typedef T name (not struct); long (a word, a warning); void* as char*;
//   const before a param's type
// - a[i]++ -- += -=, *p++ = E, *--p (statements)
// - for steps op= and on another var: p *= 10, t /= 10
// - (int) on a compare: signed (the \ ops): (int)a < (int)b
// - if (..) break; else ..
// - an initialized array in a function (set once, as static: a warning)
// - a word pointer and an index: &w[i], p + i, p - i (x 3, not << 1)
//
// Expected output at each line (the same as gcc's).

#include <stdio.h>

typedef unsigned char BYTE;
typedef BYTE* LPBYTE;

char cbuf[4];
char abc[4] = "ABC";
int warr[4];

int id(int x) { return x; }

unsigned int len(const char* s) {
  unsigned int n = 0;
  while (s[n]) n++;
  return n;
}

void* same(void* p) { return p; }

int digit(int k) {
  unsigned int bits[4] = {8, 4, 2, 1};
  return bits[k];
}

int main(void) {
  int a = 3, b = 4, c = 5, l = 2, r = 10;
  int interval, longest, words, returned, d, t, i;
  long lg;
  BYTE by;
  LPBYTE lp;
  char *src;
  char *dst;
  int *wp;

  // precedence: 23 83 5 5 53 11 6 22 91
  putn(a + b * c); putn(a - b * c + 100); putn(a + b / 2); putn(a + c % 3);
  putn('0' + c % 10); putn(a + id(b) * 2); putn(l + (r - l) / 2);
  putn(a * b + c * 2); putn(100 - 6 / 2 * 3); putz("\n");

  // a type's name as a name's start: 5 7 2 9
  interval = 5; longest = 7; words = 2; returned = 9;
  putn(interval); putn(longest); putn(words); putn(returned); putz("\n");

  // typedef, long, void*, const: 44 7 3 66
  by = 300; lg = 7; lp = cbuf; cbuf[1] = 66;
  lp = same(cbuf);
  putn(by); putn(lg); putn(len("abc")); putn(lp[1]); putz("\n");

  // a[i]++ -- += -=: 2 1 7 299
  i = 0;
  cbuf[i]++; cbuf[i]++; warr[1]++; warr[2] += 10; warr[2] -= 3; warr[3] = 300; --warr[3];
  putn(cbuf[0]); putn(warr[1]); putn(warr[2]); putn(warr[3]); putz("\n");

  // *p++ = E, *--p: ABC
  src = abc; dst = cbuf;
  *dst++ = *src++; *dst++ = *src++; *dst++ = *src++;
  src = cbuf + 3; dst = cbuf + 3; *--dst = *--src;
  putchar(cbuf[0]); putchar(cbuf[1]); putchar(cbuf[2]); putz("\n");

  // for steps: 1 10 100 / 40 20 10 5 2 1 / 6 7 8 9
  for (d = 1; d < 1000; d *= 10) putn(d);
  for (d = 40; d > 0; d /= 2) putn(d);
  t = 9876;
  for (d = 0; d < 4; t /= 10) { putn(t % 10); d++; }
  putz("\n");

  // (int) casts, if .. break; else: 1 2 3 4
  if ((int)a < (int)b) putn(1);
  for (d = 2; d < 10; d++) { if (d * 3 > 12) break; else putn(d); }
  putz("\n");

  // an initialized array in a function: 8 1
  putn(digit(0)); putn(digit(3)); putz("\n");

  // a word pointer and an index (x 3: each target its word): 7 299 1
  i = 2; wp = &warr[i]; putn(*wp);
  wp = wp + 1; putn(*wp); wp = wp - 2; putn(*wp); putz("\n");

  // (int) on a compare: signed (\< \>; a plain one is unsigned): 1 1 1 0 1
  a = 0 - 3;
  putn((int)a < (int)b); putn((int)a < b); putn((int)b > (int)a);
  putn((int)a >= 0); putn((int)a <= (int)a); putz("\n");
  return 0;
}
