{ man-pascal-err.p - MeteoriC-man.md, Pascal: what is not supported (yet)

  Pascal stops at its first error, so each program is its own part,
  between "// --- name" lines (run.sh splits them). Each must be
  rejected (no .ivm). }

// --- record
program t;
var p: record x, y: integer end;
begin end.

// --- case
program t;
var i: integer;
begin case i of 1: writeln(1) end end.

// --- var-param
program t;
procedure p(var x: integer); begin x := 1 end;
begin end.

// --- nested-procedure
program t;
procedure outer;
  procedure inner; begin end;
begin inner end;
begin end.

// --- forward
program t;
procedure p; forward;
begin end.

// --- string
program t;
var s: string;
begin end.

// --- type
program t;
type small = 0..9;
begin end.

// --- real
program t;
var x: real;
begin end.

// --- longint
program t;
var x: longint;
begin end.

// --- set
program t;
var i: integer;
begin if i in [1, 2] then writeln(1) end.

// --- with
program t;
begin with x do writeln(1) end.

// --- goto
program t;
label 1;
begin 1: goto 1 end.

// --- typed-const
program t;
const a: array[0..1] of integer = (1, 2);
begin end.

// --- width
program t;
begin writeln(5:3) end.

// --- readln
program t;
var i: integer;
begin readln(i) end.

// --- halt
program t;
begin halt end.

// --- length
program t;
var s: array[0..3] of char;
begin writeln(length(s)) end.

// --- abs
program t;
begin writeln(abs(1)) end.

// --- other-result
program t;
function f(a: integer): integer; begin f := a end;
function g(a: integer): integer; begin f := a; g := 2 end;
begin writeln(g(1)) end.

// --- a-plus-b-times-c
program t;
var a, b, c: integer;
begin writeln(a + b * c) end.

// --- call-before-define
program t;
begin p end.
procedure p; begin end;
