// test-struct-char.c - char fields of a struct: a struct variable, through
// a pointer, a chain (a.next->c), an array of structs
//
// A char field of a struct (not an array of them) is its word cell, as
// the other fields: ( p k, a store & 255. Was [ p 2k, the byte index of
// the cell's lo byte: on arm (8 byte words) it hit the wrong field (q.a
// was 300 + 7 << 16). An array of structs: f's plane, bytes, [ f i.
// The values stay below 128: the same with a signed char (gcc).

#include <stdio.h>

struct r { int a; char c; int b; struct r *next; };
struct r q;
struct r q2;
struct r rs[4];

int main(void) {
  struct r *p;
  int i, s;

  // a struct variable: its neighbours kept, a store wraps at 255
  q.a = 300; q.c = 7; q.b = 500;
  putn(q.a); putn(q.c); putn(q.b); putchar('\n');
  q.c = 300;                                  // 300 & 255
  putn(q.a); putn(q.c); putn(q.b); putchar('\n');
  q.c += 250;                                 // 44 + 250 = 294 & 255
  q.c++; q.c++; q.c--;
  putn(q.c); putn(q.b); putchar('\n');

  // through a pointer, a chain
  p = &q; q.next = &q2; q2.a = 1; q2.b = 2;
  p->c = 65;
  q.next->c = 66;
  p->next->c = p->next->c + 1;
  putn(q.c); putn(q2.a); putn(q2.c); putn(q2.b); putn(p->next->c); putchar('\n');

  // an array of structs: the plane's bytes
  for (i = 0; i < 4; i++) { rs[i].a = i * 100; rs[i].c = i + 1; rs[i].b = i; }
  rs[2].c = 300;
  s = 0;
  for (i = 0; i < 4; i++) {
    s = s + rs[i].a + rs[i].c;
    s = s + rs[i].b;
  }
  putn(s); putn(rs[2].c); putchar('\n');
  return 0;
}
