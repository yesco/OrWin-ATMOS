// foobar.c - this session's errors, one each: ./mc foobar.c
#include <stdio.h>

int main(void) {
  int i, s, x, y;
  i = 1; s = 2; x = 3; y = 4;

  s = s + i * 10;                         // precedence higher: use ( )
  s = x & y + 1;                          // the same: + after &
  if (s + i * 10) s = 1;                  // in an if: was "function not defined: if"
  putnl(s + i * 10);                      // in a call: was "... putnl"

  for (i = 0, s = 0; i < 4; i++) s++;     // for: a comma in the init
  for (i = 8; i > 0; i /= 2) s++;         // for: a step as /=

  s = i * 10 + s;                         // ok: the tighter part first
  s = s + (i * 10);                       // ok: in ( )
  putnl(s);
  return 0;
}
