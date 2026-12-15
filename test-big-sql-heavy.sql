-- sql.bnf: a heavy query, no IO: 16M values (int(1, k * k), k = 4000:
-- past the 16 bit consts), each: arithmetic, a where of 3 tests, a few
-- rows out. ptest: native only (16 bit ivm: k * k wraps), and DuckDB
-- (PREPARE / EXECUTE, generate_series). Expected: test-big-sql-heavy.out
prepare heavy(k) as select i, (i * i) % 9973, i % 7 + i % 11 * 3 from int(1, k * k) i where (i * i + i * 3) % 9973 = 17 and i % 7 <> 3 and (i % 1000 > 500 or i % 13 = 0);
heavy(4000);
