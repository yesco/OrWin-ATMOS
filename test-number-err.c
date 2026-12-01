// test-number-err.c - a number too big for 16 bits: an error, not cut
//
// The bytecode's consts are 16 bits. 100000 used to be 34464 (cut, no
// word). Each line marked ERR (in a // comment) must be reported, no
// other, and no .ivm written (./pc-test-err test-number-err.c).
// Backtracking reads a number again: reported once.

#include <stdio.h>

int main() {
  int a;
  a = 65535;
  a = 65536;                    // ERR
  a = 0xFFFF;
  a = 100000;                   // ERR
  a = 0x10000;                  // ERR
  a = 0b1111111111111111;
  a = 0b10000000000000000;      // ERR
  putnl(a);
  return 0;
}
