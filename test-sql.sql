-- sql.bnf: a query is a loop over a csv's lines (stdin)
--   ./parse.x -O sql.bnf test-sql.sql < test-sql.csv   (parse.x -DCSV_READ)
-- test-sql.csv has: a line with extra cols (drained), an empty line
-- (skipped), a short line (its rest 0), no newline at the end
-- expected: test-sql.out
select a, c from t(a, b, c) where a > 2 and b <> c and c >= 0;
