// ivm-image.c - the host compiler's -o: a program image for a target
// (sim65 .sim, oric .tap), with ivm-lib from ivm-lib-TARGET.bin (./mklib)
//
// The image the 6502 build writes (ivm.c jit_layout, jit_image, jit_save),
// but laid out for the target, not where the compiler happens to run:
//
//   [hdr][ivm-lib: a startup part .. a cut][mem[]][strings][0 gap][JIT code]
//   -z: [hdr][ivm-lib][strings][0 gap][JIT code][mem[] image: zp copy source]
//
// The lib isn't relocatable: its bytes go where mklib linked them, the
// rest right after. Its patched operands and vars are set in a copy of it.
// Included by ivm.c (HOSTSIM, after jit_targets[]).

// the .bin: "IVML" 1 target\0 org.w len.w nsym.w { addr.w name\0 }* bytes
static uchar *hl_file;          // all of it
static word   hl_org, hl_len;   // address of hl_lib[0], its length
static uchar *hl_syms;          // the symbol table in it
static word   hl_nsym;
// hl_lib (ivm-jit.c): its bytes, NULL while running in cpu6502.c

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

#define HL(a) (hl_lib + (word)((a) - hl_org))

int arm_host_image(uchar *blob, const char *outfile);
    // the lib byte at address a

// word i of the lib's table name (_ivmlib_libv: x / y's routines)
static word hl_vec(const char *name, uchar i) {
  uchar *p = HL(hl_sym(name) + 2 * i);
  return (word)(p[0] | p[1] << 8);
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
    if (w >= beg && (w < end || (w == end && !strncmp(s, "_ivmlib_cut", 11))) &&
        hl_mm_shown(s) && n < HL_MMN) {
      a[n] = w; nm[n++] = s;
    }
    p += 2 + strlen(s) + 1;
  }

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
    printf("  $00-$01  NULL: 00 00 (a NULL pointer reads 0)\n");
    printf("  $%02X-$%02X  sim65's arg pointer (CSP)\n", hl_mm.csp,
           hl_mm.csp + 1);
    printf("  $%02X-$%02X  ivm-lib: ptr1 ptr2 tmp3 tmp4\n", hl_mm.csp + 2,
           hl_mm.zplo - 1);
  } else {
    printf("  $00-$01  NULL: 00 00 (a NULL pointer reads 0)\n");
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
  word len = bh->len, memsz = bh->memsz, cidx = bh->constidx;
  word hpvec = bh->pvec, hmain = bh->main, hcode = bh->code, hcall = bh->call;
  word hfp = bh->fp, hcon = bh->con, hdata = bh->data;
  const JitTarget *tg = NULL;
  word datalen = hdata ? (word)(len - hdata) : 0;
  word code_len = (word)((hdata > hcode ? hdata : len) - hcode);
  word vec_bc[64], *map = NULL, *img = NULL, i, w, size = 0;
  word bss_n = 0, bss_img, heapend, floor, libbeg, libend, membytes = 0;
  word imgmem, imgdata, mem_base, at = 0, n, imgbytes, imgend, heap, gap;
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
  if (ncall > 64) ncall = 64;
  if (memsz > 256) { printf("%%JIT: memsz %u\n", (unsigned)memsz); goto done; }

  // static arrays (bss): reloc words past the blob's end, page aligned at
  // the top, below the target's heapend (zeroed by the startup)
  for (i = 0; cidx + i < memsz; i++) {
    w = (word)(blob[hcon + 2 * i] | (blob[hcon + 2 * i + 1] << 8));
    if (!w) break;
    if (w >= len && (word)(w - len) > bss_n) bss_n = (word)(w - len);
  }
  bss_img = (word)((tg->heapend - bss_n) & 0xFF00);
  heapend = bss_n ? bss_img : tg->heapend;
  floor = bss_n ? hl_sym("_opmemset") : 0;

  for (i = 0; i < ncall; i++)
    vec_bc[i] = (word)((blob[hcall + 2 * i] | (blob[hcall + 2 * i + 1] << 8)) - hcode);
  map = (word *)calloc(code_len ? code_len : 1, sizeof(word));
  out = (uchar *)malloc(8192);
  img = (word *)calloc(memsz ? memsz : 1, sizeof(word));
  if (!map || !out || !img) { printf("%%JIT: out of memory\n"); goto done; }

  // lay out, compile; again if the code calls more of the lib than the
  // image had, or reads a const from mem[] (then they are in it)
  libend = hl_cut(0, floor);
  for (;;) {
    kcut = (uchar)(kkeep || cidx >= memsz ? 0xff : cidx);
    membytes = (word)((kcut == 0xff ? memsz : kcut) * 2);
    imgmem = libend;
    imgdata = zp ? imgmem : (word)(imgmem + membytes);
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
    size = ivm_jit(blob + hcode, code_len, out, 8192, map, code_len,
                   mem_base, at, vec_bc, blob + hfp, ncall, (uchar)hpvec);
    if (!size) { printf("--- JIT: compilation failed ---\n"); goto done; }
    if (lc_kread && !kkeep) { kkeep = 1; continue; }
    w = hl_cut(lc_libtop, floor);
    if (w <= libend) break;
    libend = w;
  }
  if (lc_main_at) {                       // startup JMP -> main
    out[lc_jmp_at]     = (uchar)(at + lc_main_at);
    out[lc_jmp_at + 1] = (uchar)((at + lc_main_at) >> 8);
  }

#ifdef VERBOSE
  printf("--- DISASM ---\n");
  disasm((char *)out, (char *)(out + size), 2);
#endif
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

  if (!(f = fopen(outfile, "wb"))) { printf("cannot write %s\n", outfile); goto done; }
  gap = (word)(at - (imgdata + datalen));
  fwrite(h, 1, hn, f);
  fwrite(HL(libbeg), 1, (word)(libend - libbeg), f);
  if (!zp) fwrite(mb, 1, membytes, f);
  fwrite(blob + hdata, 1, datalen, f);
  while (gap--) fputc(0, f);
  fwrite(out, 1, size, f);
  if (zp) fwrite(mb, 1, imgbytes, f);
  fclose(f);
  printf("--- JIT: wrote %s (%s) $%04X-$%04X, code $%04X, heap $%04X-$%04X ---\n",
    outfile, tg->name, libbeg, imgend - 1, at, heap, heapend);
  ok = 1;

 done:
  free(map); free(out); free(img);
  hl_lib = NULL;                        // cpu6502.c again (its trap REFs)
  return ok;
}

#include <sys/stat.h>                   // chmod

/* AArch64 emit (same idea as 6502 em/em2): 32-bit words into arm_out */
static uchar   *arm_out;
static unsigned arm_at;               // byte offset in arm_out (0 = file start)

static void arm_w32(uchar *p, unsigned v) {
  p[0] = (uchar)v; p[1] = (uchar)(v >> 8);
  p[2] = (uchar)(v >> 16); p[3] = (uchar)(v >> 24);
}
static void arm_em(unsigned v) {
  if (arm_out) arm_w32(arm_out + arm_at, v);
  arm_at += 4;
}
static void arm_b(uchar c) {
  if (arm_out) arm_out[arm_at] = c;
  arm_at++;
}

// registers:
// - x0  ACC
// - x9  the operand (a slot's value), x10 .. x12 scratch
// - x19 mem base: slot s at [x19, #s * 8]
//
// A word is 8 bytes on arm (no 2 byte type): pointers are real
// addresses, word arrays step by 8 (H too).
//
// Consts are slots like the rest: mem[] is in the RW segment with
// their values. A small number is still an immediate (movz, add #k),
// an address (relocated) is loaded from its slot.

// encodings used
#define AR_PUSH  0xA9BF7BFDu           // stp x29, x30, [sp, #-16]!
#define AR_POP   0xA8C17BFDu           // ldp x29, x30, [sp], #16
#define AR_RET   0xD65F03C0u           // ret
#define AR_MOV   0xD2800000u           // movz xd, #imm16 (| d)
#define AR_MOVK  0xF2800000u           // movk xd, #imm16, lsl hw * 16
#define AR_BL    0x94000000u           // bl  imm26
#define AR_B     0x14000000u           // b   imm26
#define AR_LDR   0xF9400260u           // ldr xd, [x19, #s * 8]  (| d, s << 10)
#define AR_STR   0xF9000260u           // str xd, [x19, #s * 8]  (| d, s << 10)
#define AR_ADRP  0x90000013u           // adrp x19, page  (| imm lo << 29, hi << 5)
#define AR_ADD19 0x91000273u           // add x19, x19, #lo12  (| lo << 10)

// ACC op x9 (x0 = x0 op x9)
#define AR_ADD   0x8B090000u
#define AR_SUB   0xCB090000u
#define AR_AND   0x8A090000u
#define AR_ORR   0xAA090000u
#define AR_EOR   0xCA090000u
#define AR_MUL   0x9B097C00u           // madd x0, x0, x9, xzr
#define AR_LSL   0x9AC92000u           // lslv
#define AR_LSR   0x9AC92400u           // lsrv
#define AR_UDIV  0x9AC90800u
#define AR_UDIVT 0x9AC9080Au           // udiv x10, x0, x9
#define AR_MSUB  0x9B098140u           // msub x0, x10, x9, x0
#define AR_CBZ9  0xB4000049u           // cbz x9, +8 (over the udiv)
#define AR_ADDI  0x91000000u           // add x0, x0, #imm12
#define AR_SUBI  0xD1000000u           // sub x0, x0, #imm12
#define AR_MVN   0xAA2003E0u           // mvn x0, x0
#define AR_AND8  0x92401C00u           // and xd, x0, #0xff  (| d)
#define AR_LDRB  0x39400260u           // ldrb w0, [x19, #s * 8]  (| s * 8 << 10)
#define AR_SAVE  0xAA0003F4u           // mov x20, x0  (W: ACC kept over putnum)
#define AR_REST  0xAA1403E0u           // mov x0, x20

// R: the frame saved on sp (imm12 << 10)
// x y: ACC (the last arg) up
#define AR_MOV1  0xAA0003E1u           // mov x1, x0
#define AR_MOV2  0xAA0003E2u           // mov x2, x0

#define AR_SUBSP 0xD10003FFu           // sub sp, sp, #imm
#define AR_ADDSP 0x910003FFu           // add sp, sp, #imm
#define AR_LDRSP 0xF94003E9u           // ldr x9, [sp, #imm*8]
#define AR_STRSP 0xF90003E9u           // str x9, [sp, #imm*8]

// pointers: through x9 (a slot's value), index x10, x11
#define AR_ADR   0x91000260u           // add x0, x19, #s * 8  (| s * 8 << 10)
#define AR_LDP   0xF9400120u           // ldr x0, [x9]
#define AR_STP   0xF9000120u           // str x0, [x9]
#define AR_LDPB  0x39400120u           // ldrb w0, [x9]
#define AR_STPB  0x39000120u           // strb w0, [x9]
#define AR_LDPB1 0x38401520u           // ldrb w0, [x9], #1
#define AR_STPB1 0x38001520u           // strb w0, [x9], #1
#define AR_LDX   0xF86A7920u           // ldr x0, [x9, x10, lsl #3]
#define AR_STX   0xF82A7920u           // str x0, [x9, x10, lsl #3]
#define AR_LDXB  0x386A6920u           // ldrb w0, [x9, x10]
#define AR_STXB  0x382A6920u           // strb w0, [x9, x10]
#define AR_LDY   0xF86B792Cu           // ldr x12, [x9, x11, lsl #3]
#define AR_STY12 0xF82A792Cu           // str x12, [x9, x10, lsl #3]
#define AR_STY   0xF82B7920u           // str x0, [x9, x11, lsl #3]

// compares: cmp, then cset x0 (its cond inverted in csinc)
#define AR_CMP   0xEB09001Fu           // cmp x0, x9
#define AR_CMP0  0xF100001Fu           // cmp x0, #0
#define AR_CSLO  0x9A9F27E0u           // cset x0, lo
#define AR_CSEQ  0x9A9F17E0u           // cset x0, eq
#define AR_CSHI  0x9A9F97E0u           // cset x0, hi
#define AR_CMPI  0xF100001Fu           // cmp x0, #imm12  (| imm << 10)

// branches: one word each (the same size in both passes)
#define AR_BC    0x54000000u           // b.cond imm19  (| cond)
#define AR_CBZ   0xB4000000u           // cbz x0, imm19
#define C_NE 1
#define C_HS 2
#define C_LO 3
#define C_HI 8
#define C_LS 9
#define C_GT 12

static void arm_mov(word imm) { arm_em(AR_MOV | ((unsigned)imm << 5)); }

// Registers for the hottest slots: whole program, for good.
//
// Slot numbers are already placed by the call tree (frames live at
// the same time don't overlap), so a register per slot number is as
// safe as the memory slot: no saving around calls. The lib uses x0-x4
// x8-x12 only. Not mapped: number consts (immediates), and a slot
// whose address is taken (`). R saves its frame through these too.
//
// The score: each load / store of the slot, 20^loop depth x its
// function's weight (its calls' sites, the same way down from main).
#define AR_MOVR  0xAA0003E0u           // mov xd, xm  (| m << 16 | d)
#define ARM_NREG 16
static const uchar arm_regs[ARM_NREG] =
  { 21, 22, 23, 24, 25, 26, 27, 28, 13, 14, 15, 16, 17, 5, 6, 7 };
int arm_nregs = 0;                     // -Or[N]: N of them (-Or: all)
static uchar  arm_reg[256];            // slot -> x register, 0: memory
static uchar  arm_noreg[256];          // its address is taken
static double arm_score[256], arm_curw;

// xd = slot s / slot s = xr
static void arm_ld(uchar d, uchar s) {
  arm_score[s] += arm_curw;
  if (arm_reg[s]) arm_em(AR_MOVR | (unsigned)arm_reg[s] << 16 | d);
  else arm_em(AR_LDR | (unsigned)s << 10 | d);
}
static void arm_movx(uchar d, unsigned long v);

// the register slot s is in, as an operand: its own (mapped), else xd
// loaded (k: a number const, imm)
static uchar arm_src(uchar d, uchar s, int k, unsigned long imm) {
  if (k) { arm_movx(d, imm); return d; }
  if (!arm_reg[s]) { arm_ld(d, s); return d; }
  arm_score[s] += arm_curw;
  return arm_reg[s];
}
// an encoding's x9 / x10 operand (Rm) or its x9 base (Rn): register r
#define RM(op, r) (((op) & ~(31u << 16)) | (unsigned)(r) << 16)
#define RN(op, r) (((op) & ~(31u << 5)) | (unsigned)(r) << 5)

static void arm_st(uchar r, uchar s) {
  arm_score[s] += arm_curw;
  if (arm_reg[s]) arm_em(AR_MOVR | (unsigned)r << 16 | arm_reg[s]);
  else arm_em(AR_STR | (unsigned)s << 10 | r);
}

// xd = v: movz, then a movk per nonzero higher half
static void arm_movx(uchar d, unsigned long v) {
  unsigned k;

  arm_em(AR_MOV | (unsigned)(v & 0xffff) << 5 | d);
  for (k = 1; k < 4; k++)
    if ((v >> 16 * k) & 0xffff)
      arm_em(AR_MOVK | k << 21 | (unsigned)((v >> 16 * k) & 0xffff) << 5 | d);
}

// branch to a file offset (pc relative)
static void arm_br(unsigned op, unsigned to) {
  arm_em(op | (((to - arm_at) >> 2) & 0x3FFFFFF));
}

// b.cond / cbz: imm19
static void arm_bc(unsigned op, unsigned to) {
  arm_em(op | (((to - arm_at) >> 2) & 0x7FFFF) << 5);
}

// ELF64: header + a PT_LOAD of the text (R+X): header, code, lib.
// Then one (R+W): mem[], data, bss at file offset D, at ARM_DATA + D
// (congruent mod the page). x19 = its start: adrp + add.
#define ARM_VADDR 0x200000u
#define ARM_DATA  0x10000000u

static void arm_le(uchar *p, unsigned long v, int n) {
  while (n--) { *p++ = (uchar)v; v >>= 8; }
}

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

// text: header .. lib end. d, dsz, dmem: the RW segment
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
  arm_le(f + 56, 2, 2);               // phnum

  // program headers
  arm_ph(f + 64, 5, 0, ARM_VADDR, text, text);                // R + X
  arm_ph(f + 120, 6, d, ARM_DATA + d, dsz, dmem);             // R + W
}

// NAME.sym next to the .ivm: the arrays' types. "  ss  A  name  scope
// w[n]": arm_an[ss] = n, arm_aw[ss] = 1 for words (8 bytes). c[n]:
// bytes. Others (s[n]: striped structs) stay untyped (raw x4)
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

// K V $ x y: their lib routine (x y: by id, as ivm_libv[])
static const char *arm_lib(uchar op, uchar id) {
  static const char *xy[] = {
    "_opstrcmp", "_opstrncmp", "_opmemcmp", "_opstrchr", "_opmemchr",
    "_opstrcpy", "_opstrncpy" };
  if (op == 'K') return "_opgetchar";
  if (op == 'V') return "_opmove";
  if (op == '$') return "_opstrlen";
  return id >= 16 && id < 16 + 7 ? xy[id - 16] : "_ivmlib_exit";
}

/*
 * ARM image = ELF header + generated code + cut of ivm-lib-arm.bin
 * (IVML, same as .tap/.sim). No assembler or linker: the code is
 * emitted as words, and the lib cut is position independent (adr/bl).
 *
 * Three passes, the same sizes in the last two: the first counts and
 * scores the slots (then the registers), the second places the _bc_N
 * labels and the lib (forward bl's need them), the third emits.
 */
int arm_host_image(uchar *blob, const char *outfile) {
  const BlobHeader *bh = (const BlobHeader *)blob;
  const uchar *code;
  word code_len, i, n, main_bc, hcall, hcon, hdata, ncall, v, w;
  word memsz, cidx, vec_bc[64], data_n, raw[256];
  unsigned long img[256];
  unsigned at[256], ms, dw, bss, wide, k;
  uchar rel[256], seen0 = 0;
  word libbeg, libend, floor, top;
  word need_putchar = 0, need_printstr = 0, need_putnum = 0;
  word need_memset = 0, need_malloc = 0, need_lib = 0;
  unsigned *lab = NULL, lib, size = 0, pass, hdr, text, d = 0, dmem;
  uchar *file = NULL, *fn = NULL, *tgt = NULL, *dep = NULL;
  uchar saves = 0, dead = 0, fp = 0, bad = 0;
  double *fw = NULL, *nfw = NULL, pw[8];
  word ent = 0;
  FILE *f;
  int ok = 0;

  if (!outfile) outfile = "a.x";
  remove(outfile);

  if (!hl_load("arm")) {
    printf("%%JIT arm: run ./mklib arm first (need ivm-lib-arm.bin)\n");
    return 0;
  }

  memsz = bh->memsz; cidx = bh->constidx;
  hcall = bh->call; hcon = bh->con; hdata = bh->data;
  code = blob + bh->code;
  code_len = (word)((hdata > bh->code) ? (hdata - bh->code) : (bh->len - bh->code));
  main_bc = (word)(bh->main - bh->code);
  if (main_bc >= code_len) main_bc = 0;

  ncall = (word)((hcon - hcall) / 2);
  if (ncall > 64) ncall = 64;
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
  // - bss: by raw address, each array its .sym size, else its raw x4
  arm_syms();
  data_n = (word)(hdata < bh->len ? bh->len - hdata : 0);
  ms = memsz * 8u;
  dw = (ms + data_n + 7u) & ~7u;
  for (v = cidx, wide = dw; v < memsz; v++)
    if (rel[v] && raw[v] < bh->len && arm_aw[v] && arm_an[v]) {
      at[v] = wide;
      wide += 8u * arm_an[v];
    } else if (rel[v] && raw[v] < bh->len)
      at[v] = ms + (unsigned)(raw[v] - hdata);

  // bss: walk its raw addresses up. A typed array: its new size, its
  // raw one skipped (2 n / n). A gap, or an untyped one: raw x4
  for (bss = wide, w = bh->len;;) {
    word next = 0xffff;
    for (v = cidx; v < memsz; v++)
      if (rel[v] && raw[v] >= w && raw[v] < next) next = raw[v];
    if (next == 0xffff) break;
    bss += 4u * (unsigned)(next - w);
    for (v = cidx, k = 0, w = next; v < memsz; v++)
      if (rel[v] && raw[v] == next) {
        at[v] = bss;
        if (arm_an[v] && !k) {
          k = arm_aw[v] ? 8u * arm_an[v] : (arm_an[v] + 7u) & ~7u;
          w = (word)(next + (arm_aw[v] ? 2u : 1u) * arm_an[v]);
        }
      }
    bss += k;
    if (w == next) { w++; bss += 4; }           // untyped: its byte x4
  }
  dmem = (bss + 15) & ~15u;
  hdr = 64 + 2 * 56;

  // functions: fn[entry] = 1, | 2 when it calls (then it saves x30)
  lab = calloc((size_t)code_len + 1, sizeof *lab);
  fn = calloc((size_t)code_len + 1, 1);
  tgt = calloc((size_t)code_len + 5, 1);
  dep = calloc((size_t)code_len + 1, 1);
  fw = calloc((size_t)code_len + 1, sizeof *fw);
  nfw = calloc((size_t)code_len + 1, sizeof *nfw);
  if (!lab || !fn || !tgt || !dep || !fw || !nfw) goto done;
  fn[main_bc] = 1;
  for (v = 0; v < ncall; v++)
    if (vec_bc[v] < code_len) fn[vec_bc[v]] = 1;

  // lib cut: what the code calls
  for (i = 0, w = 0; i < code_len; i += n) {
    uchar op = code[i];
    n = ivm_oplen(code + i);
    if (!n) n = 1;
    if (fn[i]) w = i;

    // jump targets: where dead code ends (n: its loop's body too)
    v = ivm_jump(code + i, i);
    if (v <= code_len) tgt[op == 'n' ? v + 4 : v] = 1;

    // a jump back: its loop, one deeper (n: from its t / u)
    if (v < i)
      for (k = v; k <= i; k++) if (dep[k] < 7) dep[k]++;

    if (op == '"' || op == 'P') need_printstr = 1;
    if (op == 'N' || op == 'E' || op == 'O') need_putchar = 1;
    if (op == '.' || op == 'W') need_putnum = 1;
    if (op == 'm') need_memset = 1;
    if (op == 'M') need_malloc = 1;
    if (op && strchr("KV$xy", op)) {
      v = hl_sym(arm_lib(op, code[i + 1]));
      if (v > need_lib) need_lib = v;
    }
    if ((op && strchr("\"PNEO.WMmRKV$xy", op)) || op >= 0xC0)
      fn[w] |= 2;
  }
  // function weights: 1 + its call sites' (caller's weight x 20^depth),
  // a few rounds down the call tree (recursion: capped)
  for (k = 0, pw[0] = 1; k < 7; k++) pw[k + 1] = pw[k] * 20;
  for (v = 0; v < 8; v++) {
    for (i = 0; i < code_len; i++) nfw[i] = fn[i] ? 1 : 0;
    for (i = 0, w = 0; i < code_len; i += n) {
      uchar op = code[i];
      word c = 0xffff;
      n = ivm_oplen(code + i);
      if (!n) n = 1;
      if (fn[i]) w = i;
      if (op >= 0xC0 && op - 0xC0 < ncall) c = vec_bc[op - 0xC0];
      if ((op == 'T' || op == 'R') && code[i + 2] < ncall) c = vec_bc[code[i + 2]];
      if (c < code_len && (nfw[c] += fw[w] * pw[dep[i]]) > 1e15) nfw[c] = 1e15;
    }
    memcpy(fw, nfw, (size_t)code_len * sizeof *fw);
  }

  floor = hl_sym("_ivmlib_exit");
  // the cut: past the highest routine it calls (any order in the lib)
  #define NEED(c, s) do { if ((c) && hl_sym(s) > top) top = hl_sym(s); } while (0)
  top = floor;
  NEED(need_putchar || need_printstr, "_opputchar");
  NEED(need_printstr, "_opprintstr");
  NEED(need_putnum, "_opputnum");
  NEED(need_memset, "_opmemset");
  NEED(need_malloc, "_opmalloc");
  if (need_lib > top) top = need_lib;
  #undef NEED
  libbeg = hl_sym("_ivmlib_init");
  libend = hl_cut(top, floor);

  printf("--- JIT arm: lib $%04X-$%04X (%u B cut), main @%u, %u vecs ---\n",
         libbeg, libend, (unsigned)(libend - libbeg),
         (unsigned)main_bc, (unsigned)ncall);

  #define LIB(s) (lib + (unsigned)(hl_sym(s) - libbeg))

  memset(arm_reg, 0, sizeof arm_reg);
  memset(arm_noreg, 0, sizeof arm_noreg);
  memset(arm_score, 0, sizeof arm_score);

  for (pass = 0; pass < 3; pass++) {
    if (pass) lib = arm_at;

    // pass 1: the slots scored, the best get a register
    if (pass == 1) {
      uchar r, best;
      double bs;
      printf("--- JIT arm: regs:");
      for (r = 0; r < arm_nregs && r < ARM_NREG; r++) {
        for (v = 0, best = 0, bs = 0; v < memsz; v++)
          if (!arm_reg[v] && !arm_noreg[v] && !(v >= cidx && !rel[v]) &&
              arm_score[v] > bs) { best = (uchar)v; bs = arm_score[v]; }
        if (!bs) break;
        arm_reg[best] = arm_regs[r];
        printf(" x%u=%02x", arm_regs[r], best);
      }
      printf(" ---\n");
    }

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

    // _start: x19 = mem[], the registers' start values. It never
    // returns, so no save
    k = (unsigned)(((ARM_DATA + d) >> 12) - ((ARM_VADDR + arm_at) >> 12));
    arm_em(AR_ADRP | (k & 3) << 29 | ((k >> 2) & 0x7FFFF) << 5);
    arm_em(AR_ADD19 | ((ARM_DATA + d) & 0xfff) << 10);
    for (v = 0; v < memsz; v++)
      if (arm_reg[v] && img[v])
        arm_em(AR_LDR | (unsigned)v << 10 | arm_reg[v]);
    arm_br(AR_BL, lab[main_bc]);
    arm_br(AR_B, LIB("_ivmlib_exit"));

    // slot s: a number const is an immediate, else from mem[]
    #define K(s)    ((s) >= cidx && !rel[s])
    #define LD(d, s) do { if (K(s)) arm_movx(d, img[s]); \
      else arm_ld(d, s); } while (0)
    // slot s as an operand: its register, else loaded into xd
    #define SRC(d, s) arm_src(d, s, K(s), img[s])
    #define REG(s) (!K(s) && arm_reg[s])

    // return: x30 back if saved, then up to the next function is dead
    #define RETURN() do { \
      if (saves) arm_em(AR_POP); \
      arm_em(AR_RET); dead = 1; } while (0)

    for (i = 0, saves = dead = 0; i < code_len; i += n) {
      uchar op = code[i];
      n = ivm_oplen(code + i);
      if (!n) n = 1;

      lab[i] = arm_at;

      // function entry: a leaf saves nothing. fp: its frame base
      if (fn[i]) {
        ent = i;
        saves = (uchar)(fn[i] & 2); dead = 0;
        if (saves) arm_em(AR_PUSH);
        for (v = 0; v < ncall; v++)
          if (vec_bc[v] == i) fp = blob[bh->fp + v];
      }
      if (tgt[i]) dead = 0;
      if (dead) continue;
      arm_curw = fw[ent] * pw[dep[i]];

      // zero jump: forward if ACC == 0 (ACC kept)
      if (op >= 0x80 && op < 0xC0) {
        arm_bc(AR_CBZ, lab[ivm_jump(code + i, i)]);
        continue;
      }

      // inline string: _opprintstr resumes at the next word
      if (op == '"') {
        arm_br(AR_BL, LIB("_opprintstr"));
        for (v = 1; v < n - 1; v++) arm_b(code[i + v]);
        arm_b(0);
        while (arm_at & 3) arm_b(0);
        continue;
      }

      // call: ACC to the callee's FR_ACC (its last param)
      if (op >= 0xC0) {
        v = (word)(op - 0xC0);
        if (v < ncall) {
          arm_st(0, (uchar)(blob[bh->fp + v] + FR_ACC));
          arm_br(AR_BL, lab[vec_bc[v]]);
        }
        continue;
      }

      // slot operand
      w = (n > 1) ? code[i + 1] : 0;

      switch (op) {

      // print (ACC kept)
      case 'N': arm_em(AR_MOV | '\n' << 5 | 9); arm_br(AR_BL, LIB("_opputc")); break;
      case 'O': arm_em(AR_MOV | (unsigned)w << 5 | 9); arm_br(AR_BL, LIB("_opputc")); break;
      case 'E': arm_br(AR_BL, LIB("_opputchar")); break;
      case '.': arm_br(AR_BL, LIB("_opputnum")); break;
      case 'W':
        arm_em(AR_SAVE); LD(0, w); arm_br(AR_BL, LIB("_opputnum")); arm_em(AR_REST);
        break;

      // return, quit: with ACC. Q: 0, ;: the frame's VAL
      case 'Q': arm_mov(0); RETURN(); break;
      case ';': LD(0, fp + FR_VAL); RETURN(); break;
      case 'q':
      case 'X': RETURN(); break;

      // load, store
      case 'L': LD(0, w); break;
      case 'S': arm_st(0, (uchar)w); break;
      case 'Z': arm_st(31, (uchar)w); break;
      case 'Y': arm_em(AR_MOV | 1 << 5 | 9); arm_st(9, (uchar)w); break;

      // ++ --: ACC = the new value. i j: a byte (wraps at 255)
      case 'I': case 'J': case 'H': case 'i': case 'j':
        if (REG(w)) {
          uchar r = arm_reg[w];
          arm_score[w] += arm_curw;
          arm_em((op == 'J' || op == 'j' ? AR_SUBI : AR_ADDI) |
                 (op == 'H' ? 8u : 1u) << 10 | r << 5 | r);
          if (op == 'i' || op == 'j') arm_em(AR_AND8 | r << 5 | r);
          arm_em(AR_MOVR | r << 16);
          break;
        }
        LD(0, w);
        arm_em((op == 'J' || op == 'j' ? AR_SUBI : AR_ADDI) | (op == 'H' ? 8u : 1u) << 10);
        if (op == 'i' || op == 'j') arm_em(AR_AND8);
        arm_st(0, (uchar)w);
        break;

      // U a b: ACC = mem[a] += mem[b]
      case 'U':
        v = code[i + 2];
        if (REG(w)) {
          uchar r = arm_reg[w];
          arm_score[w] += arm_curw;
          if (K(v) && img[v] < 4096)
            arm_em(AR_ADDI | (unsigned)img[v] << 10 | r << 5 | r);
          else arm_em(RM(AR_ADD, SRC(9, v)) | r << 5 | r);
          arm_em(AR_MOVR | r << 16);
          break;
        }
        LD(0, w);
        if (K(v) && img[v] < 4096) arm_em(AR_ADDI | (unsigned)img[v] << 10);
        else arm_em(RM(AR_ADD, SRC(9, v)));
        arm_st(0, (uchar)w);
        break;

      // pointers: the slot's value (its register, else x9) the base.
      // ' , step it: in its register, the ldrb / strb does
      case '`': arm_noreg[w] = 1; arm_em(AR_ADR | (unsigned)w * 8 << 10); break;
      case '@': arm_em(RN(AR_LDP, SRC(9, w))); break;
      case '!': arm_em(RN(AR_STP, SRC(9, w))); break;
      case 'r': arm_em(RN(AR_LDPB, SRC(9, w))); break;
      case 'w': arm_em(RN(AR_STPB, SRC(9, w))); break;
      case '\'': case ',': {
        uchar r = SRC(9, w);
        arm_em(RN(op == ',' ? AR_STPB1 : AR_LDPB1, r));
        if (r == 9) arm_st(9, (uchar)w);
        break;
      }
      case 'P': arm_br(AR_BL, LIB("_opputs")); break;

      // M p: ACC = mem[p] = zeroed block of ACC bytes
      case 'M': arm_br(AR_BL, LIB("_opmalloc")); arm_st(0, (uchar)w); break;

      // m p b: memset(mem[p], mem[b], ACC), ACC kept
      case 'm':
        LD(10, w); LD(11, code[i + 2]);
        arm_br(AR_BL, LIB("_opmemset"));
        break;

      // arrays: base slot, index slot. ( ) words (8 bytes), [ ] bytes
      case '(': case ')': case '[': case ']':
        v = SRC(9, w);
        arm_em(RM(RN(op == '(' ? AR_LDX : op == ')' ? AR_STX :
                     op == '[' ? AR_LDXB : AR_STXB, v), SRC(10, code[i + 2])));
        break;

      // A b i j: swap words b[i] b[j], ACC = old b[i]
      case 'A':
        LD(9, w); LD(10, code[i + 2]); LD(11, code[i + 3]);
        arm_em(AR_LDX); arm_em(AR_LDY); arm_em(AR_STY12); arm_em(AR_STY);
        break;

      // byte slots: s keeps ACC, l reads the low byte
      case 's': arm_em(AR_AND8 | 9); arm_st(9, (uchar)w); break;
      case 'l':
        arm_score[w] += arm_curw;
        if (arm_reg[w]) arm_em(AR_AND8 | (unsigned)arm_reg[w] << 5);
        else arm_em(AR_LDRB | (unsigned)w * 8 << 10);
        break;
      case 'C': LD(0, code[i + 2]); arm_st(0, (uchar)w); break;
      case '8': LD(0, fp + FR_ACC); break;
      case '1': case '2': case '3': case '4': case '5': case '6': case '7':
        LD(0, fp + FR_ACC + (op - '0'));
        break;
      case '0': arm_mov(0); break;
      case '9': arm_mov(0xffff); break;

      // + -: a small const is an immediate
      case '+': case '-':
        if (K(w) && img[w] < 4096) {
          arm_em((op == '+' ? AR_ADDI : AR_SUBI) | (unsigned)img[w] << 10);
          break;
        }
        arm_em(RM(op == '+' ? AR_ADD : AR_SUB, SRC(9, w)));
        break;

      // ACC op slot (its register, else x9)
      case '*': arm_em(RM(AR_MUL, SRC(9, w))); break;
      case '&': arm_em(RM(AR_AND, SRC(9, w))); break;
      case '|': arm_em(RM(AR_ORR, SRC(9, w))); break;
      case '^': arm_em(RM(AR_EOR, SRC(9, w))); break;
      case '{': arm_em(RM(AR_LSL, SRC(9, w))); break;
      case '}': arm_em(RM(AR_LSR, SRC(9, w))); break;

      // / %: by 0 keeps ACC (as the VM). msub does that for %
      case '/':
        v = SRC(9, w);
        if (!K(w)) arm_em((AR_CBZ9 & ~31u) | v);
        arm_em(RM(AR_UDIV, v));
        break;
      case '%':
        v = SRC(9, w);
        arm_em(RM(AR_UDIVT, v)); arm_em(RM(AR_MSUB, v));
        break;

      // compares: ACC = 0 / 1 (unsigned)
      case '<': arm_em(RM(AR_CMP, SRC(9, w))); arm_em(AR_CSLO); break;
      case '=': arm_em(RM(AR_CMP, SRC(9, w))); arm_em(AR_CSEQ); break;
      case '>': arm_em(RM(AR_CMP, SRC(9, w))); arm_em(AR_CSHI); break;
      case '?': arm_em(AR_CMP0); arm_em(AR_CSEQ); break;
      case '~': arm_em(AR_MVN); break;

      // jumps
      case 'B': arm_br(AR_B, lab[ivm_jump(code + i, i)]); dead = 1; break;
      case 'G': arm_em(AR_CMP0); arm_bc(AR_BC | C_GT, lab[ivm_jump(code + i, i)]); break;

      // t a lim / u a lim / v a k: ACC = mem[a], the body or past it
      case 't': case 'u': case 'v':
        LD(0, w);
        v = code[i + 2];
        if (op == 'v') arm_em(AR_CMPI | (unsigned)v << 10);
        else if (K(v) && img[v] < 4096) arm_em(AR_CMPI | (unsigned)img[v] << 10);
        else arm_em(RM(AR_CMP, SRC(9, v)));
        arm_bc(AR_BC | (op == 't' ? C_HI : op == 'u' ? C_HS : C_NE),
               lab[ivm_jump(code + i, i)]);
        break;

      // n: ++ its loop's var, back to the body while in range
      case 'n': {
        word t = ivm_jump(code + i, i);
        uchar a = code[t + 1], lim = code[t + 2];
        if (REG(a)) {                          // ACC = the new value too
          arm_score[a] += arm_curw;
          arm_em(AR_ADDI | 1u << 10 | (unsigned)arm_reg[a] << 5);
          arm_em(AR_MOVR | arm_reg[a]);
        } else { LD(0, a); arm_em(AR_ADDI | 1u << 10); arm_st(0, a); }
        if (K(lim) && img[lim] < 4096) arm_em(AR_CMPI | (unsigned)img[lim] << 10);
        else arm_em(RM(AR_CMP, SRC(9, lim)));
        arm_bc(AR_BC | (code[t] == 'u' ? C_LO : C_LS), lab[t + 4]);
        break;
      }

      // K: ACC = getchar(), -1 at EOF
      case 'K': arm_br(AR_BL, LIB("_opgetchar")); break;

      // V d s n: memmove, ACC = mem[d]. $ s: strlen
      case 'V':
        LD(0, w); LD(1, code[i + 2]); LD(2, code[i + 3]);
        arm_br(AR_BL, LIB("_opmove"));
        break;
      case '$': LD(0, w); arm_br(AR_BL, LIB("_opstrlen")); break;

      // x id a / y id a b: C's lib, ACC the last arg
      case 'x': case 'y':
        if (w < 16 || w >= 16 + 7) { bad = 1; break; }
        if (op == 'x') { arm_em(AR_MOV1); LD(0, code[i + 2]); }
        else { arm_em(AR_MOV2); LD(0, code[i + 2]); LD(1, code[i + 3]); }
        arm_br(AR_BL, LIB(arm_lib(op, (uchar)w)));
        break;

      // T nn f: tail call, a jump. R nn f fsz: real recursion
      //
      // The args: the earlier ones from the proxy frame, ACC last,
      // into f's frame (as a call's own entry). Return addresses are
      // on sp, not in frames: T pops ours and jumps, f returns for us.
      //
      // R saves f's frame (fsz slots, sp 16 aligned) around a bl, so
      // the caller's params and temps are back after (ACC: the result).
      case 'T': case 'R': {
        uchar nn = (uchar)w, f = code[i + 2], nfp = blob[bh->fp + f];
        uchar pfp = blob[bh->fp + bh->pvec], fsz = op == 'R' ? code[i + 3] : 0;
        unsigned sz = ((unsigned)fsz * 8 + 15) & ~15u;
        if (f >= ncall) { bad = 1; break; }
        if (sz) {
          arm_em(AR_SUBSP | sz << 10);
          for (v = 0; v < fsz; v++) {
            arm_ld(9, (uchar)(nfp + v));
            arm_em(AR_STRSP | (unsigned)v << 10);
          }
        }
        for (v = 0; v + 1 < nn; v++) {
          arm_ld(9, (uchar)(pfp + FR_ACC + 1 + v));
          arm_st(9, (uchar)(nfp + FR_ACC + 1 + v));
        }
        arm_st(0, (uchar)(nfp + FR_ACC));
        if (op == 'T') {
          if (saves) arm_em(AR_POP);
          arm_br(AR_B, lab[vec_bc[f]]);
          dead = 1;
          break;
        }
        arm_br(AR_BL, lab[vec_bc[f]]);
        if (sz) {
          for (v = 0; v < fsz; v++) {
            arm_em(AR_LDRSP | (unsigned)v << 10);
            arm_st(9, (uchar)(nfp + v));
          }
          arm_em(AR_ADDSP | sz << 10);
        }
        break;
      }

      case ' ': case 0x7f: case '#': break;
      default:
        if (op < 32) { LD(0, op); break; }
        if (!pass) printf("%%JIT arm: op '%c' ($%02X) @%u not done\n",
                          op >= 32 && op < 127 ? op : '?', op, (unsigned)i);
        bad = 1;
        break;
      }
    }
    #undef K
    #undef LD
    #undef SRC
    #undef REG
    if (!dead) RETURN();
  }
  #undef RETURN
  #undef LIB

  // lib cut
  memcpy(file + lib, HL(libbeg), (size_t)(libend - libbeg));

  // RW: mem[] (the consts), data, the word arrays widened
  for (v = cidx; v < memsz; v++) arm_le(file + d + 8u * v, img[v], 8);
  memcpy(file + d + ms, blob + hdata, data_n);
  for (v = cidx; v < memsz; v++)
    if (rel[v] && raw[v] < bh->len && arm_aw[v])
      for (k = 0; k < arm_an[v] && raw[v] + 2u * k + 1 < bh->len; k++)
        arm_le(file + d + at[v] + 8u * k,
               blob[raw[v] + 2 * k] | blob[raw[v] + 2 * k + 1] << 8, 8);

  // its zeros at the end: not in the file (the loader zero fills, as bss)
  for (k = wide; k && !file[d + k - 1]; k--) ;
  size = k ? d + k : text;
  arm_elf(file, text, hdr, d, k, dmem);

  f = fopen(outfile, "wb");
  if (!f) { printf("%%JIT arm: cannot write %s\n", outfile); goto done; }
  fwrite(file, 1, size, f);
  fclose(f);
  chmod(outfile, 0755);

  if (bad) printf("%%JIT arm: some ops not done, it won't run right\n");
  printf("--- JIT: wrote %s (arm) %u B: lib %u B cut + code %u B ---\n",
         outfile, size, (unsigned)(libend - libbeg), lib - hdr);
  printf("--- JIT arm: rw: mem %u B, data %u B, words %u B, bss %u B ---\n",
         ms, (unsigned)data_n, wide - dw, dmem - wide);
  ok = 1;

 done:
  arm_out = NULL;
  free(lab); free(fn); free(tgt); free(file); free(dep); free(fw); free(nfw);
  return ok;
}




