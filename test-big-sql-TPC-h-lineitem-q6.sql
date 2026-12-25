-- TPC-H Q6, forecasting revenue change: lineitem only, one sum, a
-- where of a date range, between, < (no group by). A target: sql.bnf
-- can't run it yet.
-- Original: https://github.com/duckdb/duckdb/blob/main/extension/tpch/dbgen/queries/q06.sql
-- (TPC-H spec 2.4.6, its validation DATE = 1994-01-01, DISCOUNT =
-- 0.06, QUANTITY = 24). PageData/README.md: the data, what's missing
select
	sum(l_extendedprice * l_discount) as revenue
from
	'PageData/lineitem.csv' t(l_orderkey, l_partkey, l_suppkey, l_linenumber, l_quantity decimal, l_extendedprice decimal, l_discount decimal, l_tax decimal, l_returnflag, l_linestatus, l_shipdate, l_commitdate, l_receiptdate, l_shipinstruct, l_shipmode, l_comment)
where
	l_shipdate >= date '1994-01-01'
	and l_shipdate < date '1994-01-01' + interval '1' year
	and l_discount between 0.06 - 0.01 and 0.06 + 0.01
	and l_quantity < 24;
