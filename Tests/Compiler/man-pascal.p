{ man-pascal.p - MeteoriC-man.md, Pascal (p.bnf): the manual's examples

  A "//=>" comment: the line the program prints there, in order
  (run.sh). }

program manual;

const
  N = 5;
  TWICE = N * 2;

var
  i, total: integer;
  c: char;
  done: boolean;
  p: ^integer;
  squares: array[0..N] of integer;
  buf: array[1..8] of char;
  flags: array[0..99] of boolean;

{ a function's result: assign its name }
function fac(n: integer): integer;
begin
  if n <= 1 then fac := 1 else fac := n * fac(n - 1)
end;

function gcd(a, b: integer): integer;
begin
  if b = 0 then gcd := a else gcd := gcd(b, a mod b)
end;

procedure say(s: integer; c: char);
var twice: integer;
begin
  twice := s + s;
  write(twice); write(c); writeln
end;

{ no parameters: called without ( ) }
function answer: integer;
begin
  answer := 42
end;

begin
  writeln(fac(5));                      //=> 120
  writeln(gcd(1071, 462));              //=> 21
  writeln(TWICE, ' ', answer);          //=> 10 42
  say(21, '!');                         //=> 42!

  { left to right: a looser operator after a tighter one only }
  writeln(2 * 3 + 4, ' ', 2 + (3 * 4)); //=> 10 14
  writeln(7 div 2, ' ', 7 mod 2);       //=> 3 1
  writeln(12 and 10, ' ', 12 or 10);    //=> 8 14
  writeln(1 shl 4, ' ', 7 / 2);         //=> 16 3
  writeln(0 - 1);                       //=> 65535

  { booleans: 1 and 0 }
  done := 3 < 4;
  writeln(done, ' ', not done);         //=> 1 0

  { loops }
  total := 0;
  for i := 1 to 10 do total := total + i;
  writeln(total);                       //=> 55
  for i := 3 downto 1 do write(i, ' ');
  writeln;                              //=> 3 2 1
  i := 0;
  while i < 5 do
  begin
    inc(i);
    if i = 2 then continue;
    if i = 4 then break;
    write(i)
  end;
  writeln;                              //=> 13
  repeat dec(i) until i = 0;
  writeln(i);                           //=> 0

  { arrays: a[lo..hi] has hi + 1 elements }
  for i := 0 to N do squares[i] := i * i;
  writeln(squares[N]);                  //=> 25
  for i := 0 to 99 do flags[i] := true;
  writeln(ord(flags[99]));              //=> 1

  { chars, strings }
  c := 'A';
  writeln(c, ord(c), chr(66));          //=> A65B
  buf[1] := 'o'; buf[2] := 'k'; buf[3] := chr(0);
  writeln('it''s ', buf[1], buf[2]);    //=> it's ok

  { pointers }
  new(p);
  p^ := 7;
  writeln(p^ * 6)                       //=> 42
end.
