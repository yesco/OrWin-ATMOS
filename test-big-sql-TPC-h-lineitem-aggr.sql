-- plain aggregates over all of TPC-H's lineitem (600K rows, sf 0.1):
-- count(*) sum() avg(), no group by, no where. Not a TPC-H query: the
-- step before Q6 (test-big-sql-TPC-h-lineitem-q6.sql) without dates.
-- Fails now: "jump too far" (16 cols: the row loop over a one byte
-- jump; TODO.md long jumps). Then the 1st: ints only (needs: |
-- delimiter, the header line skipped); 2nd:
-- decimals (17.00) too. avg: an integer, truncated (as
-- test-sql-aggr.sql; DuckDB's is a double). PageData/README.md: the data
select count(*), sum(l_orderkey), sum(l_suppkey), avg(l_linenumber) from 'PageData/lineitem.csv' t(l_orderkey, l_partkey, l_suppkey, l_linenumber, l_quantity decimal, l_extendedprice decimal, l_discount decimal, l_tax decimal, l_returnflag, l_linestatus, l_shipdate, l_commitdate, l_receiptdate, l_shipinstruct, l_shipmode, l_comment);
select count(*), sum(l_quantity), avg(l_quantity), sum(l_extendedprice), sum(l_extendedprice * l_discount) from 'PageData/lineitem.csv' t(l_orderkey, l_partkey, l_suppkey, l_linenumber, l_quantity decimal, l_extendedprice decimal, l_discount decimal, l_tax decimal, l_returnflag, l_linestatus, l_shipdate, l_commitdate, l_receiptdate, l_shipinstruct, l_shipmode, l_comment) where l_quantity < 24;
