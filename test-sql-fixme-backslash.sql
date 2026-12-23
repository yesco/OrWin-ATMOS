-- sql.bnf FIXME: a '...' string's backslash is a char (SQL; DuckDB's
-- E'..' decodes them). \s decodes C's escapes: 'a\tb' is 3 chars, not
-- 4, 'C:\dir' prints C:dir. '' is a ' (both). Expected: as duckdb
select 'it''s', length('a\tb'), 'C:\dir';
