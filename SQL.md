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
- order of predicates matter numbers first; = < > <= >= <>
- then strings: == < ... 
- CREATE VIEW high_value_orders AS SELECT * FROM orders WHERE ..;
  FROM high_value_orders;  (a view: a prepare without params?)
- Done: prepare NAME(params) as select ..; execute NAME(args) or
  NAME(args): a function each, called from main. Each call opens its
  file again (x 26 csv_open). See test-sql-prepare.sql: ptest gives
  DuckDB the same as PREPARE / EXECUTE ($1 ..): its PREPARE ~100 ms
  (it sniffs the .gz), ours 12 ms; run 330 ms vs 8.7 ms (arm-Or)
- timiing --- see below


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
