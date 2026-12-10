# Usage: ./sql [NAME[.sql]] [-O0] [parse.x options]   # defaults to test-sql
#
# Compiles NAME.sql with sql.bnf and runs it. Its data: the file the
# query names (from 'NAME.csv' t(..)); NAME.gen, if there is one, makes
# it first. parse-sql.x: parse.x with csv_read (-DCSV_READ)
#
#   ./sql                test-sql.sql
#   ./sql foo            foo.sql (foo.gen first)
#   ./sql foo -c         only compile (foo.ivm)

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
