-- sql.bnf: prepare NAME(params) as select ..: a function; execute
-- NAME(args) or NAME(args): a call from main (each starts its file at
-- line 1). A plain select: in main. DuckDB: PREPARE / EXECUTE ($1 ..)
-- ./sql test-big-sql-prepare; expected: test-big-sql-prepare.out (arm: a
-- test-big: ids past 16383, the 16 bit VM signed only compiles it)
prepare big(lo, hi) as select id, a, b from 'test-sql-big.csv.gz' t(id, a, b, c) where a = lo and b < hi;
prepare sq(n) as select i, i * i from int(1, n) i;
execute big(777, 200);
big(777, 120);
sq(4);
select a, b from 'test-sql-expr.csv' t(a text, b int, c text, d int) where b > 3;
