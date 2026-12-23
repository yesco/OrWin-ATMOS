-- sql.bnf FIXME: a dropped pass's temps stay in the frame. The same
-- select twice: plain (main, 1 pass: tmps=2), and a prepare's (q's 2
-- passes: pass 1's code dropped, its 2 spills kept: tmps=4). gen_pack
-- packs by slot count, not use: the 2 dead ones stay (frame 9, not 7)
select (i * i) % (i + 3) from int(1, 5) i;
prepare f(k) as select (i * i) % (i + 3) from int(1, k) i;
f(5);
