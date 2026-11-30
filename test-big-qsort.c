// test-big-qsort.c - quicksort of 30000 words, a few rounds (native only)
//
// A test-big-*: ptest runs it on the native backends only. Word arrays,
// recursion, an LCG's numbers (15 bits: the same with clang's int).

#include <stdio.h>
#include <stdlib.h>

#define N      30000
#define ROUNDS 100

int *a;
int seed;
int r;                // global: a local r shares its slot with the proxy
                      // frame (sort's staged args): ./pc's frame packing

int rnd() {
  seed = (seed * 75 + 74) & 32767;
  return seed;
}

void sort(int lo, int hi) {
  int i, j, p, t;
  if (lo >= hi) return;
  p = a[(lo + hi) / 2];
  i = lo; j = hi;
  while (i <= j) {
    while (a[i] < p) i++;
    while (p < a[j]) j--;
    if (i <= j) {
      t = a[i]; a[i] = a[j]; a[j] = t;
      i++;
      if (j) j--; else lo = 1;
    }
  }
  if (lo < j) sort(lo, j);
  if (i < hi) sort(i, hi);
}

int main() {
  int i, bad, sum;

  a = malloc(N * sizeof(int));
  seed = 4711;
  for (r = 0; r < ROUNDS; r++) {
    for (i = 0; i < N; i++) a[i] = rnd();
    sort(0, N - 1);
  }
  bad = 0; sum = 0;
  for (i = 1; i < N; i++) if (a[i - 1] > a[i]) bad++;
  for (i = 0; i < N; i += 100) sum = sum + a[i];
  putz("unsorted: "); putn(bad); putz("sum: "); putnl(sum);
  return 0;
}
