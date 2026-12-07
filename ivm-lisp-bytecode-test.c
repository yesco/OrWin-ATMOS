// ivm-lisp-bytecode-test.c - the VM's lisp ops, hand written bytecode
//
// Host only: #includes ivm.c, runs each case on run_ivm (not ./ptest,
// ./pc can't compile it):
//
//   clang -O2 ivm-lisp-bytecode-test.c -o TMP/tlb && TMP/tlb
//
// Each case starts with the list (10 20 30) in ACC and in slot LST,
// built by c (cons), then its own ops, then q. It prints
//   name:    expected
//            ACC at the q  (FAIL if not the expected)
//
// The ops:
//   c vv     ACC = cons(mem[vv], ACC)
//   @ vv     car of mem[vv]
//   D vv     cdr of mem[vv]
//   d        cdr of ACC
//   g oo     jump forward oo if ACC isn't a cons
//   #        ACC &= ~1 (a lisp number)
//   : nn     C...R (0x80 up: no cons test, nil's car cdr are 0s),
//            add# shr# shl# nth# nthcdr#,
//            slot-get#, slot-set# vv (: 7# vv)
//
// Exits 1 if a case fails.

#define MAIN
#include "ivm.c"

// slots
#define NSLOTS 64
#define N1     40    // 10
#define N2     41    // 20
#define N3     42    // 30
#define LST    43    // the list (10 20 30)
#define NUM    44    // 4, not a cons
#define ODD    45    // 7

// C...R: steps from the top bit down, 0 car 1 cdr, ended by a 1
#define CAR    0xA0
#define CADR   0xD0
#define CADDR  0xE8
#define CDDDR  0xF8
#define CDDDDR 0xFC
#define CNOPR  0xC0

static uchar blob[sizeof(BlobHeader) + 64];
static int fails;

// Run one case: the list prefix, code, q.
//   name    printed
//   expect  ACC at the end
static void t(const char *name, word expect, const uchar *code, int n) {
  static const uchar pre[] = { '0', 'c', N3, 'c', N2, 'c', N1, 'S', LST };
  BlobHeader *h = (BlobHeader *)blob;
  Process *p;
  word got;

  // blob: header, then the code
  memset(blob, 0, sizeof(blob));
  h->len   = sizeof(blob);
  h->memsz = NSLOTS;
  h->main  = sizeof(BlobHeader);
  memcpy(blob + h->main, pre, sizeof(pre));
  memcpy(blob + h->main + sizeof(pre), code, n);
  blob[h->main + sizeof(pre) + n] = 'q';

  // slots
  p = Nevm(blob);
  p->h.mem[N1]  = 10;
  p->h.mem[N2]  = 20;
  p->h.mem[N3]  = 30;
  p->h.mem[NUM] = 4;
  p->h.mem[ODD] = 7;

  got = run_ivm(p);
  printf("%s:\t%u\n\t\t%u%s\n", name, expect, got, got == expect ? "" : "\tFAIL");
  fails += got != expect;
  free(p);
}

#define T(name, expect, ...) do { \
    static const uchar c_[] = { __VA_ARGS__ }; \
    t(name, expect, c_, sizeof(c_)); \
  } while (0)

int main(void) {

  // car cdr
  T("@ car",          10, '@', LST);
  T("D cdr, car",     20, 'D', LST, ':', CAR);
  T("d cdr, car",     20, 'd', ':', CAR);
  T("d d d nil",       0, 'd', 'd', 'd');

  // C...R
  T(": car",          10, ':', CAR);
  T(": cadr",         20, ':', CADR);
  T(": caddr",        30, ':', CADDR);
  T(": cdddr nil",     0, ':', CDDDR);
  T(": cddddr nil",    0, ':', CDDDDR);
  T(": nop, car",     10, ':', CNOPR, ':', CAR);
  T(": car of nil",    0, '0', ':', CAR);
  T("d of nil",        0, '0', 'd');

  // arithmetic
  T(": add#3 4",       7, 'L', NUM, ':', 0x13);
  T(": add#0 4 (-1)",  3, 'L', NUM, ':', 0x10);
  T(": shr#1 4",       2, 'L', NUM, ':', 0x21);
  T(": shl#2 4",      16, 'L', NUM, ':', 0x32);

  // nth nthcdr
  T(": nth#0",        10, ':', 0x40);
  T(": nth#2",        30, ':', 0x42);
  T(": nth#5 nil",     0, ':', 0x45);
  T(": nthcdr#2, car",30, ':', 0x52, ':', CAR);
  T(": nthcdr#3 nil",  0, ':', 0x53);

  // slots
  T(": slot-get#0",   10, ':', 0x60);
  T(": slot-get#1, car", 20, ':', 0x61, ':', CAR);
  T(": slot-set#0 LST", 4, 'L', NUM, ':', 0x70, LST, '@', LST);
  T(": slot-set#1 LST", 4, 'L', NUM, ':', 0x71, LST, 'D', LST);

  // g: past "L N1 q" if not a cons
  T("g cons",         10, 'g', 3, 'L', N1, 'q', 'L', N2);
  T("g 4",            20, 'L', NUM, 'g', 3, 'L', N1, 'q', 'L', N2);

  // #: no operand, the : after it runs
  T("# 7, add#1",      7, 'L', ODD, '#', ':', 0x11);

  printf("--- %d failed ---\n", fails);
  return fails != 0;
}
