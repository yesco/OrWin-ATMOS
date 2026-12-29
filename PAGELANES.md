# PAGELANES / pagez notes

Running log of pagez.pl experiments: what was tried, what it saved.
Bench: ./pztest = sherlock-all.txt (3,544,339 B) through pagez.pl.
Ratio = output / input (output size as % of the input), header
and tables always included: smaller is better.

## Current best (2026-12-14)

SHERLOCK (3,544,339 B), ratio = output / input, header included,
smaller is better. Layout tag from ./pzinfo (see below):

```
mode         ratio   hdr B   layout                      vs fsst
----------   -----   -----   -------------------------   -------
start         54.1%    186   127d.29bi.1esc               +3.9
--reclaim     51.0%    257   128d.58bi.24esc              +0.8
--remap       51.0%    259   128d.58bi.6lit.0rl.24esc     +0.8
-xdict=8      51.7%    251   128d.50bi.6lit.0rl.24esc     +1.5
-x=8          50.1%    377   128d.77bi.42lit.0rl.43esc    -0.1
-xbi          49.6%    385   128d.85bi.42lit.0rl.43esc    -0.6  best pagez
pzbpe         49.4%    456   0d.211bi (recursive), 61 stolen  -0.8  best (pzbpe.c)
fsst          50.2%      -   255 symbols <= 8 B           (ref)
```

Layout tag (./pzinfo FILE.pz), e.g. 128d.85bi.42lit.0rl.43esc:

- d    dict bytes used (of 127, or 128 + X)
- bi   pair slots: a code expands to two atoms (dict token/char)
- lit  table slots in use that hold a literal char (0, c)
- rl   of those, remapped: the char is not on its own code
- esc  distinct chars < 0x80 sent as ESC + char (no slot left)

Same modes on three DBTEXT sets of different kinds:

```
set                        mode        ratio   layout
-------------------------- ---------- ------   ---------------------------
hamlet (text)              fsst        44.4%   255 symbols <= 8 B
                           start       43.9%   127d.29bi.0esc
                           --reclaim   41.6%   128d.51bi.10esc
                           --remap     41.6%   128d.51bi.13lit.0rl.10esc
                           -xbi        40.4%   128d.72bi.55lit.0rl.20esc
                           -xdict=8    42.1%   136d.43bi.13lit.0rl.10esc
                           -x=8        40.8%   136d.64bi.55lit.0rl.20esc
hex (8 hex digits)         fsst        54.2%   255 symbols <= 8 B
                           start       63.0%   127d.29bi.0esc
                           --reclaim   59.3%   128d.54bi.0esc
                           --remap     59.3%   128d.54bi.10lit.0rl.0esc
                           -xbi        53.8%   128d.113bi.14lit.0rl.0esc
                           -xdict=8    59.6%   136d.45bi.11lit.0rl.0esc
                           -x=8        54.0%   136d.103bi.16lit.0rl.0esc
c_name (Customer#0001...)  fsst        24.6%   255 symbols <= 8 B
                           start       25.3%   14d.29bi.0esc
                           --reclaim   22.7%   14d.52bi.0esc
                           --remap     22.7%   14d.52bi.11lit.0rl.0esc
                           -xbi        18.9%   14d.126bi.1lit.0rl.6esc
                           -xdict=8    23.4%   14d.44bi.11lit.0rl.0esc
                           -x=8        20.4%   14d.104bi.6lit.0rl.0esc
```

What the numbers say:

- the win comes from more pair slots (bi): 29 -> 58 (--reclaim) ->
  85 (-xbi) on SHERLOCK; hex 29 -> 113, c_name 29 -> 126
- a char gives up its slot (esc) only when its pair saves more
  than ESC'ing it costs: SHERLOCK -xbi ESCs 43 chars
- rl is 0 everywhere: remapping never had to move a char here
  (the codes it would free, 0x01..X, are unused control chars)
- extra dict bytes (X) lose: each one costs a pair slot. -xdict=8
  on SHERLOCK didn't even grow the dict (128d), it only lost 8 bi
- c_name: the dict trains to just 14 bytes (random digits), the
  pairs do all the work: 126 of them with -xbi

Full per-file table (SHERLOCK + 13 DBTEXT sets, all modes) below in
"Remap format"; -xbi beats fsst on 9 of 14.

### pzbpe: pure recursive pairs (2026-12-15)

pzbpe.c (separate experiment, no pagez parity): classic static byte
pair encoding. Free codes (bytes the input never uses, one is ESC);
each round the most frequent adjacent pair gets a code and is
replaced everywhere; pairs of pairs build up recursively. No free
code left: steal the rarest char (its uses become ESC + char), only
while the pair saves more than the ESCs + 2 table bytes. Header:
34 B + 2 B per pair. No suffix dict at all.

ratio = output / input, all headers included, smaller is better;
-xbi from the remap run (- = not run):

```
file                bytes    fsst    -xbi    pzbpe   pairs/stolen  time
----------------   -------   -----   -----   ------  ------------  ----
sherlock-all       3544339   50.2%   49.6%    49.4%   211/61         3s
c_name             1900000   24.6%   18.9%    16.2%   235/0          1s
chinese             763287   59.6%  130.9%    54.6%   180/68         1s
city                133839   51.3%   50.8%    50.7%   226/22         0s
credentials         154265   47.5%   45.4%    43.5%   224/12         0s
email              2217251   49.2%   46.4%    44.8%   214/10         2s
faust               321380   55.3%   58.4%    52.4%   184/19         0s
firstname           437523   53.7%   53.9%    53.9%   225/10         0s
genome             1000000   34.8%   35.3%    32.8%   250/0          0s
hamlet              279663   44.4%   40.4%    36.3%   199/19         0s
hex                 893322   54.2%   53.8%    58.0%   238/0          1s
japanese            208425   50.2%  131.5%    39.2%   180/7          0s
l_comment          2745949   36.6%   36.3%    28.8%   225/6          1s
lastname           2488607   55.3%       -    54.3%   224/39         2s
location           2713714   37.0%       -    37.6%   238/3          3s
movies             2123578   62.7%       -    60.5%   185/78         2s
ps_comment         2491298   29.8%       -    21.5%   225/6         22s
street              138155   46.0%   43.1%    40.4%   217/26         0s
urls               6327875   42.9%       -    31.7%   196/125        7s
urls2              1671154   49.7%       -    42.2%   184/13         1s
uuid               3700000   43.1%   44.9%    38.8%   237/0          2s
wiki               2342244   63.4%       -    61.6%   186/120        6s
wikipedia          2862830   55.1%   56.2%    52.7%   183/104        3s
yago               1926988   64.3%       -    61.8%   183/86         2s
cmc-name            800810   58.7%   56.7%    54.9%   204/39         1s
cmc-place           945793   51.5%   47.4%    36.8%   205/18         1s
cmc-region          590268   15.5%    5.0%   402 B    96/0           0s
cmc-source         1214046   27.5%    5.7%     0.5%   214/10         1s
cmc-state           201674   26.4%   19.0%     3.2%   227/0          0s
```

(chinese/japanese -xbi from the first run: --reclaim ESCs UTF-8.)

- pzbpe beats fsst on 26 of 29, and -xbi on all but hex and
  firstname (tie); worse than fsst only on hex, firstname, location
- SHERLOCK 49.4%: just ahead of -xbi (49.6%), the suffix dict buys
  English nothing that recursive pairs don't find
- UTF-8 just works: bytes are bytes (chinese 54.6% vs fsst 59.6%)
- runs: cmc-region is 44 runs of equal values (grouped CSV): pairs
  of pairs double each level, 590,268 B -> 402 B (run-length for
  free). fsst can't (symbols <= 8 B), one-level pairs can't either.
- hex (random 8 hex digits) loses: pairs of hex digits save little
- training is fast (0-7 s, ps_comment 22 s), no trials
- cost on the 6502: recursive expansion (cmc-state: up to 384 B,
  9 levels); a stack or a size/depth cap. Host decode: flatten all
  256 codes once, as in pagez.x.

Limits (pzbpe -l / -d, defaults MAXLEN 8, MAXDEPTH 32 = depth <
32): no pair whose expansion is longer than 8 B, like FSST's 8 B
symbols. SHERLOCK + DBTEXT + CMC, ratio = output / input, all
headers included, smaller is better:

```
file                bytes     fsst    8B,d<32       d<32    nolimit
----------------  -------   ------   --------   --------   --------
sherlock-all      3544339    50.2%      49.4%      49.4%      49.4%
c_name            1900000    24.6%      22.7%      16.2%      16.2%
chinese            763287    59.6%      54.7%      54.6%      54.6%
city               133839    51.3%      50.7%      50.7%      50.7%
credentials        154265    47.5%      43.5%      43.5%      43.5%
email             2217251    49.2%      45.9%      44.8%      44.8%
faust              321380    55.3%      52.4%      52.4%      52.4%
firstname          437523    53.7%      53.9%      53.9%      53.9%
genome            1000000    34.8%      32.8%      32.8%      32.8%
hamlet             279663    44.4%      41.0%      36.3%      36.3%
hex                893322    54.2%      58.0%      58.0%      58.0%
japanese           208425    50.2%      39.6%      39.2%      39.2%
l_comment         2745949    36.6%      30.1%      28.8%      28.8%
lastname          2488607    55.3%      54.3%      54.3%      54.3%
location          2713714    37.0%      37.6%      37.6%      37.6%
movies            2123578    62.7%      60.5%      60.5%      60.5%
ps_comment        2491298    29.8%      24.3%      21.5%      21.5%
street             138155    46.0%      40.5%      40.4%      40.4%
urls              6327875    42.9%      37.5%      31.7%      31.7%
urls2             1671154    49.7%      46.6%      42.2%      42.2%
uuid              3700000    43.1%      40.1%      38.8%      38.8%
wiki              2342244    63.4%      61.6%      61.6%      61.6%
wikipedia         2862830    55.1%      52.7%      52.7%      52.7%
yago              1926988    64.3%      61.8%      61.8%      61.8%
cmc-name           800810    58.7%      55.0%      54.9%      54.9%
cmc-place          945793    51.5%      37.7%      36.8%      36.8%
cmc-region         590268    15.5%      17.8%         0%         0%
cmc-source        1214046    27.5%      15.8%        .5%        .5%
cmc-state          201674    26.4%      17.2%       3.2%       3.2%
```

- depth < 32 never binds (d<32 = nolimit everywhere)
- 8 B cap: no cost on prose (SHERLOCK, faust, wikipedia, names);
  costs on long repeats: tags (hamlet 36.3 -> 41.0), urls (31.7 ->
  37.5), comments, runs (cmc-region 402 B -> 17.8%)
- even capped at 8 B, pzbpe beats fsst on 25 of 29 (not: hex,
  firstname, location, cmc-region). Why, at equal symbol length:
  - table: 2 B per pair vs fsst up to 9 B per symbol, per ~4 MB block
  - counts on the whole file vs fsst's 16 KB sample
  - recursion: useful 8 B strings emerge from real pair counts

Answers "does the suffix dict help": not over pure recursive pairs.
A few dict entries as building blocks don't beat letting the pairs
build them. Your relative (127 back) pairs differ: pzbpe's are
static, whole-file, every code reusable everywhere.

### FSST compared with pzbpe

Same idea: grow longer symbols out of pairs of existing ones. The
difference is how much data and effort go into choosing them; FSST
deliberately trades compression for build speed:

```
                     FSST                                  pzbpe
-----------------    -----------------------------------   ------------------------------------
data it learns on    16 KB sample per ~4 MB block           the whole file
rounds               5, each rebuilds all 255 symbols       ~200, one pair at a time
from counts of       one greedy parse per round, of the     exact recount after EVERY merge
                     sample (then extrapolated)
choice metric        count x length (bytes covered),        real bytes saved minus 2 table
                     single bytes boosted x8, cut-offs      bytes; stops when it doesn't pay
encoding             greedy longest match with the table    the merges themselves (consistent
                                                            with how symbols were built)
table cost           up to 9 B per symbol, per block        2 B per pair, once
```

Where the gap comes from:

1. sample size: a string seen 200 times in 3.5 MB is seen ~once in
   16 KB; FSST guesses all but the most common strings
2. one merge at a time vs 5 batch rounds: FSST picks 255 symbols
   from counts already out of date, symbols overlap and steal each
   other's gain (its paper: the algorithm "makes mistakes", the next
   round repairs them)
3. cheaper table, no block restarts
4. greedy longest match can split text badly; BPE encodes with
   exactly the merges it learned

To do, to test 1: pzbpe -s N (learn on N KB, apply the merges to all).

The two tables on SHERLOCK (./fsstdump.x FILE dumps FSST's table as
its fsst tool builds it; pzbpe default 8 B, d<32). saved B = uses x
(len - 1):

```
                       FSST                          pzbpe (8 B, d<32)
payload                1,781,997 B (50.3%)           1,753,632 B (49.5%)
table / header         ~850 B (255 symbols)          456 B (211 pairs)
codes by length        1:58 2:98 3:69 4:20           1:44 2:98 3:70 4:25
                       5:7 6:1 7:1 8:1               5:10 6:5 7:3
escapes (ESC + byte)   2,745                         17,759

FSST top (saved B, symbol)           pzbpe top (saved B, string)
  60484 "the"                          78172 " the "
  34885 ", and "                       34624 "e "
  26046 ", "                           32480 " that "
  25000 "he "                          28707 " to "
  24939 "d "                           27185 ", and "
  24188 " th"                          25332 "of the "
  24068 "that "                        25150 "ed "
  23460 "his "                         23642 " th"
  21585 "ing "                         23508 "he "
  20774 "of "                          22257 "his "
```

- very alike: same kind of strings, same split by length (98 x 2 B
  each, 69 / 70 x 3 B)
- pzbpe's strings sit better: " the " (both spaces, 78 KB) where
  FSST has "the" (60 KB); " that ", "of the ", "in the ", " to "
- codes spent differently: FSST keeps 58 single chars, 2,745 ESCs;
  pzbpe keeps 44, steals the rest for longer strings and pays
  17,759 ESCs for it: the longer strings save more
- net: ~0.8 points (49.4% vs 50.2%)

Escape weight (pzbpe -e W, default ESCW 2.0, was 1.0): an ESC counts W bytes when
deciding to steal a char. SHERLOCK, decode = SHERLOCK x20, best of
3, all round-trip:

```
   W    total B     ratio    stolen   escapes   decode x20 CPU
-----   -------    ------    ------   -------   --------------
    1   1754088    49.49%       61     17759        0.141 s
  1.5   1756130    49.55%       55      8284        0.131 s
    2   1758400    49.61%       52      4636        0.133 s
    3   1760719    49.68%       50      2915        0.131 s
    5   1762294    49.72%       49      2452        0.139 s
   10   1769403    49.92%       45      1393        0.130 s
 1000   1829125    51.61%       17        21        0.136 s
```

- flat: W=3 has fsst's escape count (2,915 vs 2,745) for +0.19
  points, still ahead of fsst (50.2%); W=2: a quarter of the ESCs
  for +0.12 points
- host decode doesn't notice: ESCs are ~1% of ~1.75 M codes
- never stealing (W=1000, 17 free steals of chars already fully
  merged away) is clearly worse: 51.6%

W=1 vs W=2 on text and a real column (avg depth = nesting per
output code weighted by use, literal = 0; all round-trip):

```
set            W   pairs  stolen  escapes  max depth  avg depth   total B    ratio
------------   -   -----  ------  -------  ---------  ---------   -------   ------
sherlock-all   1    211      61    17759        4       0.96     1754088   49.49%
sherlock-all   2    202      52     4636        4       0.94     1758400   49.61%
cmc-name       1    204      39     3317        5       0.79      440628   55.02%
cmc-name       2    200      35     2036        5       0.78      441316   55.11%
```

- W=2: 4-9 fewer pairs (the marginal steals), ESCs -74% / -39%,
  +0.12 / +0.09 points
- depth unchanged: max 4-5 (the 8 B cap keeps it shallow), < 1
  level per code on average: cheap token by token on the 6502

Timings (pzbpe default: 8 B, depth < 32), real / user CPU s:

```
encode           bytes   fsst real/cpu    pzbpe real/cpu   pzbpe / fsst (cpu)
------------   -------   --------------   --------------   ------------------
hamlet          279663   0.062  0.025     0.257  0.244       9x
c_name         1900000   0.044  0.020     0.866  0.844      40x
l_comment      2745949   0.059  0.028     1.866  1.815      63x
urls           6327875   0.101  0.064     5.217  5.083      78x
sherlock-all   3544339   0.072  0.040     3.231  3.153      77x
start-up only        1   0.033  0.004     0.011  0.005
```

- not 1000x: 9-78x in CPU (~90x on SHERLOCK net of start-up).
  fsst: ~100 MB/s per core incl. table build; pzbpe ~1 MB/s, each
  of its ~200 rounds re-scans the whole file (count + replace)

```
decode SHERLOCK x20 (70.9 MB)   real    user
-----------------------------   -----   -----
fsst -d (2 threads)             0.115   0.14-0.17
pzbpe, putchar/fwrite per code  2.78    2.69
pzbpe, flat 16 B table          0.176   0.134
```

- decode: all 256 codes flattened once (recursion only there), then
  one blind 16 B copy per code: less CPU than fsst; fsst's wall
  time lead is its I/O threads
- 6502: either store the flattened <= 8 B expansions plainly (fast
  copy, ~8 B per code of table), or expand token by token with a
  small stack (depth < 32), table stays 2 B per pair

## Modes: what each one changes

All take the same dict training (128 B suffix dict, tokens 0x80..
0xFE); they differ in what the low codes 0x01..0x7F do:

- start (default): 0x01..0x1D are 29 pairs, counted on the greedy
  parse, then an optimal (DP) parse. CR/NL mapped to 0x1E/0x1F,
  other control chars ESC'd. Header 186 B.
- --squeeze: as default, but each pair is picked by real DP trials
  on the whole file (what it saves, not how often it occurs).
- --reclaim: codes 0x01..'@' (64) become slots, rarest char first;
  a char used in text then costs ESC + char. A slot is taken only
  while its best pair saves more than that. Header 257 B.
- --remap: same as --reclaim, but a slot can hold (0, c): "output
  c", so a char that keeps a code can live in any slot. Same result
  as --reclaim when nothing must move (X = 0). Header 259 B.
- -xdict=N: N more dict bytes (128 + N), as codes 0x01..N; fewer
  slots (0x40 - N). -xdict: try N = 0, 8, .. and keep the best.
- -xbi: slots go up to 0x7F (all 127 low codes), so letters too
  can give up their code for a pair. Header 385 B.
- -x / -x=N: -xdict and -xbi together.

### The code space, and how the lines move

Every output byte is one code. The modes only differ in how the 256
codes are split; some lines are fixed by the flag, some move with
the data:

```
code       00    01 .. X      X+1 .. L           L+1 .. 7F    80 .. FE        FF
--------   ---   ----------   ----------------   ----------   -------------   ---
start      lit   -            01..1D pairs,      literal      dict offsets    ESC
                              1E/1F = CR/NL                   0..126
--reclaim  lit   -            01..40 slots       literal      dict 0..126     ESC
--remap    lit   -            01..40 slots       literal      dict 0..126     ESC
-xdict=N   lit   dict         N+1..40 slots      literal      dict 0..126     ESC
                 128..127+N
-xbi       lit   -            01..7F slots       -            dict 0..126     ESC
-x=N       lit   dict         N+1..7F slots      -            dict 0..126     ESC
```

- X (the dict line) and L (the slot line) are fixed by the flags;
  -xdict / -x without N search X (0, 8, 16, ..) and keep the best.
- inside the slots the data moves the line: each slot ends up as a
  pair, a literal (0, c) for a char that kept its code, or unused.
  Rarest char first, a char gives up its code (then costs ESC +
  char in the text) while the best pair for that slot saves more.
- dict offset 127 has no code (0xFF is ESC).

Where the slot line landed on SHERLOCK (from the layout tags):

```
mode        slots   pairs (bi)   literal (lit)   unused   chars ESC'd
---------   -----   ----------   -------------   ------   -----------
start          29           29               -        -             1
--reclaim      64           58               6        0            24
-xbi          127           85              42        0            43
```

- -xbi: of 127 low codes, 85 became pairs, 42 stayed literal chars
  (frequent letters etc.), 43 rare chars went to ESC.
- more slots keep paying (58 -> 85 pairs); more dict bytes don't:
  one code is worth more as a pair (two existing tokens glued, 2 B
  of table) than as one more dict byte.

What one code earns (SHERLOCK -xbi, saved = direct uses x (len-1)):

```
codes      count   saved B    avg / code   avg len   weakest
--------   -----   --------   ----------   -------   -------------------
dict         127    1048663         8257       2.4   0, 0, 0, 0, 2, 4 ..
pairs         85     759094         8930       3.1   2280, 2416, 2724 ..
```

- weakest pair still saves 2,280 B; 28 dict codes save less (11 of
  them < 100 B: mid-word suffixes like "mn"), only 3 of the 28 are
  atoms of a pair
- so the dict should shrink in CODES, not bytes: ~25 dead codes as
  pairs ~ 35 KB, ~1 point (49.6% -> ~48.6%, estimate)
- but dict codes are positional (code = offset): every dict byte is
  a code, useful start or not, and the weak ones sit mid-word.
  Cutting the tail (dict < 128) drops whole words with them.
- why pairs beat spelling the same strings into the dict: a 6 char
  string costs 6 dict bytes = 6 codes (2 useful starts maybe); as a
  pair it costs 1 code + 2 table bytes. FSST, like pairs, spends one
  code per useful string.

Next: indexed dict. A code table maps dict code -> offset, so only
useful starts get a code; dict bytes can grow past 127. Cost 1 B of
header per dict code, one more lookup per dict code on the 6502.
Frees the dead codes for pairs.

Decoding: the two levels (pairs of dict tokens) cost nothing on the
host: the decoder expands all 256 codes once into flat strings, then
it's one lookup + one 16 B copy per code, like FSST. Only a 6502
decoder that expands pairs recursively would pay for it.

Data sets (tables are named by what they measure on):

```
name         bytes      what
----------   --------   ------------------------------------------------
SHERLOCK     3544339    PageData/sherlock-all.txt (symlink to
                        ../../simple6502js/65lisp/Play), tab separated,
                        no newlines
SLICE300K     300000    PageData/slice300k.txt: first 300,000 B of
                        SHERLOCK (made by gen-mix.py, not checked in)
MIX            26667    PageData/mix.txt: words + NUL CR/LF tabs ctrl
                        UTF-8 (PageData/gen-mix.py, fixed seed)
MIX6K           6000    PageData/mix6k.txt: first 6,000 B of MIX
DBTEXT       23 files   PageData/dbtext (symlink to ../../fsst/paper/
                        dbtext): FSST's corpus
FSST-PAPER   -          FSST paper Table 1 (their 8 MB dbtext sets)
CMC          5 files    PageData/cmc-*.txt: string columns of
                        PageData/CityMaxCapita_1.csv (made by
                        gen-columns.py, not checked in)
```

## FastLanes

Overview from the local artifacts (../fastlanes-vldb2025,
../FastLanes_Data, ../fastlanes_compression.ratio.txt) and what I
recall of the papers; (memory) = from recall, not checked against
the source.

### Layout: decoding 100+ billion integers/s (VLDB 2023, memory)

- 1024-value vectors
- values stored in an interleaved ("transposed") order, so a plain
  scalar loop over a 1024-bit "virtual register" (e.g. 16 x 64-bit
  lanes) auto-vectorizes for SSE, AVX2, AVX-512, NEON: no
  intrinsics, the same file is fast on any SIMD width
- delta normally is a serial chain; the transposed order splits it
  into independent lanes, so delta decodes in parallel too
- fused kernels, e.g. FFOR = unpack bits + add base in one pass

### Integer encodings

- bit-packing: each value in b bits
- FOR / FFOR (frame of reference): subtract the vector minimum,
  then bit-pack (150,240 with base 150,000 -> 240, 8 bits)
- delta: differences of neighbours (sorted ids, timestamps), then
  FFOR the deltas
- dictionary: distinct values once + a small index per row
- RLE: run values in a small dictionary, run boundaries as
  positions (increasing, so delta + FFOR); decode expands runs to
  an index vector, then a dictionary lookup: no branchy "repeat n"
  (memory)
- patches: outliers stored apart, so they don't widen the vector
- constant / frequency: one value, or one dominant value + exceptions
- cast: the narrowest int type that fits
- ALP (floats, SIGMOD 2024, memory): decimals like 12.34 become ints
  (x100), then FFOR + patches; ALP-RD for "real doubles"
- FSST for strings (see above)

### File format: expressions (VLDB 2025)

Encodings are chained per column (DICT -> FFOR; the artifacts name
e.g. EXP_DICT_I32_FFOR_U16), the chain picked by sampling. Some go
across columns: Equality (= another column), One-to-One Map, Cross
RLE.

What each one is worth (paper_result/expression_analyze/
expression_table.tex: file size / decode time gained by having it):

```
expression       file size   decode time
Dictionary        +42.4%       +44.2%
DELTA              +5.9%        -1.9%
Equality           +4.7%        +2.7%
ALP                +4.4%        -7.3%
FSST               +3.9%        +3.8%
Patch              +2.5%        -7.1%
FFOR               +1.3%        +4.5%
One-to-One Map     +1.2%        +9.5%
FSST12             +0.8%        +2.6%
Cast               +0.8%       +10.2%
RLE                +0.7%        +6.7%
CROSS RLE          +0.7%       +16.3%
ALP RD             +0.6%        -2.3%
Frequency          +0.1%        +2.1%
Constant           +0.0%        +2.9%
```

- dictionary encoding is by far the biggest win (as on CMC, where
  the value-dict ref beats every string method on low-cardinality
  columns)

Their ratios on our tables (../fastlanes_compression.ratio.txt,
output as % of input):

```
table           FastLanes   BtrBlocks   DuckDB
USCensus           5.2%        5.5%      13.0%
CityMaxCapita     34.3%       39.6%      47.4%
```

### Granularity: who chooses what (memory)

- the encoding chain: per column per row group (a big block of rows,
  I recall 64 vectors x 1024 = 65,536), picked by trying candidate
  chains on a sample of it (bench_sample_size measures that)
- the parameters (bit width, FOR base, delta start): per 1024-value
  vector, so a column that changes halfway still gets tight widths
- not one choice per column for the whole file: data drifts

For us: format per column per block (256 / 1024 rows), width and
base per block; a type byte, a width byte, a base per block.

### Patches without testing every value

FastLanes / ALP (and PFOR before them): the main loop never tests:

1. decode the whole block at the narrow width as if there were no
   outliers; outlier slots hold a filler
2. a short second pass: a list of (position, value) overwrites them,
   a scatter loop, no branches in the hot path

Cost ~1 B position + the value per exception (1 B is enough within
a 256-row block). On a 6502:

```
patch:  ldy pos,x     ; row within the block
        lda val,x
        sta out,y     ; overwrite the filler
        dex
        bpl patch
```

Bitmap instead (a bit per value)? N/8 B per block whatever the count
(32 B for 256 rows) vs 1 B per exception: the position list wins
below 32 per 256 rows; above that the encoder should pick a wider
width instead. A bitmap is the natural form for null / not-null:
nulls are not outliers (USCensus is full of them).

### 6502 bitpacking / vector ops

Pack narrow columns several values per byte: 8 x 1 bit, 4 x 2 bits,
2 x 4 bits (no odd widths: those cost shifts across bytes).

Compare all fields of a byte with one value at once (SWAR):

- 8 x 1: trivial, byte != 0 (or == 0xff)
- 4 x 2, value v (0..3):

```
x = b ^ (v * 0x55)          ; a matching field becomes 00
y = (x | x >> 1) & 0x55     ; one bit per field: 0 = that field matched
match = (y != 0x55)
```

- 2 x 4: y = (x | x>>1 | x>>2 | x>>3) & 0x11, match = (y != 0x11)

On the 6502 the shifts are the cost; a 256 B table per width removes
them (~12 cycles per 4 values):

```
        lda packed,y
        eor #pattern      ; v repeated in every field
        tax
        lda anyzero2,x    ; table: does any 2-bit field = 0?
        bne match
```

- worth it where columns really are that narrow: USCensus is full of
  2..8-value columns

Tags (field ids for sparse, protobuf-like records with fixed field
order), two options:

- OAQ: 0..127 one byte, more as OAQ
- Jonas: 0..239 one byte; 240..255 = 0xf0 | hi nibble + a low byte:
  a 12-bit tag (up to 4095) in 2 bytes. 240 one-byte tags beat
  OAQ's 128; maybe mix, or not.

### CityMaxCapita column report

PageData/CityMaxCapita_1.fastlane.txt (PageData/fastlane-report.py
TABLEDIR OUT): not FastLanes itself (its library isn't cloned here,
and I know of no FastLanes pretty printer). Per column: nulls,
distinct, runs, range bits, DuckDB's choice, every candidate
encoding's size, the FastLanes-like (bit-packed) and the 6502 (byte
aligned) pick. CityMaxCapita has 31 columns (the 519 columns full of
nulls are USCensus).

- byte alignment costs little: est. 8.20 MB bit-packed vs 8.35 MB
  byte aligned (34.1% / 34.7% of the 24.0 MB CSV). FastLanes' real
  file: 8.94 MB (the estimates skip per-vector headers, and pzbpe is
  stronger than FSST on text)
- two text columns are over half of it: Tweet Text 3.15 MB, User Bio
  1.46 MB; all int and double columns together ~1.9 MB
- low-cardinality strings vanish with RLE (the table is grouped):
  Keyword 623 B, Language 861 B, Twitter Client 13 KB (of 1.2 MB),
  Region 8 KB; DuckDB uses Dictionary there
- medium cardinality: dict, then pzbpe on the dict (City,
  State/Country, Usernames): DuckDB's Dictionary+FSST setup
- ints: FOR + OAQ (byte aligned) beats bit-packed FOR on Favorites,
  Followers, FF Ratio: mostly small values, a few large ones
- doubles / decimals (dates, Lat/Long, LPF) are the weak spot for
  byte alignment: 393 KB vs 352 KB; ALP and odd widths matter there
- nulls: First Link, the domains 85% null, Lat/Long 52%. The report
  takes the cheaper of a bitmap (rows/8) and positions (1 B per null
  + 1 B per 256-row block): City/Admin's 2 nulls cost ~260 B, not an
  8 KB bitmap (its column 8257 -> 323 B)

Null bitmap or positions: a bitmap costs 1 bit per row whatever the
count; positions cost 1-2 B per null. Bitmap wins above 1 null per
8 rows (1 B positions) or per 16 (2 B); below that, positions.

DuckDB's dictionary vectorizes (all indices of a vector decoded
together); we stay serial on the 6502, one value at a time. That's
fine there, but it is why fixed-width indices matter for them.

Ideas (Jonas):

- intermingle narrow columns: pack several bit-packed columns of a
  row into one byte (e.g. 4 x 2-bit columns). Equality filters on
  any of them is one AND + compare: (b & mask) == (value << shift),
  several columns at once. I know of no FastLanes doing this: its
  vectors are per column; cross-column encodings (Equality,
  One-to-One Map, Cross RLE) relate columns but don't interleave
  their bits.
- dictionary RLE: some dict codes mean "value, repeated n times",
  with the count baked into the code (or a postfix count byte):
  runs cost one code, no separate RLE stream
- decimals in a fixed short format (e.g. 12.34, lat/long digits):
  BCD, 2 digits per byte, no shifts beyond nibbles; values that
  don't fit the mold go to a patch list (index + value). If math is
  done on them, binary may win instead.

### What carries over to pagez and the 6502

- dictionary + narrow indices first: for low-cardinality columns
  worth far more than any string trick; <= 1 B index per row
- FOR / delta: one subtract / add per value, cheap on a 6502; odd
  bit widths cost shifts, so byte or nibble widths are the 8-bit
  compromise
- patches and frequency: keep the common case narrow
- the transposed SIMD layout doesn't apply (no SIMD), the "fuse the
  steps into one pass" idea does

To check in the FastLanes source (cloned by ../fastlanes-vldb2025 on
setup): exact row-group size, whether every chain is chosen per row
group.

## History: where pagez stood at the start (2026-12-14)

SHERLOCK: pagez.pl at 54.2%: byte-aligned tokens, 186 B header,
tiny 6502 decoder. Reference points on the same file:

```
method                                   size    ratio
--------------------------------------   ------  -----
order-2 entropy (theoretical floor)               34.0%
order-1 entropy (theoretical floor)               43.0%
bzip2 -9                                 935351  26.3%
xz -9                                    986428  27.8%
zstd -19                                 992571  28.0%
gzip -9                                 1311216  36.9%
lz4 -9                                  1500121  42.3%
pagez.pl (186 B header, byte tokens)    1921745  54.2%
order-0 entropy (ideal Huffman/arith)             54.9%
7-bit packing                                     87.5%
```

- pagez beats ideal order-0 Huffman on the raw text, with whole
  bytes and no bit decoding.
- gzip/lz4 use 32-64 KB windows and bit decoding: not comparable.
- small-dictionary 8-bit text schemes usually land at 55-65%.
- input: 105 distinct bytes, 12 printable never used
  (# $ + = @ \ ^ _ { | } ~), 13 more used < 50 times.

FSST (Boncz, Neumann, Leis, PVLDB 13, 2020), Table 1, on their own
"dbtext" corpus (each set an 8 MB file), not on sherlock. Symbol
table: up to 255 symbols of 1..8 bytes (max 8*255+255 B, "typically
a few hundred bytes"). FSST-PAPER, ratio = 1 / compression factor:

```
FSST data set                    avg len   LZ4     FSST    FSST ratio
------------------------------   -------   -----   -----   ----------
wikipedia (German prose)             130   1.45x   1.82x        54.9%
faust (German verse)                  24   1.48x   1.86x        53.8%
hamlet (English, <LINE> tags)         30   2.13x   2.42x        41.3%
wiki (English titles)                 23   1.31x   1.65x        60.6%
average, 23 sets                       -   1.70x   2.28x        43.9%
```

- no plain English prose set: hamlet is the closest, and its
  repeated <LINE> tags help it a lot.
- pagez on sherlock: 54.2% (186 B header), --reclaim 51.2% on the
  300 KB slice (257 B header).

### FSST vs pagez, measured (2026-12-14)

FSST built from ../fsst (github.com/cwida/fsst), its fsst utility
(16 KB sample per block, table stored per block). dbtext files from
../fsst/paper/dbtext (smaller than the paper's 8 MB). SHERLOCK +
DBTEXT, sizes include headers/tables, all round-trip checked:

```
file                 bytes   fsst            pagez.x         pagez.x --reclaim
----------------   -------   -------------   -------------   -----------------
sherlock-all.txt   3544339   50.2%   0.13s   54.1%   5.95s   51.0%   36.4s
hex                 893322   54.2%   0.06s   63.0%   5.64s   59.3%   21.3s
yago               1926988   64.3%   0.08s   67.0%   5.71s   64.7%   20.1s
email              2217251   49.2%   0.07s   51.1%   3.51s   48.9%   19.0s
wiki               2342244   63.4%   0.08s   71.5%   3.38s   68.8%   24.2s
uuid               3700000   43.1%   0.08s   56.6%   2.19s   52.3%   42.6s
urls2              1671154   49.7%   0.07s   56.2%   1.46s   53.8%   17.1s
urls               6327875   42.9%   0.11s   44.6%   4.50s   41.7%   66.8s
firstname           437523   53.7%   0.06s   58.0%   4.89s   55.7%   11.9s
lastname           2488607   55.3%   0.08s   60.3%   5.81s   57.5%   26.7s
city                133839   51.3%   0.05s   56.6%   3.87s   53.4%    5.9s
credentials         154265   47.5%   0.05s   50.4%   4.03s   47.8%    6.0s
street              138155   46.0%   0.06s   48.0%   2.92s   45.7%    4.3s
movies             2123578   62.7%   0.08s   65.1%   5.88s   63.0%   24.8s
faust               321380   55.3%   0.06s   60.8%   4.44s   59.3%    6.7s
hamlet              279663   44.4%   0.06s   43.9%   2.44s   41.6%    4.4s
chinese             763287   59.6%   0.06s  131.0%   0.34s  130.9%    0.6s
japanese            208425   50.2%   0.05s  131.5%   0.12s  131.5%    0.1s
wikipedia          2862830   55.1%   0.08s   59.6%   5.74s   57.3%   26.9s
genome             1000000   34.8%   0.06s   44.8%   1.46s   40.1%   26.8s
location           2713714   37.0%   0.07s   50.4%   2.21s   44.5%   89.2s
c_name             1900000   24.6%   0.09s   25.3%   1.28s   22.7%   26.1s
l_comment          2745949   36.6%   0.10s   44.4%   3.43s   39.3%   56.9s
ps_comment         2491298   29.8%   0.11s   41.4%   2.92s   35.9%   50.1s
```

- sherlock-all, whole file, --reclaim: 51.0% (first full-file run;
  the 300 KB slice gave 51.2%). FSST: 50.2%.
- pagez --reclaim wins: hamlet, email, street, c_name.
  About even: credentials, yago, movies.
- FSST wins big on hex, uuid, genome, location, ps_comment, wiki:
  few distinct chars carry everything (digits, hex, acgt), and FSST
  gives all of its 255 codes to symbols, single chars included.
- chinese/japanese: 131%, pagez ESCs every UTF-8 char (2-4 B + ESC);
  pagez has no tokens for bytes >= 0x80.
- FSST's table (up to 255 symbols x 8 B, per block) is in its size;
  pagez: 186 / 257 B. FSST trains in ms, pagez in seconds.

### FSST's table build (libfsst.cpp, buildSymbolTable)

Bottom-up, whole table rebuilt every round, 5 rounds:

- sample: 16 KB (FSST_SAMPLETARGET); the rounds use a growing part
  of it: 8, 38, 68, 98, 128 /128
- round: compress the sample greedily (longest match) with the
  current table, and count:
  - count1[sym]: each symbol used, plus its first byte alone
  - count2[sym1][sym2]: each adjacent symbol pair, plus sym1 + the
    next single byte
- candidates: every symbol (gain = count * len, single bytes * 8),
  and every pair concatenated, cut at 8 bytes (gain = count2 * len);
  the same string from different pairs adds up; count < 5 dropped
- new table = top 255 by gain (priority queue)
- keep the table whose round compressed the sample best, rebuild it
  once more from its counts, renumber the codes
- escape: code 255 + raw byte (2 B); one rare byte is the terminator

So: pair counts over a growing "alphabet" of symbols, longer grams
come from concatenating pairs, round after round. Simple and fast:
no trial evaluation per candidate.

Differences to pagez:

- FSST: all 255 codes are symbols; a literal costs 2 B unless its
  byte earns a code. pagez: 0x00..0x7F literals reserved, 127 dict
  starts, 29 / 64 pair slots.
- FSST: symbols are separate strings (8 B max, 9 B per table entry).
  pagez: overlapping dict (128 B holds many tokens via suffixes),
  pairs cost 2 B each.
- FSST: gain = count * len (bytes covered). pagez training: (len-1)
  * count (bytes saved), then real trials.
- FSST rebuilds the whole table per round; pagez adds one entry at a
  time (greedy, tie-sensitive).

### pagez.c (C twin of pagez.pl)

./pzparity FILE [flags]: both encode, outputs compared, both decode.
SLICE300K, all modes byte-identical:

```
mode                  total B   ratio   C        perl
-------------------   -------   -----   ------   -------
default                161107   53.7%    4.4s     114s
--greedy               161513   53.8%    4.3s     111s
--squeeze              160360   53.5%    6.1s     219s
--squeeze --swap       160295   53.4%   12.0s     604s
--reclaim              153532   51.2%    7.6s     331s
--sample=16k --nonl    162639   54.2%    1.4s      36s
```

- pagez.x FILE mmaps the input; the decoder makes all 256 code
  expansions once, then copies 8 B blind per code (dict entries are
  <= 7 B in practice): sherlock decodes in 0.02 s, like fsst -d.

SHERLOCK decode speed, user CPU, 3 runs (hamlet is
too small: 0.05 s each, mostly process start):

```
decoder                    user CPU     ~speed
------------------------   ----------   ---------
fsst -d                    0.02-0.03s   ~120 MB/s+ (I/O bound)
pagez.x, naive (first port)  0.17-0.22s   ~17 MB/s
pagez.x, table + 8 B copy    0.01-0.02s   like fsst -d
pagez.x encode             6.46s
```

- naive port: getchar per byte, expand_atom per code. Now: 256 code
  expansions made once, mmap'ed input, 8 B blind copy per code.

Decode throughput: small files only time process start, so SHERLOCK
x20 (70.9 MB; pagez -xbi 35.2 MB = header + payload x20, fsst 35.8
MB), output to /dev/null, 3 runs each, all alike:

```
SHERLOCK x20, 70.9 MB out    real     user    sys     CPU total
fsst -d                      0.12 s   0.14 s  0.07 s  ~0.21 s  (2 threads, I/O overlapped)
pagez.x, 8 B chunk loop      0.27 s   0.22 s  0.05 s  ~0.27 s
pagez.x, flat 16 B table     0.19 s   0.18 s  0.01 s  ~0.19 s  (1 thread)
```

- flat table: 256 x 16 B, one unconditional 16 B copy per code
  (slow path for longer), decode into 1 MB, flushed when full
- CPU: pagez now = fsst. fsst's wall time lead is its double
  buffered I/O threads (read / decode / write overlap).
- the 6502 decoder is the real target anyway: per code one table
  lookup, copy up to 12 (dict) or 24 (pair) bytes.

## Experiments

```
date        experiment                              SHERLOCK         SLICE300K        notes
----------  --------------------------------------  ---------------  ---------------  --------------------------------
2026-12-14  greedy dict + counted bigrams (d46a4fb) 1921745  54.2%   -                baseline
2026-12-14  0x01..0x1D as more dict (Jonas)         worse            -                losing bigrams costs more
2026-12-14  blind bigrams first (Jonas)             worse            -                breaks dict suffixes
2026-12-14  optimal parse (DP), dict stage only     1921745  54.2%   -                0 gain: dict is suffix-closed,
                                                                                      greedy is already optimal
2026-12-14  DP on final stage (ca91375, default)    1920754  54.2%   165530  55.2%    -991 B; tokens + bigram strings
2026-12-14  DP-aware bigrams, 64 KB sample          1913889  54.0%   -                -7856 B vs baseline; replaced
                                                                                      by --squeeze
2026-12-14  --squeeze: DP-aware bigrams, whole      not run yet      162314  54.1%    -3216 B vs default; +117 s
            file, incremental trials (b9561ee)                                        (est. 20-25 min on full file)
2026-12-14  --squeeze --swap                        not run yet      162237  54.1%    swap: -77 B more for +218 s
2026-12-14  --reclaim: 128 B dict, codes 0x01..'@'   not run yet      155019  51.7%    -7295 B vs --squeeze; 58 codes
            as pair slots by rarity, 257 B header                                     taken, stop at '?' (267 uses); +227 s
2026-12-14  --reclaim + 12 unused codes above '@'   -                152507  50.8%    -2512 B (incl. +24 B table);
            (scratch only, would need sparse table)                                   70 codes taken, ~210 B each
```

- incremental trial: a bigram change only matters where its string
  occurs; redo the DP backwards from each match until the cost diff
  is constant for 24 positions (longest bigram), then everything
  left of that is shifted by the same diff. Exact, checked against
  the final full DP.
- --squeeze picks longer pairs (", and " "was " "e of ") that pair
  counting misses; gain is not count (" in ": 53 uses, saves 90 B).

## Payload byte stats (printed by pagez.pl since b9561ee)

SHERLOCK, DP-aware bigram run, payload 1,913,703 B:

```
payload byte stats                    bits/B   payload B   of payload   of orig
-----------------------------------   ------   ---------   ----------   -------
as is (1 byte = 1 token)               8.000     1913703       100%      54.0%
order-0 entropy (ideal)                7.077     1692936      88.5%      47.8%
real Huffman (code lengths 5..21)      7.112     1701172      88.9%      48.0%
order-1 entropy (prev byte context)    4.920     1176843      61.5%      33.2%
```

- Huffman on top: ~6 points, but loses byte alignment, 6502 gets a
  bit reader. Kept in mind, not planned.
- 22 byte codes unused in the payload (41 on the 300 KB slice, 15 of
  them dict offsets into the middle of words). NL occurs once: it is
  nearly always absorbed by tokens and bigrams.

## Next

- a few more experiments in perl, then rewrite pagez in C (the DP
  loops are per-byte perl, C should make --squeeze and --sample=all
  minutes instead of tens of minutes).

### Reclaim chars (the plan)

All tables fit in 256 bytes, for the 6502:

- 128 B dict data, tokens 0x80..0xFE; 0xFF stays ESC (it would
  point at the last dict byte = one char, useless as a token, but
  that byte still ends a word starting earlier)
- 128 B pair table for codes 0x01..'@' (0x40): 64 slots, index =
  code - 1, 2 bytes each
- 0x00 stays as is
- slot first byte 0: the code is just itself (literal char)
- else: bigram, expand both bytes
- slots go to the codes least frequent in the whole file, the rare
  ones get ESC'd; stop when the next code's bigram no longer saves
  more than ESC'ing that code costs
- CR and NL need no special mapping any more: they are just codes in
  the range, literal or reclaimed by frequency
- codes above '@' stay literal: using them too would make a sparse
  table, little gain on 6502

### Remap format (--remap, -xdict, -xbi, -x), 2026-12-14

Header 0x02 X L, dict 128+X B, table 2*(L-X) B:

- 0x80..0xFE dict offsets 0..126, 0x01..X offsets 128..127+X
  (offset 127 has no code), 0xFF ESC
- X+1..L table slots: (0, c) outputs c, else a pair of atoms
- 0x00 and L+1..0x7F literal
- chars of 0x01..L keep a slot anywhere (remap) or get ESC'd

Flags:

- --remap: X = 0, L = '@' (page: 259 B header)
- -xdict=N: X = N; -xdict: try N = 0, 8, 16 .. L, keep the smallest
- -xbi: L = 0x7F (all low codes are slots, table 254 B)
- -x / -x=N: both

MIX (26,667 B synthetic), pagez.pl = pagez.x.
ratio = total B / input B (output size as % of the input):

```
mode           X    L     input B   hdr B   payload B   total B   ratio
------------   --   ----  -------   -----   ---------   -------   -----
input           -   -       26667       -          -     26667   100.0%
default (start) -   0x1D    26667     186      11997     12183    45.7%
--reclaim       -   0x40    26667     257       8790      9047    33.9%
--remap         0   0x40    26667     259       8790      9049    33.9%
-xdict=16      16   0x40    26667     243       9796     10039    37.6%
-xdict=40      40   0x40    26667     219      10820     11039    41.4%
-xbi            0   0x7F    26667     385       8645      9030    33.9%
-x=24          24   0x7F    26667     361       9419      9780    36.7%
```

- --remap X=0 has exactly --reclaim's payload: remap only moves
  chars, it pays when codes are reserved (X > 0, or -xbi)
- parity: all 7 modes above + the -xdict search byte-identical

SHERLOCK + DBTEXT, ratio = output / input, headers included; X =
what the -xdict / -x search picked:

```
file                 bytes   fsst    reclaim  remap   -xbi    -xdict (X)   -x (X)
----------------   -------   -----   -------  -----   -----   ----------   ----------
hamlet              279663   44.4%   41.6%    41.6%   40.4%   41.6% (0)    40.4% (0)
city                133839   51.3%   53.4%    53.4%   50.8%   53.4% (0)    50.8% (0)
street              138155   46.0%   45.7%    45.7%   43.1%   45.7% (0)    43.1% (0)
credentials         154265   47.5%   47.8%    47.8%   45.4%   47.8% (0)    45.4% (0)
faust               321380   55.3%   59.3%    59.3%   58.4%   59.3% (0)    58.4% (0)
firstname           437523   53.7%   55.7%    55.7%   53.9%   55.7% (0)    53.9% (0)
hex                 893322   54.2%   59.3%    59.3%   53.8%   59.3% (0)    53.8% (0)
genome             1000000   34.8%   40.1%    40.1%   35.3%   40.1% (0)    35.3% (0)
email              2217251   49.2%   48.9%    48.9%   46.4%   48.9% (0)    46.4% (0)
wikipedia          2862830   55.1%   57.3%    57.3%   56.2%   57.3% (0)    56.2% (0)
sherlock-all.txt   3544339   50.2%   51.0%    51.0%   49.6%   51.0% (0)    49.6% (0)
uuid               3700000   43.1%   52.3%    52.3%   44.9%   52.3% (0)    44.9% (0)
l_comment          2745949   36.6%   39.3%    39.3%   36.3%   39.3% (0)    36.3% (0)
c_name             1900000   24.6%   22.7%    22.7%   18.9%   22.7% (0)    18.9% (0)
```

- -xbi (all low codes 0x01..0x7F are slots, 385 B header) beats
  FSST on 9 of 14: SHERLOCK 49.6% vs 50.2%, hamlet, city, street,
  credentials, hex, email, l_comment, c_name (18.9% vs 24.6%)
- close: firstname (+0.2), genome (+0.5); FSST wins: faust (+3.1),
  wikipedia (+1.1), uuid (+1.8)
- X (extra dict bytes) is 0 everywhere: at the margin a code is
  worth more as a pair than as one more dict byte. Mechanism works
  (hamlet: X=8 uses 3 ext tokens, X=32 uses 12), it just loses:

```
hamlet, -xdict=X   dict B   ext tokens used   pairs   total B   ratio
----------------   ------   ---------------   -----   -------   -----
X = 0                 128                 0      52    116501   41.7%
X = 8                 136                 3      44    117955   42.2%
X = 16                144                 6      36    119718   42.8%
X = 32                160                12      21    124290   44.4%
```

### Real columns: CMC (CityMaxCapita), 2026-12-14

DBTEXT is deduplicated: all columns but faust/hamlet have ~100%
distinct values (FSST is meant for a dictionary's unique strings).
So it never tests "repeated values become tokens". CMC does:
PageData/gen-columns.py cuts string columns out of
PageData/CityMaxCapita_1.csv (65,536 rows, one value per line).

CMC, ratio = output / input, headers included. value-dict ref =
plain dictionary encoding of the column: each distinct value stored
once (raw + terminator), plus each row's value index at the ideal
order-0 entropy (perfect Huffman over value counts, row order
ignored). A reference, not a lower bound:

```
CMC column       bytes  distinct  fsst           --reclaim      -xbi           value-dict ref
cmc-region      590268        6   15.5%  0.05s    5.0%   1.0s    5.0%   1.0s    2.7%
cmc-state       201674       51   26.4%  0.05s   19.0%   2.5s   19.0%   2.3s   19.6%
cmc-source     1214046       46   27.5%  0.05s    5.7%  26.3s    5.7%  25.0s    1.2%
cmc-place       945793     5752   51.5%  0.09s   49.1%  10.8s   47.4%  11.2s   17.5%
cmc-name        800810    28331   58.7%  0.09s   57.8%  13.4s   56.7%  16.7s   63.4%
```

- value-dict wins on region, source, place: bits vs bytes. An index
  costs ~1.8 bits/row (source) or ~10 bits (place, 5752 values);
  pagez spends >= 1 byte per code, several codes per place value.
  FSST loses there too: its paper dictionary-encodes first, then
  compresses the unique strings. pagez is that second step.
- pagez wins on state, name: the ref stores distinct values raw
  (28,331 names), pagez compresses inside them; it also gets row
  order (partly the row-crossing effect below).
- whole values do become single codes: cmc-source is 1.06 B/row,
  " for iPhone\n"-like pairs; cmc-region 0.45 B/row
- tokens cross row ends ("east\nso", "d\nTwitt"), so a row can't
  be decoded alone. The fsst utility does the same: it compresses
  ~4 MB blocks as one stream ("apples-to-apples with lz4", fsst.cpp),
  not each value. So these comparisons are fair: both block mode.
- per value (random access): to do, --rows: the delimiter (\n, or
  \0) only as the LAST char of a token or pair, every row starts on
  a code boundary; FSST then needs its per-string API to compare.
- FSST's symbols are <= 8 B: a 19 B value takes >= 3 codes.

CMC decode (the times above are encode = training), 10 runs avg:

```
CMC column      bytes   fsst-dec   pagez-dec   process start only
cmc-region     590268     0.058s      0.022s       0.025s
cmc-state      201674     0.052s      0.023s       0.025s
cmc-source    1214046     0.038s      0.014s       0.015s
cmc-place      945793     0.039s      0.016s       0.013s
cmc-name       800810     0.038s      0.015s       0.015s
```

- pagez.x decode = process start: the decode itself is noise here.

### Next: FSST-style training, but backwards (Jonas)

FSST counts token+token and token+next byte (libfsst.cpp,
compressCount): symbols grow to the right. For FSST direction does
not matter, its symbols are separate strings.

For a suffix dict it does: grow backwards (letter + token).

- prepend: "ing" -> "sting" costs 2 B, and "ing", "ng", "ting" stay
  tokens (suffixes of the new entry): closure for free
- append: "ing" -> "ings" moves the end mark: token "ing" now reads
  "ings", "ing" is gone

Plan: per round, greedy-parse the sample, count:

- byte before a token: "prepend c to entry e" (1 dict byte)
- token + token: pair candidates (as FSST's count2)

rebuild from the best few, a few rounds, no trial per candidate:
training in ms instead of seconds.

### Next: remapped literals (Jonas)

- table entry first byte 0: second byte is the char it outputs
  (today: the code itself)
- so a char of 0x01..'@' that stays literal can sit in any slot,
  not only its own code
- the slots can be laid out freely: e.g. dict offset codes 0x01..k
  contiguous (floating line), literals and pairs in the rest, no
  matter which chars are rare

# ordering (can only use shared prefix)

(2026-12-28.) Can < be done on the codes, without decoding? = can
(a deterministic encoding of each value on its own: equal strings,
equal codes; not if pairs span the values' separators). < is harder.

## The counter example

Codes ordered by what they expand to (a < ab < b < c), greedy
longest match (FSST):

```
string   codes      codes compare          strings compare
------   --------   --------------------   ---------------
"ab"     [ab]
"ac"     [a][c]     [a] < [ab]: ac < ab    "ab" < "ac"   wrong
"aa"     [a][a]     [a] < [ab]: aa < ab    "aa" < "ab"   right
```

[a] stands for every "a.." not followed by b: some below "ab" (aa),
some above (ac). No place for its code is right for both: what
starts with [a] isn't an interval, "ab.." is cut out of its middle.

## All prefixes in the dict: not enough alone, but one byte decides

{a, b, c, ab} is prefix closed, and the counter example still
holds: prefix closure doesn't make the codes' order the strings'.
What it does give (with greedy longest match):

- the shared prefix: equal codes, equal bytes; skip them
- at the first differing codes c1, c2 (ranked by expansion):
  - neither's expansion a prefix of the other's: rank(c1) vs
    rank(c2) decides, no decoding
  - exp(c1) a prefix of exp(c2) (the [a] vs [ab] case): the next
    byte of string 1 (its next code's first byte; none: string 1 is
    shorter, it's less) vs exp(c2)[len(c1)]. They differ for sure:
    were they equal, exp(c2)'s first len(c1) + 1 bytes would be a
    symbol too (prefix closed), longer than c1, and greedy would
    have taken it. One byte look, never a decode loop
- without prefix closure (FSST: "abx" in, "ab" not; "aby" is
  [a][by]) that byte can be equal: decode on, byte by byte, till
  they differ. Still right, only slower
- not greedy (pagez's DP parse, pzbpe's merge order): the same
  strings' shared prefix can get different codes (the parse looks
  ahead); the first difference comes earlier, the bytes from there
  decide (the general fallback)

The prefix case is a range test: sorted by expansion, all the codes
that start with exp(c1) come right after c1. A table end[c] (1 B a
code): exp(c1) is a prefix of exp(c2) iff rank(c1) < rank(c2) <=
end[c1].

## Ours: the suffix dict is the mirror, pzbpe is neither

- the suffix dict (a token reads from its offset to the end mark):
  all suffixes of an entry are tokens, "closure for free" (see "FSST-
  style training, but backwards"). That's suffix closed: the mirror,
  good for compares from the right (ends with, LIKE '%ing'), not <
- pzbpe's pairs: exp(X) is a prefix of pair (X, Y): a chain of some
  prefixes ("abcd" = ab + cd: "a" "ab" in, "abc" not): not closed
- not ordered: the dict codes are offsets in the dict string, the
  pairs in merge order. rank[c] (1 B a code, a permutation) fixes it

## Greedy isn't needed: the intervals are enough (Jonas)

Greedy longest match exhausts the dict fast; we want an entry in it
only while it's not very common. So no greedy: the codes as
intervals (rank[c], and end[c] for the prefix range) and decoding on
in the prefix case is enough, with any parse. Greedy + prefix closed
only buys "one byte decides".

## The suffix dict: where the codes alone break

The dict entry "sing|": tokens sing, ing, ng, g; letters literal.
Codes ranked by expansion:

```
string   codes          rank compare               strings      result
------   ------------   ------------------------   ----------   ------
"sing"   [sing]
"sit"    [s][i][t]      [s] < [sing]: sit < sing   sing < sit   wrong
"sin"    [s][i][n]      [s] < [sing]: sin < sing   sin < sing   right
```

- a code's expansion a prefix of another's: all over a suffix dict:
  a literal letter vs every token starting with it ([s] vs [sing]),
  a pair (X, Y) vs its X
- end[] sees it: [sing] is in [s]'s range. Decode on: "sit" i = i,
  then t > n: sing < sit
- more than one byte: si, sin aren't tokens (the parse couldn't take
  them). At most len(exp(c2)) - len(exp(c1)) bytes, then on as a
  byte compare till they differ

So the suffix dict does < too: skip the equal codes, rank, decode a
few bytes in a prefix range. Its compact 6502 layout (the tokens run
into each other) stays. Cost: rank[] and end[] in the header, 2 B a
code (the prefix trie below: a parent byte, 1 B).

## A prefix dict: closed and ordered for free

Read the dict the other way: a token is from its word's start mark
up to its offset (not from it to the end mark):
- "sting" gives s, st, sti, stin, sting: prefix closed for free; 1
  dict byte = 1 code, as now
- growing is appending: "ing" -> "ings" costs 1 B and "ing" stays
  (the mirror of the suffix dict's prepend)
- shared prefixes once: lay it out as a trie, one byte a node, in
  preorder with sorted children. Preorder of a sorted trie IS the
  strings' order: code = rank, no rank table; a node's subtree (all
  that start with it) is the range code .. end[code]
- the cost: decode walks up to the root, a parent byte a code (1 B
  a code of header, as LZW's dictionary). The host flattens the 256
  codes once (as pagez.x does); the 6502 copies backwards

Then < on the codes: skip the equal ones, compare the first
different pair: by number, or (in its range) by one byte. A where's
name < 'm' or a sort by a string column without decoding.

To do: measure what a prefix trie dict gives vs the suffix dict
(pagez -xbi, SHERLOCK and the CMC columns): the ratio, the header
(a parent byte a code).

--------------------

-- dictionary first 127 bytes + bigrams after (include dict entries)

54% on 3.2 MB of Sherlock Holmes with a 186-byte header already beats
Boncz's FSST (~50%–55% on English prose with a 2,048-byte table).

-- You thini\\\\f
two-stage idea—encoding the 29 low-control bigrams (0x01..0x1D)
first, and then letting the 127-byte high-bit dictionary pack
sequences of those bigram tokens—turns every dictionary byte into
2×–4× more text.

--------------------


Across all 32,768 rows of USCensus_1.csv (57.3 MB), your updated pagelanes.pl hits an rock-solid 10.10% (176.5 bytes/row)—beating DuckDB native (13.0%) with completely honest 2-bit state accounting ($bitmaps) and zero-subtraction integer ranges.
(One tiny accounting note before we stress-test it: in if ($c eq "") { $empty++; next; }, $empty skips adding to $oaq without being counted in $null or $up—merging $empty into $null or counting it keeps empty fields paid for too.)

The Worst Integer-Heavy Tables to Stress-Test pagelanes.pl

If you want to break your current row-delta scheme (up / zero / 1-byte / 2-byte) on integer-heavy tables (where strings aren't the bottleneck), test these three from the Public BI / FastLanes suite:

Table Name	FastLanes %	DuckDB %	Why It Will Stress-Test Your Row-Delta Scheme
CityMaxCapita	34.3%	47.4%	High-entropy 32-bit/64-bit population & financial integers that rarely repeat row-to-row (up ≈ 0) and overflow your 2-byte w28k range (< 61,184), forcing 5-byte integers on almost every column.
Redfin1	35.7%	55.3%	Real-estate listing IDs, zip codes, prices, and square footages—high-cardinality integers that jump erratically between rows (defeating up and +1 inc).
HashTags or Euro2016	17.5% / 39.8%	35.6% / 43.5%	Dense integer event/timestamp/ID counters where nearly every column changes every single row (up drops below w / 8, paying sparse index lists on top of multi-byte integers).


Where Your Current Scheme Will Lose Against FastLanes on Those Tables

When you run pagelanes.pl on CityMaxCapita or Redfin1, watch for two specific pain points:
1. No Frame-of-Reference (FOR) Base Offset: Numbers like 150,240 and 150,310 (e.g., zip codes, prices, or population counts) exceed 61,184, so your script charges 5 bytes each, whereas subtracting a per-column base (150,000) turns both into 1-byte deltas (240 and 310).
2. up Drops to Zero on Unsorted Tables: Unlike USCensus (which is sorted by household), unsorted tables change every column on every row—meaning up drops to ~0%, while a 16- or 32-row mini-block can still exploit vertical locality or per-column base offsets.
If you run pagelanes.pl on CityMaxCapita or Redfin1 (or check which integer-heavy CSVs you have locally), share the TOT OAQ line—we can see exactly where the bytes go and how to add a 1-byte base-offset (FOR) trick without hurting 6502 decoding speed!


       ===== TOT OAQ: 3410 rows=10 bytes/row=341.0  84.974% (/4013)



--- recusrive encoding


    Savings are modest: it was total 83% now --- =>   36  +36  +36 (row=36 102.9% all=36 102.9%) --- http://instagram.com/p/sQtGX3j199/^@
    --    2 =>    3   +2   +2 (row=38 102.7% all=38 102.7%) --- F^@
    --    6 =>    7   +6   +6 (row=44 102.3% all=44 102.3%) --- cuban^@
    --    3 =>    4   +2   +2 (row=46 100.0% all=46 100.0%) --- en^@
    --   14 =>   15   +8   +8 (row=54 90.0% all=54 90.0%) --- instagram.com^@
    --   14 =>   15   +4   +4 (row=58 78.4% all=58 78.4%) --- instagram.com^@
    --   80 =>   74  +67  +67 (row=125 81.2% all=125 81.2%) --- My man @Smetweet and his #cuban. #bermuda @ The Waterlot h>
    --   10 =>   11   +6   +6 (row=131 79.9% all=131 79.9%) --- Instagram^@
    --   87 =>   74  +68  +68 (row=199 79.3% all=199 79.3%) --- publicist, strategist, social mediaist (ok, not quite) aut>
    --   24 =>   25  +24  +24 (row=223 81.1% all=223 81.1%) --- T: 40.738941,-74.031116^@
    --   15 =>   16  +12  +12 (row=235 81.0% all=235 81.0%) --- Kimberly Yorio^@
    --    9 =>   10   +5   +5 (row=240 80.3% all=240 80.3%) --- kimyorio^@
    423 : oaq=369 c  0 w28k=  0 ""  0 ^  0, ~  6 z  0 i  0 #  0 s 12 (299 B)
    --    4 =>    5   +5   +4 (row=5 125.0% all=244 80.5%) --- fag^@
    --   10 =>   10   +8   +8 (row=13 92.9% all=252 80.5%) --- face fag.^@
    --   19 =>   19  +18  +17 (row=31 93.9% all=269 81.0%) --- Twitter for iPhone^@
    --   15 =>   16  +15  +13 (row=46 95.8% all=282 81.3%) --- @officialjaden^@
    --    5 =>    6   +4   +4 (row=50 94.3% all=286 81.2%) --- rose^@
    --    8 =>    9   +7   +8 (row=57 93.4% all=294 81.7%) --- _Leeenz^@
    206 : oaq=141 c  0 w28k=  0 ""  0 ^  9, ~  4 z  0 i  0 #  0 s  6 ( 61 B)
    --    6 =>    7   +7   +4 (row=7 116.7% all=298 81.4%) --- admin^@
    --    8 =>    9   +8   +7 (row=15 107.1% all=305 81.6%) --- cracker^@
    --   36 =>   36  +34  +32 (row=49 98.0% all=337 82.2%) --- Greater Vancouver, British Columbia^@
    --   42 =>   41  +36  +33 (row=85 92.4% all=370 81.9%) --- Special K cracker chips are too damn good^@
    --   19 =>   20  +15  +12 (row=100 90.1% all=382 81.1%) --- Twitter Web Client^@
    --  120 =>  102  +90  +90 (row=190 82.3% all=472 79.9%) --- Boat rocking Troublemaker Non-conforming Shit-starter... T>
    --   31 =>   29  +25  +27 (row=215 82.1% all=499 80.2%) --- 1st Capital City of BC, Canada^@
    --   10 =>   11  +10  +10 (row=225 82.7% all=509 80.5%) --- Lisa Mack^@
    --   16 =>   17  +12  +12 (row=237 82.3% all=521 80.4%) --- dontwannaBaclue^@
    404 : oaq=331 c  0 w28k=  0 ""  0 ^ 11, ~  2 z  0 i  0 #  0 s  9 (288 B)
    --   15 =>   16  +16  +13 (row=16 106.7% all=534 80.5%) --- Montral, Qubec^@
    --  139 =>  112 +109 +105 (row=125 81.2% all=639 79.7%) --- Today's test kitchen project: recreate graham cracker/pean>
    --  135 =>  114 +105 +103 (row=230 79.6% all=742 79.2%) --- Veterinarian. Grad student. Wildlife biologist. Beginner b>
    --    9 =>   10   +8   +8 (row=238 79.9% all=750 79.3%) --- Montreal^@
    --   15 =>   16  +13  +13 (row=251 80.2% all=763 79.4%) --- Victoria Sarah^@
    --   15 =>   16  +14  +14 (row=265 80.8% all=777 79.6%) --- FirAndFeathers^@
    479 : oaq=346 c  0 w28k=  0 ""  0 ^ 15, ~  0 z  0 i  0 #  0 s  6 (328 B)
    --   19 =>   20  +20  +16 (row=20 105.3% all=793 79.7%) --- Middlesex, Ontario^@
    --   98 =>   87  +81  +80 (row=101 86.3% all=873 79.9%) --- @WesJohnsonVoice @toddstarnes NO, because Cracker Barrel a>
    --  161 =>  134 +124 +130 (row=225 80.9% all=1003 80.0%) --- Arts & social health issues blogger unicorn. Social media>
    --    8 =>    9   +7   +5 (row=232 81.1% all=1008 79.9%) --- Toronto^@
    --   14 =>   14  +13  +13 (row=245 81.7% all=1021 80.0%) --- Ashley Ashbee^@
    --   16 =>   16  +12  +11 (row=257 81.3% all=1032 79.9%) --- cartooninperson^@
    466 : oaq=337 c  0 w28k=  0 ""  0 ^ 16, ~  0 z  0 i  0 #  0 s  6 (316 B)
    --    6 =>    7   +7   +6 (row=7 116.7% all=1038 80.0%) --- cuban^@
    --   18 =>   19  +18  +14 (row=25 104.2% all=1052 79.9%) --- Waterloo, Ontario^@
    --   53 =>   51  +45  +42 (row=70 90.9% all=1094 79.9%) --- @Stana_Katic Great Pick, Cuban kids going to School.^@
    --  159 =>  134 +126 +124 (row=196 83.1% all=1218 79.7%) --- I'M a big fan of STANA KATIC & CASTLE Best show on televi>
    --   22 =>   23  +19  +19 (row=215 83.3% all=1237 79.8%) --- Kitchener Ont. Canada^@
    --   11 =>   12  +10  +10 (row=225 83.6% all=1247 79.9%) --- Mara Todic^@
    --   10 =>   11   +5   +5 (row=230 82.4% all=1252 79.7%) --- MaraTodic^@
    425 : oaq=309 c  0 w28k=  0 ""  0 ^ 16, ~  0 z  0 i  0 #  0 s  7 (279 B)
    --   82 =>   79  +79  +73 (row=79 96.3% all=1325 80.2%) --- http://indiegogo.com/projects/help-angelina-chic-publish-h>
    --   14 =>   14   +7   +7 (row=86 89.6% all=1332 79.9%) --- indiegogo.com^@
    --   14 =>   14   +4   +4 (row=90 81.8% all=1336 79.5%) --- indiegogo.com^@
    --   19 =>   20  +19  +18 (row=109 84.5% all=1354 79.6%) --- Middlesex, Ontario^@
    --  139 =>  123 +115 +115 (row=224 83.6% all=1469 79.9%) --- @jackiejcollins http://t.co/DlFTpy1hsC Life Lovers!!! My >
    --  140 =>  104  +95  +92 (row=319 78.2% all=1561 78.9%) --- Writer of romance, relationships, love, and drama. Lover >
    --   12 =>   13  +12  +12 (row=331 78.8% all=1573 79.0%) --- *worldwide*^@
    --   14 =>   15  +12  +12 (row=343 79.0% all=1585 79.1%) --- Angelina Chic^@
    --   15 =>   16  +10  +10 (row=353 78.6% all=1595 79.0%) --- ChicCulinarian^@
    584 : oaq=455 c  0 w28k=  0 ""  0 ^ 13, ~  0 z  0 i  0 #  0 s  9 (449 B)
    --    5 =>    6   +6   +5 (row=6 120.0% all=1600 79.0%) --- cunt^@
    --   15 =>   16  +14  +12 (row=20 100.0% all=1612 79.0%) --- Montral, Qubec^@
    --  141 =>  104 +102 +100 (row=122 75.8% all=1712 78.5%) --- B is for bitch R is for retard E is for excuse you N is f>
    --   19 =>   19  +14  +13 (row=136 75.6% all=1725 78.4%) --- Twitter for iPhone^@
    --    9 =>   10   +8   +6 (row=144 76.2% all=1731 78.4%) --- Montreal^@
    --   16 =>   16  +12  +13 (row=156 76.1% all=1744 78.4%) --- Caroline Kuflik^@
    --    9 =>   10   +7   +7 (row=163 76.2% all=1751 78.4%) --- kuflik13^@
    353 : oaq=257 c  0 w28k=  0 ""  0 ^  8, ~  4 z  0 i  0 #  0 s  7 (214 B)
    --   17 =>   17  +17  +16 (row=17 100.0% all=1767 78.5%) --- Toronto, Ontario^@
    --   60 =>   57  +53  +46 (row=70 90.9% all=1813 78.5%) --- 'Bye cunt face, love you' my roommate is so freaking sweet>
    --   19 =>   20  +18  +12 (row=88 91.7% all=1825 78.3%) --- Twitter Web Client^@
    --   67 =>   60  +49  +52 (row=137 84.0% all=1877 78.3%) --- Future Academy Award Winner. I like to pretend to be othe>
    --    8 =>    9   +9   +4 (row=146 85.4% all=1881 78.2%) --- Toronto^@
    --   14 =>   15  +13  +14 (row=159 85.9% all=1895 78.3%) --- Megan Maxwell^@
    --   15 =>   16   +9  +10 (row=168 84.0% all=1905 78.3%) --- msmeganmaxwell^@
    328 : oaq=253 c  0 w28k=  0 ""  0 ^ 13, ~  2 z  0 i  0 #  0 s  7 (200 B)
    --   17 =>   18  +18  +17 (row=18 105.9% all=1922 78.4%) --- Longueuil, Qubec^@
    --   58 =>   53  +53  +49 (row=71 94.7% all=1971 78.6%) --- rule of the thumb you can't be ugly fat AND a bitch cunt.^@
    --   91 =>   80  +73  +73 (row=144 86.7% all=2044 78.6%) --- Born in Slovakia, raised in Canada. #Tennis, #Bears, #Hab>
    --   13 =>   14  +12  +12 (row=156 87.2% all=2056 78.7%) --- Jana Stastny^@
    --   14 =>   14  +12  +12 (row=168 87.0% all=2068 78.7%) --- proratingnine^@
    345 : oaq=237 c  0 w28k=  0 ""  0 ^ 16, ~  1 z  0 i  0 #  0 s  5 (193 B)


     ===== TOT OAQ: 3035 rows=10 bytes/row=303.5  75.629% (/4013)


--- per columns stream

    134 +134 +130 (col=417 80.5% all=1003 80.0%) --- Arts & social hea>
    --    8 =>    9   +7   +5 (col=68 94.4% all=1008 79.9%) --- Toronto^@
    --   14 =>   14  +10  +13 (col=54 91.5% all=1021 80.0%) --- Ashley Ashbee^@
    --   16 =>   16  +13  +11 (col=62 96.9% all=1032 79.9%) --- cartooninperson^@
    466 : oaq=313 c  0 w28k=  0 ""  0 ^ 16, ~  0 z  0 i  0 #  0 s  6 (316 B)
    --    6 =>    7   +4   +6 (col=23 95.8% all=1038 80.0%) --- cuban^@
    --   18 =>   19  +10  +14 (col=76 86.4% all=1052 79.9%) --- Waterloo, Ontario^@
    --   53 =>   51  +51  +42 (col=344 81.5% all=1094 79.9%) --- @Stana_Katic Grea>
    --  159 =>  134 +126 +124 (col=543 80.2% all=1218 79.7%) --- I'M a big fan of >
    --   22 =>   23  +16  +19 (col=84 89.4% all=1237 79.8%) --- Kitchener Ont. Can>
    --   11 =>   12   +8  +10 (col=62 88.6% all=1247 79.9%) --- Mara Todic^@
    --   10 =>   11   +9   +5 (col=71 95.9% all=1252 79.7%) --- MaraTodic^@
    425 : oaq=276 c  0 w28k=  0 ""  0 ^ 16, ~  0 z  0 i  0 #  0 s  7 (279 B)
    --   82 =>   79  +70  +73 (col=106 90.6% all=1325 80.2%) --- http://indiegogo.>
    --   14 =>   14  +10   +7 (col=25 89.3% all=1332 79.9%) --- indiegogo.com^@
    --   14 =>   14  +10   +4 (col=25 89.3% all=1336 79.5%) --- indiegogo.com^@
    --   19 =>   20   +8  +18 (col=84 78.5% all=1354 79.6%) --- Middlesex, Ontario>
    --  139 =>  123 +117 +115 (col=461 82.2% all=1469 79.9%) --- @jackiejcollins h>
    --  140 =>  104 +104  +92 (col=647 79.2% all=1561 78.9%) --- Writer of romance>
    --   12 =>   13  +11  +12 (col=95 89.6% all=1573 79.0%) --- *worldwide*^@
    --   14 =>   15  +11  +12 (col=73 86.9% all=1585 79.1%) --- Angelina Chic^@
    --   15 =>   16  +11  +10 (col=82 92.1% all=1595 79.0%) --- ChicCulinarian^@
    584 : oaq=409 c  0 w28k=  0 ""  0 ^ 13, ~  0 z  0 i  0 #  0 s  9 (449 B)
    --    5 =>    6   +4   +5 (col=27 93.1% all=1600 79.0%) --- cunt^@
    --   15 =>   16   +7  +12 (col=91 74.6% all=1612 79.0%) --- Montral, Qubec^@
    --  141 =>  104  +91 +100 (col=552 78.6% all=1712 78.5%) --- B is for bitch R >
    --   19 =>   19   +7  +13 (col=51 76.1% all=1725 78.4%) --- Twitter for iPhone>
    --    9 =>   10   +4   +6 (col=99 86.1% all=1731 78.4%) --- Montreal^@
    --   16 =>   16  +12  +13 (col=85 85.0% all=1744 78.4%) --- Caroline Kuflik^@
    --    9 =>   10   +9   +7 (col=91 92.9% all=1751 78.4%) --- kuflik13^@
    353 : oaq=210 c  0 w28k=  0 ""  0 ^  8, ~  4 z  0 i  0 #  0 s  7 (214 B)
    --   17 =>   17   +8  +16 (col=99 71.2% all=1767 78.5%) --- Toronto, Ontario^@
    --   60 =>   57  +57  +46 (col=609 79.9% all=1813 78.5%) --- 'Bye cunt face, l>
    --   19 =>   20   +7  +12 (col=58 67.4% all=1825 78.3%) --- Twitter Web Client>
    --   67 =>   60  +53  +52 (col=700 79.2% all=1877 78.3%) --- Future Academy Aw>
    --    8 =>    9   +4   +4 (col=103 83.7% all=1881 78.2%) --- Toronto^@
    --   14 =>   15  +12  +14 (col=97 85.1% all=1895 78.3%) --- Megan Maxwell^@
    --   15 =>   16  +14  +10 (col=105 92.9% all=1905 78.3%) --- msmeganmaxwell^@
    328 : oaq=214 c  0 w28k=  0 ""  0 ^ 13, ~  2 z  0 i  0 #  0 s  7 (200 B)
    --   17 =>   18   +9  +17 (col=108 69.2% all=1922 78.4%) --- Longueuil, Qubec^@
    --   58 =>   53  +45  +49 (col=654 79.8% all=1971 78.6%) --- rule of the thumb>
    --   91 =>   80  +71  +73 (col=771 79.1% all=2044 78.6%) --- Born in Slovakia,>--   13 =>   14  +10  +12 (col=107 84.3% all=2056 78.7%) --- Jana Stastny^@
    --   14 =>   14   +9  +12 (col=114 89.8% all=2068 78.7%) --- proratingnine^@
    345 : oaq=202 c  0 w28k=  0 ""  0 ^ 16, ~  1 z  0 i  0 #  0 s  5 (193 B)
    ===== TOT OAQ: 2747 rows=10 bytes/row=274.7  68.453% (/4013)
    (END)



	    $col_streams[$i] //= [];
	    my @col_enc = encode_rel_bpe_exact($c, $col_streams[$i]);
	    $col_streams[$i] = [] if scalar(@{$col_streams[$i]}) > 256;


    12  +11  +11 (col=730 84.7% all=15146 78.2%) --- VS_evANGEL       284 : oaq=148 c  0 w28k=  0 ""  0 ^ 18, ~  0 z  0 i  0 #  0 s  5 (115 B)       --   10 =>   11   +2   +4 (col=6913 75.8% all=15150 78.2%) --- tony homo       --    3 =>    4   +1   +3 (col=551 73.7% all=15153 78.2%) --- PA               --   14 =>   15  +12  +12 (col=673 79.6% all=15165 78.2%) --- alyssa kivlin    --   14 =>   15  +10   +7 (col=740 84.5% all=15172 78.2%) --- alyssa_kivlin    215 : oaq= 78 c  0 w28k=  0 ""  0 ^ 18, ~  1 z  0 i  0 #  0 s  4 ( 41 B)       --   49 =>   47  +40  +32 (col=6953 75.8% all=15204 78.2%) --- @allyssakovich I would never kiss a homo anyways                                               --   96 =>   81  +74  +76 (col=3497 76.2% all=15280 78.2%) --- my future plans involve changing people's lives // heart to hearts and chill? // @caitlincroles--   14 =>   14  +10  +12 (col=683 79.4% all=15292 78.2%) --- Sierra Hoover    --   14 =>   15  +10   +9 (col=750 84.3% all=15301 78.2%) --- itssierradear    346 : oaq=191 c  0 w28k=  0 ""  0 ^ 18, ~  0 z  0 i  0 #  0 s  4 (173 B)       ===== TOT OAQ: 19989 rows=100 bytes/row=199.9  52.969% (/37737)

     !!!!!!!!!!!!!!!!!!!!!!
     
// heart to hearts and chill? // @caitlincroles--   14 =>   14  +10  +12 (col=683 79.4% all=15292 78.2%) --- Sierra Hoover    --   14 =>   15  +10   +9 (col=750 84.3% all=15301 78.2%) --- itssierradear    346 : oaq=191 c  0 w28k=  0 ""  0 ^ 18, ~  0 z  0 i  0 #  0 s  4 (173 B)       ===== TOT OAQ: 19989 rows=100 bytes/row=199.9  52.969% (/37737)

 