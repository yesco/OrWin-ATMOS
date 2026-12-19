// test-fun-many-vectors.c - 200 functions, all called: more than 64 vectors
//
// A call is one byte, 0xC0 + vector: 6 bits. Past 62: 0xFF nn, a call
// of vector nn, up to 240 functions (ivm-blob.c IVM_CALLX IVM_XVEC).
// Before (2026-12-18): "too many functions", MAX_VECTORS 64.
//
// The call tree: f0 calls f1 f2, fi calls f(2i+1) f(2i+2) (those under
// 200), f100..f199 are leaves. Each mixes its arg with i % 16 and
// i / 16: a pair of its own, so a wrong vector (a call to the wrong
// function) shows in the sums. Few consts (an image holds < 240
// slots, consts too). main calls the tree for 3 args (globals).
// Expected: clang on this file.
//
// -O0 doesn't pack: 200 frames don't fit in byte slots, fixed or not.

#include <stdio.h>

// leaves first: a function is defined before its callers
int f199(int x) { return ((x + 7) ^ 12) & 1023; }
int f198(int x) { return ((x + 6) ^ 12) & 1023; }
int f197(int x) { return ((x + 5) ^ 12) & 1023; }
int f196(int x) { return ((x + 4) ^ 12) & 1023; }
int f195(int x) { return ((x + 3) ^ 12) & 1023; }
int f194(int x) { return ((x + 2) ^ 12) & 1023; }
int f193(int x) { return ((x + 1) ^ 12) & 1023; }
int f192(int x) { return ((x + 0) ^ 12) & 1023; }
int f191(int x) { return ((x + 15) ^ 11) & 1023; }
int f190(int x) { return ((x + 14) ^ 11) & 1023; }
int f189(int x) { return ((x + 13) ^ 11) & 1023; }
int f188(int x) { return ((x + 12) ^ 11) & 1023; }
int f187(int x) { return ((x + 11) ^ 11) & 1023; }
int f186(int x) { return ((x + 10) ^ 11) & 1023; }
int f185(int x) { return ((x + 9) ^ 11) & 1023; }
int f184(int x) { return ((x + 8) ^ 11) & 1023; }
int f183(int x) { return ((x + 7) ^ 11) & 1023; }
int f182(int x) { return ((x + 6) ^ 11) & 1023; }
int f181(int x) { return ((x + 5) ^ 11) & 1023; }
int f180(int x) { return ((x + 4) ^ 11) & 1023; }
int f179(int x) { return ((x + 3) ^ 11) & 1023; }
int f178(int x) { return ((x + 2) ^ 11) & 1023; }
int f177(int x) { return ((x + 1) ^ 11) & 1023; }
int f176(int x) { return ((x + 0) ^ 11) & 1023; }
int f175(int x) { return ((x + 15) ^ 10) & 1023; }
int f174(int x) { return ((x + 14) ^ 10) & 1023; }
int f173(int x) { return ((x + 13) ^ 10) & 1023; }
int f172(int x) { return ((x + 12) ^ 10) & 1023; }
int f171(int x) { return ((x + 11) ^ 10) & 1023; }
int f170(int x) { return ((x + 10) ^ 10) & 1023; }
int f169(int x) { return ((x + 9) ^ 10) & 1023; }
int f168(int x) { return ((x + 8) ^ 10) & 1023; }
int f167(int x) { return ((x + 7) ^ 10) & 1023; }
int f166(int x) { return ((x + 6) ^ 10) & 1023; }
int f165(int x) { return ((x + 5) ^ 10) & 1023; }
int f164(int x) { return ((x + 4) ^ 10) & 1023; }
int f163(int x) { return ((x + 3) ^ 10) & 1023; }
int f162(int x) { return ((x + 2) ^ 10) & 1023; }
int f161(int x) { return ((x + 1) ^ 10) & 1023; }
int f160(int x) { return ((x + 0) ^ 10) & 1023; }
int f159(int x) { return ((x + 15) ^ 9) & 1023; }
int f158(int x) { return ((x + 14) ^ 9) & 1023; }
int f157(int x) { return ((x + 13) ^ 9) & 1023; }
int f156(int x) { return ((x + 12) ^ 9) & 1023; }
int f155(int x) { return ((x + 11) ^ 9) & 1023; }
int f154(int x) { return ((x + 10) ^ 9) & 1023; }
int f153(int x) { return ((x + 9) ^ 9) & 1023; }
int f152(int x) { return ((x + 8) ^ 9) & 1023; }
int f151(int x) { return ((x + 7) ^ 9) & 1023; }
int f150(int x) { return ((x + 6) ^ 9) & 1023; }
int f149(int x) { return ((x + 5) ^ 9) & 1023; }
int f148(int x) { return ((x + 4) ^ 9) & 1023; }
int f147(int x) { return ((x + 3) ^ 9) & 1023; }
int f146(int x) { return ((x + 2) ^ 9) & 1023; }
int f145(int x) { return ((x + 1) ^ 9) & 1023; }
int f144(int x) { return ((x + 0) ^ 9) & 1023; }
int f143(int x) { return ((x + 15) ^ 8) & 1023; }
int f142(int x) { return ((x + 14) ^ 8) & 1023; }
int f141(int x) { return ((x + 13) ^ 8) & 1023; }
int f140(int x) { return ((x + 12) ^ 8) & 1023; }
int f139(int x) { return ((x + 11) ^ 8) & 1023; }
int f138(int x) { return ((x + 10) ^ 8) & 1023; }
int f137(int x) { return ((x + 9) ^ 8) & 1023; }
int f136(int x) { return ((x + 8) ^ 8) & 1023; }
int f135(int x) { return ((x + 7) ^ 8) & 1023; }
int f134(int x) { return ((x + 6) ^ 8) & 1023; }
int f133(int x) { return ((x + 5) ^ 8) & 1023; }
int f132(int x) { return ((x + 4) ^ 8) & 1023; }
int f131(int x) { return ((x + 3) ^ 8) & 1023; }
int f130(int x) { return ((x + 2) ^ 8) & 1023; }
int f129(int x) { return ((x + 1) ^ 8) & 1023; }
int f128(int x) { return ((x + 0) ^ 8) & 1023; }
int f127(int x) { return ((x + 15) ^ 7) & 1023; }
int f126(int x) { return ((x + 14) ^ 7) & 1023; }
int f125(int x) { return ((x + 13) ^ 7) & 1023; }
int f124(int x) { return ((x + 12) ^ 7) & 1023; }
int f123(int x) { return ((x + 11) ^ 7) & 1023; }
int f122(int x) { return ((x + 10) ^ 7) & 1023; }
int f121(int x) { return ((x + 9) ^ 7) & 1023; }
int f120(int x) { return ((x + 8) ^ 7) & 1023; }
int f119(int x) { return ((x + 7) ^ 7) & 1023; }
int f118(int x) { return ((x + 6) ^ 7) & 1023; }
int f117(int x) { return ((x + 5) ^ 7) & 1023; }
int f116(int x) { return ((x + 4) ^ 7) & 1023; }
int f115(int x) { return ((x + 3) ^ 7) & 1023; }
int f114(int x) { return ((x + 2) ^ 7) & 1023; }
int f113(int x) { return ((x + 1) ^ 7) & 1023; }
int f112(int x) { return ((x + 0) ^ 7) & 1023; }
int f111(int x) { return ((x + 15) ^ 6) & 1023; }
int f110(int x) { return ((x + 14) ^ 6) & 1023; }
int f109(int x) { return ((x + 13) ^ 6) & 1023; }
int f108(int x) { return ((x + 12) ^ 6) & 1023; }
int f107(int x) { return ((x + 11) ^ 6) & 1023; }
int f106(int x) { return ((x + 10) ^ 6) & 1023; }
int f105(int x) { return ((x + 9) ^ 6) & 1023; }
int f104(int x) { return ((x + 8) ^ 6) & 1023; }
int f103(int x) { return ((x + 7) ^ 6) & 1023; }
int f102(int x) { return ((x + 6) ^ 6) & 1023; }
int f101(int x) { return ((x + 5) ^ 6) & 1023; }
int f100(int x) { return ((x + 4) ^ 6) & 1023; }
int f99(int x) { return (f199(x ^ 3) + 6) & 4095; }
int f98(int x) { return (f197(x + 2) + (f198(x ^ 6) & 255)) & 4095; }
int f97(int x) { return (f195(x + 1) + (f196(x ^ 6) & 255)) & 4095; }
int f96(int x) { return (f193(x + 0) + (f194(x ^ 6) & 255)) & 4095; }
int f95(int x) { return (f191(x + 15) + (f192(x ^ 5) & 255)) & 4095; }
int f94(int x) { return (f189(x + 14) + (f190(x ^ 5) & 255)) & 4095; }
int f93(int x) { return (f187(x + 13) + (f188(x ^ 5) & 255)) & 4095; }
int f92(int x) { return (f185(x + 12) + (f186(x ^ 5) & 255)) & 4095; }
int f91(int x) { return (f183(x + 11) + (f184(x ^ 5) & 255)) & 4095; }
int f90(int x) { return (f181(x + 10) + (f182(x ^ 5) & 255)) & 4095; }
int f89(int x) { return (f179(x + 9) + (f180(x ^ 5) & 255)) & 4095; }
int f88(int x) { return (f177(x + 8) + (f178(x ^ 5) & 255)) & 4095; }
int f87(int x) { return (f175(x + 7) + (f176(x ^ 5) & 255)) & 4095; }
int f86(int x) { return (f173(x + 6) + (f174(x ^ 5) & 255)) & 4095; }
int f85(int x) { return (f171(x + 5) + (f172(x ^ 5) & 255)) & 4095; }
int f84(int x) { return (f169(x + 4) + (f170(x ^ 5) & 255)) & 4095; }
int f83(int x) { return (f167(x + 3) + (f168(x ^ 5) & 255)) & 4095; }
int f82(int x) { return (f165(x + 2) + (f166(x ^ 5) & 255)) & 4095; }
int f81(int x) { return (f163(x + 1) + (f164(x ^ 5) & 255)) & 4095; }
int f80(int x) { return (f161(x + 0) + (f162(x ^ 5) & 255)) & 4095; }
int f79(int x) { return (f159(x + 15) + (f160(x ^ 4) & 255)) & 4095; }
int f78(int x) { return (f157(x + 14) + (f158(x ^ 4) & 255)) & 4095; }
int f77(int x) { return (f155(x + 13) + (f156(x ^ 4) & 255)) & 4095; }
int f76(int x) { return (f153(x + 12) + (f154(x ^ 4) & 255)) & 4095; }
int f75(int x) { return (f151(x + 11) + (f152(x ^ 4) & 255)) & 4095; }
int f74(int x) { return (f149(x + 10) + (f150(x ^ 4) & 255)) & 4095; }
int f73(int x) { return (f147(x + 9) + (f148(x ^ 4) & 255)) & 4095; }
int f72(int x) { return (f145(x + 8) + (f146(x ^ 4) & 255)) & 4095; }
int f71(int x) { return (f143(x + 7) + (f144(x ^ 4) & 255)) & 4095; }
int f70(int x) { return (f141(x + 6) + (f142(x ^ 4) & 255)) & 4095; }
int f69(int x) { return (f139(x + 5) + (f140(x ^ 4) & 255)) & 4095; }
int f68(int x) { return (f137(x + 4) + (f138(x ^ 4) & 255)) & 4095; }
int f67(int x) { return (f135(x + 3) + (f136(x ^ 4) & 255)) & 4095; }
int f66(int x) { return (f133(x + 2) + (f134(x ^ 4) & 255)) & 4095; }
int f65(int x) { return (f131(x + 1) + (f132(x ^ 4) & 255)) & 4095; }
int f64(int x) { return (f129(x + 0) + (f130(x ^ 4) & 255)) & 4095; }
int f63(int x) { return (f127(x + 15) + (f128(x ^ 3) & 255)) & 4095; }
int f62(int x) { return (f125(x + 14) + (f126(x ^ 3) & 255)) & 4095; }
int f61(int x) { return (f123(x + 13) + (f124(x ^ 3) & 255)) & 4095; }
int f60(int x) { return (f121(x + 12) + (f122(x ^ 3) & 255)) & 4095; }
int f59(int x) { return (f119(x + 11) + (f120(x ^ 3) & 255)) & 4095; }
int f58(int x) { return (f117(x + 10) + (f118(x ^ 3) & 255)) & 4095; }
int f57(int x) { return (f115(x + 9) + (f116(x ^ 3) & 255)) & 4095; }
int f56(int x) { return (f113(x + 8) + (f114(x ^ 3) & 255)) & 4095; }
int f55(int x) { return (f111(x + 7) + (f112(x ^ 3) & 255)) & 4095; }
int f54(int x) { return (f109(x + 6) + (f110(x ^ 3) & 255)) & 4095; }
int f53(int x) { return (f107(x + 5) + (f108(x ^ 3) & 255)) & 4095; }
int f52(int x) { return (f105(x + 4) + (f106(x ^ 3) & 255)) & 4095; }
int f51(int x) { return (f103(x + 3) + (f104(x ^ 3) & 255)) & 4095; }
int f50(int x) { return (f101(x + 2) + (f102(x ^ 3) & 255)) & 4095; }
int f49(int x) { return (f99(x + 1) + (f100(x ^ 3) & 255)) & 4095; }
int f48(int x) { return (f97(x + 0) + (f98(x ^ 3) & 255)) & 4095; }
int f47(int x) { return (f95(x + 15) + (f96(x ^ 2) & 255)) & 4095; }
int f46(int x) { return (f93(x + 14) + (f94(x ^ 2) & 255)) & 4095; }
int f45(int x) { return (f91(x + 13) + (f92(x ^ 2) & 255)) & 4095; }
int f44(int x) { return (f89(x + 12) + (f90(x ^ 2) & 255)) & 4095; }
int f43(int x) { return (f87(x + 11) + (f88(x ^ 2) & 255)) & 4095; }
int f42(int x) { return (f85(x + 10) + (f86(x ^ 2) & 255)) & 4095; }
int f41(int x) { return (f83(x + 9) + (f84(x ^ 2) & 255)) & 4095; }
int f40(int x) { return (f81(x + 8) + (f82(x ^ 2) & 255)) & 4095; }
int f39(int x) { return (f79(x + 7) + (f80(x ^ 2) & 255)) & 4095; }
int f38(int x) { return (f77(x + 6) + (f78(x ^ 2) & 255)) & 4095; }
int f37(int x) { return (f75(x + 5) + (f76(x ^ 2) & 255)) & 4095; }
int f36(int x) { return (f73(x + 4) + (f74(x ^ 2) & 255)) & 4095; }
int f35(int x) { return (f71(x + 3) + (f72(x ^ 2) & 255)) & 4095; }
int f34(int x) { return (f69(x + 2) + (f70(x ^ 2) & 255)) & 4095; }
int f33(int x) { return (f67(x + 1) + (f68(x ^ 2) & 255)) & 4095; }
int f32(int x) { return (f65(x + 0) + (f66(x ^ 2) & 255)) & 4095; }
int f31(int x) { return (f63(x + 15) + (f64(x ^ 1) & 255)) & 4095; }
int f30(int x) { return (f61(x + 14) + (f62(x ^ 1) & 255)) & 4095; }
int f29(int x) { return (f59(x + 13) + (f60(x ^ 1) & 255)) & 4095; }
int f28(int x) { return (f57(x + 12) + (f58(x ^ 1) & 255)) & 4095; }
int f27(int x) { return (f55(x + 11) + (f56(x ^ 1) & 255)) & 4095; }
int f26(int x) { return (f53(x + 10) + (f54(x ^ 1) & 255)) & 4095; }
int f25(int x) { return (f51(x + 9) + (f52(x ^ 1) & 255)) & 4095; }
int f24(int x) { return (f49(x + 8) + (f50(x ^ 1) & 255)) & 4095; }
int f23(int x) { return (f47(x + 7) + (f48(x ^ 1) & 255)) & 4095; }
int f22(int x) { return (f45(x + 6) + (f46(x ^ 1) & 255)) & 4095; }
int f21(int x) { return (f43(x + 5) + (f44(x ^ 1) & 255)) & 4095; }
int f20(int x) { return (f41(x + 4) + (f42(x ^ 1) & 255)) & 4095; }
int f19(int x) { return (f39(x + 3) + (f40(x ^ 1) & 255)) & 4095; }
int f18(int x) { return (f37(x + 2) + (f38(x ^ 1) & 255)) & 4095; }
int f17(int x) { return (f35(x + 1) + (f36(x ^ 1) & 255)) & 4095; }
int f16(int x) { return (f33(x + 0) + (f34(x ^ 1) & 255)) & 4095; }
int f15(int x) { return (f31(x + 15) + (f32(x ^ 0) & 255)) & 4095; }
int f14(int x) { return (f29(x + 14) + (f30(x ^ 0) & 255)) & 4095; }
int f13(int x) { return (f27(x + 13) + (f28(x ^ 0) & 255)) & 4095; }
int f12(int x) { return (f25(x + 12) + (f26(x ^ 0) & 255)) & 4095; }
int f11(int x) { return (f23(x + 11) + (f24(x ^ 0) & 255)) & 4095; }
int f10(int x) { return (f21(x + 10) + (f22(x ^ 0) & 255)) & 4095; }
int f9(int x) { return (f19(x + 9) + (f20(x ^ 0) & 255)) & 4095; }
int f8(int x) { return (f17(x + 8) + (f18(x ^ 0) & 255)) & 4095; }
int f7(int x) { return (f15(x + 7) + (f16(x ^ 0) & 255)) & 4095; }
int f6(int x) { return (f13(x + 6) + (f14(x ^ 0) & 255)) & 4095; }
int f5(int x) { return (f11(x + 5) + (f12(x ^ 0) & 255)) & 4095; }
int f4(int x) { return (f9(x + 4) + (f10(x ^ 0) & 255)) & 4095; }
int f3(int x) { return (f7(x + 3) + (f8(x ^ 0) & 255)) & 4095; }
int f2(int x) { return (f5(x + 2) + (f6(x ^ 0) & 255)) & 4095; }
int f1(int x) { return (f3(x + 1) + (f4(x ^ 0) & 255)) & 4095; }
int f0(int x) { return (f1(x + 0) + (f2(x ^ 0) & 255)) & 4095; }

// the args from globals: no peval (it would fold the tree away, the
// calls wouldn't run: test-peval-tree does that)
int a1, a2, a3;

int main(void) {
  a1 = 1; a2 = 2; a3 = 3;
  putz("f0:\t733 609 657\n\t");
  putn(f0(a1));
  putn(f0(a2));
  putnl(f0(a3));
  return 0;
}
