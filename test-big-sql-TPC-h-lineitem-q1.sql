-- TPC-H Q1, pricing summary report: lineitem only, group by + sums +
-- avgs over ~600K rows (sf 0.1). A target: sql.bnf can't run it yet.
-- Original: https://github.com/duckdb/duckdb/blob/main/extension/tpch/dbgen/queries/q01.sql
-- (TPC-H spec 2.4.1, its validation DELTA = 90). PageData/README.md:
-- the data, what's missing (| delimiter, header line, decimals, dates)
select
	l_returnflag,
	l_linestatus,
	sum(l_quantity) as sum_qty,
	sum(l_extendedprice) as sum_base_price,
	sum(l_extendedprice * (1 - l_discount)) as sum_disc_price,
	sum(l_extendedprice * (1 - l_discount) * (1 + l_tax)) as sum_charge,
	avg(l_quantity) as avg_qty,
	avg(l_extendedprice) as avg_price,
	avg(l_discount) as avg_disc,
	count(*) as count_order
from
	'PageData/lineitem.csv' t(l_orderkey, l_partkey, l_suppkey, l_linenumber, l_quantity decimal, l_extendedprice decimal, l_discount decimal, l_tax decimal, l_returnflag, l_linestatus, l_shipdate, l_commitdate, l_receiptdate, l_shipinstruct, l_shipmode, l_comment)
where
	l_shipdate <= date '1998-12-01' - interval '90' day
group by
	l_returnflag,
	l_linestatus
order by
	l_returnflag,
	l_linestatus;
