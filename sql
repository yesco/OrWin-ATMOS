# Usage: ./sql [NAME[.sql]] [-O0] [parse.x options]   # defaults to test-sql
#
# Compiles NAME.sql with sql.bnf and runs it. Its data: the file the
# query names (from 'NAME.csv' t(..)); NAME.gen, if there is one, makes
# it first. parse-sql.x: parse.x with csv_read (-DCSV_READ)
#
#   ./sql                test-sql.sql
#   ./sql foo            foo.sql (foo.gen first)
#   ./sql foo -c         only compile (foo.ivm)

# TODO: optimizations
# - to several times retart targetting different parts! \`> \`<  ...
# - order of predicates matter numbers first; = < > <= >= <>
# - then strings: == < ... 

# - make each query it's own function, use PREPARE and EXECUTE! (params)
#
#   1.  CREATE VIEW high_value_orders AS
#       SELECT * FROM orders WHERE amount > 500;
#       -- Run it by name:
#       FROM high_value_orders;
#
#   2.  PREPARE get_orders AS
#       SELECT * FROM orders WHERE customer_id = $1 AND amount > $2;
#       -- Execute by name:
#       EXECUTE get_orders(42, 500);




. ./deps   # stale: rebuild only when a source changed

# name: NAME, NAME.sql all ok
name="${1:-test-sql}"; [ $# -gt 0 ] && shift
case "${name##*/}" in ?*.*) name="${name%.*}";; esac
[ -f "$name.sql" ] || { echo "sql: no $name.sql"; exit 1; }

# the compiler, csv_read in its VM
if stale parse-sql.x $PARSE_SRC sql.bnf sql; then
  clang -DSYMS -DRUN -DVERBOSE -DIVM_OPS -DCSV_READ -O3 parse.c -o parse-sql.x || exit 1
fi

# -O0: no optimizations, else -O
opt=-O
for a in "$@"; do
  shift
  if [ "$a" = -O0 ]; then opt=; else set -- "$@" "$a"; fi
done

rm $name.ivm 2>/dev/null

# its data: NAME.gen makes it (a big file: not in git)
[ -f "$name.gen" ] && { sh "$name.gen" || exit 1; }

# the query names its file (from 'NAME.csv' t(..)): stdin unused
time ./parse-sql.x $opt -v "$@" sql.bnf $name.sql < /dev/null

echo
echo "=== parse.c: `./wcode parse.c` LOC ==="
echo "=== sql.bnf: `./wcode sql.bnf` LOC ==="
echo "=== $name.sql: `./wcode $name.sql` LOC ==="
echo
ls -ugGlf $name.sql $name.ivm 2>/dev/null
echo


# =======================================================================
#
# jsk> Great. I have to say it's kind of crazy that my compiler can this
#      easily handle C pascal lisp BCPL and now well, a very small
#      subset of .sql. LOL
#
# It really is, and it says something about the design. The SQL front
# end is about 40 lines of grammar plus 10 lines of C for
# \`+. Everything else was already there:
#
# - **Nested-loop codegen:** break and continue (`\( \~ \/ \)`) gave the
#     SQL semantics, "a failed WHERE skips to the next line", for free.
#
# - **Code reordering:** \`m / \`c / \`i, built for Lisp's nested
#     functions, moved the select's print code after the where.
#
# - **Compile-time folding:** `\=!`, built for C constant expressions,
#     doubles the SQL constants.
#
# - **String literals:** `\s` already took `'...'` (from Pascal), so the
#     DuckDB-style file name parsed with no changes.
#
# Each front end so far has added a few general mechanisms, and the next
# language mostly just combines them. Few compilers have that.
#
