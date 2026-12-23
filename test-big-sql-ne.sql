-- sql.bnf: the where's <> tests last (rule A's pass K): written first
-- here, the worst order: two <> (keep 6/7, 10/11 of the rows), then a
-- > and a < (keep 1/1000, 1/13). 16M values (int(1, k * k), k = 4000),
-- no IO. test-big-sql-ne-best: the same where, the best order.
-- Expected: test-big-sql-ne.out (as duckdb)
prepare ne(k) as select i from int(1, k * k) i where i % 7 <> 3 and i % 11 <> 5 and i % 1000 > 998 and i % 13 < 1;
ne(4000);
