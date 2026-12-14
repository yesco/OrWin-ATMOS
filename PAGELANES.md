# PAGELANES / pagez notes

Running log of pagez.pl experiments: what was tried, what it saved.
Bench: ./pztest = sherlock-all.txt (3,544,339 B) through pagez.pl.
Ratio = output / input, header (186 B) included.

## Where pagez stands (2026-12-14)

pagez.pl at 54.2%: byte-aligned tokens, 186 B header, tiny 6502
decoder. Reference points on the same file:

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

## Experiments

```
date        experiment                              sherlock-all     300 KB slice     notes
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
```

- incremental trial: a bigram change only matters where its string
  occurs; redo the DP backwards from each match until the cost diff
  is constant for 24 positions (longest bigram), then everything
  left of that is shifted by the same diff. Exact, checked against
  the final full DP.
- --squeeze picks longer pairs (", and " "was " "e of ") that pair
  counting misses; gain is not count (" in ": 53 uses, saves 90 B).

## Payload byte stats (printed by pagez.pl since b9561ee)

DP-aware bigram run, sherlock-all, payload 1,913,703 B:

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

 