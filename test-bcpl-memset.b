// b.bnf's memset: FOR i = 0 TO n DO v%i := k / v!i := 0 becomes one m op.
// The value must fold to a constant (1 + 2 does); v%i := 1 + x is a
// plain loop. Each line: its name, the sum of the bytes/words written.
// Expected: w0 0, b3 60, bx 60

LET start() = VALOF
{
  LET v = getvec(9)
  LET s, x = 0, 2

  // word 0: 10 words, 20 bytes
  FOR i = 0 TO 9 DO v!i := 0
  FOR i = 0 TO 9 DO s := s + v!i
  writef("w0 %n*n", s)

  // byte, a constant: 20 bytes of 3
  FOR i = 0 TO 19 DO v%i := 1 + 2
  s := 0
  FOR i = 0 TO 19 DO s := s + v%i
  writef("b3 %n*n", s)

  // byte, not a constant: the plain loop
  FOR i = 0 TO 19 DO v%i := 1 + x
  s := 0
  FOR i = 0 TO 19 DO s := s + v%i
  writef("bx %n*n", s)

  RESULTIS 0
}
