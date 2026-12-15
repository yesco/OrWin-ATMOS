-- sql.bnf: a select without from: one row, its values once
-- ./sql test-sql-nofrom; expected: test-sql-nofrom.out (= duckdb)
select 'foo', 3 + 5, 7 / 2, 10 % 3 * 4, length('abc');
select 2 * (3 + 4) - 1;
