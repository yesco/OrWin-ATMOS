# Usage: ./mc PROG.EXT [-c] [-O0] [parse.x options]
#
# Compiles (and runs) PROG with the grammar its extension names:
# - .c  c.bnf (C, as ./pc)
# - .l  l.bnf (Lisp, as ./lc)
# - .p  p.bnf (Pascal; tpi.bnf, the old one, until p.bnf is there)
#
# PROG alone: the one PROG.c / .l / .p there is (more: say which).
# -c: don't run it, -O0: no optimizations (else -O)

if [ -z "$1" ]; then
  echo "Usage: ./mc PROG.EXT [-c] [-O0] [parse.x options]   (.c .l .p)"; exit 1
fi

# name, ext: PROG.c, or PROG alone (find its one source)
name="$1"
case "${name##*/}" in
  ?*.*) ext="${name##*.}"; name="${name%.*}";;
  *)    ext=; n=0
        for e in c l p; do
          if [ -f "$name.$e" ]; then ext="$ext $e"; n=$((n + 1)); fi
        done
        if [ $n = 0 ]; then echo "mc: no $name.c / .l / .p"; exit 1; fi
        if [ $n != 1 ]; then
          echo "mc: more than one:$ext (say which: $name.c ...)"; exit 1
        fi
        ext=${ext# };;
esac

# the grammar
case "$ext" in
  c) bnf=c.bnf;;
  l) bnf=l.bnf;;
  p) bnf=p.bnf
     if [ ! -f "$bnf" ]; then bnf=tpi.bnf; echo "mc: no p.bnf yet: $bnf"; fi;;
  *) echo "mc: .$ext: no grammar (.c .l .p)"; exit 1;;
esac
src="$name.$ext"
[ -f "$src" ] || { echo "mc: no $src"; exit 1; }

rm $name.ivm 2>/dev/null

. ./deps   # stale: rebuild only when a source changed
if stale parse.x $PARSE_SRC mc; then
  clang -DSYMS -DRUN -DVERBOSE -DIVM_OPS -O3 parse.c -o parse.x || exit 1
fi

shift 2>/dev/null   # the rest: parse.x options, e.g. -c: don't run it

# -O0: no optimizations (the baseline: no -O, so no partial evaluation,
# no frame packing ...); else -O
opt=-O
for a in "$@"; do
  shift
  if [ "$a" = -O0 ]; then opt=; else set -- "$@" "$a"; fi
done
time ./parse.x $opt -v "$@" $bnf $src

echo
echo "=== parse.c: `./wcode parse.c` LOC ==="
echo "=== $bnf: `./wcode $bnf` LOC ==="
echo "=== $src: `./wcode $src` LOC ==="
echo
ls -ugGlf $src $name.ivm 2>/dev/null
echo
