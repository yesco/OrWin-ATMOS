-- sql.bnf: its \ ops, signed (#signed): \< \> compares, \x \d \m (* /
-- %), \- \a (-x, abs), \. print. Small numbers: the 16 bit VM's signed
-- tagged range (-16384..16383) too. Expected: test-sql-ops.out (= duckdb)
select i, -i, abs(i), i * 3, i / 4, i % 4, -i * -i from int(-20, 20, 7) i where i <> 1 and i > -15 and not i > 14;
