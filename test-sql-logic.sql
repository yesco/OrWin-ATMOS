-- sql.bnf: or, and, not, ( ). ./sql test-sql-logic (test-sql-expr.csv)
-- or binds loosest, then and, then not: b = 1 or (b = 4 and (not d = 50))
-- expected: test-sql-logic.out (as duckdb)
select a, b, d from 'test-sql-expr.csv' t(a text, b int, c text, d int) where (b = 1 or b = 4 and not d = 50) or not (b < 5 or d < 20) or b = 9;
