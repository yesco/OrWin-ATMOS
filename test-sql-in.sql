-- sql.bnf: x in (select e ..), not in: a dependent subquery, as exists
-- (its own static nested function), its select's code: e = x returns 1.
-- x is read in place (the outer one's slot). The primes to 30 (no
-- multiple i / j * j of a j below it), the squares to 50.
-- ./sql test-sql-in; expected: test-sql-in.out
prepare primes(n) as
select i from int(2, n) i
where not i in (select i / j * j from int(2, i - 1) j);
primes(30);
select k from int(1, 50) k where k in (select s * s from int(1, 7) s);
