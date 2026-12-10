-- the big one: 30000 lines (test-sql-big.gen makes the .csv.gz), a
-- few match. ./sql test-sql-big, ./ptest sql-big.sql (and duckdb)
select id, a, b, c from 'test-sql-big.csv.gz' t(id, a, b, c) where a = 777 and b < 300;
