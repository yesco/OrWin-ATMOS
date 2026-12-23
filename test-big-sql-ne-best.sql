-- sql.bnf: test-big-sql-ne's where, written in the best order: the
-- > and < (keep 1/1000, 1/13) first, the two <> (keep 6/7, 10/11)
-- last. The time to beat for test-big-sql-ne (the worst order).
-- Expected: test-big-sql-ne-best.out (as duckdb)
prepare ne(k) as select i from int(1, k * k) i where i % 1000 > 998 and i % 13 < 1 and i % 7 <> 3 and i % 11 <> 5;
ne(4000);
