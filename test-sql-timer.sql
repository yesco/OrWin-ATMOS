-- sql.bnf: .timer on (DuckDB's): each statement's time after its rows,
-- "Run Time (us): N" (x 1 1, the clock in us); .timer off: none. A
-- prepare gets one too (as DuckDB's). ptest compares it as "Run Time"
-- (each run differs) and shows the times. ./sql test-sql-timer
select 1;
.timer on
select i, i * i from int(1, 4) i;
prepare odd(n) as select i from int(1, n) i where i % 2 = 1;
odd(7);
execute odd(3);
.timer off
select 2;
