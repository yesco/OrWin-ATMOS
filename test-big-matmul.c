// test-big-matmul.c - 60 x 60 word matrices multiplied (native only)
//
// A test-big-*: ptest runs it on the native backends only. Nested loops,
// index arithmetic (i * N + k), word arrays. Small entries: the sums fit
// clang's int.

#include <stdio.h>
#include <stdlib.h>

#define N      60
#define ROUNDS 100

int *a;
int *b;
int *c;

int main() {
  int r, i, j, k, s, t, sum, ik, kj;

  a = malloc(N * N * sizeof(int));
  b = malloc(N * N * sizeof(int));
  c = malloc(N * N * sizeof(int));
  for (i = 0; i < N * N; i++) { a[i] = i % 7; b[i] = i % 5; }
  for (r = 0; r < ROUNDS; r++) {
    for (i = 0; i < N; i++) {
      for (j = 0; j < N; j++) {
        s = 0;
        for (k = 0; k < N; k++) {
          ik = i * N + k; kj = k * N + j;
          t = a[ik] * b[kj];      // s + a[ik] * b[kj]: ./pc can't parse
          s = s + t;
        }
        ik = i * N + j;
        c[ik] = s;
      }
    }
  }
  sum = 0;
  for (i = 0; i < N * N; i++) sum = sum + c[i];
  putz("sum: "); putnl(sum);
  return 0;
}
