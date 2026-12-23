-- sql.bnf: a subquery's from name, the same as the outer one's (i), is
-- its own var (SQL's scope: the inner i hides the outer). Two passes
-- (\`> \`<): its from's names first, then its select. Before: the inner
-- loop wrote the outer i (exists: 7; in: no end)
select i from int(1, 4) i where exists (select i from int(7, 8) i);
select i from int(1, 5) i where i in (select i * 2 from int(1, 2) i);
select i from int(1, 5) i where not i in (select i from int(2, 3) i);
