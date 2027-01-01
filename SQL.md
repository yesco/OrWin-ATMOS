# =======================================================================
#
# jsk> Great. I have to say it's kind of crazy that my compiler can this
#      easily handle C pascal lisp BCPL and now well, a very small
#      subset of .sql. LOL
#
# It really is, and it says something about the design. The SQL front
# end is about 40 lines of grammar plus 10 lines of C for
# \`+. Everything else was already there:
#
# - **Nested-loop codegen:** break and continue (`\( \~ \/ \)`) gave the
#     SQL semantics, "a failed WHERE skips to the next line", for free.
#
# - **Code reordering:** \`m / \`c / \`i, built for Lisp's nested
#     functions, moved the select's print code after the where.
#
# - **Compile-time folding:** `\=!`, built for C constant expressions,
#     doubles the SQL constants.
#
# - **String literals:** `\s` already took `'...'` (from Pascal), so the
#     DuckDB-style file name parsed with no changes.
#
# Each front end so far has added a few general mechanisms, and the next
# language mostly just combines them. Few compilers have that.
#


# PLAN: a query's action, chunks, a library (Jonas, 2026-12-28)

A csv: parsed and its predicates applied as now (a row's tests right
after its fields, the first false skips the line). No vectors in
between: that's DuckDB's way (# DUCKDB EXECUTION), not ours.

Each query gets an action parameter (extends "a query's rows to
something else than a print" below):

    0              print (as now)
    small consts   built in ones: exists, in, .., one is aggregate
    hibyte != 0    a pointer to a buffer, system dependent:
                     6502   256 B (a page)
                     arm    bigger, 16 KB suggested

- the buffer is either:
  - rows: a serialization of the select's output columns, or
  - columns: a vector of column destinations, a vector-buffer each
- encoding into it: most likely a function call (the library's)
- the query returns the number of rows produced in the chunk:
    n > 0   rows in the buffer, call again for more
    0       done
    -1      a group done
- either form can be the input of another query: a virtual table

A library: predicates (and encoders) for the right types and storage
formats, each working on fixed size chunks, a page / buffer at a
time. That covers:
- a coarse group by (a buffer a group, -1 at its end)
- internal / external storage of data (a buffer written out, read
  back as a virtual table)

Strings stored in full: compressing (FSST and such) costs more than
it gains here; for now a host feature.

Open:
- the small consts vs a pointer: a buffer never in page 0 (hibyte 0
  is a const), the 6502's zp is ours anyway
- -1 on the 6502: $FFFF, the count's sign; a 256 B buffer holds at
  most 128 words: no clash
- the row format: a byte a column's type, or the select's types known
  at compile time (both sides compiled: no header needed)

## Chunks only where they cut the bookkeeping (Jonas, 2026-12-29)

A query stays compiled to a program / function. Chunks only where
the processing gets cheaper: an operator (or a set of them) as a
tight loop over a chunk, less per row bookkeeping. Today's tests
pass: change it slowly, a step at a time, the outputs the same.

- the future: no fetch in the loops, except the read leaves (a csv,
  int(), a stored table): they give chunks. Everything else's input
  is bounded
- a controller runs the chunks: a merge join (two inputs, the
  smaller key advances), the time to the first row printed (small
  chunks first), and such
- an interactive SQL: later; on arm, libify the compiler and the JIT
  (parse a query, JIT it, run it, in one process)

## The loops resume: no saved PC

Prototype: test-sql-prototype-block.c (by hand, in C: q1 a cross
product in chunks of 3, q2 a group by with $80nn). Numbers: unsigned
on the 6502 (its % / compares: no sign work, 2.5x oscar's signed
ints), signed on arm (Jonas, 2026-12-30).

The return word, lo byte the count:

    $0000         DONE (hibyte 0, no rows)
    $01nn         n rows (n may be 0), call again
    $80nn (hibit) n rows, a group done (-1: $FFFF, a group, 255 rows?
                  or the count's byte alone: to decide)

A query instance is a closure (x 41: (vector . block)): its env is
its function's frame (and the nested ones), the region y 42 swaps in
from the heap block and back on the return. So the state persists
between calls, and the same query can be open many times (a block
each), by many callers; not threads.

    env slot        holds
    params          the args of the open
    cursors         i, j, the leaves' chunk positions
    row vars        the current rows' columns (the from's names)
    aggregates      sums, counts, the group's key
    buf cap count   where the chunk goes

One function, a mode arg: q(0, params): the inits, return; q(1,
buf): run. Each from is init / test / step; an inner from's init
also right after the outer's step:

    q(1, buf):  count = 0
      L1: while test_1:
            the outer where tests (pure: rerun on a call, harmless)
            L2: while test_2:
                  the where tests: a false one -> s2
                  the row into buf; ++count
            s2:   step_2
                  if count == cap: return $0100 | count
            step_1; init_2
      return count ? $0100 | count : 0     (the last rows, then DONE)

Where does it resume: always at the top. The step ran before the
return, the cursors are in the env: the tests fall through to where
it left off (L1's test true, its where again, L2's test with j
already advanced). No resume point, no PC, nothing on a stack: the
return is at a statement's end, every value in a named slot.

- a group by (sorted input): at a key change, the totals out, return
  $80nn; the new group's first row is already in the row vars: a
  "pending" flag in the env, the next call starts from it
- a long scan with few matches: a budget (rows looked at) checked at
  the step too, returns $0100 | count (0 rows, call again): only if
  the controller needs it (the time to the first row), else not
- a virtual table (from (select ..)): its leaf is another instance:
  init = open + the first call, test = rows left in the buffer or
  more to come, step = the next row of the buffer, or call again
- true generators (a saved PC and registers, yield anywhere in an
  expression): not needed, the yield is always at a loop's step.
  That's cooperative multitasking: maybe later (IO, a REPL)

To check: x 41 / y 42 / y 43 (CALLS-DESIGN.md case 8) give exactly
this: a fresh region per open (y 43 "adder's region fresh"), the
region kept in the block after the return, two instances of the same
query. The first step: q's mode arg and the return word with the
print action as now; the sql tests' outputs the same.

## Storage: column chunks in memory, OAQ rows to order and keep (Jonas, 2026-12-31)

Two layouts, each where it's strong:

    use                       layout                       why
    operator -> operator,     a chunk: an array of column  a tight loop over one
    in memory (step 4 on)     pointers, each column fixed  column (filter, sum); a
                              width (ivmvar) to start      column can be const /
                                                           dict / packed later, the
                                                           operators the same; row
                                                           i: col[k][i]
    sort, group by, order     OAQ rows (oaq.c): all the    memcmp orders any types
    by, storage, spill,       columns one key, the group   (signed: its sign byte,
    files                     by / order by columns its    NULLs placed, DESC); a
                              prefix                       group ends where the
                                                           key's prefix changes

- the 6502: a column's pointer in zp, lda (col),y with Y = 2 i: row i,
  no multiply, 128 words a page. A row array is as cheap (Y = 2 k, the
  row pointer steps by its stride): the 6502 doesn't decide it, the
  per column implementations do
- a plain row array (all values ivmvar size): the simplest, best when
  the consumer takes every column of a row (print, encoding to OAQ).
  A column chunk gives that too: a load a column a row
- a csv converted to an OAQ row file: a stored table, read as a leaf
  by any query. No parse: a factor faster than csv; compressing it is
  easy to add later (not for speed)
- memory: in RAM while it fits, else spill. The 6502: pages to the
  disk. arm: mmap first (the OS pages it out under pressure); a buffer
  manager (DuckDB's) only when a working set outgrows RAM
- strings: whole (compressing them: a host feature for now). In a
  column chunk: a pointer, the bytes in the chunk's string area; in
  OAQ: StrOAQ, inline, orderable

For the steps (TODO.md NEXT): step 4 is the select writing into a
column chunk (the pointer table, fixed width columns), print its
consumer. OAQ comes with the first sort or stored table, after 5..7.


The OAQ row file (.soaq, csv2soaq): see SOAQ.md.


TODO: optimizations
- to several times retart targetting different parts! \`> \`<  ...
- a mini optimizer: the order of a where's tests (each and-group; or's
  groups too). Ours tests in the written order, the first false one
  skips the row: cheap and selective first wins. Order:
    1. int = const (one cmp, the most selective)
    2. the mathy ones (* / % then a compare: test-big-sql-heavy's)
    3. int >, int <  (>= <=)
    4. int <> (keeps most rows: last of the ints)
    5. strings: = then < > (strcmp), then length() / functions
  No side effects in a test: any order is the same result. A cost per
  test (its ops), a guess of its selectivity (= small, <> big)
- DuckDB (2026-12-15, ./duckdb 16M rows of range()): EXPLAIN keeps the
  written order (LIKE '%7%' only becomes contains()); at run time the
  order doesn't matter either: a costly test costs the same first or
  last (= and math: 0.20 s; the string one alone 1.74 s; all three,
  either order, 1.8 s): it works on whole vectors, the string test
  runs on (about) every row. Ours would skip it after a false = :
  the order is ours to win
- CREATE VIEW high_value_orders AS SELECT * FROM orders WHERE ..;
  FROM high_value_orders;  (a view: a prepare without params?)
- Done: prepare NAME(params) as select ..; execute NAME(args) or
  NAME(args): a function each, called from main. Each call opens its
  file again (x 26 csv_open). See test-big-sql-prepare.sql: ptest gives
  DuckDB the same as PREPARE / EXECUTE ($1 ..): its PREPARE ~100 ms
  (it sniffs the .gz), ours 12 ms; run 330 ms vs 8.7 ms (arm-Or)
- Done (2026-12-21): .timer on / off (DuckDB's): each statement's
  time, "Run Time (us): N", in the program (x 1 1: the clock in us; no
  process start). ptest compares it as "Run Time", shows the times
  next to DuckDB's. test-sql-timer.sql. TODO: the tables below again
  with these (like for like), the Atmos' us (the 6522's T1)

TODO: order by / group by for free on sorted input (2026-12-26)
- reading the file for a GROUP BY or ORDER BY: an ordered flag, set
  at the start. Each row: its key cols compared with the previous
  row's, in the query's order (asc / desc). Out of order: the flag
  reset (the rest of the scan doesn't compare any more)
- the flag still set at the end: the file is in that order
  - ORDER BY: free, the rows as they come (no sort, no buffer)
  - GROUP BY: streaming, a group done when its key changes: one
    group's sums at a time, no hash table (fits the 6502)
- the catch: a row is printed before the end says "ordered". So:
  - remember it: the flag kept per file and key (name, size, mtime),
    the next query on it uses it; the first one sorts / hashes
  - or a first pass that only compares the keys (a scan), then the
    query streaming, or the fallback
  - GROUP BY may stream optimistically: an out of order key that was
    seen before means start over (or fall back from that row: merge)
- the compare is cheap: one col = a cmp a row; a string key: the
  previous one copied (csv_read's strings live for their line only)
- DuckDB doesn't use sorted input for grouping (hash always, see
  "Group by: hash, not order"): this is where ours can win on
  already sorted data (TPC-H lineitem: by l_orderkey)

TODO: a query's rows to something else than a print (2026-12-16)
- a callback, the last arg of a prepared query: cb, a magic constant
  (even: a tagged number, as the values) or a function:
    0       print (as now)
    2       exists: return 1 at the first row (none: 0)
    4 6 8   more built in ones (in: a match returns 1, ..), to 254
    > 256   a function: applied (e / f), the row's values its args
            (arity: the select's values). Its 0: go on, else the
            query returns it. A value out (a scalar): it sets a slot
            of the function around it and returns 1 (a number 0 is
            a 0: no stop flag)
- a generator / iterator: a query yields at one place only (the
  select), so it is one function with two entries:
    q(0, args..)   init: params, open / int() set up, to TOP
    q(1)           next: to NEXT (cols 0, B TOP)
    at the select: return 1, the row in q's slots; done: return 0
  The handle is q's frame (static: it stays after the return). The
  user pulls, its code at the call: print, exists (q(0, ..) <> 0), in
  (q(1) until a match), a callback. No apply a row
- interleaved: two queries open at once (a merge join): static frames
  aren't enough when it is the same query twice: closures (y 42 / 43,
  their regions) then
- Done (2026-12-16): exists (select ..), not exists: a nested static
  function (no args, it reads the outer names in place), called
  directly. test-sql-exists.sql: the primes to 30
- Done (2026-12-16): x in (select e ..), not in: exists (.. and e =
  x), the same function, x read in place. test-sql-in.sql
- Done (2026-12-21): a subquery's or a prepare's from names are its own
  (SQL's scope: the inner i hides an outer i). Two passes, parse.c's
  \`> \`< (mark the input place, back to it): the from's names first
  (rule D, \+), then the select. Before: \`+ took the outer i, the
  inner loop wrote it (exists: wrong rows, in: no end).
  test-sql-shadow.sql. Costs: a csv file name twice in the data (a
  prepare's: +20 B), a temp of pass 1's select stays (+1 slot)
- Done (2026-12-23): the where's tests in passes, the same \`> \`<:
  = first, then the strings' =, > <, <>, the rest (TODO.md NEXT).
  test-sql-where-order; test-big-sql-heavy worst order 238 -> 145 ms
- hoisting: a subquery that reads no outer name is independent (all
  its names declared after its \f): run it once, before the loop
- subqueries: a scalar (select ..). Not dependent (no outer name): hoisted, once
  before the loop (in: a set, the dynamic array). Dependent: run each
  row, its own function, best a static lexical one (an outer name: a
  slot of the function around it, as l.bnf's lambda; e f: cheap)
- the goal: primes up to N (int() only, csv_open has one file):
    prepare primes(n) as
    select i from int(2, n) i
    where not exists (select j from int(2, i - 1) j where i % j = 0);
    primes(30);


# PROGRESS

## 2026-12-14..15: what sql.bnf does now

- select: expressions (+ - * / %, ( ), length(), precedence as SQL's),
  'strings', as alias (dropped); output: TAB between values (DuckDB:
  .mode tabs)
- from 'file.csv[.gz]' t(col [type], ..), or from int(from, to[, step])
  i (as generate_series: both ends in)
- where: or, and, not, ( ), = <> < > <= >= (a string: strcmp)
- prepare NAME(p, ..) as select ..: a function, named params;
  execute NAME(args) or NAME(args): a call from main. Each call opens
  its file again (x 26 csv_open). A plain select: in main
- compiler fixes it took (parse.c ivm-gen.c): \~N \/N (or, not), a
  block's continues to the outer loop, main's frame not at slot 0,
  \`j (insert the newest cut), a cut keeps a pending function entry

## 2026-12-25: aggregates, one row (test-sql-aggr.sql)

- count(*) count(x) sum avg min max, a whole select item each (not in
  an expression yet: sum(a) // count(*) doesn't parse). No group by,
  no order by: one row, after the loop
- avg: sum // count, truncated (ours are ints); ptest gives DuckDB
  trunc(avg(..))::BIGINT. No rows: 0 (DuckDB: NULL)
- // : DuckDB's integer division, the same as our / (truncates). The
  // comment style is gone from sql.bnf (#= //), ptest's too
- each aggregate is three blocks of code (parse.c's new block kinds):
  zero its slot before the loop (\`b \`B), add in the loop (the
  select's, \`j), print after it (\`a \`A)

## 2026-12-15: ours vs DuckDB, all the sql tests (./ptest NAME)

Ours: run = arm-Or, the whole process (its start ~0.4 ms in it).
DuckDB: EXECUTE in its own process (.timer), its start (~150 ms) not
counted; PREPARE likewise. Build: ours = the JIT's [ms] (jit-arm.x, a
process: its start most of it), the compile (./sql: bash, ~40 ms) not
in it; their work under 1 ms each (see below). Same output in all.

    test              rows       run: ours   EXECUTE   x    build: ours  PREPARE
    test-sql          4          0.49 ms     15.2 ms   31   10 ms        16 ms
    test-sql-expr     5          0.50 ms     13.0 ms   26   11 ms        24 ms
    test-sql-logic    5          0.49 ms     12.6 ms   26   11 ms        16 ms
    test-sql-int      25 (int)   0.50 ms      1.7 ms    3   10 ms        10 ms
    test-sql-big      30k (.gz)  4.9 ms      80.5 ms   16   11 ms        69 ms
    test-sql-prepare  2x30k +    8.7 ms     193 ms     22   11 ms        71 ms
                      int + 5    (2 prepares, 3 executes, a select)

Conclusions:

- A file query: DuckDB's EXECUTE is 12-15 ms however small the file:
  read_csv sniffs it (dialect, types) each time, PREPARE too. Without
  the sniffing (auto_detect = false, columns = {..}): ~5 ms small,
  ~20-25 ms big, we are still 4-10x (see below).
- No file (int()): 3x, the smallest gap. Our 0.5 ms is mostly the
  process start: DuckDB's per query cost is ~1.7 ms, ours ~0.
- Big file: 16x, ours ~5 ms for 30k lines through gzip (the gzip
  process, in parallel, most of it).
- prepare / execute: each EXECUTE reads its file again, both ours and
  theirs; theirs sniffs again: 22x.
- Build: our compile + JIT are under 1 ms of work each (a process
  start, 8-12 ms here, is most of every [ms]); DuckDB's PREPARE is
  10-70 ms (it reads the file). And ours doesn't read the data.
- Size: our .ivm 105-373 B, the arm ELF 0.8-3 KB (its lib in it).
- Not like for like yet: our times include a process start, theirs
  don't. Now .timer on gives ours in process (2026-12-21): to redo.

## 2026-12-15: a heavy query, no IO (test-big-sql-heavy.sql)

    prepare heavy(k) as select i, (i * i) % 9973, i % 7 + i % 11 * 3
      from int(1, k * k) i
      where (i * i + i * 3) % 9973 = 17 and i % 7 <> 3
        and (i % 1000 > 500 or i % 13 = 0);
    heavy(4000);          -- 16M values (k * k: past the 16 bit consts)

DuckDB the same: PREPARE .. generate_series(1, $1 * $1) t(i) ..;
EXECUTE heavy(4000). Same rows (1477; 64M: 5909). Its threads: 8.

    values  ours: arm-Or   arm     DuckDB: series  table, 8 threads
                  1 thread                         wall   cpu    (create)
    16M     0.11 s         0.22 s  0.68-0.78 s     0.21   1.0 s  (0.39 s)
    64M     0.44 s         -       3.1 s           0.83   3.9 s  (1.6 s)

(ours: the whole process; DuckDB: its .timer, no start)

- range() / generate_series() feed one thread: DuckDB runs this on
  one, 6-7x ours
- from a table (made first, not counted) it runs on all 8: still 2x
  ours in wall time, and 9x the CPU
- arm-Or (the hot slots in registers) is 2x plain arm here: a tight
  loop of a few slots
- ours: one compiled loop, no vectors / batches; the where's tests in
  order, the first false one skips the row

## 2026-12-15: negative numbers (arm: 64 bit; test-big-sql-neg.sql)

- the csv's numbers: 64 bit on arm (no 16 bit mask), a - before them;
  EOL EOF: -3 -1, the word's width
- \ op (ivm.c, ivm-jit.c's arm): \< vv \> vv signed compares (cmp,
  b.lt / b.gt: as the unsigned ones cost), \a abs, \- negate. sql.bnf
  compares numbers with them; abs(x), -x
- \} vv \/ vv \% vv: signed >> / % (arm: asrv, sdiv, msub; by 0 ACC
  kept, as / %): a * b >> 1 of a negative, / % truncate as C's (=
  DuckDB's // %). } / % stay unsigned: C's, Lisp's code as it was
- consts are 16 bit (a later design): a negative one isn't made, -3
  is \- at run time (k takes no -; \- isn't folded)
- the 16 bit VM: compares signed, prints unsigned (doubled, a word is
  0..32767 so): negatives on arm only, the test is a test-big


# DUCKDB EXECUTION (2026-12-23)

How DuckDB runs a query, and what it means for ours. From its source
and papers as remembered, not checked on this device.

## Three layers, two sizes

    layer                  unit                       layout
    storage (own tables)   row group: 122,880 rows    per column, compressed
                                                      (RLE, dict, bitpack,
                                                      FSST, constant)
    execution, streaming   DataChunk: <= 2048 rows    per column: a vector
                                                      each, NOT rows
    execution, breakers    hash tables, sort          ROW layout (packed)

- 122,880 (60 x 2048): its own tables' storage and the threads' unit
  (a morsel). A scan walks a row group 2048 rows at a time
- a csv has no row groups: the reader splits the file in byte ranges
  (the threads) and parses straight into 2048 row chunks
- a chunk is columnar: N vectors and a count, "row i" is index i in
  each. A vector: flat (an array), constant (one value, all rows),
  dictionary (a selection vector into another), sequence (start, step)
- rows only when materialized: hash tables (join build, group by) and
  sort pack rows (a probe or a compare wants the row in one cache
  line). A rescanned buffer (cross product's right side, a CTE) and
  the result stay columnar

## Push: fill until consumed or full

Pipelines: a source, operators, a sink. An operator:

    Execute(input chunk, output chunk) -> NEED_MORE_INPUT    input used up
                                          HAVE_MORE_OUTPUT   output full, again,
                                                             same input
                                          FINISHED

Pipeline breakers (end a pipeline, take all their input first): the
hash join's build, aggregates, order by.

## Filter

- the expression over the whole vector gives a selection vector (the
  rows that passed); the output is the input sliced by it, no copy. It
  can be 3 rows of 2048: a caching operator gathers small outputs
  before the costly ones (joins)
- and: the first term over all rows, the next only over the rows
  selected. Our short circuit, a vector at a time
- adaptive: it times each and term at run time and permutes them now
  and then, the fastest kept. Why the written order didn't matter
  (see "a mini optimizer" above). Ours: the order fixed at compile
  time, free at run time
- pushed into the scan: col = const and ranges; a row group's min /
  max (zone map) skips all its 122,880 rows. The filter's columns
  read first, the others only for the rows that passed (late
  materialization in the scan)

## Predicates over a chunk: one at a time, narrowing (2026-12-28)

Control: a pipeline task pulls one chunk (<= 2048 rows, all the
projected columns) from the source and pushes it through the
operators; each returns to the executor loop. The filter doesn't loop
to fill its output: it evaluates the chunk, slices it, hands it on.

    AND(p1, p2, p3) on a chunk:
      sel = all 2048 rows
      p1 over sel  -> sel1   (300 rows left)
      p2 over sel1 -> sel2   (only those 300 tested)
      p3 over sel2 -> sel3
      a count 0    -> stop, the rest skipped for the whole chunk

- one predicate at a time over the vector, the same column or not; no
  per row break (the selection vector does it: p2 never sees a row
  p1 dropped). Not parallel inside a chunk: a thread a pipeline,
  parallel across morsels
- a compare is a tight templated loop (flat / constant, nulls or not,
  a sel or not), branchless:
      true_sel[count] = idx;  count += (a[idx] > c);
  no mispredicts at a 50% yield, the compiler can vectorize it
- the same column pushed into a scan (own tables): at plan time a
  filter combiner merges ranges (x > 5 and x > 7: x > 7; x = 3 and
  x > 5: false); zone maps skip row groups; the range per vector on
  the decoded column, the other columns only for the rows left

    the cost   theirs: rows alive x a test's cost, a store a row (sel)
               ours:   the same work, a branch a row (mispredicts),
                       no loop a predicate, the first false ends it

## Low yield: cached by count, time only for order

- the filter is a caching operator: an output below ~64 rows goes
  into a cache chunk, NEED_MORE_INPUT, nothing passed on; flushed as
  one chunk when nearly full (~2048). Off where the next operator
  doesn't gain
- time: a task runs ~50 chunks, then yields to the scheduler (threads
  and queries share). The adaptive filter times an AND's runs, now
  and then swaps terms, keeps the faster: time picks the order, never
  how much flows

## A csv: parse a chunk, then filter it

Not a row's predicates as it's parsed: the reader's tokenizer is a
state machine a byte, but it writes column vectors (2048 rows, the
strings converted a column at a time), and the filter runs after,
vectorized as above: all the predicates, narrowing. As far as known
no filter is pushed into the csv reader. Ours: a row's tests right
after its fields are read, the first false skips to the next line.

## Strings: FSST, dictionaries, ordering

- FSST (CWI's, also in FastLanes, a separate format): a symbol table
  (<= 255 symbols of 1..8 bytes) a segment, greedy longest match:
  deterministic, so = can be done compressed (the constant encoded
  once with the segment's table, memcmp the codes). DuckDB keeps an
  FSST vector (decompression delayed) but, as far as known,
  decompresses to compare
- < is the hard one: sorting the symbols mixed with the letters
  (a < ab < b < c) isn't enough, greedy matching breaks it:

      "ab"  [ab]
      "ac"  [a][c]   [a] < [ab]: ac < ab, but "ab" < "ac"   wrong
      "aa"  [a][a]   [a] < [ab]: aa < ab                    right

  [a] stands for every "a.." not followed by b: some below "ab"
  (aa), some above (ac): no place for its code is right for both.
  Order-preserving ones exist: HOPE (SIGMOD 2020), ALM: codes for
  intervals of strings, a concatenation keeps the order; they
  compress less
- a dictionary (or FSST) table must stay loaded with the chunk: the
  vector holds a reference to it (its buffer). A dictionary vector:
  a predicate on the dictionary's entries once, mapped to the rows'
  indices (newer DuckDB)

## DECIMAL widths

    width     stored as   ours
    1..4      int16       the 6502's word: (4,2) 99.99
    5..9      int32
    10..18    int64       arm: 18 digits with the sign; TPC-H (15,2)
    19..38    int128      -

See TODO.md "DECIMAL(x,y) as a scaled int".

## Wide tables (500+ columns)

The vector stays 2048 rows (STANDARD_VECTOR_SIZE, a compile time
constant): wider rows make bigger chunks, not fewer rows.

    chunk of 2048 rows     bytes
    3 int64 columns        3 x 2048 x 8     =  48 KB   L1/L2
    500 int64 columns      500 x 2048 x 8   =   8 MB   past L2
    500 varchar            500 x 2048 x 16  =  16 MB   + the strings

- only the columns the query uses are in the chunk (projection
  pushdown): 3 of 500 used, 3 vectors
- nulls save no chunk memory: a validity mask (1 bit a row), the slot
  stays. Except a chunk's all null column: a constant vector. In
  storage nulls are cheap (each column segment compressed on its own)
- a csv: every field still tokenized (to find the line's end), the
  unused ones not converted

## No going back to the source

A csv: the projected columns ride the whole pipeline, the print only
ones too (a csv can't be seeked by row). Own tables, newer DuckDB
(1.2 / 1.3, 2025): late materialization for top-N / limit: the query
with the sort / filter columns and the row id, then the rest fetched
for the rows left.

## Group by: hash, not order

- radix partitioned hash aggregation: a thread's own hash tables,
  partitioned by hash bits, merged at the end. A breaker: nothing out
  before all is in
- perfect hash aggregate: small int key ranges, a direct array
- sorted input not used for grouping (no streaming sorted aggregate;
  some window functions stream)

## Joins: merge only for inequalities

    join                     DuckDB
    a.x = b.y                hash join (always; spills partitions)
    a.x < b.y (one)          piecewise merge join (sort both, merge)
    two inequalities         IEJoin
    else                     nested loop join

Cross product: the right side materialized (a sink); then for a left
chunk, one row of one side as a constant vector next to a chunk of
the other; HAVE_MORE_OUTPUT until all pairs, then NEED_MORE_INPUT.
The smaller side is the one repeated. N x M / 2048 calls, little
copied. A nested loop join: the same and a filter. A hash probe: a
chunk at a time, HAVE_MORE_OUTPUT when a row matches many.

## Theirs vs ours

    model        DuckDB: vectorized interpreter,    ours: compiled, a row at
                 2048 rows                          a time, nested loops
                                                    (HyPer's produce / consume)
    a row costs  no dispatch (amortized); each      no dispatch; values in
                 test on the whole vector           registers / slots
    and order    adaptive, at run time              first false skips the
                                                    row: order is all (TODO.md
                                                    NEXT, at compile time)
    cross prod.  right side materialized once       inner loop runs its source
                                                    again (csv_open each outer
                                                    row)
    group by     hash (RAM, threads)                -
    memory       chunks: 2048 x cols x 8+ B         one row: the vars

What it means for ours:
- the where's order: compile time, the cost / selectivity guess; a
  profiled run later
- cross product / join: theirs wins, the inner side read once. Ours:
  materialize the inner side (a first loop fills an array of rows or
  of columns, the inner loop walks it): a pass 1 over the inner from
- group by over sorted input: a streaming loop, no memory: key <>
  the previous row's: out the totals, reset. A few slots, no hash
  table: fits the 6502 and the nested loops (one if at the loop's
  top). The input sorted on the key (written so, or a sort first)
- merge equi-join over two sorted inputs: two cursors, the smaller
  one advances. Streaming, no file read again, nothing materialized
- chunks: not on the 6502; on arm a compiled loop beats a 2048 row
  interpreter for simple filters. Vectors win only with SIMD or a big
  cost a call, we have neither
- their choices (hash everything, vectors, adaptive) follow from lots
  of RAM and threads; ours: compiled streaming over sorted input,
  materialized only when there's no order to use


# TPC-H single table queries

(2026-12-25) A bigger target than our test-sql-big: TPC-H's lineitem
at scale factor 0.1. PageData/README.md has the data (symlinks into
../FastLanes_Data), why this table, and what sql.bnf lacks to run it.

    PageData/lineitem.csv      75.4 MB  600,572 rows, 16 cols, | , a header
    PageData/lineitem.parquet  14.6 MB  ZSTD, 5 row groups
    native .duckdb             19.1 MB  create table li as from the csv

Of TPC-H's 22 queries two use lineitem alone (Q1, Q6), one has a
lineitem only part (Q15's revenue0 view and its max; the original
joins supplier only for the name). Each a test, its .out DuckDB's:

    test-big-sql-TPC-h-lineitem-q1.sql    group by 2 flags, sums, avgs, count
    test-big-sql-TPC-h-lineitem-q6.sql    one sum, a date range, between
    test-big-sql-TPC-h-lineitem-q15.sql   group by l_suppkey, sum, max subquery

All three filter on dates, Q1 and Q15 group by: none is a plain
sum/count/avg alone. A first step: Q6 without its dates,
test-big-sql-TPC-h-lineitem-aggr.sql (count sum avg over all of it;
the aggregates run now, test-sql-aggr.sql; its file still needs |,
the header line skipped, decimals).

## DuckDB: load once, then query

DuckDB v2.0.1, its .timer (real), aarch64 Termux, 8 threads. The
load (create table li as from 'PageData/lineitem.csv': sniffs,
parses, compresses into its own storage):

    load csv -> native table   2.73 s   (2.90 s another run)

Then the queries, 3 runs each (the first cold). Q1x: a Q1 like one
(group by the 2 flags, count, 2 sums), no date filter:

    query   native table          parquet               read_csv (typed)
    Q1x     0.025 0.016 0.016     0.067 0.058           0.497 0.471
    Q1      0.069 0.041 0.043     0.127 0.084 0.085     0.562 0.542 0.521
    Q6      0.013 0.012 0.013     0.037 0.041 0.038     0.477 0.462 0.465
    Q15     0.022 0.022 0.019     0.066 0.051 0.050     0.507 0.476 0.449

- read_csv is ~0.45-0.55 s whatever the query: parsing 75 MB is all
  of it (our tests so far ran DuckDB on csvs: what we "beat")
- native is 20-40x faster than the csv; Q6 at 12 ms is a scan of 4
  cols with a filter, 600K rows: ~20 ns a row over 8 threads
- parquet: 3x the native, ZSTD to decompress
- the number to report against: native (load not counted, as their
  PREPARE isn't), and the load beside it (2.7 s: our csv read is the
  same work done every query)
- FastLanes: not now (no DuckDB extension for android arm64)


# US vs DUCKDB (2026-12-14, aarch64, Termux)

Run: ./ptest test-sql-big (and test-sql, test-sql-expr). Its duckdb
line is DuckDB's own .timer: EXECUTE (mean, the first, cold, not
counted), its [ms] the PREPARE. Not its process start (about 150 ms
here: a fresh duckdb, select 1).

    ./ptest NAME          arm-Or     duckdb EXECUTE
    test-sql (4 lines)    507 us     12,083 us    24x
    test-sql-expr          559 us     12,333 us    22x
    test-sql-big (30k .gz) 4,617 us   81,833 us    18x

## EXECUTE sniffs the csv each time

Most of DuckDB's time is not its setup (PREPARE is not counted): a
read_csv sniffs the file (dialect, types) on each EXECUTE, also when
names / types are given. auto_detect = false, delim = ',' and
columns = {..} turn it off:

    test-sql-big EXECUTE  sniffs: ~80 ms   not: ~25 ms (.gz), ~20 ms (csv)
    test-sql     EXECUTE  sniffs: ~12 ms   not: ~5 ms
    test-sql-expr EXECUTE sniffs: ~12 ms   not: ~8 ms

Against that we are 4-5x on the big one, ~10x on the small. The fair
number: TODO ptest's duck_query (both, or the not sniffing one).

## Build: their PREPARE vs our compile + JIT

PREPARE (parse, bind, plan, optimize) also sniffs: it binds the
read_csv, so it reads the file. Means of 5 (.timer):

    PREPARE               sniffs     not
    test-sql              18 ms      3 ms
    test-sql-expr         22 ms      11 ms
    test-sql-big          69 ms      3 ms

Ours: parse-sql.x -O (sql.bnf -> .ivm) and jit-arm.x -Or (.ivm -> .x)
are each under ~1 ms of work: CPU time (200 runs) minus an empty
main's is inside the noise (+-1 ms). A process start here is 8-12 ms,
so the ptest [ms] (pc-O0 ~50, ivm ~40: ./sql's bash and its deps
check; arm ~10) are mostly that. Both, wall: ~26 ms (2 processes).

So: our build is under DuckDB's PREPARE without its sniffing (3 ms),
and far under it with (18-69 ms), and it does not read the data.
What a DuckDB-like setup is: PREPARE once in a running process; ours
is a process each. To compare like with like: time it in the process
(parse.c has no timer yet: TODO a -t, us of parse+codegen, of JIT).


# TIMING of DUCKDB

To measure compilation phases, execution time, and plan/memory
footprint in DuckDB, use the built-in JSON profiler

(PRAGMA enable_profiling = 'json') combined with
EXPLAIN ANALYZE.

[1](https://duckdb.org/docs/1.5/configuration/pragmas),
[2](https://duckdb.org/docs/1.4/guides/meta/explain_analyze)

Because DuckDB is a vectorized interpreter rather than a JIT compiler
that emits native machine code binaries, "compiled code size" maps to
the operator count/tree depth of the physical plan and the
intermediate memory/byte footprint allocated during execution.

[1](https://motherduck.com/duckdb-book-summary-chapter10/)

1. Timing Compilation vs. Execution (JSON Profiler)

Standard EXPLAIN ANALYZE only shows runtime operator execution. To
separate compilation time (parsing, binding, planning, and optimizing)
from execution time, enable detailed profiling and output to JSON:

[1](https://duckdb.org/docs/1.4/guides/meta/explain_analyze),
[2](https://duckdb.org/docs/1.5/configuration/pragmas),
[3](https://kimsereylam.com/duckdb/2026/11/04/duckdb-query-metrics-and-monitoring.html)

```
-- Enable profiling and write metrics to a file (or omit
   profiling_output to print to console)

PRAGMA enable_profiling = 'json';
PRAGMA profiling_mode = 'detailed';
PRAGMA profiling_output = 'profile.json';

-- Run your query
SELECT customer_id, SUM(amount) FROM orders GROUP BY customer_id;

-- Turn off profiling when done
PRAGMA disable_profiling;
```

(Note: In DuckDB 2.0+, detailed metrics are collected automatically
whenever profiling is enabled, and you can filter them using SET
tracked_metrics = ['*'];.)

[1](https://duckdb.org/docs/2.0/dev/profiling)

Key Timing Metrics in profile.json

The root node of the JSON output breaks total latency into compilation
phases and runtime execution:

[1](https://kimsereylam.com/duckdb/2026/11/04/duckdb-query-metrics-and-monitoring.html)

• Compilation (Front-end & Optimizer).

   • parser.total_time (or PARSER): Time spent turning SQL text into
     an AST.
   • planner.binding_time (or BINDER): Time resolving table/column
     names and types against the catalog.
   • planner.total_time (or PLANNER): Time generating the logical
     plan.

   • optimizer.total_time (or OPTIMIZER): Time spent on rule/cost
     optimizations (join reordering, filter pushdown).
     [1](https://motherduck.com/duckdb-book-summary-chapter10/),
     [2](https://kimsereylam.com/duckdb/2026/11/04/duckdb-query-metrics-and-monitoring.html)
	
• Execution (Runtime).

   • cpu_time: Active CPU execution time across all worker threads.
   • latency / total_time: End-to-end wall-clock time.
   • Per-operator timing: Wall-clock time spent inside each physical
     pipeline node (e.g., HASH_GROUP_BY, SEQ_SCAN).

     [1](https://duckdblab.org/en/post/duckdb-performance-tuning-5-tips/),
     [2](https://duckdb.org/docs/1.4/guides/meta/explain_analyze),
     [3](https://duckdb.org/docs/2.0/clients/rust/profiling),
     [4](https://kimsereylam.com/duckdb/2026/11/04/duckdb-query-metrics-and-monitoring.html)

2. Measuring "Compiled Plan Size" & Memory Footprint

Since DuckDB compiles SQL into a tree of C++ physical operators
(pipelines) rather than standalone bytecode or machine code, you
measure the "size" of the compiled artifact in two ways: [1]
(https://motherduck.com/duckdb-book-summary-chapter10/)

1. Plan Complexity (Operator & Pipeline Count).

    • JSON Node Count. In profile.json, count the nested children
      objects under the root node. Each object represents one compiled
      physical operator.

    • Optimizer Tree View. Run PRAGMA enable_profiling =
      'query_tree_optimizer'; to print every optimization pass and see
      how large the logical plan grows or shrinks before physical code
      generation.

    • Plan-Only Inspection. Run EXPLAIN (FORMAT json) <query>; to
      inspect the compiled physical plan structure and operator count
      without executing it.
      [1](https://duckdb.org/docs/1.5/dev/profiling),
      [2](https://duckdb.org/docs/1.5/configuration/pragmas),
      [3](https://motherduck.com/duckdb-book-summary-chapter10/)

2. Execution Memory & Intermediate Size.

    • In profile.json, inspect total_intermediate_size_bytes (total
      bytes passed between operators) and per-operator memory_usage /
      operator_cardinality to see how much state (like hash tables or
      sort buffers) the compiled plan allocates at runtime.

    • You can also check SELECT * FROM duckdb_memory(); before and
      after execution to see buffer pool and temporary memory
      consumption per tag. [1]
      (https://duckdb.org/docs/2.0/dev/profiling), [2]
      (https://duckdblab.org/en/post/duckdb-performance-tuning-5-tips/)

3. Quick CLI & Prepared Statement Timing

If you are benchmarking from the DuckDB CLI or isolating compilation
from execution:

• CLI Wall-Clock Timer. Run .timer on in the DuckDB CLI. Every
  subsequent query will print Run Time (s): real ... user ... sys
  ... underneath the results.

• Isolating Compilation vs. Execution with PREPARE.

  • Running PREPARE q AS <sql>; executes only the parser, binder, planner, and optimizer. Timing PREPARE gives you pure compilation latency.
  • Running EXECUTE q; executes only the pre-compiled physical plan, giving you pure execution time without compilation overhead. [1] (https://duckdb.org/docs/1.4/guides/performance/how_to_tune_workloads), [2] (https://motherduck.com/duckdb-book-summary-chapter10/)
