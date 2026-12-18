// test-fun-many-slots.c - 32 leaf functions, 4 params each: too many slots
//
// KNOWN BUG (to fix): ./mc fails, "out of slots". Slot numbers are a
// uchar in parse.c: every function's params and locals get their own
// slot while compiling, before layout overlaps the frames of functions
// that are never live at the same time (the call tree). 32 leaves x 4
// params + 8 middles + main run past the slot limit, though the frames
// would fit once overlapped.
//
// The fix: slots as a word inside parse.c (the type byte moves out of
// the slot number), the final image still at most 255 - 16 slots.
//
// The call tree: main -> top -> m0..m7, each m calls 4 leaves l00..l31.
// Each leaf mixes its 4 args with + - ^ and its own number, so a wrong
// arg, a clobbered frame or a missed call shows in the sums. Expected:
// clang on this file (ptest's clang build).

#include <stdio.h>

// leaves: 4 params each
int l00(int a, int b, int c, int d) { return ((a + b) ^ (c - d)) + 1; }
int l01(int a, int b, int c, int d) { return ((a - b) + (c ^ d)) + 2; }
int l02(int a, int b, int c, int d) { return ((a ^ b) - (c + d)) + 3; }
int l03(int a, int b, int c, int d) { return ((a + c) ^ (b + d)) - 4; }
int l04(int a, int b, int c, int d) { return ((a + b) ^ (c - d)) + 5; }
int l05(int a, int b, int c, int d) { return ((a - b) + (c ^ d)) + 6; }
int l06(int a, int b, int c, int d) { return ((a ^ b) - (c + d)) + 7; }
int l07(int a, int b, int c, int d) { return ((a + c) ^ (b + d)) - 8; }
int l08(int a, int b, int c, int d) { return ((a + b) ^ (c - d)) + 9; }
int l09(int a, int b, int c, int d) { return ((a - b) + (c ^ d)) + 10; }
int l10(int a, int b, int c, int d) { return ((a ^ b) - (c + d)) + 11; }
int l11(int a, int b, int c, int d) { return ((a + c) ^ (b + d)) - 12; }
int l12(int a, int b, int c, int d) { return ((a + b) ^ (c - d)) + 13; }
int l13(int a, int b, int c, int d) { return ((a - b) + (c ^ d)) + 14; }
int l14(int a, int b, int c, int d) { return ((a ^ b) - (c + d)) + 15; }
int l15(int a, int b, int c, int d) { return ((a + c) ^ (b + d)) - 16; }
int l16(int a, int b, int c, int d) { return ((a + b) ^ (c - d)) + 17; }
int l17(int a, int b, int c, int d) { return ((a - b) + (c ^ d)) + 18; }
int l18(int a, int b, int c, int d) { return ((a ^ b) - (c + d)) + 19; }
int l19(int a, int b, int c, int d) { return ((a + c) ^ (b + d)) - 20; }
int l20(int a, int b, int c, int d) { return ((a + b) ^ (c - d)) + 21; }
int l21(int a, int b, int c, int d) { return ((a - b) + (c ^ d)) + 22; }
int l22(int a, int b, int c, int d) { return ((a ^ b) - (c + d)) + 23; }
int l23(int a, int b, int c, int d) { return ((a + c) ^ (b + d)) - 24; }
int l24(int a, int b, int c, int d) { return ((a + b) ^ (c - d)) + 25; }
int l25(int a, int b, int c, int d) { return ((a - b) + (c ^ d)) + 26; }
int l26(int a, int b, int c, int d) { return ((a ^ b) - (c + d)) + 27; }
int l27(int a, int b, int c, int d) { return ((a + c) ^ (b + d)) - 28; }
int l28(int a, int b, int c, int d) { return ((a + b) ^ (c - d)) + 29; }
int l29(int a, int b, int c, int d) { return ((a - b) + (c ^ d)) + 30; }
int l30(int a, int b, int c, int d) { return ((a ^ b) - (c + d)) + 31; }
int l31(int a, int b, int c, int d) { return ((a + c) ^ (b + d)) - 32; }

// middles: each calls 4 leaves
int m0(int x, int y) {
  int s, t;
  s = l00(x, y, 0, 1);
  t = l01(s, x, y, 2);
  s = (s + t) & 1023;
  t = l02(y, s, x, 3);
  s = (s ^ t) & 1023;
  t = l03(s, t, x, y);
  return (s + t) & 1023;
}

int m1(int x, int y) {
  int s, t;
  s = l04(x, y, 1, 1);
  t = l05(s, x, y, 2);
  s = (s + t) & 1023;
  t = l06(y, s, x, 3);
  s = (s ^ t) & 1023;
  t = l07(s, t, x, y);
  return (s + t) & 1023;
}

int m2(int x, int y) {
  int s, t;
  s = l08(x, y, 2, 1);
  t = l09(s, x, y, 2);
  s = (s + t) & 1023;
  t = l10(y, s, x, 3);
  s = (s ^ t) & 1023;
  t = l11(s, t, x, y);
  return (s + t) & 1023;
}

int m3(int x, int y) {
  int s, t;
  s = l12(x, y, 3, 1);
  t = l13(s, x, y, 2);
  s = (s + t) & 1023;
  t = l14(y, s, x, 3);
  s = (s ^ t) & 1023;
  t = l15(s, t, x, y);
  return (s + t) & 1023;
}

int m4(int x, int y) {
  int s, t;
  s = l16(x, y, 4, 1);
  t = l17(s, x, y, 2);
  s = (s + t) & 1023;
  t = l18(y, s, x, 3);
  s = (s ^ t) & 1023;
  t = l19(s, t, x, y);
  return (s + t) & 1023;
}

int m5(int x, int y) {
  int s, t;
  s = l20(x, y, 5, 1);
  t = l21(s, x, y, 2);
  s = (s + t) & 1023;
  t = l22(y, s, x, 3);
  s = (s ^ t) & 1023;
  t = l23(s, t, x, y);
  return (s + t) & 1023;
}

int m6(int x, int y) {
  int s, t;
  s = l24(x, y, 6, 1);
  t = l25(s, x, y, 2);
  s = (s + t) & 1023;
  t = l26(y, s, x, 3);
  s = (s ^ t) & 1023;
  t = l27(s, t, x, y);
  return (s + t) & 1023;
}

int m7(int x, int y) {
  int s, t;
  s = l28(x, y, 7, 1);
  t = l29(s, x, y, 2);
  s = (s + t) & 1023;
  t = l30(y, s, x, 3);
  s = (s ^ t) & 1023;
  t = l31(s, t, x, y);
  return (s + t) & 1023;
}

// top: calls the 8 middles, each result feeds the next
int top(int x) {
  int r, v;
  r = x;
  v = m0(r, 1);
  putn(v);
  r = (r + v) & 4095;
  v = m1(r, 2);
  putn(v);
  r = (r + v) & 4095;
  v = m2(r, 3);
  putn(v);
  r = (r + v) & 4095;
  v = m3(r, 4);
  putn(v);
  r = (r + v) & 4095;
  v = m4(r, 5);
  putn(v);
  r = (r + v) & 4095;
  v = m5(r, 6);
  putn(v);
  r = (r + v) & 4095;
  v = m6(r, 7);
  putn(v);
  r = (r + v) & 4095;
  v = m7(r, 8);
  putnl(v);
  r = (r + v) & 4095;
  return r;
}

int main(void) {
  int r;

  putz("m0..m7:\t1016 23 49 241 869 465 621 57\n\t\t");
  r = top(5);
  putz("top:\t3346\n\t\t");
  putnl(r);
  return 0;
}
