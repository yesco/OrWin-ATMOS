// test-fun-fexcl-local.c - a function's own local is not a staged arg
//
// Was a bug (fixed 2026-12-18): ./mc failed, "constants collided with
// frames".
// call_check (parse.c) looks for args staged in another function's
// frame, still live across this call (fexcl: that frame gets its own
// band in gen_pack, never shared). It takes the params as
// [base + 4, base + 4 + nparams): one too many, the last arg stays in
// ACC (base + 3). So base + 4 + nparams - 1, the first local, counts
// too: "s = x + k; t = lf(s, x);" in mK stores its own s, then calls
// lf: mK is made exclusive. 40 of them, 6 cells each, don't fit.
//
// Fixed: nparams - 1, as rdir_safe has it. Then the m's share one
// band (none calls another): 56 slots.
//
// -O0 doesn't pack: it can't compile this (40 frames), fixed or not.
//
// Expected: clang on this file (ptest's clang build).

#include <stdio.h>

int lf(int a, int b) { return (a + b) & 1023; }

int m0(int x) { int s, t; s = x + 1; t = lf(s, x); return t; }
int m1(int x) { int s, t; s = x + 2; t = lf(s, x); return t; }
int m2(int x) { int s, t; s = x + 3; t = lf(s, x); return t; }
int m3(int x) { int s, t; s = x + 4; t = lf(s, x); return t; }
int m4(int x) { int s, t; s = x + 5; t = lf(s, x); return t; }
int m5(int x) { int s, t; s = x + 6; t = lf(s, x); return t; }
int m6(int x) { int s, t; s = x + 7; t = lf(s, x); return t; }
int m7(int x) { int s, t; s = x + 8; t = lf(s, x); return t; }
int m8(int x) { int s, t; s = x + 9; t = lf(s, x); return t; }
int m9(int x) { int s, t; s = x + 10; t = lf(s, x); return t; }
int m10(int x) { int s, t; s = x + 11; t = lf(s, x); return t; }
int m11(int x) { int s, t; s = x + 12; t = lf(s, x); return t; }
int m12(int x) { int s, t; s = x + 13; t = lf(s, x); return t; }
int m13(int x) { int s, t; s = x + 14; t = lf(s, x); return t; }
int m14(int x) { int s, t; s = x + 15; t = lf(s, x); return t; }
int m15(int x) { int s, t; s = x + 16; t = lf(s, x); return t; }
int m16(int x) { int s, t; s = x + 17; t = lf(s, x); return t; }
int m17(int x) { int s, t; s = x + 18; t = lf(s, x); return t; }
int m18(int x) { int s, t; s = x + 19; t = lf(s, x); return t; }
int m19(int x) { int s, t; s = x + 20; t = lf(s, x); return t; }
int m20(int x) { int s, t; s = x + 21; t = lf(s, x); return t; }
int m21(int x) { int s, t; s = x + 22; t = lf(s, x); return t; }
int m22(int x) { int s, t; s = x + 23; t = lf(s, x); return t; }
int m23(int x) { int s, t; s = x + 24; t = lf(s, x); return t; }
int m24(int x) { int s, t; s = x + 25; t = lf(s, x); return t; }
int m25(int x) { int s, t; s = x + 26; t = lf(s, x); return t; }
int m26(int x) { int s, t; s = x + 27; t = lf(s, x); return t; }
int m27(int x) { int s, t; s = x + 28; t = lf(s, x); return t; }
int m28(int x) { int s, t; s = x + 29; t = lf(s, x); return t; }
int m29(int x) { int s, t; s = x + 30; t = lf(s, x); return t; }
int m30(int x) { int s, t; s = x + 31; t = lf(s, x); return t; }
int m31(int x) { int s, t; s = x + 32; t = lf(s, x); return t; }
int m32(int x) { int s, t; s = x + 33; t = lf(s, x); return t; }
int m33(int x) { int s, t; s = x + 34; t = lf(s, x); return t; }
int m34(int x) { int s, t; s = x + 35; t = lf(s, x); return t; }
int m35(int x) { int s, t; s = x + 36; t = lf(s, x); return t; }
int m36(int x) { int s, t; s = x + 37; t = lf(s, x); return t; }
int m37(int x) { int s, t; s = x + 38; t = lf(s, x); return t; }
int m38(int x) { int s, t; s = x + 39; t = lf(s, x); return t; }
int m39(int x) { int s, t; s = x + 40; t = lf(s, x); return t; }

int main(void) {
  int r;

  r = 1;
  r = m0(r);
  r = m1(r);
  r = m2(r);
  r = m3(r);
  r = m4(r);
  r = m5(r);
  r = m6(r);
  r = m7(r);
  r = m8(r);
  r = m9(r);
  r = m10(r);
  r = m11(r);
  r = m12(r);
  r = m13(r);
  r = m14(r);
  r = m15(r);
  r = m16(r);
  r = m17(r);
  r = m18(r);
  r = m19(r);
  r = m20(r);
  r = m21(r);
  r = m22(r);
  r = m23(r);
  r = m24(r);
  r = m25(r);
  r = m26(r);
  r = m27(r);
  r = m28(r);
  r = m29(r);
  r = m30(r);
  r = m31(r);
  r = m32(r);
  r = m33(r);
  r = m34(r);
  r = m35(r);
  r = m36(r);
  r = m37(r);
  r = m38(r);
  r = m39(r);
  putz("r:\t982\n\t");
  putnl(r);
  return 0;
}
