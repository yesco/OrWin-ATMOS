// test-big-memmove.c - memmove / memcpy (V), 10000 rounds (native only)
//
// A test-big-*: long enough to time: ptest runs it on the native
// backends only. Big overlapping moves both ways (dst above src: the
// copy goes backwards) and a plain copy, odd sizes: the lib's 32 byte
// blocks and its byte tail both run.

#include <stdio.h>

#define SIZE  8192
#define N     8001

unsigned char a[SIZE];
unsigned char b[SIZE];

int main() {
  unsigned int i, iter, sum;

  // a: 0 1 2 .. 255 0 1 ..
  for (i = 0; i < SIZE; i++)
    a[i] = i;

  // up 1, down 3, copy: a drifts down 2 a round
  for (iter = 1; iter <= 10000; iter++) {
    memmove(a + 1, a, N);
    memmove(a, a + 3, N);
    memcpy(b, a, N + 2);
  }

  // all of both: a wrong byte anywhere shows
  sum = 0;
  for (i = 0; i < SIZE; i++)
    sum = sum + (a[i] ^ i) + b[i];

  putz("sum: "); putnl(sum);
  putz("a: "); putn(a[0]); putn(a[1]); putn(a[100]); putnl(a[8000]);
  putz("b: "); putn(b[0]); putn(b[4097]); putnl(b[8002]);
  return 0;
}
