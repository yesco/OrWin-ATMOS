-- sql.bnf: expressions and strings. ./sql test-sql-expr
-- a string column, 3 numbers (d is not selected); the types: for duckdb; expected: test-sql-expr.out
-- b + 3, b * 5, b / 2, 9 % b: numbers (doubled inside); 7 + length(a)
-- * 2: * binds tighter; as: an alias (dropped); length('foo'): a literal; a >= 'b': strcmp
select a, b + 3 as x, length(a) as n, 7 + length(a) * 2, (b + 1) * 3, b * 5 - d % 7 from 'test-sql-expr.csv' t(a text, b int, c text, d int) where length(a) > 2 and a >= 'b';
