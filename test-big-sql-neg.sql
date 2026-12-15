-- sql.bnf: negative numbers (arm: 64 bit; the 16 bit ivm only compiles
-- it: test-big). The csv's -, unary -, abs(), signed compares (\< \>),
-- int() from a negative; * / % of negatives (arm: asr sdiv, not
-- IVM_UNSIGNED). Expected: test-big-sql-neg.out (= duckdb, / as //)
select a, -a, abs(a), a - 10, c, c + 1, s from 'test-big-sql-neg.csv' t(a int, s text, c bigint) where (a < 0 or a > 5) and c > -3;
select i, abs(i) - 2, -i + 1 from int(-3, 3, 2) i where i <> 1;
select a, a * 3, a / 2, a % 3, -a * -a, (a - 1) / 3 * 2, c / -7, c % 1000 from 'test-big-sql-neg.csv' t(a int, s text, c bigint);
