-- sql.bnf: plain aggregates, no group by: count(*) count(x) sum() avg()
-- min() max() scan all the rows, one row out. avg: an integer,
-- truncated (sum // count; ptest gives DuckDB trunc(avg(..))). Also
-- // (DuckDB's integer division, as our /). ./sql test-sql-aggr
-- expected: test-sql-aggr.out
select count(*), sum(i), avg(i), min(i), max(i) from int(1, 99) i;
select count(*), sum(b), avg(b), sum(d), min(d), max(b) from 'test-sql-expr.csv' t(a text, b int, c text, d int);
select count(*), sum(i * i) as sq, min(i - 50), max(0 - i), avg(i * 3) from int(1, 20) i where i % 3 = 0;
select count(i), sum(i // 2), avg(i), min(i), max(i) from int(-7, 2) i;
select i, i // 2, 7 // i from int(-3, 3) i where i <> 0;
select count(*), sum(3), avg(7), min(4), max(5);
