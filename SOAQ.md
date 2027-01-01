# SOAQ: Stream OAQ, rows sorted by memcmp (sketch, 2026-12-30)

A .soaq file: a header, three lines, then the rows in binary.
csv2soaq.c writes it from a csv: a stored table, read as a leaf by
any query, no parse (SQL.md "Storage").

The design criterion, as everywhere: the smallest code, live on
the 6502. Each choice below keeps the reader a few short routines.

    SOAQ 1 any text       magic, version, free text
    n t1 t2 .. tn         the types: n OAQ, n type bytes
    a,b,c                 the column names (or an empty line)
    <the rows>            binary, to EOF

- line 2: the column count (OAQ, one byte up to 127), then one
  byte a column, then a newline
- line 3: the names, comma separated. Empty: no names, the reader
  calls them A B C D ..
- a row: its fields concatenated. No row delimiter, no lengths:
  each field ends itself (its type says how)

## The rule: prefix free, ordered

Every field's encoding is prefix free and orders like its values.
Then memcmp of two rows orders them as ORDER BY a, b, c:
- equal fields: the same bytes, the next field decides
- different fields: they differ at a byte both have (prefix free),
  that byte decides, the rest never looked at
- rows of different lengths: memcmp(a, b, min(la, lb)) is enough,
  equal there means equal rows
- group by k columns: the first k fields' bytes are the key

The key columns go first: csv2soaq takes the columns in the order
given.

One value, one encoding: always the shortest (no overlong forms),
else two equal values compare unequal. A decoder may take longer
forms, the encoder never writes them.

## The type byte

    bits       means
    hibit      nullable (shows inverse on most 8 bit machines)
    case 0x20  lower: ASC, upper: DESC (every byte complemented)
    the rest   the letter

    unsigned  signed  width   bytes
    b         h       1 byte  1
    w         i       2       1-3
    q         j       4       1-5
    o         k       8       1-9
    s                 string  n+2

- signed adds one byte, the tag (below)
- nullable adds nothing: NULL is ff alone, a value never starts
  with ff. Except b: all 256 bytes are values, a nullable b has a
  tag byte
- b h: the byte itself, no routine (h: after its tag)
- a bool is a b: 0 false, 1 true (as the VM's and Lisp's), one
  byte each, false < true
- the reader: BMI on the type byte, then a CMP #$FF on the field's
  first byte: NULL. AND #$20, a DESC column: EOR #$FF each byte

## The numbers: the domain's width

The domain picks the encoding, not the value: woaq (w i), qoaq
(q j), ooaq (o k), of the value's bits (oaq.c). One routine under
them all, oaqn, on the value's bytes:
- fe is all bits set of the width: w 0xffff, q 0xffffffff
- fd xx is the top 256 of the width, fc..fa the ffs above 2..4
  bytes
- unsigned it's the maximum, the biggest bytes too: ordered
- signed the same bits are -1, -256..-1: the tag fixes their order

    byte    w         q          o          untyped  tagged
    00..7f  1 0       1 0        1 0        1 0      00 -NULL
    80..ef  2 128     2 128      2 128      2 128    -
    f0      3 28672   3 28672    3 28672    3 28672  -
    f1      -         4 2^16     4 2^16     4 2^16   -
    f2      -         5 2^24     5 2^24     5 2^24   -
    f3      -         -          6 2^32     6 2^32   -
    f4      -         -          7 2^40     7 2^40   -
    f5      -         -          8 2^48     8 2^48   -NaN
    f6      -         -          9 2^56     9 2^56   -INF
    f7      -         -          -          NEG      NEG
    f8      -         -          -          POS      POS
    f9      -         -          -          code     +INF
    fa      -         -          5 top2^32  5 -2^32  +NaN
    fb      -         4 top2^24  4 top2^24  4 -2^24  -
    fc      -         3 top2^16  3 top2^16  3 -2^16  -
    fd      2 top256  2 top256   2 top256   2 -256   -
    fe      1 T       1 T        1 T        1 -1     -
    ff      NULL      NULL       NULL       NULL     +NULL

A cell: the bytes, where that range starts. T is the domain's max
(all bits set), "top 2^n" its top 2^n values. Untyped: no domain,
the ffs above are negatives. Tagged: a tag byte. oaq.c's tests
check each domain against this table.

Untyped, f5 f6 fa are values and f9 the code change: no room for
+-INF, +-NaN. A value never starts with f7 f8, so a tag pair could
hold them, ordered as the tagged column:
- f7 f7 (neg,neg): -NaN
- f7 f8 (neg,pos): -INF
- f8 f7 (pos,neg): +INF
- f8 f8 (pos,pos): +NaN

- o: from 2^56 to the top 2^32 it takes 9 bytes (a reversed µs
  timestamp lands there). The ffs above stop at 4 bytes: the tags
  took their slots

## The tags and NULL

    byte  means
    00    -NULL, sorts first (in a tag byte only)
    f5    -NaN
    f6    -INF
    f7    NEG: a negative value follows
    f8    POS: a positive value follows
    f9    +INF (untyped streams: code change)
    fa    +NaN
    ff    +NULL, sorts last (in any field, tag or value)

- signed: f7 / f8 orders the negatives first. As bits they sort
  after the positives (8000..ffff in a word): the tag fixes that
- NULL is ff, always: a number's first byte, a string's, a tag.
  One test for every type, no per column NULL codes, no pass over
  the data to find a free value
- nulls last, as Postgres and DuckDB. DESC complements it: 00,
  first. Nulls first on an ASC column: a tag byte's 00 (a signed
  column has one)

f9, when does it mean what? A value never starts with f7 f8 f9,
so a reader that doesn't know what comes next (an untyped stream)
can read them as tags where a value could start: there f9 is the
code change, f5 f6 fa are values. A typed SOAQ field knows its
type: an unsigned field's first byte is a value or ff, a signed
field's is its tag byte (the table's tagged column), f9 +INF.

## s: string (soaq)

One type for strings and blobs: a string is a blob without zeros.

    bytes   means
    00 m    a run of 256-m zeros (m 01..ff: 255..1 zeros)
    00 00   the end
    fe      first: the next byte is the string's (fe or ff)
    01..ff  as is

- "ab" 61 62 00 00 sorts before "abc" 61 62 63 00 00 (00 < 63)
- a zero run costs two bytes, whatever its length (<= 255);
  longer: the next run
- a zero run sorts "funny": "a\0" 61 00 ff 00 00 after "a\0\0" 61
  00 fe 00 00. Accepted: still distinct, still prefix free, only
  data with zeros affected
- the end costs two bytes (00 00): the price of one routine
- NULL is ff: a string starting with fe or ff gets an fe before
  it (fe fe, fe ff), still ordered. UTF-8 never has fe ff: text
  never pays
- path keys (oafs.c: FF for a directory's /, 00 before the
  name): the leading FF escaped fe ff, each 00 a zero run 00 ff.
  00 ff still sorts below ff: a directory's files before its
  subdirectories

## No terminator: the UTF-8 idea

UTF-8 never has f5..ff: a string could end at the next field's
first byte, if that is f5..ff (a tag), no 00 00 written. The order
breaks: the end must be the smallest byte. "ab" then f8 sorts
after "abc" (f8 > 63). It works only after the key, in the
columns never compared (a payload), and in untyped streams
(below).

## Two rows

    SOAQ 1 test
    03 69 f3 f7           3 columns: i, s nullable, w nullable
    a,b,c

    csv     -7,,1000
    bytes   f7 fd f9   ff   83 e8
            a = -7     b    c = 1000

    csv     3,abc,
    bytes   f8 03   61 62 63 00 00   ff
            a = 3   b = "abc"        c

memcmp: f7 < f8, -7's row first.

## Untyped streams (not ordered)

A serialization, self describing, no schema: numbers by default,
text after a code change. Not ordered, not for keys.

- numbers: as the table's untyped column. No domain: the ffs above
  are negatives (fe -1, fd xx -256..-2)
- f9: text follows, UTF-8
- text ends at any byte f5..ff (never in UTF-8): that byte is a
  number's, read at once, no overhead
- two strings in a row: f9 "a" f9 "b". An empty one: f9, then a
  byte f5..ff

A number after text must start f5..ff ("overlong"):
- a positive: f8, then the value (f8 03: 2 bytes)
- -1: fe; NULL: ff
- negatives: fa..fd start them already
- f0..f4 can't: they start 4 byte UTF-8 chars

Inside text, the bytes UTF-8 never has:
- a stray 10xxxxxx (no lead before it): a tag, 0..63 (as a
  protocol buffer's field number). The reader counts a lead's
  continuation bytes (1..3) to tell them apart
- C1 then a woaq: a tag number, 64 and up
- C0 80: NUL (Java's modified UTF-8), a 0 inside a 00 terminated
  string
- C0 81..bf: reserved, the escape hatch

Open: a blob (bytes f5..ff can't be text): a tag saying "blob",
then its length and the bytes, maybe.

## Later

- f float: the IEEE trick (positive: the sign bit set, negative:
  all bits flipped), 4 / 8 bytes
- a signed column as unsigned with a bias (v - min, in the
  header): no tag byte
- csv2soaq -s: the rows sorted (memcmp), a stored index

## oaq.c (2027-01-01)

- NULL high: ff NULL, fe all bits set, fd xx the top 256, fc..fa
  the ffs above 2..4 bytes; f7 f8 f9 tags (was: ff all bits set,
  NULL only in a tag byte)
- woaq / qaow: the original OAQ / QAO, for the new layout. The
  6502's, and the most common: straight byte tests, no loops.
  cc65: 548 bytes, the generic pair 829
- the generic oaqn / qaon for q and o (ARM, hosts), on the value's
  bytes (little endian), 00s or ffs above
- names by the SOAQ letters: woaq qoaq ooaq, signed ioaq joaq
  koaq, the string soaq; the decoders qaow qaoq qaoo qaoi qaoj
  qaok qaos. ooaq: OAQ_U64, host only (cc65 has no 64 bit ints)
- fixed on the way (2026-12-30): LOAQ's 65535 was -1's ff; QAOL
  wrote through a NULL; StrOAQ wrote 00 k, not 00 256-k; QAOStr
  lost the rest after a zero
- the tests: oaq.c's main, each part under its #ifdef (./oaq sets
  them all): every word, every value near a range edge of q and
  o (signed too), each domain's ranges against the table, strings
  over 00 01 61 fe ff
