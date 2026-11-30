// test-big-sieve.c - the byte sieve, 63K flags, many rounds (native only)
//
// A test-big-*: too big for the 6502 (64K), long enough to time: ptest
// runs it on the native backends only (arm arm-Or clang clang.s).
// Byte arrays, a tight inner loop.

#include <stdio.h>
#include <stdlib.h>

#define SIZE   (63*1024)
#define ROUNDS 500

char *flags;

int main() {
  int i, prime, k, count, iter;

  flags = malloc(SIZE + 1);
  for (iter = 1; iter <= ROUNDS; iter++) {
    count = 0;
    for (i = 0; i <= SIZE; i++) flags[i] = 1;
    for (i = 0; i <= SIZE; i++) {
      if (flags[i]) {
        prime = i + i + 3;
        k = i + prime;
        while (k <= SIZE) { flags[k] = 0; k = k + prime; }
        count++;
      }
    }
  }
  putz("primes: "); putnl(count);
  return 0;
}
