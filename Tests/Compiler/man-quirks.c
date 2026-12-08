// man-quirks.c - MeteoriC-man.md: the NOTE (silent) cases, what our
// compiler does where C differs. MC65 only: the expected values are ours
//
// Each case: its name and the values we give, then (indented) what we got.

#include <stdio.h>

int keep(void) {
  static int t[2] = {5, 0};
  t[0] = t[0] + 1;
  return t[0];
}

int main(void) {
  int x;

  // 16 bit, unsigned: %d prints unsigned, compares are unsigned, but a
  // compare with 0 is signed (a warning)
  printf("unsigned:\t65535 neg big\n\t\t");
  x = 0 - 1;
  printf("%d ", x);
  if (x < 0) printf("neg "); else printf("pos ");
  if (x < 1) printf("small\n"); else printf("big\n");

  // an initialized local array needs static (C too: set once)
  printf("static array:\t6 7\n\t\t");
  printf("%d ", keep());
  printf("%d\n", keep());
  return 0;
}
