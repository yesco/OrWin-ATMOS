-- TPC-H Q15, top supplier: its revenue0 view and the max over it, the
-- lineitem only part (the original joins supplier only for its name,
-- address, phone). Group by, sum, a subquery on the same view. A
-- target: sql.bnf can't run it yet.
-- Original: https://github.com/duckdb/duckdb/blob/main/extension/tpch/dbgen/queries/q15.sql
-- (TPC-H spec 2.4.15, its validation DATE = 1996-01-01; the view as a
-- with). PageData/README.md: the data, what's missing
with revenue0 (supplier_no, total_revenue) as (
	select
		l_suppkey,
		sum(l_extendedprice * (1 - l_discount))
	from
		'PageData/lineitem.csv' t(l_orderkey, l_partkey, l_suppkey, l_linenumber, l_quantity decimal, l_extendedprice decimal, l_discount decimal, l_tax decimal, l_returnflag, l_linestatus, l_shipdate, l_commitdate, l_receiptdate, l_shipinstruct, l_shipmode, l_comment)
	where
		l_shipdate >= date '1996-01-01'
		and l_shipdate < date '1996-01-01' + interval '3' month
	group by
		l_suppkey
)
select
	supplier_no,
	total_revenue
from
	revenue0
where
	total_revenue = (
		select
			max(total_revenue)
		from
			revenue0
	)
order by
	supplier_no;
