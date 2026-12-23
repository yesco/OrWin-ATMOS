-- sql.bnf: a where's tests in passes (rule A: G H I K J), written in the
-- worst order: the rest, the numbers, col = 'str', col = const. The
-- code tests col = const first, then = 'str', the numbers, <>, the rest.
-- An or group is one test, its and-groups get their own passes. The
-- <> (a string's, a number's) go after > < >= <=.
-- Expected: test-sql-where-order.out (as duckdb)
select a, b from 'test-sql-expr.csv' t(a text, b int, c text, d int) where not d = 10 and b * 2 > 3 and c = 'zz' and b = 3;
select a, b from 'test-sql-expr.csv' t(a text, b int, c text, d int) where (d > 5 and c = 'k' or a = 'apa' and b = 1) and b < 9;
select i from int(1, 20) i where i in (select j from int(1, 9) j where j % 3 <> 0 and j = 4) and i % 2 = 0 and 7 = i + 3;
select i from int(1, 6) i where exists (select j from int(1, 3) j where j > i and j = 2) and i <> 9;
select a, b from 'test-sql-expr.csv' t(a text, b int, c text, d int) where a <> 'apa' and b <> 4 and d >= 10 and c < 'zz';
