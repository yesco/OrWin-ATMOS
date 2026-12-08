// from wikipedia byte sieve: flags a vector (byte-sieve-primes.c)
// Expected: 10 iterations, primes: 1899

GET "libhdr"
GET "sys"

MANIFEST {
  SIZE   = 8190
  SIZEPL = 8191
}

LET start() = VALOF
{
  LET count, prime, k = 0, 0, 0
  LET flags = getvec(SIZEPL)

  writef("10 iterations*n")

  FOR iter = 1 TO 10 DO
  {
    count := 0

    FOR i = 0 TO SIZEPL-1 DO      // Initialise array
      flags!i := 1

    FOR i = 0 TO SIZE DO
    {
      IF flags!i THEN
      {
        prime := i + i + 3
        k := i + prime

        WHILE k <= SIZE DO
        {
          flags!k := 0
          k := k + prime
        }

        count := count + 1
      }
    }
  }

  writef("Primes: %n*n", count)

  freevec(flags)
  RESULTIS 0
}
