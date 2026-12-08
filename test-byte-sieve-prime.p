{ test-byte-sieve-prime.p - the byte sieve (test-byte-sieve-prime.c, .b)

  Expected: 10 iterations, primes: 1899 }

program sieve;

const
  SIZE = 8190;

var
  flags: array[0..SIZE] of boolean;
  i, prime, k, count, iter: integer;

begin
  writeln('10 iterations');
  for iter := 1 to 10 do
  begin
    count := 0;
    for i := 0 to SIZE do flags[i] := true;
    for i := 0 to SIZE do
      if flags[i] then
      begin
        prime := i + i + 3;
        k := i + prime;
        while k <= SIZE do
        begin
          flags[k] := false;
          k := k + prime
        end;
        count := count + 1
      end
  end;
  write('primes: ');
  writeln(count)
end.
