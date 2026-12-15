-- sql.bnf: test-big-sql-heavy's query, small enough for 16 bit (every
-- value < 16384): int(1, k * k), k = 10, the where's 3 tests, rows out
-- by csv_print (x 25) on every backend, the 6502 VMs and JITs too.
-- Expected: test-sql-heavy-small.out
prepare heavy(k) as select i, (i * i) % 97, i % 7 + i % 11 * 3 from int(1, k * k) i where (i * i + i * 3) % 23 = 1 and i % 7 <> 3 and (i % 10 > 5 or i % 13 = 0);
heavy(10);
