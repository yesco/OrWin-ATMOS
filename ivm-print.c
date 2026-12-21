// Shared IVM bytecode pretty-printer + blob dump
//   #include "ivm-print.c" from tpi.c / parse.c
//   or:  cc -DIVM_PRINT_MAIN ivm-print.c -o ivm-print
//        ./ivm-print foo.ivm

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>

#ifndef UCHAR
#define UCHAR
typedef unsigned char uchar;
typedef uint16_t       word;
#endif

#ifndef IVM_PRINT_C
#define IVM_PRINT_C

// opcode table: operand bytes / slots / jumps (all bytecode walkers)
#include "ivm-walk.c"

// the blob header (BlobHeader)
#include "ivm-blob.c"

// ---- bytecode pretty-printer (existing) ---- 

// " string / # name at *pi: its bytes, then \0 and a newline
static void ivm_print_str(FILE *fp, const uchar *code, unsigned len, unsigned *pi) {
  unsigned i = *pi;

  do {
    fputc((int)code[i], fp);
    i++;
  } while (i < len && code[i] != 0);
  if (i < len) {
    fputs("\\0\n", fp);
    i++;
  }
  *pi = i;
}

static void ivm_print_one(FILE *fp, const uchar *code, unsigned len, unsigned *pi) {
  uchar c;
  unsigned i = *pi;

  if (i >= len) return;

  c = code[i];

  if (c == '"') {                         // " string
    fputc('\n', fp);
    ivm_print_str(fp, code, len, pi);
    return;
  }

  // a call: (vv), IVM_CALLX nn too (vv: nn)
  if (c == IVM_CALLX && i + 1 < len) {
    fprintf(fp, "(%02x) ", (unsigned)code[i + 1]);
    *pi = i + 2;
    return;
  }
  if (c >= 0xC0) {
    fprintf(fp, "(%02x) ", (unsigned)(c - 0xC0));
    *pi = i + 1;
    return;
  }
  if (c >= 0x80) {
    // zjp: jump forward if ACC == 0 - same as the "?G rr" it replaced
    fprintf(fp, "zj%02x ", (unsigned)(c & 0x3f));
    *pi = i + 1;
    return;
  }

  if (c < 32) {
    fprintf(fp, "<%02x> ", (unsigned)c);
    *pi = i + 1;
    return;
  }
  if (c == ' ') {
    fputs("_ ", fp);
    *pi = i + 1;
    return;
  }

  // \< vv \> vv \a: the sub-op as a char
  if (c == '\\' && i + 1 < len) {
    unsigned n = ivm_oplen(code + i);
    fprintf(fp, "\\%c", code[i + 1]);
    if (n == 3 && i + 2 < len) fprintf(fp, "%02x", code[i + 2]);
    fputc(' ', fp);
    *pi = i + n;
    return;
  }

  if (c > ' ' && c < 127) {
    unsigned n = ivm_oplen(code + i), k;

    // op then its operand bytes in hex; unknown / cut off: just the op
    if (!n || i + n > len) n = 1;
    fputc((int)c, fp);
    for (k = 1; k < n; k++)
      fprintf(fp, "%02x", code[i + k]);
    fputc(' ', fp);
    *pi = i + n;
    return;
  }

  fprintf(fp, "$%02x ", (unsigned)c);
  *pi = i + 1;
}

unsigned ivm_print_code_range(
  FILE *fp, const uchar *code, unsigned start,
  unsigned end, unsigned wrap)
{
  unsigned i = start;
  unsigned n = 0, bol = 1;
  word t;

  if (!code || end < start) return 0;

  // wrap: one line per statement-ish, each line starts with its code
  // offset; every jump shows its target: "t080f31 >0048"
  while (i < end) {
    unsigned before = i;
    uchar ch = code[i];

    if (wrap && !bol && (strchr("\"#tuvnB", ch) != NULL || (ch ^ 0x80) < 64)) {
      fputc('\n', fp);
      bol = 1;
      n = 0;
    }
    if (wrap && bol) fprintf(fp, "%04x  ", i);
    bol = 0;

    if (wrap && ch == '"') {
      ivm_print_str(fp, code, end, &i);
      bol = 1;
      continue;
    }

    ivm_print_one(fp, code, end, &i);
    if (i <= before) i = before + 1;

    // the target: relative to code, as ivm_jump() counts
    t = ivm_jump(code + before, (word)before);
    if (t != 0xffff) fprintf(fp, ">%04x ", t);

    if (wrap && ((strchr("tuvnGB_mN;XQ", ch) != NULL) || ++n >= wrap)) {
      fputc('\n', fp);
      bol = 1;
      n = 0;
    }
  }
  if (wrap && !bol) fputc('\n', fp);
  return i - start;
}

unsigned ivm_print_code(FILE *fp, const uchar *code, unsigned len) {
  return ivm_print_code_range(fp, code, 0, len, 10);
}

// ---- blob dump ----
//
// Layout (matches ivm.c comments / build_blob):
//   BlobHeader
//   call vectors... 0000
//   const words...
//   fp bytes
//   code
// data
// *
// Slot lines (word-aligned regions):
//   1234 V vector12:   0325  - name
//   1240 C constant03: 002a
//   1242 S string00:   0008  "hi"
//
// Bytecode: 8 bytes/line, global offset + internal offset, hexdump -C style.


static word ivm_rd16(const uchar *p) {
  return (word)(p[0] | ((word)p[1] << 8));
}

static void ivm_dump_str_preview(
  FILE *fp, const uchar *blob, unsigned len,
  word data_off, word val)
{
  unsigned pos;
  int n;

  /* val is data-relative offset, or already absolute inside [data,len) */
  if (val >= data_off && val < len)
    pos = val;
  else if ((unsigned)val + data_off < len)
    pos = (unsigned)val + data_off;
  else
    return;

  fputs("  \"", fp);
  for (n = 0; n < 40 && pos < len; n++, pos++) {
    uchar c = blob[pos];
    if (c == 0) break;
    if (c >= 32 && c < 127)
      fputc((int)c, fp);
    else
      fprintf(fp, "\\x%02x", (unsigned)c);
  }
  fputc('"', fp);
  if (pos < len && blob[pos] != 0)
    fputs("...", fp);
}

void ivm_dump_blob(FILE *fp, const uchar *blob, unsigned len) {
  BlobHeader h;
  unsigned off;
  unsigned i, nvec, nconst, code_len;
  word w;

  if (!blob || len < sizeof(BlobHeader)) {
    fprintf(fp, "ivm_dump_blob: too short (%u)\n", len);
    return;
  }

  // the file is the struct (little-endian words, as every host we run on)
  memcpy(&h, blob, sizeof(h));

    if (blob[0] != 'I' || blob[1] != 'V' || blob[2] != 'M' || blob[3] != 0) {
    fprintf(fp, "ivm_dump_blob: not an IVM blob (magic %02x %02x %02x %02x",
            blob[0], blob[1], blob[2], blob[3]);
    if (blob[0] >= 32 && blob[0] < 127 && blob[1] >= 32 && blob[1] < 127)
      fprintf(fp, " = '%c%c..'", blob[0], blob[1]);
    fprintf(fp, ").\n");
    fprintf(fp, "  Expected binary .ivm from the compiler (e.g. test-nums.ivm),\n");
    fprintf(fp, "  not a source/script file.\n");
    return;
  }

if (h.len == 0 || h.len > len)
    h.len = (word)len;

  fprintf(fp, "--- IVM BLOB dump (%u bytes) ---\n", (unsigned)h.len);
  // the field's offset in the file
  #define HOFF(f) (unsigned)offsetof(BlobHeader, f)
  fprintf(fp, "%04x  H  magic:      %c%c%c%c\n", 0u,
    blob[0], blob[1], blob[2], blob[3] ? blob[3] : ' ');
  fprintf(fp, "%04x  H  len:        %04x  (%u)\n", HOFF(len), h.len, h.len);
  fprintf(fp, "%04x  H  memsz:      %04x  (%u cells)\n", HOFF(memsz), h.memsz, h.memsz);
  fprintf(fp, "%04x  H  constidx:   %04x\n", HOFF(constidx), h.constidx);
  fprintf(fp, "%04x  H  pvec:       %04x%s\n", HOFF(pvec), h.pvec,
          h.pvec == 0xff ? "  (unused)" : "");
  fprintf(fp, "%04x  H  flags:      %04x%s\n", HOFF(flags), h.flags,
          h.flags & BLOB_SAFE ? "  (safe lisp)" : "");
  fprintf(fp, "%04x  H  main:       %04x\n", HOFF(main), h.main);
  fprintf(fp, "%04x  H  code:       %04x\n", HOFF(code), h.code);
  fprintf(fp, "%04x  H  call:       %04x\n", HOFF(call), h.call);
  fprintf(fp, "%04x  H  fp:         %04x\n", HOFF(fp), h.fp);
  fprintf(fp, "%04x  H  con:        %04x\n", HOFF(con), h.con);
  fprintf(fp, "%04x  H  data:       %04x\n", HOFF(data), h.data);
  fprintf(fp, "%04x  H  dataw:      %04x\n", HOFF(dataw), h.dataw);
  fprintf(fp, "%04x  H  bssw:       %04x  (len + %u)\n", HOFF(bssw), h.bssw,
          (unsigned)(h.bssw - h.len));
  #undef HOFF

  // ---- call vectors (through h.con; no 0000 terminator) ----
  if (h.call < h.len) {
    unsigned vend = h.con && h.con > h.call ? h.con : h.len;
    fprintf(fp, "-- vectors (then string consts / 0000) --\n");
    off = h.call;
    nvec = 0;
    while (off + 1 < vend) {
      w = ivm_rd16(blob + off);
      fprintf(fp, "%04x  V  vector%02u:   %04x", off, nvec, w);
      if (h.code && w >= h.code)
        fprintf(fp, "  code+%u", (unsigned)(w - h.code));
      fputc('\n', fp);
      nvec++;
      off += 2;
    }
  } else {
    off = sizeof(BlobHeader);
    nvec = 0;
  }

  // ---- constants: [string offs...][0000][ints...] (no reloc list) ----
  if (h.con && h.con < h.len) {
    unsigned con_end = h.fp && h.fp > h.con ? h.fp : (h.code && h.code > h.con ? h.code : h.len);
    unsigned max_words = (con_end > h.con) ? (con_end - h.con) / 2 : 0;
    unsigned seen0 = 0, bss = 0;

    if (h.constidx <= 253)
      nconst = (unsigned)(253 - h.constidx + 1);
    else
      nconst = max_words;
    if (nconst > max_words)
      nconst = max_words;

    // static arrays (bss): reloc words past the blob (>= len), offsets
    // into zeroed memory the loader sets aside; the largest is the end
    // marker: the bss size (not in the header, not in the file)
    for (i = 0; i < nconst; i++) {
      w = ivm_rd16(blob + h.con + i * 2);
      if (!w) break;
      if (w >= h.len && w - h.len > bss) bss = w - h.len;
    }

    fprintf(fp, "-- constants (%u words @ %04x) [strings..|0|ints] --\n", nconst, h.con);
    for (i = 0; i < nconst; i++) {
      unsigned slot = (h.constidx <= 253) ? (unsigned)(h.constidx + i) : i;
      off = h.con + i * 2;
      w = ivm_rd16(blob + off);
      if (!seen0) {
        if (w == 0) {
          seen0 = 1;
          fprintf(fp, "%04x  C  zero:        0000  slot=%02x  (reloc end + real 0)\n",
                  off, slot);
        } else if (w >= h.len) {
          fprintf(fp, "%04x  A  array%02u:    %04x  slot=%02x  bss+%u%s\n", off, i,
                  w, slot, w - h.len, w - h.len == bss ? "  (end: bss size)" : "");
        } else {
          fprintf(fp, "%04x  S  string%02u:   %04x  slot=%02x", off, i, w, slot);
          ivm_dump_str_preview(fp, blob, h.len, h.data, w);
          fputc('\n', fp);
        }
      } else {
        fprintf(fp, "%04x  C  constant%02u: %04x  slot=%02x : %5u  $%04x\n",
                off, i, w, slot, (unsigned)w, (unsigned)w);
      }
    }
    if (bss)
      fprintf(fp, "-- bss (static arrays): %u bytes, zeroed after the blob,"
                  " not in the file --\n", bss);
  }

  // ---- frame bases (bytes) ---- 
  if (h.fp && h.fp < h.len && h.code > h.fp) {
    unsigned fp_end = h.code;

    fprintf(fp, "-- frame bases --\n");
    for (off = h.fp, i = 0; off < fp_end; off++, i++) {
      fprintf(fp, "%04x  F  frame%02u:    %02x\n", off, i, blob[off]);
    }
  }

  // ---- bytecode ---- 
  if (h.code && h.code < h.len) {
    unsigned code_end = h.data && h.data > h.code ? h.data : h.len;
    code_len = code_end - h.code;

    // pad note: prefer even start
    fprintf(fp, "-- bytecode (%u bytes @ %04x) --\n", code_len, h.code);

    for (off = h.code; off < code_end; ) {
      unsigned line = (unsigned)(off - h.code);
      unsigned nb = code_end - off;
      unsigned k;

      if (nb > 8) nb = 8;

      fprintf(fp, "%04x  B  +%04x  ", off, line);

      for (k = 0; k < 8; k++) {
        if (k < nb)
          fprintf(fp, "%02x ", blob[off + k]);
        else
          fputs("   ", fp);
      }

      fputs(" |", fp);

      for (k = 0; k < nb; k++) {
        uchar c = blob[off + k];

        fputc((c >= 32 && c < 127) ? (int)c : '.', fp);
      }

      fputs("|\n", fp);
      off += nb;
    }
  }

  // ---- data (string bytes) ---- a
  if (h.data && h.data < h.len) {
    unsigned data_len = h.len - h.data;

    fprintf(fp, "-- data (%u bytes @ %04x) --\n", data_len, h.data);

    for (off = h.data; off < h.len; ) {
      unsigned line = (unsigned)(off - h.data);
      unsigned nb = h.len - off;
      unsigned k;

      if (nb > 8) nb = 8;
      fprintf(fp, "%04x  D  +%04x  ", off, line);
      for (k = 0; k < 8; k++) {
        if (k < nb)
          fprintf(fp, "%02x ", blob[off + k]);
        else
          fputs("   ", fp);
      }

      fputs(" |", fp);

      for (k = 0; k < nb; k++) {
        uchar c = blob[off + k];

        fputc((c >= 32 && c < 127) ? (int)c : '.', fp);
      }
      fputs("|\n", fp);
      off += nb;
    }
  }

  fprintf(fp, "--- end blob ---\n");

  fprintf(fp, "\n\n--- BYTECODE (%u bytes) ---\n", code_len);
  ivm_print_code(fp, blob + h.code, code_len);
  fprintf(fp, "\n--- BYTECODE (%u bytes) ---\n\n", code_len);
}

#endif // IVM_PRINT_C

#ifndef MAIN

int main(int argc, char **argv) {
  FILE *f;
  uchar *buf;
  long sz;
  const char *path;

  // - get arg filename
  if (argc < 2) {
    fprintf(stderr, "usage: %s file.ivm\n", argv[0]);
    return 1;
  }

  // - open file
  path = argv[1];
  f = fopen(path, "rb");
  if (!f) {
    // try path.ivm
    char alt[512];

    snprintf(alt, sizeof(alt), "%s.ivm", path);
    f = fopen(alt, "rb");
    if (f)
      path = alt;
    else {
      perror(argv[1]);
      return 1;
    }
  }

  // - get size for malloc
  if (fseek(f, 0, SEEK_END) != 0) {
    perror("seek");
    fclose(f);
    return 1;
  }
  sz = ftell(f);
  if (sz < 0 || sz > 8 * 1024 * 1024) {
    fprintf(stderr, "bad size %ld\n", sz);
    fclose(f);
    return 1;
  }

  // - allocate
  rewind(f);
  buf = (uchar *)malloc((size_t)sz);
  if (!buf) {
    fprintf(stderr, "oom\n");
    fclose(f);
    return 1;
  }

  // - read
  if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
    perror("read");
    free(buf);
    fclose(f);
    return 1;
  }
  fclose(f);

  ivm_dump_blob(stdout, buf, (unsigned)sz);

  free(buf);
  return 0;
}
#endif // MAIN

