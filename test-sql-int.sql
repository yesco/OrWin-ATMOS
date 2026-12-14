-- sql.bnf: from int(from, to[, step]) i, no file: i from .. to (both
-- in), by step (1). DuckDB: generate_series(from, to, step) t(i)
-- ./sql test-sql-int; expected: test-sql-int.out
select i, i * i as sq, i % 7 from int(3, 100, 4) i where i % 7 = 0 or not i > 15;
