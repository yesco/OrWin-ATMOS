-- sql.bnf: exists (select ..), not exists: a dependent subquery, its
-- own static nested function (it reads i, the outer one's slot), 1 at
-- its first row, 0 if none. The primes to 30, and the ones with a
-- divisor (exists). ./sql test-sql-exists; expected: test-sql-exists.out
prepare primes(n) as
select i from int(2, n) i
where not exists (select j from int(2, i - 1) j where i % j = 0);
primes(30);
select k from int(2, 12) k where exists (select d from int(2, k - 1) d where k % d = 0);
