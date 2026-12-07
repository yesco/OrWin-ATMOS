// test-big-byte-sieve.c - test-byte-sieve-array, 10000 rounds (native only)
//
// A test-big-*: long enough to time: ptest runs it on the native
// backends only. The same sieve as test-big-byte-sieve.l, to compare
// clang with sbcl ecl and our arm JIT on one program.
//
// 8190 flags (16 bit values on the 6502: k <= 8190 + 16383 still fits).

#include <stdio.h>

#define SIZE   8190
#define SIZEPL 8191

unsigned char flags[SIZEPL];

int main() {
  unsigned int i, prime, k, count, iter;

  for (iter = 1; iter <= 10000; iter++) {
    count = 0;
    for (i = 0; i < SIZEPL; i++)
      flags[i] = 1;
    for (i = 0; i <= SIZE; i++) {
      if (flags[i]) {
        prime = i + i + 3;
        k = i + prime;
        while (k <= SIZE) {
          flags[k] = 0;
          k += prime;
        }
        count = count + 1;
      }
    }
  }

  putz("primes: "); putnl(count);
  return 0;
}
