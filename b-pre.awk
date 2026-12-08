# b-pre.awk - ./mc's pre-pass for a .b: writef(), string escapes, start()
#   LET start()  ->  LET main()   (the IVM entry)
#   writef("n=%n*n", x)  ->  { writes("n=") writen(x) newline() }
# One writef per line, closing ) on the same line. Formats: %n %s %c %%

# - quoted text: BCPL * escapes to C escapes
function esc(s,   r, i, c) {
  r = ""
  for (i = 1; i <= length(s); i++) {
    c = substr(s, i, 1)
    if (c == "*") {
      c = substr(s, ++i, 1)
      if (c == "n" || c == "N") r = r "\\n"
      else if (c == "t" || c == "T") r = r "\\t"
      else if (c == "\"" || c == "'" || c == "*")
        r = r (c == "*" ? "*" : "\\" c)
      else r = r c
    } else if (c == "\\") r = r "\\\\"
    else r = r c
  }
  return r
}

# - literal piece (still BCPL escapes: strings() does them)
function lit(s) { return s == "" ? "" : " writes(\"" s "\")" }

# - one writef: format and argument text
function writef(f, args,   out, a, n, d, i, c, cur, piece, k) {
  n = 0; d = 0; cur = ""
  for (i = 1; i <= length(args); i++) {
    c = substr(args, i, 1)
    if (c == "(") d++
    if (c == ")") d--
    if (c == "," && d == 0) { if (cur != "") a[n++] = cur; cur = "" }
    else cur = cur c
  }
  if (cur != "") a[n++] = cur

  out = "{"; piece = ""; k = 0
  for (i = 1; i <= length(f); i++) {
    c = substr(f, i, 1)
    if (c == "*") { piece = piece c substr(f, ++i, 1) }
    else if (c == "%") {
      c = substr(f, ++i, 1)
      if (c == "%") { piece = piece "%"; continue }
      out = out lit(piece); piece = ""
      if (c == "n")      out = out " writen(" a[k++] ")"
      else if (c == "s") out = out " writes(" a[k++] ")"
      else if (c == "c") out = out " wrch(" a[k++] ")"
      else { print "writef: bad %" c > "/dev/stderr"; exit 1 }
    } else piece = piece c
  }
  return out lit(piece) " }"
}

# - all "..." and '.' in a line, not in // comments
function strings(s,   r, i, c, q, body) {
  r = ""
  for (i = 1; i <= length(s); i++) {
    c = substr(s, i, 1)
    if (c == "/" && substr(s, i + 1, 1) == "/") return r substr(s, i)
    if (c != "\"" && c != "'") { r = r c; continue }
    q = c; body = ""
    while (++i <= length(s) && (c = substr(s, i, 1)) != q) {
      body = body c
      if (c == "*") body = body substr(s, ++i, 1)
    }
    r = r q esc(body) q
  }
  return r
}

# - each line (// comments kept as they are)
{
  line = $0
  if (line !~ /^[ \t]*\/\// &&
      match(line, /writef[ \t]*\([ \t]*"([^"*]|\*.)*"/)) {
    head = substr(line, 1, RSTART - 1)
    m = substr(line, RSTART, RLENGTH)
    rest = substr(line, RSTART + RLENGTH)
    sub(/^writef[ \t]*\([ \t]*"/, "", m); sub(/"$/, "", m)
    d = 1
    for (i = 1; i <= length(rest); i++) {
      c = substr(rest, i, 1)
      if (c == "(") d++
      if (c == ")" && --d == 0) break
    }
    line = head writef(m, substr(rest, 1, i - 1)) substr(rest, i + 1)
  }
  if (match(line, /^[ \t]*[Ll][Ee][Tt][ \t]+/) &&
      tolower(substr(line, RLENGTH + 1)) ~ /^start[ \t]*\(/)
    line = substr(line, 1, RLENGTH) "main" substr(line, RLENGTH + 6)
  print strings(line)
}
