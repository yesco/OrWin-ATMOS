# hs-pre.awk - ./mc's pre-pass for a .hs: Haskell's layout as { ; }
#
#   main = do               main = do { putStrLn "hi"
#     putStrLn "hi"   ->      ; print 42 }
#     print 42              ;
#
# Line for line (errors say PROG.pp:LINE), the Report's layout
# algorithm, simplified (HASKELL.md "Layout"):
#   - do of where let: a block, its column the next token's (on the
#     same line, or the next line's first). A source { after it: none
#   - a line at the block's column: a new item, ; before it
#   - a line left of it: the block closes (} at the end of the line
#     before)
#   - let .. in: the in closes the let's block
#   - the top level is a block at column 1: each declaration ends with ;
# _ (a wildcard) is a name of its own: _1 _2 ...
# Dropped (a blank line): type signatures (name :: ..), import, module
#
# foldM, its function first (one line): the bounds before the body,
# the accumulator and the index named (hs.bnf's loop, a call needs
# all its arguments)
#   foldM (f x) z [a .. b]       foldM z [a .. b] $ \fold'c fold'i
#                                  -> f x fold'c fold'i
#   foldM (\c i -> e) z [a .. b] foldM z [a .. b] $ \c i -> e

# foldM (f ..) z [a .. b]: the function after the bounds (above)
function foldm(s,   i, j, d, f, rest) {
  i = index(s, "foldM (")
  if (!i) return s
  j = i + 7
  for (d = 1; j <= length(s) && d; j++) {
    if (substr(s, j, 1) == "(") d++
    if (substr(s, j, 1) == ")") d--
  }
  f = substr(s, i + 7, j - i - 8)
  rest = substr(s, j)
  sub(/^[ \t]+/, "", rest)
  if (f !~ /^\\/) f = "\\fold'c fold'i -> " f " fold'c fold'i"
  return substr(s, 1, i - 1) "foldM " rest " $ " f
}

# the column of a line's first token (a tab: to the next 8)
function indent(s,   i, c, n) {
  n = 0
  for (i = 1; i <= length(s); i++) {
    c = substr(s, i, 1)
    if (c == " ") n++
    else if (c == "\t") n = n - n % 8 + 8
    else break
  }
  return n + 1
}

# a blank line, or only a comment
function blank(s) {
  return s ~ /^[ \t]*$/ || s ~ /^[ \t]*--/
}

# the block opened: push its column (0: the next line's first token)
function push(col, kind) {
  ncol++
  col_at[ncol] = col
  kind_at[ncol] = kind
}

# close the innermost block: a } after the last line kept
function close_one() {
  out[last] = out[last] " }"
  ncol--
}

# the line's tokens: a block keyword opens one. Returns the line with
# its { (and a let's } before an in on the same line). Skips strings,
# chars, -- comments
function scan(s,   r, i, c, w, j, n, kw) {
  r = ""
  n = length(s)
  i = 1
  while (i <= n) {
    c = substr(s, i, 1)

    # a comment: the rest of the line
    if (substr(s, i, 2) == "--") { r = r substr(s, i); break }

    # a string or a char literal: as it is
    if (c == "\"" || (c == "'" && substr(s, i + 2, 1) == "'")) {
      j = i + 1
      while (j <= n && substr(s, j, 1) != c) j += substr(s, j, 1) == "\\" ? 2 : 1
      r = r substr(s, i, j - i + 1)
      i = j + 1
      continue
    }

    # a word: a block keyword, or in
    if (c ~ /[A-Za-z_]/) {
      j = i
      while (j <= n && substr(s, j, 1) ~ /[A-Za-z0-9_']/) j++
      w = substr(s, i, j - i)

      # _: a name of its own (each one: _1 _2 ..), a pattern's wildcard
      if (w == "_") w = "_" ++nwild
      r = r w
      i = j

      # in: closes the innermost let
      if (w == "in" && ncol && kind_at[ncol] == "let") {
        r = substr(r, 1, length(r) - 2) "} in"
        ncol--
        continue
      }
      if (w != "do" && w != "of" && w != "where" && w != "let") continue

      # a source {: no layout
      while (i <= n && substr(s, i, 1) ~ /[ \t]/) { r = r substr(s, i, 1); i++ }
      if (substr(s, i, 1) == "{") continue

      # the block: the next token's column (none on this line: the next's)
      r = r "{ "
      kw = substr(s, i) ~ /^(--.*)?$/ ? 0 : length(r) - 1
      push(kw ? colof(s, i) : 0, w)
      continue
    }
    r = r c
    i++
  }
  return r
}

# the column of s[i] (tabs as indent's)
function colof(s, i,   k, col) {
  col = 0
  for (k = 1; k < i; k++)
    if (substr(s, k, 1) == "\t") col = col - col % 8 + 8
    else col++
  return col + 1
}

BEGIN { ncol = 1; col_at[1] = 1; kind_at[1] = "top"; last = 0; n = 0 }

{
  line = foldm($0)
  n++
  out[n] = ""

  # dropped: signatures, import, module (a blank line)
  if (line ~ /^[a-z_][A-Za-z0-9_']*[ \t]*::/ || line ~ /^(import|module)[ \t]/) {
    out[n] = ""
    next
  }
  if (blank(line)) { out[n] = line; next }

  c = indent(line)

  # a block waiting for its column: this line's first token
  if (col_at[ncol] == 0) {
    col_at[ncol] = c
    out[n] = scan(line)
    last = n
    next
  }

  # left of blocks: close them; at one's column: a new item
  while (ncol > 1 && c < col_at[ncol]) close_one()
  pre = ""
  if (c == col_at[ncol] && last) pre = ncol == 1 ? "" : "; "
  if (c == col_at[ncol] && ncol == 1 && last) out[last] = out[last] " ;"
  out[n] = pre scan(line)
  last = n
}

END {
  while (ncol > 1) close_one()
  if (last) out[last] = out[last] " ;"
  for (i = 1; i <= n; i++) print out[i]
}
