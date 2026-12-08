// man-struct-err.c - MeteoriC-man.md: structs, what is an error
//
// - struct pointer arithmetic: p++ p + n p[i] ... stepped 2 bytes, not
//   the struct's size (silently wrong, C steps sizeof(struct pt)): now
//   an error. Use an array of structs a[i].f, or of pointers ps[i]
// - a struct variable is its address, but can't be assigned
//
// Each line marked ERR (in a // comment) must be reported, no other, and
// no .ivm written.

struct pt { int x; int y; int z; };
struct pt g;
struct pt h;
struct pt *ps[2];

int main(void) {
  struct pt *p;
  struct pt *q;
  int n;

  p = &g;
  p++;                              // ERR
  ++p;                              // ERR
  p--;                              // ERR
  --p;                              // ERR
  p += 2;                           // ERR
  p -= 1;                           // ERR
  q = p + 1;                        // ERR
  q = p - 1;                        // ERR
  n = p[1].x;                       // ERR
  n = p[0];                         // ERR
  g = h;                            // ERR a struct variable: its address

  // these are fine
  ps[0] = p;
  ps[1] = ps[0];
  n = ps[0]->x;
  n = p->y - 1;
  q = p;
  q = &h;
  p = ps[1];
  if (p == q) n = 1;
  return n;
}
