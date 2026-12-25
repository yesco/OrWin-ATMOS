// parse-syms.c - the .sym file of parse.c (-DSYMS): variables, functions,
// call graph, jump patches. #included by parse.c (needs its statics:
// sym_r/sym_w, change_ext, last_func_vec).

// frame_sz[]: in ivm-gen.c (gen_vec_compact renumbers it)

// size of frame v: distance to the next higher frame base, else the size
// noted at alloc time (frame_sz), at least the 4 header cells
static uchar frame_size(uchar v) {
  uchar j, sz = 0;
  slot_t ob, fb = frame_base[v];

  for (j = 0; j < nvector; j++) {
    ob = frame_base[j];
    if (ob > fb && (!sz || (uchar)(ob - fb) < sz)) sz = (uchar)(ob - fb);
  }
  if (!sz) sz = frame_sz[v] ? frame_sz[v] : 4;
  return sz;
}

#ifdef IVM_OPT
// frame_line: the rest of frame v's -v line: its locals' and temps'
// cells, all its cells (the header too: ret val prev ACC), then its
// function / params:
//   locals=0 tmps=1 slots=5  fib/1
// A temp: a cell not the header, a param, a local (frame_slots_note).
// After the name, when there are:
//   (in the tail proxy's cells)  its header and params are (no cells of
//            its own: the proxy was made at its base)
//   (n locals in nested)  n of its locals in a nested function's cells
//   proxy=n  n cells the tail / apply proxy's band (in the frame: fexcl)
//   outer=n  n cells an outer function's locals (its frame after a
//            nested one's: gen_pack's band)
static void frame_line(uchar v) {
  word i;
  uchar np = frame_nparams[v], hdr = (uchar)(3 + (np ? np : 1));
  uchar inside = (uchar)(frame_locals[v] - frame_lout[v]);
  const char *name;

  if (IS_PROXY(v)) {
    eprintf("  locals=0 tmps=0 slots=%u  %s", (unsigned)frame_slots[v],
            v == recurse_vec ? "(the tail proxy)" : "(the apply proxy)");
    return;
  }
  name = (i = sym_func(v)) != SYM_NONE ? syms[i].name : "?";
  eprintf("  locals=%u tmps=%d slots=%u  %s/%u", (unsigned)frame_locals[v],
    (int)frame_slots[v] - hdr - inside - frame_proxy[v] - frame_lin[v],
    (unsigned)frame_slots[v], *name ? name : "(lambda)", (unsigned)np);
  if (frame_inpx[v]) eprintf(" (in the tail proxy's cells)");
  if (frame_lout[v])
    eprintf(" (%u locals in nested)", (unsigned)frame_lout[v]);
  if (frame_proxy[v]) eprintf(" proxy=%u", (unsigned)frame_proxy[v]);
  if (frame_lin[v]) eprintf(" outer=%u", (unsigned)frame_lin[v]);
}
#endif

// "c" "w*", an array "c[100]". An array is its memory: c[n] bytes, else
// w[n] words (structs, an array of them: their fields' words), a
// striped one (z) its lo and hi bytes: c[2n]
static void sym_type_str(Symbol *s, char *buf) {
  buf[0] = (char)(s->vtype ? s->vtype : 'w');
  buf[1] = 0;
  if (s->nelem) {
    uchar z = s->vtype == 'z';
    buf[0] = s->vtype == 'c' || z ? 'c' : 'w';
    sprintf(buf + 1, "[%u]", (unsigned)s->nelem << z);
  }
  else if (s->is_ptr) { buf[1] = '*'; buf[2] = 0; }
}

// a local / param (gone at its scope's end, kept in sym_dead): slot,
// name, type, its function
static void sym_local(Symbol *s) {
  char tbuf[12];
  uchar v, best = 0xff;
  if (s->type != SYM_VAR) return;
  sym_type_str(s, tbuf);
  fprintf(sym_fp, "  %02x  %c  %-20s  %s  %-5s", s->address,
          s->nelem ? 'A' : 'M', s->name, s->pidx ? "param    " : "local    ",
          tbuf);

  // its function: the frame with the highest base <= its slot
  for (v = 0; v < nvector; v++)
    if (frame_base[v] <= s->address &&
        (best == 0xff || frame_base[v] > frame_base[best])) best = v;
  if (best != 0xff && !s->nelem) fprintf(sym_fp, "  V%02x", best);
  fputc('\n', sym_fp);
}

// the function the code at offset at is in: the vector with the highest
// entry <= at (0xff: none)
static uchar sym_vec_at(word at) {
  uchar i, best = 0xff;

  for (i = 0; i < nvector; i++)
    if (vectors[i] != 0xFFFF && vectors[i] <= at &&
        (best == 0xff || vectors[i] > vectors[best])) best = i;
  return best;
}

// one jump line of the final code (after squeeze, offsets as ivm-print):
//   F forward, B back, Z zjp; op offset, target, distance, function
static void sym_jump(word at, word to) {
  uchar vec = sym_vec_at(at);
  char kind = (uchar)(bin[at] - 0x80) < 64 ? 'Z' : to < at ? 'B' : 'F';

  fprintf(sym_fp, "  %c   %04x    %04x    %+d", kind, at, to,
          (int)to - (int)at);
  if (vec != 0xff) fprintf(sym_fp, "     V%02x", vec);
  fputc('\n', sym_fp);
}

// open NAME.sym for writing
static void sym_open(const char *path) {
  char out[128];

  // TODO: these rewrites happen in several places
  // A: done: change_ext() is now shared with the .ivm name in main()
  change_ext(out, path, ".sym");

  memset(sym_r, 0, sizeof(sym_r));
  memset(sym_w, 0, sizeof(sym_w));
  memset(frame_sz, 0, sizeof(frame_sz));
  nsym_dead = 0;                         // a compile again: not twice

  if (sym_fp) fclose(sym_fp);            // (a compile again)
  sym_fp = fopen(out, "w");
  if (sym_fp)
    fprintf(sym_fp, "# %s\n# num  tag  name  scope  type  refs\n", out);
}

static void sym_write_all(void) {
  word i, j, pc, t;
  uchar v, sz, op, callee = 0;
  slot_t fb;
  char tbuf[12];
  Symbol *s;
  // reuse the static note_* arrays: 512 bytes less on the cc65 C stack
  uchar *r = sym_r, *wcnt = sym_w;
  uchar ccall[MAX_VECTORS];
  word cmask[MAX_VECTORS];

  if (!sym_fp) return;

  memset(sym_r, 0, sizeof(sym_r));
  memset(sym_w, 0, sizeof(sym_w));
  memset(ccall, 0, sizeof(ccall));
  memset(cmask, 0, sizeof(cmask));

  // Final bytecode only — emit-time note_* is inflated by backtracking
  // Parses bytecode to figure out number of read and write references
  // (that can potentiall by replaced by one byte ops)
  for (pc = 0; pc < (word)bin_ptr; ) {

    op = bin[pc];
    if (op >= 0xC0) callee = CALL_VEC(bin + pc);
    j = bin_oplen(bin + pc);
    t = bin_jump(bin + pc, pc);
    if (t != 0xffff) sym_jump(pc, t);
    pc += j ? j : 1;

    // only count L S !!! (thats the byte savers!) - <32 is a one-byte L
    if (op < 32) {
      if (r[op] < 255) r[op]++;
      continue;
    }
    if (op == 'L' && r[bin[pc - 1]] < 255) r[bin[pc - 1]]++;
    if (op == 'S' && wcnt[bin[pc - 1]] < 255) wcnt[bin[pc - 1]]++;

    if (op >= 0xC0) {
      uchar caller;
      word at = (word)(pc - 1);

      if (callee < MAX_VECTORS && ccall[callee] < 255)
        ccall[callee]++;

      caller = sym_vec_at(at);
      if (caller != 0xff && callee < 16)
        cmask[caller] |= (word)(1u << callee);
    }
  }

  // one line per variable: slot, name, global/local/param, type, how
  // often it's loaded (L) and stored (S) in the final code, and which
  // function's frame it's in.
  for (i = 0; i < nsym; i++) {

    s = &syms[i];
    if (s->type != SYM_VAR) continue;
    sym_type_str(s, tbuf);
    fprintf(sym_fp, "  %02x  %c  %-20s  ", s->address, s->nelem ? 'A' : 'M',
            s->name);
    if (s->pidx) fprintf(sym_fp, "param     ");
    else if (s->scope == 0) fprintf(sym_fp, "global    ");
    else fprintf(sym_fp, "local     ");
    fprintf(sym_fp, "%-5s  L=%u S=%u",
            tbuf, (unsigned)r[s->address], (unsigned)wcnt[s->address]);

    // find the function whose frame holds this variable (a param or
    // local): the frame is [frame_base[v], +frame_size(v)). Prints Vnn.
    for (v = 0; v < nvector; v++) {
      fb = frame_base[v];
      if (s->address >= fb && s->address < (slot_t)(fb + frame_size(v))) {
        fprintf(sym_fp, "  V%02x", v);
        break;
      }
    }

    fputc('\n', sym_fp);
  }

  // the locals and params
  for (i = 0; i < nsym_dead; i++) sym_local(&sym_dead[i]);

  // one line per function: entry address, vector, frame base and
  // size, how often it's called, and its parameter list.
  for (i = 0; i < nsym; i++) {
    s = &syms[i];
    if (s->type != SYM_FUNC) continue;
    v = (uchar)s->address;                     // a FUNC's: its vector
    if (v >= nvector) continue;                // dropped (gen_vec_compact)
    fb = frame_base[v];
    sz = frame_size(v);

    fprintf(sym_fp, "%04x  V%02x  %-20s  fp=%02x  sz=%02x  c=%u",
            (unsigned)vectors[v], v, s->name, fb, sz, (unsigned)ccall[v]);

    // print the parameters in order (pidx 1..n): param j is at base+4+j,
    // the last one at base+3 (params_end). Only while still in scope.
    for (j = 0; j < frame_nparams[v]; j++) {
      word k;
      uchar at = (j + 1 == frame_nparams[v]) ? fb + 3 : fb + 4 + j;

      for (k = 0; k < nsym; k++) {
        if (syms[k].type != SYM_VAR || syms[k].pidx != j + 1 ||
            syms[k].address != at)
          continue;
        sym_type_str(&syms[k], tbuf);
        fprintf(sym_fp, "%s%s %s", j ? "," : "  ", tbuf, syms[k].name);
        break;
      }
    }
    fputc('\n', sym_fp);
  }

  // TODO: document what this loop does
  // A: call graph: for each function, the functions it calls
  for (v = 0; v < nvector; v++) {
    fprintf(sym_fp, "V%02x:", v);

    // TODO: document what this loop does
    // A: bit j of cmask[v] = V(v) calls V(j), from the first loop
    //   (only 16 bits: callees >= 16 aren't shown)
    for (j = 0; j < nvector && j < 16; j++)
      if (cmask[v] & (word)(1u << j))
        fprintf(sym_fp, " V%02x", j);
    fputc('\n', sym_fp);
  }

  fclose(sym_fp);
  sym_fp = 0;
}
