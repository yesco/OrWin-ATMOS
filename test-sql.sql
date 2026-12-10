-- sql.bnf: a query is a loop over a csv's lines (stdin)
--   ./sql test-sql
-- test-sql.csv has: a line with extra cols (drained), an empty line
-- (skipped), a short line (its rest 0), no newline at the end
-- expected: test-sql.out
select a, c from 'test-sql.csv' t(a, b, c) where a > 2 and b <> c and c >= 0;
