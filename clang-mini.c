// clang-mini.c - a tiny libc for ptest's clang.s: static, no libc
//
// clang.s builds a test as clang -O2 -static -nostdlib -ffreestanding
// with this, so its size and speed compare with our arm image (also
// static, no loader). Termux has no static libc to link instead.
//
// Only what the tests use, raw Linux syscalls (aarch64):
// - putchar puts fputs getchar (a syscall per call, as ivm-lib-arm)
// - malloc calloc free (a bump on brk, never freed)
// - mem* str* (simple loops)
// - _start: exit(main())
//
// A test using anything else (printf ...) fails to link: FAIL.
// Linux's nolibc (tools/include/nolibc) would be the full one.

#include <stdio.h>
#include <stddef.h>

FILE *stdout, *stdin;

// syscall n, 3 args: its result
static long sys3(long n, long a, long b, long c) {
  register long x8 __asm__("x8") = n, x0 __asm__("x0") = a;
  register long x1 __asm__("x1") = b, x2 __asm__("x2") = c;
  __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
  return x0;
}

void exit(int c) { sys3(93, c, 0, 0); for (;;) ; }

int putchar(int c) { char b = (char)c; sys3(64, 1, (long)&b, 1); return c; }

int fputs(const char *s, FILE *f) {
  const char *e = s;
  while (*e) e++;
  sys3(64, 1, (long)s, e - s);
  return 0;
  (void)f;
}

int puts(const char *s) { fputs(s, stdout); putchar('\n'); return 0; }

int getchar(void) {
  unsigned char b;
  return sys3(63, 0, (long)&b, 1) == 1 ? b : -1;
}

// malloc: a bump on brk, 16 aligned. Fresh pages are zero
void *malloc(size_t n) {
  static char *top;
  char *p;
  if (!top) top = (char *)sys3(214, 0, 0, 0);
  p = top;
  top += (n + 15) & ~(size_t)15;
  if (sys3(214, (long)top, 0, 0) < (long)top) return 0;
  return p;
}
void *calloc(size_t n, size_t m) { return malloc(n * m); }
void free(void *p) { (void)p; }

void *memset(void *d, int c, size_t n) {
  unsigned char *p = d;
  while (n--) *p++ = (unsigned char)c;
  return d;
}
void *memcpy(void *d, const void *s, size_t n) {
  unsigned char *p = d;
  const unsigned char *q = s;
  while (n--) *p++ = *q++;
  return d;
}
void *memmove(void *d, const void *s, size_t n) {
  unsigned char *p = d;
  const unsigned char *q = s;
  if (p <= q) while (n--) *p++ = *q++;
  else while (n--) p[n] = q[n];
  return d;
}
int memcmp(const void *a, const void *b, size_t n) {
  const unsigned char *p = a, *q = b;
  for (; n; n--, p++, q++) if (*p != *q) return *p - *q;
  return 0;
}
void *memchr(const void *s, int c, size_t n) {
  const unsigned char *p = s;
  for (; n; n--, p++) if (*p == (unsigned char)c) return (void *)p;
  return 0;
}

size_t strlen(const char *s) { const char *e = s; while (*e) e++; return e - s; }
int strncmp(const char *a, const char *b, size_t n) {
  for (; n; n--, a++, b++)
    if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b;
  return 0;
}
int strcmp(const char *a, const char *b) { return strncmp(a, b, (size_t)-1); }
char *strcpy(char *d, const char *s) { char *p = d; while ((*p++ = *s++)) ; return d; }
char *strncpy(char *d, const char *s, size_t n) {
  char *p = d;
  for (; n && *s; n--) *p++ = *s++;
  while (n--) *p++ = 0;
  return d;
}
char *strchr(const char *s, int c) {
  for (;; s++) {
    if (*s == (char)c) return (char *)s;
    if (!*s) return 0;
  }
}

int main();
void _start(void) { exit(main()); }
