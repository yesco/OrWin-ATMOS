{ test-pascal.p - the Pascal front end (p.bnf): declarations, functions,
  procedures, loops, arrays, chars, strings, pointers, the operators.
  Expected: test-pascal.out }

program features;
{ comments: braces }
(* and parens *)
// and slashes

const
  N = 10;
  M = N * 2;

var
  i, j, total: integer;
  c: char;
  ok: boolean;
  p: ^integer;
  squares: array[0..N] of integer;
  buf: array[0..9] of char;
  flags: array[1..20] of boolean;

function fac(n: integer): integer;
begin
  if n <= 1 then fac := 1 else fac := n * fac(n - 1);
end;

function gcd(a, b: integer): integer;
begin
  if b = 0 then gcd := a else gcd := gcd(b, a mod b);
end;

function add3(a, b, c: integer): integer;
var s: integer;
begin
  s := a + b;
  add3 := s + c;
end;

procedure show(s: integer; c: char);
begin
  write(s); write(c); writeln;
end;

procedure hello;
begin
  writeln('hello from a procedure');
end;

begin
  writeln(fac(5));
  writeln(gcd(1071, 462));
  writeln(add3(1, 2, 3));
  writeln(M);
  show(42, '!');
  hello;
  total := 0;
  for i := 1 to 10 do total := total + i;
  writeln('sum 1..10: ', total);
  for i := 0 to N do squares[i] := i * i;
  writeln(squares[7]);
  write('down: ');
  for i := 3 downto 0 do write(i, ' ');
  writeln;
  i := 0;
  while i < 5 do begin inc(i); if i = 3 then continue; write(i) end;
  writeln;
  i := 0;
  repeat inc(i, 2) until i >= 7;
  writeln(i);
  i := 0;
  while true do begin inc(i); if i > 4 then break end;
  writeln(i);
  c := 'A';
  writeln(c);
  writeln(ord(c), ' ', chr(66));
  buf[0] := 'o'; buf[1] := 'k'; buf[2] := chr(0);
  writeln(buf);
  ok := 3 < 4;
  writeln(ok);
  writeln(not ok);
  writeln(7 div 2, ' ', 7 mod 2, ' ', 12 and 10, ' ', 12 or 10, ' ', 12 xor 10);
  writeln(1 shl 4, ' ', 256 shr 2);
  writeln(succ(41), ' ', pred(43), ' ', odd(3), ' ', sqr(9));
  writeln(5 <> 6, 5 >= 6, 5 <= 6);
  writeln(-7 + 10);
  new(p);
  p^ := 99;
  writeln(p^);
  for i := 1 to 20 do flags[i] := true;
  flags[5] := false;
  j := 0;
  for i := 1 to 20 do if flags[i] then inc(j);
  writeln(j);
  writeln((2 * 3) + 4, ' ', 2 + (3 * 4));
  WriteLn('Case INSENSITIVE keywords');
end.
