# Usage: ./sql [NAME[.sql]] [-O0] [parse.x options]   # defaults to test-sql
#
# Compiles NAME.sql with sql.bnf and runs it. Its data: the file the
# query names (from 'NAME.csv' t(..)); NAME.gen, if there is one, makes
# it first. parse-sql.x: parse.x with csv_read (-DCSV_READ)
#
#   ./sql                test-sql.sql
#   ./sql foo            foo.sql (foo.gen first)
#   ./sql foo -c         only compile (foo.ivm)
#   ./sql 'select ..'    a query (a space in it): its rows (arm here)

# TODO: optimizations
# - to several times retart targetting different parts! \`> \`<  ...
# - order of predicates matter numbers first; = < > <= >= <>
# - then strings: == < ... 

# - CREATE VIEW high_value_orders AS SELECT * FROM orders WHERE ..;
#   FROM high_value_orders;  (a view: a prepare without params?)
#
# Done: prepare NAME(params) as select ..; execute NAME(args) / NAME(args)
# (test-big-sql-prepare.sql): a function, called from main




. ./deps   # stale: rebuild only when a source changed

# name: NAME, NAME.sql all ok
name="${1:-test-sql}"; [ $# -gt 0 ] && shift

# the compiler, csv_read in its VM
if stale parse-sql.x $PARSE_SRC sql.bnf sql; then
  clang -DSYMS -DRUN -DVERBOSE -DIVM_OPS -DCSV_READ -O3 parse.c -o parse-sql.x || exit 1
fi

# a query (a space in it): ./sql 'select a, 3 + b from ..' runs it, its
# rows only (or what didn't parse). Its file: TMP/q.sql (parse.x: short
# paths). arm (64 bit, signed) when jit-arm.x is here, else the VM
case "$name" in
  *' '*)
    mkdir -p TMP
    printf '%s\n' "$name" > TMP/q.sql
    rm -f TMP/q.ivm
    if [ "$(uname -m)" = aarch64 ]; then
      if stale jit-arm.x $IVM_SRC; then
        clang -DJIT -DHOSTSIM -DCSV_READ -O2 ivm.c -o jit-arm.x || exit 1
      fi
      if stale ivm-lib-arm.bin ivm-lib-arm.asm mklib; then ./mklib arm >/dev/null || exit 1; fi
      ./parse-sql.x -O -c "$@" sql.bnf TMP/q.sql < /dev/null > TMP/q.log 2>&1
      if [ -f TMP/q.ivm ]; then
        ./jit-arm.x -tarm -Or -oTMP/q.x TMP/q.ivm > TMP/q.jit.log 2>&1 &&
          exec TMP/q.x
        cat TMP/q.jit.log; exit 1
      fi
    else
      ./parse-sql.x -O "$@" sql.bnf TMP/q.sql < /dev/null > TMP/q.log 2>&1
      grep -q '^--- RUN ---' TMP/q.log && {
        sed -n '/^--- RUN ---$/,$p' TMP/q.log | sed '1d; s/--- END acc=.*//' |
          sed '${/^$/d}'
        exit 0
      }
    fi
    grep -E -A4 'ERROR|REJECT' TMP/q.log | grep -v '^\(EXPECTED\|STACK\)' >&2
    exit 1;;
esac

case "${name##*/}" in ?*.*) name="${name%.*}";; esac
[ -f "$name.sql" ] || { echo "sql: no $name.sql"; exit 1; }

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
