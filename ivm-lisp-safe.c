// ivm-lisp-safe.c - the lisp lib's SAFE part (l.bnf SAFE: tagged values)
// on the host: intern prin1 readline (x 38 39 40).
//
// On any memory m: ivm.c's soft heap (the host VM), the 6502 sim's
// cpu_mem (ivm-jit.c's traps). The 6502's own: ivm-lib.asm.
//
// A symbol: its address xxx01 (parse.c LISP ATOMS)
//   +0 car   its value
//   +2 cdr   the next symbol
//   +4 len   of its name, 0..63 (LISP_MAXLEN): bits 7, 6 clear, an
//            object's type byte has 6 set (GC-DESIGN.md "One meta byte").
//            128: the anchor, linked
//   +5 name  0 terminated
//
// #include "ivm-lisp-safe.c" (include guarded; needs uchar, word)

#ifndef IVM_LISP_SAFE_C
#define IVM_LISP_SAFE_C

#ifndef LISP_MAXLEN
#define LISP_MAXLEN 63           // a name's length, 0..63 (64+: no symbol)
#endif

// a word at m + a, little endian (the 6502's, the host's)
static word lisp_w(const uchar *m, word a) {
  return (word)(m[a] | m[(word)(a + 1)] << 8);
}

static void lisp_setw(uchar *m, word a, word v) {
  m[a] = (uchar)v;
  m[(word)(a + 1)] = (uchar)(v >> 8);
}

// lisp_intern: the symbol named s, a new one if none.
//   a      the anchor: the data's first symbol (its address - 1: the
//          data's start)
//   s      the name, a string
//   alloc  n zeroed bytes, 0: no room
//
// The first one turns the static symbols' cdr offsets into addresses
// (the anchor's len: 128 then): the oblist is the anchor's cdr chain. A
// new symbol goes right after the anchor.
//
// Returns: the symbol, 0: no room
static word lisp_intern(uchar *m, word a, word s, word (*alloc)(word)) {
  word n = (word)strlen((char *)m + s), p, q;

  // linked yet?
  if (!m[a + 4]) {
    for (p = a; (q = lisp_w(m, p + 2)); p = q) {
      q = (word)(q + a - 1);
      lisp_setw(m, p + 2, q);
    }
    m[a + 4] = 128;
  }

  // known
  for (p = lisp_w(m, a + 2); p; p = lisp_w(m, p + 2))
    if (m[p + 4] == n && !memcmp(m + p + 5, m + s, n)) return p;

  // new: at 1 mod 4 (+ up to 3), car cdr len name 0
  if (n > LISP_MAXLEN || !(q = alloc((word)(n + 9)))) return 0;
  p = (word)(q + ((1 - q) & 3));
  m[p + 4] = (uchar)n;
  memcpy(m + p + 5, m + s, n + 1);
  lisp_setw(m, p + 2, lisp_w(m, a + 2));
  lisp_setw(m, a + 2, p);
  return p;
}

// lisp_prin1: x, a tagged value
// - a number: n (0 too: nil is 0)
// - t: t
// - a symbol: its name
// - a list: (a b c), (a . b)
static void lisp_prin1(const uchar *m, word x) {
  char sep = '(';

  if (!(x & 1)) printf("%u", (unsigned)(x >> 1));
  else if (x == 1) putchar('t');
  else if ((x & 3) == 1) {
    if (m[x + 4] < 128) printf("%s", (const char *)m + x + 5);
    else printf("#<%u>", (unsigned)x);
  }
  else {
    for (; (x & 3) == 3; x = lisp_w(m, x + 2), sep = ' ') {
      putchar(sep);
      lisp_prin1(m, lisp_w(m, x));
    }
    if (x) { printf(" . "); lisp_prin1(m, x); }
    putchar(')');
  }
}

// lisp_readline: a line from stdin into buf, 0 terminated, no newline:
// at most n - 1 chars (n 0 or over 256: 255). Edits:
// - BS DEL: a char back
// - ^U: the line
// - ^C: an empty line
// - ^D (or the end) at the start: 0xFFFF, the end
//
// Returns: its length
static word lisp_readline(uchar *m, word buf, word n) {
  word i = 0;
  int c;

  if (!n || n > 256) n = 256;
  for (;;) {
    c = getchar();
    if (c == EOF || c == 4) { if (!i) return 0xFFFF; break; }
    if (c == '\n' || c == '\r') break;
    if (c == 8 || c == 127) { if (i) i--; continue; }
    if (c == 21) { i = 0; continue; }
    if (c == 3) { i = 0; break; }
    if (i + 1 < n) m[(word)(buf + i++)] = (uchar)c;
  }
  m[(word)(buf + i)] = 0;
  return i;
}

#endif // IVM_LISP_SAFE_C
