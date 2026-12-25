// test-string-shared.c - equal string literals share one copy (ivm-gen.c
// add_string: kind 1), a char array's "text" is its own (kind M, 2):
// writing the array leaves the literal and the other array as they were
//
// Plain C: gcc test-string-shared.c putn.c '-Dputz(s)=fputs(s,stdout)'

#include <stdio.h>

char s[] = "fish";
char t[] = "fish";

int main(void) {
  char *a = "fish";
  char *b = "fish";

  s[0] = 'd';
  t[3] = 'k';
  b[0] = b[0];
  putz(a); putz(" ");
  putz(b); putz(" ");
  putz(s); putz(" ");
  putz(t); putz(" ");
  putz("fish"); putz("\n");
  return 0;
}
