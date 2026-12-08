{ man-pascal-quirks.p - MeteoriC-man.md, Pascal: the silent differences

  Each compiles and runs, but prints something else than Free Pascal
  would (its value after the second //). A "//=>" comment: the line the
  program prints there, in order (run.sh). }

program quirks;

var
  a: array[1..3] of integer;
  b: array[0..2] of boolean;
  i: integer;

function f(n: integer): integer;
begin
  f := 5;
  if n > 0 then exit;
  f := 6
end;

begin
  { 16 bit, unsigned }
  writeln(0 - 1);                       //=> 65535 // fpc: -1
  writeln(-1 < 1);                      //=> 0 // fpc: TRUE
  writeln(300 * 300);                   //=> 24464 // fpc: 90000

  { not: logical, / is div }
  writeln(not 5);                       //=> 0 // fpc: -6
  writeln(7 / 2);                       //=> 3 // fpc: 3.5

  { booleans print as numbers }
  writeln(true, ' ', 3 > 4);            //=> 1 0 // fpc: TRUE FALSE

  { a plain exit in a function: 0, not the result so far }
  writeln(f(1));                        //=> 0 // fpc: 5

  { an array starts at 0: lo is not subtracted, no bounds checks }
  a[0] := 9;
  writeln(a[0]);                        //=> 9 // fpc: a range error

  { bytes: a boolean array element prints as a char, chr cuts to a byte }
  b[1] := true;
  writeln(ord(b[1]));                   //=> 1
  i := 300;
  writeln(chr(i))                       //=> , // fpc: a range error
end.
