// test-fun-straddle-recurse.c - a self call (R) in the args of a plain
// call to a function the self call's own body calls too
//
// mg(ms(n - 1), ms(n - 2)) in ms: ms(n - 1)'s value is staged in mg's
// frame (its a), then ms(n - 2) runs ms again, and its own mg(...)
// stages over it. mg ran with the inner a: ms(4) was 21, not 1121.
// Silent. call_save didn't see it: reaches(ms, mg) looks at ms's code
// so far, and the call to mg isn't there yet (it's the one being
// compiled). R saves ms's frame, not mg's.
//
// Now (parse.c call_unstage) mg's \v moves the args staged before the
// last self R to temps of ms's frame, the R saves cover them, then
// they go to mg's params. An arg staged after the R stays as it was
// (t: its b).
//
// The Lisp's merge sort (msort: merge-lists of two msorts) did this:
// test-lisp-msort.l. test-fun-straddle-recurse.l: this one in Lisp.
//
// Variables (the loop's), not consts: -O would run ms while compiling.
// n < 2, not n < 1: unsigned, n - 2 of 1 is 65535.
//
// Prints:
//   ms:	1 1 11 111 1121
//   		1 1 11 111 1121
//   t:		1 8 17 28 41
//   		1 8 17 28 41

#include <stdio.h>
int i;
int mg(int a, int b) { return a * 10 + b; }
int ms(int n) {
  if (n < 2) return 1;
  return mg(ms(n - 1), ms(n - 2));
}
int h(int a, int b, int c) { return a + b + c; }
int t(int n) {
  if (n < 1) return 1;
  return h(n, t(n - 1), n + 5);
}
int main() {
  putz("ms:\t1 1 11 111 1121\n\t\t");
  for (i = 0; i < 4; i++) putn(ms(i));
  putnl(ms(i));
  putz("t:\t\t1 8 17 28 41\n\t\t");
  for (i = 0; i < 4; i++) putn(t(i));
  putnl(t(i));
  return 0;
}
