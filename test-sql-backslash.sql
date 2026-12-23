-- sql.bnf: strings. '..' as SQL's: a \ is a char (\`s), '' is a '.
-- E'..' (DuckDB's, Postgres'): C's escapes (\s), '' too. A name before
-- a ' is not a name: c = E'zz' (rules p v). Expected: as duckdb
select 'it''s', length('a\tb'), 'C:\dir', length(E'a\tb'), E'it''s';
select a from 'test-sql-expr.csv' t(a text, b int, c text, d int) where c = E'zz' and length(E'\\') = 1;
