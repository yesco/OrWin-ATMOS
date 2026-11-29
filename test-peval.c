// test-peval.c - calls run by the compiler ("partial evaluation")
//
// A call is run by ./pc itself, on the VM, when the function has no
// side effects, uses no globals/statics, and the arguments are constant.
// Only its value is left. All other calls are compiled as usual.
//
// Each case: name and the values C gives, (indented) what we got.
// The values are the same folded or not: see ./pc -v for the code.
//
// folded:
// - square:   sq(7)
// - recurse:  fac(7), fib(15): calls itself (R)
// - tail:     gcd(1071, 462): calls itself last (T)
// - returned: ret() ends in "return add(40, 2);"
// - loop:     sum(N): 1+..+10
// - nested:   twice(3): calls add and sq
// - args:     add(2*N, sq(2)): expression and call as arguments
// - reuse:    sq(2+3) after x=2+3: the temp of x is not constant to us
// not folded:
// - variable: sq(v): argument not constant
// - static:   local(3) twice: the static counts
// - read:     rd(5): uses global g
// - write:    wr(7), deep(8): set global g, deep through a call
// - output:   out(2): prints a dot, when run, not when compiled
// - forever:  spin, down, dive, never reached: the compiler must give up

#include <stdio.h>

#define N 10

static int g;
static int v;

static int spin(int x) { while(x) {} return 7; }
static int sq(int x) { return x*x; }
static int sum(int n) { int i, s; s=0; for(i=1; i<=n; ++i) s+=i; return s; }
static int add(int a, int b) { return a+b; }
static int twice(int x) { return add(sq(x), sq(x)); }
static int local(int x) { static int c; c=c+x; return c; }
static int rd(int x) { return x+g; }
static int wr(int x) { g=x; return x; }
static int out(int x) { putchar('.'); return x; }
static int deep(int x) { return wr(x)+1; }

static int fac(int n) { if (n<=1) return 1; return n*fac(n-1); }
static int fib(int n) { if (n<=1) return n; return fib(n-1)+fib(n-2); }
static int gcd(int a, int b) { if (b==0) return a; return gcd(b, a%b); }
static int rg(int n) { if (n<=1) return g; return rg(n-1); }
static int ret() { return add(40, 2); }
static int down(int x) { return down(x+1); }
static int dive(int x) { return 1+dive(x+1); }

int main() {
  v=4;
  putz("square\t\t49\n\t\t");
  putnl(sq(7));
  putz("loop\t\t55\n\t\t");
  putnl(sum(N));
  putz("nested\t\t18\n\t\t");
  putnl(twice(3));
  putz("args\t\t24\n\t\t");
  putnl(add(2*N, sq(2)));
  putz("reuse\t\t5 25\n\t\t");
  v=2+3;
  putn(v);
  putnl(sq(2+3));
  v=4;
  putz("recurse\t\t5040 610\n\t\t");
  putn(fac(7));
  putnl(fib(15));
  v=6;
  putz("not const\t720\n\t\t");
  putnl(fac(v));
  putz("tail\t\t21\n\t\t");
  putnl(gcd(1071, 462));
  putz("returned\t42\n\t\t");
  putnl(ret());
  g=9;
  putz("recurse read\t9\n\t\t");
  putnl(rg(3));
  putz("variable\t16\n\t\t");
  putnl(sq(v));
  putz("static\t\t3 6\n\t\t");
  v=local(3);
  putn(v);
  v=local(3);
  putnl(v);
  g=100;
  putz("read\t\t105\n\t\t");
  putnl(rd(5));
  putz("write\t\t7 7 9 8\n\t\t");
  v=wr(7);
  putn(v);
  putn(g);
  v=deep(8);
  putn(v);
  putnl(g);
  putz("output\t\t.2\n\t\t");
  v=out(2);
  putnl(v);
  v=0;
  if (v) putnl(spin(1));
  if (v) putnl(down(1));
  if (v) putnl(dive(1));
  return 0;
}
