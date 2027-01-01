// ivm-image.c - the host compiler's -o: a program image for a target
// (sim65 .sim, oric .tap), with ivm-lib from ivm-lib-TARGET.bin (./mklib)
//
// The image the 6502 build writes (ivm.c jit_layout, jit_image, jit_save),
// but laid out for the target, not where the compiler happens to run:
//
//   [hdr][ivm-lib: a startup part .. a cut][mem[]][strings][0 gap][JIT code]
//   -z: [hdr][ivm-lib][strings][0 gap][JIT code][mem[] image: zp copy source]
//
// The lib: its startup where mklib linked it, then only the units the
// code needs (and what they need), packed one after another and
// relocated (the .bin's units and relocations, mklib). No units (the arm
// lib): from the startup up to a cut. Its patched operands and vars are
// set in a copy of it.
// Included by ivm.c (HOSTSIM, after jit_targets[]).

// the .bin: "IVML" 1 target\0 org.w len.w nsym.w { addr.w name\0 }* bytes
static uchar *hl_file;          // all of it
static word   hl_org, hl_len;   // address of hl_lib[0], its length
static uchar *hl_syms;          // the symbol table in it
static word   hl_nsym;
// hl_lib (ivm-jit.c): its bytes, NULL while running in cpu6502.c

// the units (the .bin's tail, mklib): bytes that stay together. Unit 0
// is the startup, it doesn't move; the others an image packs after it,
// only those its code needs (and what they need)
#define HL_NU 192                // a unit number is a byte (the .bin's dep.b)
static word   hl_nu, hl_ub[HL_NU], hl_ue[HL_NU];   // lib offsets: beg end
static uchar  hl_und[HL_NU], *hl_udep[HL_NU];      // what each needs
static uchar  hl_use[HL_NU];    // the code called into it
static uchar  hl_inc[HL_NU];    // in the image
static word   hl_unew[HL_NU];   // its address there
static word   hl_nrel;          // relocations: off.w kind.b target.w
static uchar *hl_rel;
#ifndef LIB_NOPAGEPAD
static word   hl_nloop;         // loops kept in one page: beg.w end.w
static uchar *hl_loop;
static word   hl_upad[HL_NU];   // the gap before it (hl_layout)
#endif

// address of lib symbol name ("_opmul"), 0 if none
static word hl_sym(const char *name) {
  const uchar *p = hl_syms;
  word i;

  for (i = 0; i < hl_nsym; i++) {
    if (!strcmp((const char *)p + 2, name)) return (word)(p[0] | p[1] << 8);
    p += 2 + strlen((const char *)p + 2) + 1;
  }
  printf("%%JIT: ivm-lib has no %s\n", name);
  return 0;
}

// hl_has: 1 if the lib has symbol name (no message: an optional one)
static uchar hl_has(const char *name) {
  const uchar *p = hl_syms;
  word i;

  for (i = 0; i < hl_nsym; i++) {
    if (!strcmp((const char *)p + 2, name)) return 1;
    p += 2 + strlen((const char *)p + 2) + 1;
  }
  return 0;
}

#define HL(a) (hl_lib + (word)((a) - hl_org))

int arm_host_image(uchar *blob, const char *outfile);
    // the lib byte at address a

// the unit lib address a is in, 0xff if none
static uchar hl_unit(word a) {
  word o = (word)(a - hl_org);
  uchar k;

  if (a < hl_org) return 0xff;
  for (k = 0; k < hl_nu; k++)
    if (o >= hl_ub[k] && o < hl_ue[k]) return k;
  return 0xff;
}

// lib address a in the image (packed); not in it yet: as it is
static word hl_map(word a) {
  uchar k = hl_unit(a);

  if (k == 0xff || !k || !hl_inc[k]) return a;
  return (word)(hl_unew[k] + (word)(a - hl_org - hl_ub[k]));
}

// the code uses lib address a: its unit is needed. Its address in the image
static word hl_at(word a) {
  uchar k = hl_unit(a);

  if (k != 0xff) hl_use[k] = 1;
  return hl_map(a);
}

// the code uses lib symbol name: its address in the image
static word hl_ref(const char *name) { return hl_at(hl_sym(name)); }

// lib symbol name: in the image (its unit laid out)? A cut, or not
// in this lib (ivm-lib-arm-z.bin: no _opflush): no
static uchar hl_in(const char *name) {
  uchar k;

  if (!hl_nu || !hl_has(name)) return 0;
  k = hl_unit(hl_sym(name));
  return (uchar)(k != 0xff && hl_inc[k]);
}

// word i of the lib's table name (_ivmlib_libv: x / y's routines)
static word hl_vec(const char *name, uchar i) {
  uchar *p = HL(hl_sym(name) + 2 * i);
  return hl_at((word)(p[0] | p[1] << 8));
}

// what the code used, and what those need, into the image.
// 1: more than it had (lay out and compile again)
static uchar hl_more(void) {
  uchar k, j, more = 0, again = 1;

  for (k = 1; k < hl_nu; k++)
    if (hl_use[k] && !hl_inc[k]) hl_inc[k] = more = 1;
  while (again)
    for (again = 0, k = 1; k < hl_nu; k++)
      if (hl_inc[k])
        for (j = 0; j < hl_und[k]; j++)
          if (!hl_inc[hl_udep[k][j]]) hl_inc[hl_udep[k][j]] = more = again = 1;
  return more;
}

// the units in the image, one after another after the startup (unit 0).
// A loop may cross a page there (+1 c a turn): TODO.md "Lib units".
//
// Pads (on; -DLIB_NOPAGEPAD: off). A unit whose loop would cross a
// page moves up to the next page instead. The gap is never run (a unit
// ends in a jump / rts). Each pad is shown: an %Info line when it pads,
// and its own line in MEMMAP.
//
// Measured (2026-12-07, zsim, ptest-host.result = the cut images):
// without it 22 tests were 1-5% slower, almost all _opputnum's digit
// loop (16 turns a digit) across a page. With it, 10 B more an image:
//
//   test         result      without     with pads   bytes
//   addr         17,061       17,941        17,061   1097 1087 1097
//   ternary      10,206       10,665        10,206   1043 1033 1043
//   incdec       57,851       60,482        57,757   2309 2197 2207
//   string       28,650       29,622        28,642   2144 1862 1872
//   opts      1,365,348    1,406,298     1,405,502   1368 1256 1266
//
// arrayinit pluseq swap cse peekpoke loops: back to the result or
// faster too. opts stays +3%: where its JIT code lands, not the lib.
// Every image still as small as with the cuts, or smaller.
//
// Returns: the lib's end
static word hl_layout(void) {
  word at = (word)(hl_org + hl_ue[0]);
  uchar k;
#ifndef LIB_NOPAGEPAD
  word i, b, e;
  uchar *l;
#endif

  for (k = 1; k < hl_nu; k++)
    if (hl_inc[k]) {
    #ifndef LIB_NOPAGEPAD
      hl_upad[k] = 0;
      for (i = 0, l = hl_loop; i < hl_nloop; i++, l += 4) {
        b = (word)(l[0] | l[1] << 8);
        e = (word)(l[2] | l[3] << 8);
        if (b < hl_ub[k] || b >= hl_ue[k]) continue;
        b = (word)(at + b - hl_ub[k]);
        e = (word)(at + e - 1 - hl_ub[k]);
        if (b >> 8 == e >> 8) continue;
        hl_upad[k] = (word)(hl_upad[k] + 0x100 - (b & 0xFF));
        at = (word)(at + 0x100 - (b & 0xFF));
      }
    #endif
      hl_unew[k] = at;
      at = (word)(at + hl_ue[k] - hl_ub[k]);
    }
  return at;
}

// unit k's name: its first symbol ("?" if none)
static const char *hl_uname(uchar k) {
  const uchar *p = hl_syms;
  const char *n = "?";
  word i, a, best = 0xffff;

  for (i = 0; i < hl_nsym; i++) {
    a = (word)((p[0] | p[1] << 8) - hl_org);
    if (a >= hl_ub[k] && a < hl_ue[k] && a < best &&
        strncmp((const char *)p + 2, "_ivmlib_cut", 11)) {
      best = a;
      n = (const char *)p + 2;
    }
    p += 2 + strlen((const char *)p + 2) + 1;
  }
  return n;
}

#ifndef LIB_NOPAGEPAD
// each pad the final layout has: one line (the user sees what it costs)
static void hl_padinfo(void) {
  uchar k;

  for (k = 1; k < hl_nu; k++)
    if (hl_inc[k] && hl_upad[k])
      printf("%%Info: lib: PAD %u bytes before %s at $%04X: its loop in "
             "one page\n", hl_upad[k], hl_uname(k), hl_unew[k]);
}
#endif

// the image's lib, libbeg .. libend, into dst: the startup from libbeg,
// the units, then every address in them relocated
static void hl_pack(uchar *dst, word libbeg, word libend) {
  word i, loc, v, o = (word)(hl_org + hl_ue[0]);
  uchar k, *r, *d;

  memset(dst, 0, (word)(libend - libbeg));
  memcpy(dst, HL(libbeg), (word)(o - libbeg));
  for (k = 1; k < hl_nu; k++)
    if (hl_inc[k])
      memcpy(dst + (word)(hl_unew[k] - libbeg), hl_lib + hl_ub[k],
             (word)(hl_ue[k] - hl_ub[k]));

  for (i = 0, r = hl_rel; i < hl_nrel; i++, r += 5) {
    loc = (word)(hl_org + (r[0] | r[1] << 8));
    k = hl_unit(loc);
    if (k == 0xff || (k ? !hl_inc[k] : loc < libbeg)) continue;
    v = (word)(hl_org + (r[3] | r[4] << 8));
    if (hl_unit(v) && !hl_inc[hl_unit(v)])
      printf("%%JIT: lib $%04X: needs $%04X, not in the image\n", loc, v);
    v = hl_map(v);
    d = dst + (word)(hl_map(loc) - libbeg);
    if (d >= dst + (word)(libend - libbeg)) continue;
    if (r[2] == 'W') { d[0] = (uchar)v; d[1] = (uchar)(v >> 8); }
    else if (r[2] == 'L') d[0] = (uchar)v;
    else d[0] = (uchar)(v >> 8);
  }
}
static void hl_b(const char *s, uchar v) { *HL(hl_sym(s)) = v; }
static void hl_w(const char *s, word v) {
  uchar *p = HL(hl_sym(s));
  p[0] = (uchar)v; p[1] = (uchar)(v >> 8);
}

// load ivm-lib-TARGET.bin. 0: none
static int hl_load(const char *target) {
  char f[80];
  FILE *fp;
  long n;
  uchar *p, *end;
  word i;

  sprintf(f, "ivm-lib-%.40s.bin", target);
  if (!(fp = fopen(f, "rb"))) { printf("%%JIT: no %s (./mklib)\n", f); return 0; }
  fseek(fp, 0, SEEK_END);
  n = ftell(fp);
  fseek(fp, 0, SEEK_SET);
  free(hl_file);
  hl_file = (uchar *)malloc((size_t)n + 1);
  if (!hl_file || fread(hl_file, 1, (size_t)n, fp) != (size_t)n) n = 0;
  fclose(fp);
  end = hl_file + n;
  if (n < 12 || memcmp(hl_file, "IVML", 4) || hl_file[4] != 1) {
    printf("%%JIT: %s: not an ivm-lib (./mklib)\n", f);
    return 0;
  }
  p = hl_file + 5;
  if (strcmp((const char *)p, target)) {
    printf("%%JIT: %s is for %s\n", f, p);
    return 0;
  }
  p += strlen((const char *)p) + 1;
  hl_org  = (word)(p[0] | p[1] << 8);
  hl_len  = (word)(p[2] | p[3] << 8);
  hl_nsym = (word)(p[4] | p[5] << 8);
  hl_syms = p += 6;
  for (i = 0; i < hl_nsym && p < end; i++) p += 2 + strlen((const char *)p + 2) + 1;
  if (p + hl_len > end) { printf("%%JIT: %s: cut short\n", f); return 0; }
  hl_lib = p;

  // units and relocations (mklib), if there: only the needed units go in
  // an image. None (the arm lib): the cuts
  p += hl_len;
  hl_nu = hl_nrel = 0;
  if (p + 2 <= end) {
    hl_nu = (word)(p[0] | p[1] << 8);
    if (hl_nu > HL_NU) { printf("%%JIT: %s: %u units\n", f, hl_nu); return 0; }
    p += 2;
    for (i = 0; i < hl_nu && p + 5 <= end; i++) {
      hl_ub[i] = (word)(p[0] | p[1] << 8);
      hl_ue[i] = (word)(p[2] | p[3] << 8);
      hl_und[i] = p[4];
      hl_udep[i] = p + 5;
      p += 5 + p[4];
    }
    hl_nrel = (word)(p[0] | p[1] << 8);
    hl_rel = p + 2;
  #ifndef LIB_NOPAGEPAD
    p = hl_rel + 5 * hl_nrel;
    hl_nloop = p + 2 <= end ? (word)(p[0] | p[1] << 8) : 0;
    hl_loop = p + 2;
    if (hl_loop + 4 * hl_nloop > end) hl_nloop = 0;
  #endif
    if (i < hl_nu || hl_rel + 5 * hl_nrel > end) {
      printf("%%JIT: %s: units cut short\n", f);
      return 0;
    }
  }
  return 1;
}

// the cut after lib address top (the highest routine called; floor: the
// startup's own call)
static word hl_cut(word top, word floor) {
  static const char *const cut[] = { "_ivmlib_cut0", "_ivmlib_cut1",
    "_ivmlib_cut2", "_ivmlib_cut3", "_ivmlib_cut4", "_ivmlib_cut5",
    "_ivmlib_cut6", "_ivmlib_cut7", "_ivmlib_end" };
  uchar k;

  if (top < floor) top = floor;
  for (k = 0; k < 8 && top >= hl_sym(cut[k]); k++) ;
  return hl_sym(cut[k]);
}

// JIT-compile an un-relocated blob (as load_blob reads it on the host) and
// write the image for target to outfile. zp: -z (zp_at 0: top down), org:
// -a (0: right after the strings). 0: failed
#ifdef MEMMAP
// the lib in the memory map: its .bin's symbols in [beg, end], by
// address. Each routine on its own line (its size: to the next one), a
// "-- cut N --" line at each cut. Not listed: the startup's patched
// operands, the routines' own (_adr)
static int hl_mm_shown(const char *n) {
  static const char *const show[] = { "_ivmlib_init", "_ivmlib_zpclr",
    "_ivmlib_zpinit", "_ivmlib_start", "_ivmlib_exit", "_ivmlib_args",
    "_ivmlib_libv", "_ivmlib_heap", "_ivmlib_heapend", 0 };
  uchar k;

  if (!strncmp(n, "_ivmlib_cut", 11) || !strncmp(n, "_ivmlib_pf", 10))
    return 1;
  if (!strncmp(n, "_op", 3)) return !strstr(n, "_adr");
  for (k = 0; show[k]; k++)
    if (!strcmp(n, show[k])) return 1;
  return 0;
}

#define HL_MMN 128
static void hl_mm_lib(word beg, word end) {
  static word a[HL_MMN];
  static const char *nm[HL_MMN];
  const uchar *p = hl_syms;
  const char *s, *t;
  word i, w, n = 0, k, m;

  // the symbols in it
  for (i = 0; i < hl_nsym; i++) {
    w = (word)(p[0] | p[1] << 8);
    s = (const char *)p + 2;
    if (hl_nu) {                        // units: where the image has it
      k = hl_unit(w);
      if (k == 0xff || (k && !hl_inc[k]) || !strncmp(s, "_ivmlib_cut", 11)) {
        p += 2 + strlen(s) + 1;
        continue;
      }
      w = hl_map(w);
    }
    if (w >= beg && (w < end || (w == end && !strncmp(s, "_ivmlib_cut", 11))) &&
        hl_mm_shown(s) && n < HL_MMN) {
      a[n] = w; nm[n++] = s;
    }
    p += 2 + strlen(s) + 1;
  }
#ifndef LIB_NOPAGEPAD
  // the pads: a line each (the name's first char is skipped, as "_")
  for (k = 1; k < hl_nu; k++)
    if (hl_inc[k] && hl_upad[k] && n < HL_MMN) {
      a[n] = (word)(hl_unew[k] - hl_upad[k]);
      nm[n++] = "_(PAD: the next one's loop in one page)";
    }
#endif

  // by address (a cut first: it ends what was before)
  for (k = 1; k < n; k++)
    for (m = k; m && (a[m - 1] > a[m] || (a[m - 1] == a[m] &&
                 strncmp(nm[m], "_ivmlib_cut", 11) == 0)); m--) {
      w = a[m]; a[m] = a[m - 1]; a[m - 1] = w;
      t = nm[m]; nm[m] = nm[m - 1]; nm[m - 1] = t;
    }

  // the list
  for (k = 0; k < n; k++) {
    if (!strncmp(nm[k], "_ivmlib_cut", 11)) {
      printf("  -- cut %s --%s\n", nm[k] + 11,
             a[k] == end ? "  (the image's lib ends here)" : "");
      continue;
    }
    printf("  $%04X  %-24s %5u bytes\n", a[k], nm[k] + 1,
           (unsigned)((k + 1 < n ? a[k + 1] : end) - a[k]));
  }
}
#endif

#ifdef MEMMAP
// the map's head: the file (its bytes, where they load), the target's
// base (the startup parts this image doesn't need: not loaded), zero page
static char hl_mm_name[200];
static struct {
  const char *tg;
  word hdr, base, beg, end, zplo, zptop, zpa, zpn, csp;
} hl_mm;

static void hl_mm_head(void) {
  int sim = !strcmp(hl_mm.tg, "sim6502");

  // the file
  printf("file: %u bytes: a %u byte header, then $%04X-$%04X (%u bytes),"
         " starts at $%04X\n\n",
         (unsigned)(hl_mm.hdr + hl_mm.end - hl_mm.beg), (unsigned)hl_mm.hdr,
         hl_mm.beg, hl_mm.end - 1, (unsigned)(hl_mm.end - hl_mm.beg),
         hl_mm.beg);

  // zero page
  printf("$0000 --- zero page ---\n");
  if (sim) {
    printf("  $00-$04  NIL: 0 (NULL, car and cdr of nil and t read 0)\n");
    printf("  $05      ivm-lib: zp04+1 (the string loop's page)\n");
    printf("  $%02X-$%02X  sim65's arg pointer (CSP)\n", hl_mm.csp,
           hl_mm.csp + 1);
    printf("  $%02X-$%02X  ivm-lib: ptr1 ptr2 tmp3 tmp4\n", hl_mm.csp + 2,
           hl_mm.zplo - 1);
  } else {
    printf("  $00-$04  NIL: 0 (NULL, car and cdr of nil and t read 0)\n");
    printf("  $05      ivm-lib: zp04+1 (the string loop's page)\n");
    printf("  $E2-$FB  ivm-lib: cc65's zero page (ptr1 .. tmp4)\n");
  }
  if (hl_mm.zpn)
    printf("  $%02X-$%02X  mem[] (-z)\n", hl_mm.zpa,
           hl_mm.zpa + hl_mm.zpn - 1);
  else
    printf("  (mem[] not in it: -z puts it below $%02X)\n", hl_mm.zptop);
  printf("  $FC-$FD  JIT: array element pointer\n");
  printf("  $FE-$FF  JIT: scratch (tmp1 tmp2)\n");

  // the base, up to the image
  if (hl_mm.beg > hl_mm.base)
    printf("$%04X --- not loaded: the lib's startup parts this image doesn't"
           " need (%u bytes) ---\n", hl_mm.base,
           (unsigned)(hl_mm.beg - hl_mm.base));
}
#endif

int host_image(uchar *blob, const char *target, uchar zp, uchar zp_at,
               word org, const char *outfile) {
  const BlobHeader *bh = (const BlobHeader *)blob;  // ivm-blob.c
  lc_signed = (uchar)(bh->flags & BLOB_SIGNED);
  word len = bh->len, memsz = bh->memsz, cidx = bh->constidx;
  word hpvec = bh->pvec, hmain = bh->main, hcode = bh->code, hcall = bh->call;
  word hfp = bh->fp, hcon = bh->con, hdata = bh->data;
  const JitTarget *tg = NULL;
  word datalen = hdata ? (word)(len - hdata) : 0;
  word code_len = (word)((hdata > hcode ? hdata : len) - hcode);
  word vec_bc[IVM_XVEC], *map = NULL, *img = NULL, i, w, size = 0;
  word bss_n = 0, bss_w = 0, bss_img, heapend, floor, libbeg, libend, membytes = 0;
  word imgmem, imgdata, mem_base, at = 0, n, imgbytes, imgend, heap, gap;
  word dpad;
  uchar ncall = (uchar)((hcon - hcall) / 2), kkeep = 0, kcut, seen0, zpa = 0;
  uchar *out = NULL, mb[512], h[17], hn = 0;
  FILE *f;
  int ok = 0;

  if (!target) target = "sim6502";
  for (i = 0; i < sizeof(jit_targets) / sizeof(jit_targets[0]); i++)
    if (!strcmp(jit_targets[i].name, target)) tg = &jit_targets[i];
  if (!tg) { printf("%%JIT: unknown target '%s'\n", target); return 0; }
  /* -tarm: first-hack path in ivm-jit.c (no ivm-lib-*.bin / mklib yet) */
  if (!strcmp(target, "arm"))
    return arm_host_image(blob, outfile);
  if (!hl_load(target)) return 0;
  TIMING_SKIP("lib", tclk);
  if (ncall > IVM_XVEC) ncall = IVM_XVEC;
  if (memsz > 256) { printf("%%JIT: memsz %u\n", (unsigned)memsz); goto done; }

  // static arrays (bss): reloc words past the blob's end, page aligned at
  // the top, below the target's heapend (zeroed by the startup). Its
  // word arrays from the header's bssw (the GC's range)
  for (i = 0; cidx + i < memsz; i++) {
    w = (word)(blob[hcon + 2 * i] | (blob[hcon + 2 * i + 1] << 8));
    if (!w) break;
    if (w >= len && (word)(w - len) > bss_n) bss_n = (word)(w - len);
  }
  if (bss_n) bss_w = (word)(bh->bssw - len);
  bss_img = (word)((tg->heapend - bss_n) & 0xFF00);
  heapend = bss_n ? bss_img : tg->heapend;
  floor = bss_n ? hl_sym("_opmemset") : 0;

  for (i = 0; i < ncall; i++)
    vec_bc[i] = (word)((blob[hcall + 2 * i] | (blob[hcall + 2 * i + 1] << 8)) - hcode);
  map = (word *)calloc(code_len ? code_len : 1, sizeof(word));
  out = (uchar *)malloc(JIT_OUT_MAX);
  img = (word *)calloc(memsz ? memsz : 1, sizeof(word));
  if (!map || !out || !img) { printf("%%JIT: out of memory\n"); goto done; }

  // lay out, compile; again if the code calls more of the lib than the
  // image had, or reads a const from mem[] (then they are in it).
  // Units: only the ones it calls (memset: for the startup's bss)
  memset(hl_use, 0, sizeof hl_use);
  memset(hl_inc, 0, sizeof hl_inc);
  if (hl_nu && floor) hl_at(floor);
  if (hl_nu) hl_more();
  libend = hl_nu ? hl_layout() : hl_cut(0, floor);
  for (;;) {
    kcut = (uchar)(kkeep || cidx >= memsz ? 0xff : cidx);
    membytes = (word)((kcut == 0xff ? memsz : kcut) * 2);
    imgmem = libend;
    imgdata = zp ? imgmem : (word)(imgmem + membytes);

    // the data at 0 mod 4: a lisp symbol is xxx01 (l.bnf SAFE)
    dpad = (word)((0 - imgdata) & 3);
    imgdata = (word)(imgdata + dpad);
    if (zp) {
      zpa = zp_at ? zp_at : (uchar)(tg->zptop - membytes);
      if (membytes > tg->zptop || zpa + membytes > tg->zptop ||
          zpa < *HL(hl_sym("_ivmlib_zplo"))) {
        printf("%%JIT: -z: mem[] %u bytes at $%02X does not fit in zp\n",
          (unsigned)membytes, zpa);
        goto done;
      }
      mem_base = zpa;
    } else mem_base = imgmem;
    at = (word)(imgdata + datalen);
    if (org) {
      if (org < at) {
        printf("%%JIT: -a %04X overlaps ivm-lib/mem/strings, min %04X\n",
          (unsigned)org, (unsigned)at);
        goto done;
      }
      at = org;
    }

    // mem[]: vars 0, consts from the pool; string words are blob offsets
    // (before the 0), static arrays past its end -> their addresses
    memset(img, 0, (memsz ? memsz : 1) * sizeof(word));
    for (seen0 = 0, i = 0; cidx + i < memsz; i++) {
      w = (word)(blob[hcon + 2 * i] | (blob[hcon + 2 * i + 1] << 8));
      if (!w) seen0 = 1;
      else if (!seen0)
        w = w >= len ? (word)(bss_img + (w - len)) : (word)(imgdata + (w - hdata));
      img[cidx + i] = w;
    }
    lc_main_bc = (word)(hmain - hcode);
    lc_main_at = 0;
    lc_constidx = (uchar)cidx;
    lc_constmem = img;
    lc_initmem = img;              // _start's global inits fold into it
    lc_kcut = kcut;
    size = ivm_jit(blob + hcode, code_len, out, JIT_OUT_MAX, map, code_len,
                   mem_base, at, vec_bc, blob + hfp, ncall, (uchar)hpvec);
    if (!size) { printf("--- JIT: compilation failed ---\n"); goto done; }
    if (lc_kread && !kkeep) { kkeep = 1; continue; }
    if (hl_nu) {
      if (!hl_more()) break;
      libend = hl_layout();
      continue;
    }
    w = hl_cut(lc_libtop, floor);
    if (w <= libend) break;
    libend = w;
  }
#ifndef LIB_NOPAGEPAD
  if (hl_nu) hl_padinfo();
#endif
  if (lc_main_at) {                       // startup JMP -> main
    out[lc_jmp_at]     = (uchar)(at + lc_main_at);
    out[lc_jmp_at + 1] = (uchar)((at + lc_main_at) >> 8);
  }

  TIMING("jit", tclk);
#ifdef VERBOSE
  printf("--- DISASM ---\n");
  disasm((char *)out, (char *)(out + size), 2);
#endif
  TIMING_SKIP("print", tclk);
  printf("\n--- JIT: emitted %u bytes (BC: %u) of 6502 at org 0x%04X ---\n\n",
    (unsigned)size, (unsigned)code_len, (unsigned)at);

  // the mem[] image, little endian. -z: up to its last non-0 byte (copied
  // to zp at start, the rest of the live mem[] zeroed there); else all
  for (i = 0; i < membytes / 2; i++) {
    mb[2 * i] = (uchar)img[i];
    mb[2 * i + 1] = (uchar)(img[i] >> 8);
  }
  n = membytes;
  if (zp) while (n && !mb[n - 1]) n--;
  else n = 0;
  imgbytes = zp ? n : membytes;
  imgend = (word)(at + size + n);
  heap = (word)((imgend + 0xFF) & ~0xFF);       // page: no (zp),Y crossing
  if (heap >= heapend)
    printf("%%JIT: warning: no heap left ($%04X >= $%04X)\n", heap, heapend);

  // the startup: from the first part it needs; its operands, the vars
  hl_b("_ivmlib_bssp", (uchar)(bss_n >> 8));
  hl_b("_ivmlib_bssr", (uchar)bss_n);
  hl_w("_opmemset_adr", (word)((bss_img + bss_n) & 0xFF00));   // last page
  hl_b("_ivmlib_zpclen", (uchar)(zp ? membytes : 0));
  hl_b("_ivmlib_zpcn", (uchar)n);
  hl_b("_ivmlib_zplen", (uchar)n);
  hl_w("_ivmlib_zpsrc", (word)(at + size - 1));
  hl_b("_ivmlib_zpdst", (uchar)(zpa - 1));
  hl_b("_ivmlib_zpcdst", (uchar)(zpa - 1));
  hl_w("_ivmlib_entry", at);
  hl_w("_ivmlib_heap", heap);
  hl_w("_ivmlib_heapend", heapend);
  // the GC's roots (ivm-lib.asm gcroots): mem[] (-z: where it is in the
  // zero page; the lib scans only its own zp), the data (the atoms),
  // malloc's first top (its blocks, bss below)
  hl_w("_ivmlib_gcr1", mem_base);
  hl_w("_ivmlib_gcr1n", membytes);
  hl_w("_ivmlib_gcr2", imgdata + (bh->dataw - hdata));   // from dataw
  hl_w("_ivmlib_gcr2n", hdata ? (word)(len - bh->dataw) : 0);
  hl_w("_ivmlib_gcr3", heapend + bss_w);  // the word arrays: to gctop
  hl_w("_ivmlib_gctop", tg->heapend);
  libbeg = hl_sym(bss_n ? "_ivmlib_init" : zp && membytes > n ? "_ivmlib_zpclr" :
                  n ? "_ivmlib_zpinit" : "_ivmlib_start");


  if (tg->hdr == 1) {                   // sim65: "sim65" ver cpu sp load reset
    memcpy(h, "sim65", 5);
    h[5]  = 2;
    h[6]  = 0;                          // 6502
    h[7]  = *HL(hl_sym("_ivmlib_spzp"));
    h[8]  = (uchar)libbeg; h[9]  = (uchar)(libbeg >> 8);   // load
    h[10] = (uchar)libbeg; h[11] = (uchar)(libbeg >> 8);   // reset
    hn = 12;
  } else if (tg->hdr == 2) {            // oric tap, machine code, autorun
    h[0] = h[1] = h[2] = 0x16; h[3] = 0x24;
    h[4] = 0; h[5] = 0;
    h[6] = 0x80;                        // machine code
    h[7] = 0xC7;                        // autorun (at start address)
    h[8]  = (uchar)((imgend - 1) >> 8); h[9]  = (uchar)(imgend - 1); // big endian
    h[10] = (uchar)(libbeg >> 8);       h[11] = (uchar)libbeg;
    h[12] = 0;
    h[13] = 'I'; h[14] = 'V'; h[15] = 'M'; h[16] = 0;
    hn = 17;
  }

  TIMING("image", tclk);
#ifdef MEMMAP
  // the memory map (./jit): all it knows. The file, zero page, the lib
  // from its .bin's symbols, mem[], the strings, the code, the heap
  sprintf(hl_mm_name, "%.120s (%s, from %.60s)", outfile, tg->name,
          mm_ivm ? mm_ivm : "?");
  hl_mm.tg = tg->name; hl_mm.hdr = hn;
  hl_mm.base = hl_sym("_ivmlib_init"); hl_mm.beg = libbeg; hl_mm.end = imgend;
  hl_mm.zplo = *HL(hl_sym("_ivmlib_zplo")); hl_mm.zptop = tg->zptop;
  hl_mm.zpa = zp ? zpa : 0; hl_mm.zpn = zp ? membytes : 0;
  hl_mm.csp = *HL(hl_sym("_ivmlib_spzp"));
  mm_area(MM_SLOTS, mem_base, membytes);
  mm_area(MM_LIB, libbeg, (word)(libend - libbeg));
  mm_area(MM_IMG, (word)(at + size), zp ? n : 0);
  mm_area(MM_DATA, imgdata, datalen);
  mm_area(MM_BSS, bss_img, bss_n);
  mm_area(MM_CODE, at, size);
  mm_area(MM_HEAP, heap, (word)(heapend - heap));
  mm_lib = hl_mm_lib;
  mm_title = hl_mm_name;
  mm_head = hl_mm_head;
  mm_print((uchar)memsz);
#endif
  TIMING_SKIP("print", tclk);

  if (!(f = fopen(outfile, "wb"))) { printf("cannot write %s\n", outfile); goto done; }
  gap = (word)(at - (imgdata + datalen));
  fwrite(h, 1, hn, f);
  if (hl_nu) {
    uchar *pk = (uchar *)malloc((word)(libend - libbeg) + 1);
    if (!pk) { printf("%%JIT: out of memory\n"); fclose(f); goto done; }
    hl_pack(pk, libbeg, libend);
    fwrite(pk, 1, (word)(libend - libbeg), f);
    free(pk);
  } else
    fwrite(HL(libbeg), 1, (word)(libend - libbeg), f);
  if (!zp) fwrite(mb, 1, membytes, f);
  for (n = 0; n < dpad; n++) fputc(0, f);
  fwrite(blob + hdata, 1, datalen, f);
  while (gap--) fputc(0, f);
  fwrite(out, 1, size, f);
  if (zp) fwrite(mb, 1, imgbytes, f);
  fclose(f);
  TIMING_SKIP("save", tclk);
  printf("--- JIT: wrote %s (%s) $%04X-$%04X, code $%04X, heap $%04X-$%04X ---\n",
    outfile, tg->name, libbeg, imgend - 1, at, heap, heapend);
  ok = 1;

 done:
  free(map); free(out); free(img);
  hl_lib = NULL;                        // cpu6502.c again (its trap REFs)
  return ok;
}

#include <sys/stat.h>                   // chmod

// ELF64: header + one PT_LOAD (R+W+X), the whole file:
// - the text: header, code, lib
// - the RW part: mem[], data at file offset D (ARM_DATA + D), its bss
//   after the file's end
// x19 = the RW part's start: adrp + add.
//
// One segment: a program header less (56 B) than text R+X, RW R+W.
// No tiny-ELF overlaps: the phdr at offset 56 puts p_flags in
// e_shnum, which must be 0 without a section table.
//
// The lib's output buffer: the bss's end, up to ARM_OUTBUF +
// ARM_OUTSZ (when the image has _opflush).
//
// ARM_VADDR ARM_DATA ARM_OUTBUF: in ivm-jit.c (the codegen's _start
// needs them)

static void arm_le(uchar *p, unsigned long v, int n) {
  while (n--) { *p++ = (uchar)v; v >>= 8; }
}

#define ARM_NPH 1                       // text + RW: RWX

static void arm_ph(uchar *ph, unsigned flags, unsigned off, unsigned long va,
                   unsigned fsz, unsigned msz) {
  arm_le(ph + 0, 1, 4);               // PT_LOAD
  arm_le(ph + 4, flags, 4);
  arm_le(ph + 8, off, 8);
  arm_le(ph + 16, va, 8);             // vaddr
  arm_le(ph + 24, va, 8);             // paddr
  arm_le(ph + 32, fsz, 8);
  arm_le(ph + 40, msz, 8);
  arm_le(ph + 48, 0x10000, 8);        // align (16K pages ok)
}

// text: header .. lib end. d, dsz, dmem: the RW part (its file
// bytes, its memory from d)
static void arm_elf(uchar *f, unsigned text, unsigned entry,
                    unsigned d, unsigned dsz, unsigned dmem) {

  // ELF header
  memcpy(f, "\177ELF\2\1\1", 7);      // 64-bit, little endian, v1
  arm_le(f + 16, 2, 2);               // ET_EXEC
  arm_le(f + 18, 183, 2);             // EM_AARCH64
  arm_le(f + 20, 1, 4);               // version
  arm_le(f + 24, ARM_VADDR + entry, 8);
  arm_le(f + 32, 64, 8);              // phoff
  arm_le(f + 52, 64, 2);              // ehsize
  arm_le(f + 54, 56, 2);              // phentsize
  arm_le(f + 56, ARM_NPH, 2);         // phnum

  // the program header: no RW bytes in the file: the text
  arm_ph(f + 64, 7, 0, ARM_VADDR, dsz ? d + dsz : text, d + dmem);
}

// NAME.sym next to the .ivm: the arrays' types. "  ss  A  name  scope
// w[n]": arm_an[ss] = n, arm_aw[ss] = 1 for words (8 bytes). c[n]:
// bytes (a striped array of structs too: its fields' lo, hi bytes)
const char *arm_ivm;                   // the .ivm file (run_file sets it)
static word  arm_an[256];
static uchar arm_aw[256];

static void arm_syms(void) {
  char path[256], line[256], name[64], scope[16], type[32], *dot = 0, *q;
  unsigned a, n;
  char tag;
  FILE *f;

  memset(arm_an, 0, sizeof arm_an);
  if (!arm_ivm || strlen(arm_ivm) > 200) return;
  strcpy(path, arm_ivm);
  for (q = path; *q; q++) if (*q == '.') dot = q;
  strcpy(dot ? dot : q, ".sym");
  if (!(f = fopen(path, "r"))) return;
  while (fgets(line, sizeof line, f))
    if (sscanf(line, " %x %c %63s %15s %31s", &a, &tag, name, scope, type) == 5 &&
        tag == 'A' && a < 256 && (type[0] == 'w' || type[0] == 'c') &&
        sscanf(type + 1, "[%u]", &n) == 1) {
      arm_an[a] = (word)n;
      arm_aw[a] = type[0] == 'w';
    }
  fclose(f);
}

// arm: the units in the image, one after another after the startup
// (unit 0). Each keeps its address mod 4; one with an aligned loop
// (.p2align 4: the .bin's loops) mod 16, as linked, its zeros before it
// never run. hl_a16: one is (then the lib's start is too).
//
// Returns: the lib's end
static uchar hl_a16;
static word hl_alayout(void) {
  word at = (word)(hl_org + hl_ue[0]);
  uchar k, a;
#ifndef LIB_NOPAGEPAD
  word i, b;
#endif

  hl_a16 = 0;
  for (k = 1; k < hl_nu; k++)
    if (hl_inc[k]) {
      a = 4;
    #ifndef LIB_NOPAGEPAD
      for (i = 0; i < hl_nloop; i++) {
        b = (word)(hl_loop[4 * i] | hl_loop[4 * i + 1] << 8);
        if (b >= hl_ub[k] && b < hl_ue[k]) a = hl_a16 = ARM_LOOPALIGN;
      }
    #endif
      at = (word)(at + ((hl_org + hl_ub[k] - at) & (a - 1)));
      hl_unew[k] = at;
      at = (word)(at + hl_ue[k] - hl_ub[k]);
    }
  return at;
}

// arm: the image's lib into dst: the startup from libbeg, the units,
// then each branch between units patched to its new distance (mklib's
// kinds: B imm26, C imm19, T imm14, A adr's imm21 in bytes)
static void hl_apack(uchar *dst, word libbeg) {
  word i, loc, v;
  uchar k, *r, *d;
  unsigned w, o;

  memcpy(dst, HL(libbeg), (word)(hl_org + hl_ue[0] - libbeg));
  for (k = 1; k < hl_nu; k++)
    if (hl_inc[k])
      memcpy(dst + (word)(hl_unew[k] - libbeg), hl_lib + hl_ub[k],
             (word)(hl_ue[k] - hl_ub[k]));

  for (i = 0, r = hl_rel; i < hl_nrel; i++, r += 5) {
    loc = (word)(hl_org + (r[0] | r[1] << 8));
    k = hl_unit(loc);
    if (k == 0xff || (k && !hl_inc[k])) continue;
    v = (word)(hl_org + (r[3] | r[4] << 8));
    if (hl_unit(v) && !hl_inc[hl_unit(v)])
      printf("%%JIT arm: lib $%04X: needs $%04X, not in the image\n", loc, v);

    // the distance (two's complement: its low bits are the field)
    o = (unsigned)hl_map(v) - (unsigned)hl_map(loc);
    d = dst + (word)(hl_map(loc) - libbeg);
    w = d[0] | d[1] << 8 | d[2] << 16 | (unsigned)d[3] << 24;
    if (r[2] == 'B') w = (w & 0xFC000000u) | (o >> 2 & 0x3FFFFFFu);
    else if (r[2] == 'C') w = (w & 0xFF00001Fu) | (o >> 2 & 0x7FFFFu) << 5;
    else if (r[2] == 'T') w = (w & 0xFFF8001Fu) | (o >> 2 & 0x3FFFu) << 5;
    else w = (w & 0x9F00001Fu) | (o & 3) << 29 | (o >> 2 & 0x7FFFFu) << 5;
    arm_le(d, w, 4);
  }
}

/*
 * ARM image = ELF header + generated code + ivm-lib-arm.bin's units
 * the code calls (IVML, same as .tap/.sim; an old .bin: a cut). No
 * assembler or linker: the code is emitted as words, the lib is pc
 * relative, its branches between units patched (hl_apack).
 *
 * Three passes, the same sizes in the last two: the first counts and
 * scores the slots (then the registers), the second places the _bc_N
 * labels and the lib (forward bl's need them), the third emits.
 */
int arm_host_image(uchar *blob, const char *outfile) {
  const BlobHeader *bh = (const BlobHeader *)blob;
  const uchar *code;
  word code_len, i, main_bc, hcall, hcon, hdata, ncall, v, w;
  word memsz, cidx, vec_bc[IVM_XVEC], data_n, raw[256];
  word sym_off[256], nsym = 0;   // SAFE: the static symbols' data offsets
  unsigned sym_at[256];          // and where they go (RW offsets, xxx01)
  unsigned long img[256];
  unsigned at[256], ms, dw, bss, wide, k;
  uchar rel[256], seen0 = 0;
  word libbeg, libend, floor, top;
  unsigned lib = 0, size = 0, pass, hdr, text = 0, d = 0, dmem, rwmem;
  uchar *file = NULL;
  FILE *f;
  int ok = 0;

  if (!outfile) outfile = "a.x";
  remove(outfile);

  if (!hl_load(arm_outbuf ? "arm" : "arm-z")) {
    printf("%%JIT arm: run ./mklib arm arm-z first\n");
    return 0;
  }
  TIMING_SKIP("lib", tclk);

  memsz = bh->memsz; cidx = bh->constidx;
  hcall = bh->call; hcon = bh->con; hdata = bh->data;
  aj_safe = (uchar)(bh->flags & BLOB_SAFE);    // car / cdr of t: nil
  aj_typed = (uchar)(bh->flags & BLOB_TYPED);  // car / cdr: a cons or nil
  aj_signed = (uchar)(bh->flags & BLOB_SIGNED); // signed math (\ tagged, < > } / %)
  code = blob + bh->code;
  code_len = (word)((hdata > bh->code) ? (hdata - bh->code) : (bh->len - bh->code));
  main_bc = (word)(bh->main - bh->code);
  if (main_bc >= code_len) main_bc = 0;

  ncall = (word)((hcon - hcall) / 2);
  if (ncall > IVM_XVEC) ncall = IVM_XVEC;
  for (i = 0; i < ncall; i++)
    vec_bc[i] = (word)((blob[hcall + 2 * i] | (blob[hcall + 2 * i + 1] << 8))
                       - bh->code);

  // constants: before the first 0 they are addresses (rel), into the
  // data or past the blob's end (bss)
  memset(img, 0, sizeof img);
  memset(rel, 0, sizeof rel);
  if (memsz > 256) memsz = 256;
  for (i = 0; cidx + i < memsz; i++) {
    w = (word)(blob[hcon + 2 * i] | (blob[hcon + 2 * i + 1] << 8));
    if (!w) seen0 = 1;
    img[cidx + i] = raw[cidx + i] = w;
    if (w && !seen0) rel[cidx + i] = 1;
  }

  // the RW segment, offsets from x19:
  // - mem[]: memsz slots of 8
  // - the blob's data (strings, char arrays) as is
  // - initialized word arrays (.sym w[n]), widened to 8 byte words
  // - bss: by raw address, each array its .sym size
  TIMING("prep", tclk);
  arm_syms();
  TIMING_SKIP("sym", tclk);
  data_n = (word)(hdata < bh->len ? bh->len - hdata : 0);
  ms = memsz * 8u;
  dw = (ms + data_n + 7u) & ~7u;
  for (v = cidx, wide = dw; v < memsz; v++)
    if (rel[v] && raw[v] < bh->len && arm_aw[v] && arm_an[v]) {
      at[v] = wide;
      wide += 8u * arm_an[v];
    } else if (rel[v] && raw[v] < bh->len)
      at[v] = ms + (unsigned)(raw[v] - hdata);

  // SAFE: the static symbols (parse.c LISP ATOMS: car cdr 2 bytes, len,
  // name; from the anchor at data offset 1, a cdr the next one's data
  // offset) laid out again for 8 byte cells: car +0, cdr +8, len +16,
  // name +17 (ivm-lib-arm.asm _opintern), each at 1 mod 8, linked. A
  // const of one (an odd data offset): its new place
  if (aj_safe && data_n > 5)
    for (w = 1; w && w + 5u < data_n && nsym < 256; ) {
      sym_off[nsym] = w;
      sym_at[nsym++] = wide + 1;
      wide += (1u + 17u + blob[hdata + w + 4] + 1u + 7u) & ~7u;
      w = (word)(blob[hdata + w + 2] | blob[hdata + w + 3] << 8);
    }
  for (v = cidx; v < memsz; v++)
    for (k = 0; rel[v] && k < nsym; k++)
      if (raw[v] == hdata + sym_off[k]) at[v] = sym_at[k];

  // bss: its arrays by raw address up, each its .sym size (8 aligned)
  for (bss = wide, w = bh->len;;) {
    word next = 0xffff;
    for (v = cidx; v < memsz; v++)
      if (rel[v] && arm_an[v] && raw[v] >= w && raw[v] < next) next = raw[v];
    if (next == 0xffff) break;
    for (v = cidx; v < memsz; v++)
      if (rel[v] && arm_an[v] && raw[v] == next) at[v] = bss;
    for (v = cidx; raw[v] != next || !rel[v] || !arm_an[v]; v++) ;
    bss += arm_aw[v] ? 8u * arm_an[v] : (arm_an[v] + 7u) & ~7u;
    w = (word)(next + (arm_aw[v] ? 2u : 1u) * arm_an[v]);
  }

  // a const into an array (an array of structs' field): its place in
  // it, a word 8 bytes. Past the last one: the bss end (its marker).
  // One in none, past the data: not in the .sym
  for (v = cidx; v < memsz; v++) {
    if (!rel[v] || arm_an[v]) continue;
    for (k = cidx; k < memsz; k++)
      if (rel[k] && arm_an[k] && raw[v] >= raw[k] &&
          raw[v] <= raw[k] + (arm_aw[k] ? 2u : 1u) * arm_an[k]) break;
    if (k < memsz)
      at[v] = at[k] + (arm_aw[k] ? 4u : 1u) * (unsigned)(raw[v] - raw[k]);
    else if (raw[v] >= w && raw[v] >= bh->len) at[v] = bss;
    else if (raw[v] >= bh->len) {
      printf("%%JIT arm: const %02x ($%04X): in no array of the .sym\n",
             (unsigned)v, (unsigned)raw[v]);
      goto done;
    }
  }
  dmem = (bss + 15) & ~15u;
  hdr = 64 + ARM_NPH * 56;

  // the codegen's view of the program, its prescan (ivm-jit.c)
  aj_bh = bh; aj_blob = blob; aj_code = code; aj_len = code_len;
  aj_main = main_bc; aj_ncall = ncall; aj_cidx = cidx; aj_memsz = memsz;
  aj_rel = rel; aj_img = img;
  memcpy(aj_vec, vec_bc, sizeof aj_vec);
  if (!(top = arm_scan())) goto done;

  // closures: the regions' owners, a word per base, after the end
  aj_own = dmem;
  if (aj_clo) dmem += 256 * 8u;
  aj_rwsz = dmem;                       // the GC's roots: all of it
  floor = hl_sym("_ivmlib_exit");
  libbeg = hl_sym("_ivmlib_init");

  // units: what arm_gen calls (ARM_LIB marks it), laid out after each
  // pass. A cut: past the highest routine arm_scan saw
  memset(hl_use, 0, sizeof hl_use);
  memset(hl_inc, 0, sizeof hl_inc);
  libend = hl_nu ? hl_alayout() : hl_cut(top, floor);

  // the passes (the codegen: arm_gen): 0 counts and scores the slots,
  // 1 places the labels and the lib (the registers picked), 2 emits
  for (pass = 0; pass < 3; pass++) {
    // the lib: at its own alignment mod 16 (as linked), so its .p2align
    // 4 loops stay aligned (zeros between: never run). Only if it has
    // one (the cut: memset is the first)
    if (pass) lib = arm_at;
    if (pass && (hl_nu ? hl_a16 : libend > hl_sym("_opmemset")))
      lib += (libbeg - arm_at) & (ARM_LOOPALIGN - 1);

    if (pass == 1) { arm_pick(); TIMING("pick", tclk); }

    // pass 2: the layout is known, relocate the address consts
    if (pass == 2) {
      text = lib + (unsigned)(libend - libbeg);
      d = (text + 7) & ~7u;
      size = d + wide;
      file = calloc(1, size);
      if (!file) goto done;
      arm_out = file;
      for (v = cidx; v < memsz; v++)
        if (rel[v]) img[v] = ARM_DATA + d + at[v];
    }
    arm_at = hdr;

    arm_gen(lib, libbeg, ARM_DATA + d, pass);

    // the units it called, what they need: placed. Pass 2 must not
    // find more (its bl's went to the layout pass 1 made)
    if (hl_nu && hl_more()) {
      if (pass == 2) {
        printf("%%JIT arm: the last pass called more of the lib\n");
        goto done;
      }
      libend = hl_alayout();
    }
    TIMING("pass", tclk);
  }

  // the lib: the startup, the units (the cut: as is)
  if (hl_nu) hl_apack(file + lib, libbeg);
  else memcpy(file + lib, HL(libbeg), (size_t)(libend - libbeg));
  printf("--- JIT arm: lib $%04X-$%04X (%u B), main @%u, %u vecs ---\n",
         libbeg, libend, (unsigned)(libend - libbeg),
         (unsigned)main_bc, (unsigned)ncall);

  // RW: mem[] (the consts), data, the word arrays widened
  for (v = cidx; v < memsz; v++) arm_le(file + d + 8u * v, img[v], 8);
  memcpy(file + d + ms, blob + hdata, data_n);
  for (v = cidx; v < memsz; v++)
    if (rel[v] && raw[v] < bh->len && arm_aw[v])
      for (k = 0; k < arm_an[v] && raw[v] + 2u * k + 1 < bh->len; k++)
        arm_le(file + d + at[v] + 8u * k,
               blob[raw[v] + 2 * k] | blob[raw[v] + 2 * k + 1] << 8, 8);

  // SAFE: the symbols (above): car, cdr the next one's address, len
  // (the anchor's 128: linked), the name
  for (k = 0; k < nsym; k++) {
    uchar *y = file + d + sym_at[k];
    const uchar *x = blob + hdata + sym_off[k];
    arm_le(y, (unsigned long)(x[0] | x[1] << 8), 8);
    if (k + 1 < nsym) arm_le(y + 8, ARM_DATA + d + sym_at[k + 1], 8);
    y[16] = k ? x[4] : 128;
    memcpy(y + 17, x + 5, (size_t)x[4] + 1);
  }

  // its zeros at the end: not in the file (the loader zero fills, as bss)
  for (k = wide; k && !file[d + k - 1]; k--) ;
  size = k ? d + k : text;

  // the output buffer: the bss reaches its end (below it: all of ours)
  rwmem = dmem;
  if (hl_in("_opflush")) {
    if (ARM_DATA + d + dmem > ARM_OUTBUF - ARM_OUTHDR) {
      printf("%%JIT arm: rw %u B: over the output buffer\n", dmem);
      goto done;
    }
    rwmem = ARM_OUTBUF + ARM_OUTSZ - ARM_DATA - d;
  }
  arm_elf(file, text, hdr, d, k, rwmem);
  TIMING("image", tclk);

  f = fopen(outfile, "wb");
  if (!f) { printf("%%JIT arm: cannot write %s\n", outfile); goto done; }
  fwrite(file, 1, size, f);
  fclose(f);
  chmod(outfile, 0755);
  TIMING_SKIP("save", tclk);

  if (aj_bad) printf("%%JIT arm: some ops not done, it won't run right\n");
  printf("--- JIT: wrote %s (arm) %u B: lib %u B + code %u B ---\n",
         outfile, size, (unsigned)(libend - libbeg), lib - hdr);
  printf("--- JIT arm: rw: mem %u B, data %u B, words %u B, bss %u B ---\n",
         ms, (unsigned)data_n, wide - dw, dmem - wide);
  ok = 1;

 done:
  arm_out = NULL;
  arm_free(); free(file);
  return ok;
}
