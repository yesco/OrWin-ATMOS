# PageData

Test data, mostly symlinks (outside the repo, not in git's content):
see PAGELANES.md for the text sets (SHERLOCK, MIX, DBTEXT, CMC ..).
This file: the big tables for SQL (sql.bnf) against DuckDB.


## The TPC-H lineitem table (2026-12-25)

Symlinks into ../../FastLanes_Data (the FastLanes bench data repo):

    lineitem.csv      75,448,328 B   tpch/sf_0_1/tables/lineitem/
    lineitem.parquet  14,577,564 B   (same, ZSTD, 5 row groups)
    orders.csv        16,743,231 B   tpch/sf_0_1/tables/orders/

lineitem (scale factor 0.1):
- 600,572 rows, 16 cols, | between fields, a header line
- no NULLs
- 8 numeric cols: 4 ints (keys, line number), 4 decimals (17.00,
  24386.67: quantity, price, discount, tax)
- 3 dates (1996-03-13)
- short strings: 1 char flags (N, O), TRUCK, DELIVER IN PERSON
- one free text col (l_comment)

Why this one: the csvs over 5 MB in ../../FastLanes_Data and
../../HappyDB were profiled (2000 rows each: cols, NULL %, numeric
%). Most FastLanes tables (public_bi, NextiaJD) are cut to their first
65,536 rows. The closest others:

    file                     rows    cols  numeric cols  NULL%  note
    lineitem (tpch)          600K    16    8             0      big, clean, mixed
    orders (tpch)            150K     9    4             0      same family, smaller
    Chicago_Crimes_2005_07    65K    23    7             0      real data, wide, capped
    senselabel (HappyDB)     2.0M     8    2             8      big, mostly strings
    yellow_tripdata_2019_01   66K    18   14             6      mostly numbers


## DuckDB on it: csv vs native

DuckDB v2.0.1, its .timer, a Q1 like query (group by the two flags,
count, two sums):

    source                         first     again
    read_csv (sniffs every time)   0.60 s    0.47 s
    parquet (14.6 MB)              0.53 s    0.06 s
    native table (.duckdb, 19 MB)  0.025 s   0.016 s
    the load (create table .. as)  2.7 s     (once)

More (Q1 Q6 Q15 on each): SQL.md, # TPC-H single table queries.

So on a csv most of DuckDB's time is the sniffing and parsing: its
own storage is ~30x faster than the csv. "Native" is the default:

    create table li as from 'PageData/lineitem.csv';

in a .duckdb file (its built in light compression: RLE, bitpacking,
dictionary, FSST, ALP ..). That 0.018 s is the number to report
against, not the csv one.

Sizes: csv 75.4 MB, native .duckdb 19.1 MB, parquet 14.6 MB (ZSTD;
35.4 MB uncompressed pages).

FastLanes: none here yet. DuckDB 2.0.1 has no FastLanes (or tpch)
extension for linux_arm64_android (install .. from community: HTTP
404). ../../fastlanes-vldb2025 is the bench scripts only, not the
library. A FastLanes number means building its C++ library (cwida
FastLanes) on Termux and timing its own reader, outside DuckDB.


## TPC-H's single table queries

Of the 22 TPC-H queries only two use lineitem alone, a third has a
lineitem only part:

    Q1   pricing summary   group by 2 flags, 4 sums, 3 avgs, count
    Q6   revenue change    one sum, a date range, between, <
    Q15  top supplier      its revenue0 view (group by l_suppkey,
                           sum) and the max over it; the original
                           joins supplier only for name/address/phone

All the others join (part: Q14 Q17 Q19, orders: Q4 Q12 Q18 Q21 ..).

Each is a test, its original query (TPC-H's validation parameters),
the table as sql.bnf's from 'file' t(cols):

    test-big-sql-TPC-h-lineitem-q1.sql
    test-big-sql-TPC-h-lineitem-q6.sql
    test-big-sql-TPC-h-lineitem-q15.sql

test-big-: 600K rows, 64 bit sums, not for the 6502 (as ptest's other
big tests). Their .out is DuckDB's answer (.mode tabs, no header;
lineitem typed as TPC-H's: decimal(15,2), date). Q6's 11803420.2534
and Q15's supplier 677 are the known sf 0.1 answers.

What sql.bnf lacks to run them:
- the file: | as a delimiter (csv_read: , ; tab only), skip the
  header line
- decimals: 17.00 as a number (fixed point, 2 digits: cents)
- dates: date 'YYYY-MM-DD', + / - interval N day / month / year
  (a date as a number: YYYYMMDD compares right)
- group by, order by (sum avg count min max: one row, done
  2026-12-25, test-sql-aggr.sql)
- between; a with (or view), a scalar subquery (Q15)
