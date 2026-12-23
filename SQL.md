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
- Next: the where's tests in passes, the same \`> \`< (TODO.md NEXT)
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
