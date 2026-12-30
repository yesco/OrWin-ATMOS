# Usage: ./mc PROG.EXT [-c] [-O0] [parse.x options]
#
# Compiles (and runs) PROG with the grammar its extension names: EXT.bnf
# - .c  c.bnf (C, as ./pc)
# - .l  l.bnf (Lisp, as ./lc)
# - .p  p.bnf (Pascal; tpi.bnf, the old one, until p.bnf is there)
# - .b  b.bnf (BCPL, as ./bcpl)
# - .hs hs.bnf (Haskell: HASKELL.md)
# - any .x with an x.bnf
#
# EXT-pre.awk, if there is one, rewrites the source first: into PROG.pp,
# line for line (errors say PROG.pp:LINE). The image: PROG.EXT.ivm (parse.x
# writes PROG.pp.ivm: renamed).
#
# PROG alone: the one PROG.EXT there is with an EXT.bnf (more: say which).
# -c: don't run it, -O0: no optimizations (else -O)

if [ -z "$1" ]; then
  echo "Usage: ./mc PROG.EXT [-c] [-O0] [parse.x options]   (any EXT with an EXT.bnf)"; exit 1
fi

# the grammar of an extension (none: empty)
grammar() {
  if [ -f "$1.bnf" ]; then echo "$1.bnf"
  elif [ "$1" = p ] && [ -f tpi.bnf ]; then echo tpi.bnf
  fi
}

# name, ext: PROG.c, or PROG alone (find its one source)
name="$1"
case "${name##*/}" in
  ?*.*) ext="${name##*.}"; name="${name%.*}";;
  *)    ext=; n=0
        for f in "$name".*; do
          e="${f##*.}"
          if [ -f "$f" ] && [ -n "`grammar $e`" ]; then
            ext="$ext $e"; n=$((n + 1))
          fi
        done
        if [ $n = 0 ]; then echo "mc: no $name.EXT with an EXT.bnf"; exit 1; fi
        if [ $n != 1 ]; then
          echo "mc: more than one:$ext (say which: $name.EXT)"; exit 1
        fi
        ext=${ext# };;
esac

# the grammar
bnf=`grammar $ext`
if [ -z "$bnf" ]; then echo "mc: .$ext: no $ext.bnf"; exit 1; fi
if [ "$bnf" = tpi.bnf ]; then echo "mc: no p.bnf yet: $bnf"; fi
src="$name.$ext"
[ -f "$src" ] || { echo "mc: no $src"; exit 1; }

rm $name.$ext.ivm 2>/dev/null

# the pre-pass: PROG.pp (no .EXT: not taken for a source itself)
if [ -f "$ext-pre.awk" ]; then
  awk -f "$ext-pre.awk" "$src" > "$name.pp" || exit 1
  src="$name.pp"
fi

. ./deps   # mk: its tools (the Makefile), SIM65

# the compiler: a .sql's has csv_read in its VM (parse-sql.x, as ./sql)
px=parse.x
if [ "$ext" = sql ]; then
  px=parse-sql.x
  mk parse-sql.x
else
  mk parse.x
fi

shift 2>/dev/null   # the rest: parse.x options, e.g. -c: don't run it

# -O0: no optimizations (the baseline: no -O, so no partial evaluation,
# no frame packing ...); else -O
opt=-O
for a in "$@"; do
  shift
  if [ "$a" = -O0 ]; then opt=; else set -- "$@" "$a"; fi
done
# ";; parse.x -DSAFE" in the source: its own parse.x options
flags=`sed -n 's/^;; parse\.x //p' $src | head -1`
time ./$px $opt -T $flags -v "$@" $bnf $src

# a pre-pass's image: PROG.pp.ivm -> PROG.EXT.ivm
if [ "$src" != "$name.$ext" ]; then
  for e in ivm sym; do [ -f "$src.$e" ] && mv "$src.$e" "$name.$ext.$e"; done
fi

echo
echo "=== parse.c: `./wcode parse.c` LOC ==="
echo "=== $bnf: `./wcode $bnf` LOC ==="
echo "=== $src: `./wcode $src` LOC ==="
echo
ls -ugGlf $src $name.$ext.ivm 2>/dev/null
echo
