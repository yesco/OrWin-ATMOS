// pagez.c - C twin of pagez.pl: dictionary + pair compressor for 6502.
//
// Same algorithm, same output bytes as pagez.pl, for every flag:
// - default, --greedy, --squeeze, --swap, --reclaim
// - --sample=N[k|m]|all, --nonl
// - decodes when stdin starts with a pagez header
//
// The two stay in sync (parity): a change in one goes in the other
// in the same commit. Check with: ./pzparity FILE [flags]
//
// Build: cc -O2 -o pagez.x pagez.c -lm

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <math.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>

typedef unsigned char u8;

// Format: old (0x00 header) and --reclaim (0x01 header)
#define ESC      0xFF
#define RC_DICT  128
#define RC_CODES 0x40
#define RC_HDR   (1 + RC_DICT + 2 * RC_CODES)

static int CR_MAP = 30, NL_MAP = 31;
static int MAX_DICT = 127, MAX_BIGRAMS = 29, HDR_SIZE = 1 + 127 + 29 * 2;

// Search limits
#define MAXW     12   // longest dict word / match
#define POOL_MAX 800  // dict candidates kept
#define MOVES    8    // dict moves really tried per step
#define BI_CANDS 24   // pair candidates tried per slot
#define WIN      24   // longest pair string: two 12 char atoms
#define SLICES   32   // training sample slices
#define MAXBIS   130  // pair slots, room for 127 (-xbi)

// Flags
static int ignore_nl, greedy, squeeze, swap_on, reclaim;

// --remap / -xdict / -xbi format, header 0x02 X L, dict, table:
// - 0xFF ESC, 0x80..0xFE dict offsets 0..126
// - 0x01..X: dict offsets 128..127+X (offset 127 has no code)
// - X+1..L: table slot (code - X - 1), 2 bytes each
//   first byte 0: outputs the second byte (remapped literal)
//   else a pair of atoms
// - 0x00, L+1..0x7F: literal
// - chars of 0x01..L either keep a slot or get ESC'd
// Page sized by default: L = '@', 3 + (128 + X) + 2 * (L - X) B.
#define RM_DICT 128
static int remap, xd_search;
static int XD = 0, LIM = 0x40;

// Dict offset <-> token code: 0x80..0xFE, then 0x01..X past 127.
static int tok_code(int off) { return off < 127 ? 0x80 | off : off == 127 ? 0 : off - 127; }
static int tok_off(int c) { return c >= 0x80 ? c & 0x7F : c + 127; }
static int is_ext(int c) { return c >= 1 && c <= XD; }

// Emit byte of a pair: --remap pairs use ids X+1..L, else codes < 0x80.
static int is_pair(int e) { return remap ? (e > XD && e <= LIM) : (e && e < 0x80); }
static long sample_cap = 65536;
static volatile sig_atomic_t interrupted;

static void on_int(int sig) {
    (void)sig;
    interrupted = 1;
    fputs("\n[Caught ^C] Stopping search and emitting current best solution...\n", stderr);
}

static void *xalloc(size_t n) {
    void *p = calloc(1, n ? n : 1);
    if (!p) { fputs("out of memory\n", stderr); exit(1); }
    return p;
}

// Byte vector
typedef struct { u8 *a; long n, cap; } Bytes;

static void bput(Bytes *v, int b) {
    if (v->n == v->cap) {
        v->cap = v->cap ? v->cap * 2 : 4096;
        v->a = realloc(v->a, v->cap);
    }
    v->a[v->n++] = (u8)b;
}

// Byte string compare, like perl cmp under "use bytes"
static int bcmp2(const u8 *a, int la, const u8 *b, int lb) {
    int n = la < lb ? la : lb;
    int c = memcmp(a, b, n);
    return c ? c : (la > lb) - (la < lb);
}


// ---------------------------------------------------------------- map

// Map: byte string -> long.
// Keys point into memory that outlives the map (no copies).
typedef struct { const u8 *k; int len; long val; } Ent;
typedef struct { Ent *e; long cap, n; } Map;

static unsigned long hash(const u8 *k, int len) {
    unsigned long h = 2166136261u;
    while (len--) h = (h ^ *k++) * 16777619u;
    return h;
}

static void map_init(Map *m, long cap) {
    m->cap = cap;
    m->n = 0;
    m->e = xalloc(cap * sizeof(Ent));
}

static void map_free(Map *m) {
    free(m->e);
    m->e = 0;
    m->cap = m->n = 0;
}

static void map_clear(Map *m) {
    memset(m->e, 0, m->cap * sizeof(Ent));
    m->n = 0;
}

static Ent *map_slot(Map *m, const u8 *k, int len) {
    unsigned long i = hash(k, len) & (m->cap - 1);
    while (m->e[i].k && !(m->e[i].len == len && !memcmp(m->e[i].k, k, len)))
        i = (i + 1) & (m->cap - 1);
    return &m->e[i];
}

static Ent *map_get(Map *m, const u8 *k, int len) {
    Ent *e;
    if (!m->cap) return 0;
    e = map_slot(m, k, len);
    return e->k ? e : 0;
}

static Ent *map_put(Map *m, const u8 *k, int len) {
    Ent *e;
    if ((m->n + 1) * 2 > m->cap) {
        Map g;
        long i;
        map_init(&g, m->cap * 2);
        for (i = 0; i < m->cap; i++)
            if (m->e[i].k) {
                *map_slot(&g, m->e[i].k, m->e[i].len) = m->e[i];
                g.n++;
            }
        map_free(m);
        *m = g;
    }
    e = map_slot(m, k, len);
    if (!e->k) {
        e->k = k;
        e->len = len;
        e->val = 0;
        m->n++;
    }
    return e;
}


// ---------------------------------------------------------------- helpers

static int utf8_seq_len(int b) {
    if (b < 0x80) return 1;
    if ((b & 0xE0) == 0xC0) return 2;
    if ((b & 0xF0) == 0xE0) return 3;
    if ((b & 0xF8) == 0xF0) return 4;
    return 1;
}

// Expand one atom: literal < 0x80 or dict offset 0x80..0xFE.
static void expand_atom(int b, const u8 *dict, int ndict, Bytes *out) {
    int off, fb, nb, ch;
    if (b == CR_MAP) { bput(out, 13); return; }
    if (b == NL_MAP) { bput(out, 10); return; }
    if (b < 0x80 && !is_ext(b)) { bput(out, b); return; }

    off = tok_off(b);
    fb = dict[off] & 0x7F;
    bput(out, fb == CR_MAP ? 13 : fb == NL_MAP ? 10 : fb);
    for (off++; off < ndict; off++) {
        nb = dict[off];
        ch = nb & 0x7F;
        bput(out, ch == CR_MAP ? 13 : ch == NL_MAP ? 10 : ch);
        if (nb >= 0x80) break;
    }
}

// C string style printable form, into out (big enough: 4 * n + 1).
static char *fmt_c(const u8 *b, int n, char *out) {
    char *o = out;
    int k = 0, slen;
    while (k < n) {
        int c = b[k];
        if (c == 10)      { *o++ = '\\'; *o++ = 'n'; k++; }
        else if (c == 13) { *o++ = '\\'; *o++ = 'r'; k++; }
        else if (c == 9)  { *o++ = '\\'; *o++ = 't'; k++; }
        else if (c == 34) { *o++ = '\\'; *o++ = '"'; k++; }
        else if (c == 92) { *o++ = '\\'; *o++ = '\\'; k++; }
        else if (c >= 32 && c <= 126) { *o++ = (char)c; k++; }
        else if (c >= 0xC0) {
            slen = utf8_seq_len(c);
            if (k + slen > n) slen = n - k;
            memcpy(o, b + k, slen);
            o += slen;
            k += slen;
        } else {
            o += sprintf(o, "\\x%02x", c);
            k++;
        }
    }
    *o = 0;
    return out;
}


// ---------------------------------------------------------------- decode

// Fast decode: every code's expansion is made once, then each code is
// one table lookup and a blind 16 byte copy (*BLAM*), a slow path for
// the rare longer one (entries are <= 7 bytes in practice); the output
// pointer moves on by the real length.
#define CHUNK 8
#define FAST 16           // flat table entry: one 16 B copy per code
#define OUTBUF (1 << 20)  // decode buffer, flushed when full

static void decode(const u8 *in, long n) {
    Bytes ex = {0};
    const u8 *dict, *tab, *enc;
    u8 *xs[256], *out, *o;
    int xl[256], nd, nt, fmt = in[0], b, maxl = 1, h = 1;
    long idx = 0, ne;

    // Header: 0x00 old, 0x01 --reclaim, 0x02 X L --remap
    if (fmt == 0x02) {
        CR_MAP = NL_MAP = -1;
        XD = in[1];
        LIM = in[2];
        h = 3;
        nd = RM_DICT + XD;
        nt = 2 * (LIM - XD);
    } else if (fmt == 0x01) {
        CR_MAP = NL_MAP = -1;
        nd = RC_DICT;
        nt = 2 * RC_CODES;
    } else {
        nd = MAX_DICT;
        nt = 2 * MAX_BIGRAMS;
    }
    dict = in + h;
    tab = in + h + nd;
    enc = in + h + nd + nt;
    ne = n - (h + nd + nt);

    // Expansion of every code, padded to whole chunks
    for (b = 0; b < 256; b++) {
        const u8 *e = 0;
        ex.n = 0;
        if (fmt == 0x02 && b > XD && b <= LIM) e = tab + (b - XD - 1) * 2;
        else if (fmt == 0x01 && b >= 1 && b <= RC_CODES && tab[(b - 1) * 2]) e = tab + (b - 1) * 2;
        else if (fmt == 0x00 && b >= 1 && b <= MAX_BIGRAMS) e = tab + (b - 1) * 2;

        if (b == ESC) bput(&ex, 0);
        else if (e && fmt == 0x02 && !e[0]) bput(&ex, e[1]);
        else if (e) {
            expand_atom(e[0], dict, nd, &ex);
            expand_atom(e[1], dict, nd, &ex);
        } else {
            expand_atom(b, dict, nd, &ex);
        }
        xl[b] = (int)ex.n;
        xs[b] = xalloc((ex.n / CHUNK + 1) * CHUNK);
        memcpy(xs[b], ex.a, ex.n);
        if (xl[b] > maxl) maxl = xl[b];
    }

    // Flat table: every expansion padded to FAST bytes, so a code is
    // one unconditional FAST byte copy; longer ones take the slow path.
    {
        static u8 fast[256][FAST];
        long total = 0;
        for (b = 0; b < 256; b++) memcpy(fast[b], xs[b], xl[b] < FAST ? xl[b] : FAST);

        // Decode into a buffer, flushed when nearly full
        out = o = xalloc(OUTBUF + maxl + 2 * FAST);
        while (idx < ne) {
            int c = enc[idx++];
            if (c == ESC) {
                int lead = idx < ne ? enc[idx] : 0, k;
                idx++;
                *o++ = (u8)lead;
                for (k = 1; k < utf8_seq_len(lead); k++) {
                    if (idx < ne) *o++ = enc[idx];
                    idx++;
                }
            } else {
                int l = xl[c];
                memcpy(o, fast[c], FAST);
                if (l > FAST) memcpy(o, xs[c], l);
                o += l;
            }
            if (o - out >= OUTBUF) {
                fwrite(out, 1, o - out, stdout);
                total += o - out;
                o = out;
            }
        }
        fwrite(out, 1, o - out, stdout);
        total += o - out;
        o = out + total;  // for the size report below
        out = o - total;
    }
    fprintf(stderr, "Decoded %ld B -> %ld B\n", n, (long)(o - out));
}


// ---------------------------------------------------------------- state

// Input
static u8 *raw;
static long rawn;

// Prepared input: one entry per char or ESC run.
// - prep[p] >= 0: char (CR/NL mapped unless --reclaim)
// - prep[p] < 0: ESC run -prep[p]-1
// - seg[p]: the same as bytes, 0xFF for ESC runs
static int *prep;
static u8 *seg;
static long plen;
static long *esc_at;
static int *esc_len;
static long nesc;

// Training sample
static u8 *train;
static long tlen;
static double scale_factor;

// Dictionary
typedef struct { u8 s[MAXW]; int len; } Word;

static Word chosen[256];
static int nchosen;
static u8 dict[256];
static int ndict;
static int wstart[256];
static u8 tokstr[256][32];
static int toklen[256];
static Map tokmap;           // string -> 0x80 | start
static u8 *str_for_tok[256]; // final token strings, for atoms
static int len_for_tok[256];

static int tok_of(const u8 *s, int len) {
    Ent *e = map_get(&tokmap, s, len);
    return e ? (int)e->val : 0;
}

// Pack words into dict: last byte of each word has hibit; a word
// starting with the previous word's last char shares that byte.
static void pack_words(const Word *w, int n) {
    int i, p, ws;
    ndict = 0;
    for (i = 0; i < 256; i++) wstart[i] = -1;

    for (i = 0; i < n; i++) {
        if (ndict && (dict[ndict - 1] & 0x7F) == w[i].s[0]) {
            ws = ndict - 1;
            dict[ndict - 1] |= 0x80;
            memcpy(dict + ndict, w[i].s + 1, w[i].len - 1);
            ndict += w[i].len - 1;
        } else {
            if (ndict) dict[ndict - 1] |= 0x80;
            ws = ndict;
            dict[ndict++] = w[i].s[0] | 0x80;
            memcpy(dict + ndict, w[i].s + 1, w[i].len - 1);
            ndict += w[i].len - 1;
        }
        dict[ndict - 1] |= 0x80;
        for (p = ws; p < ndict; p++)
            if (wstart[p] < 0) wstart[p] = ws;
    }
}

// Token lookup: string from every start up to the next hibit byte;
// the first start wins.
static void rebuild_lookup(void) {
    int start, p, len;
    map_clear(&tokmap);
    for (start = 0; start < ndict; start++) {
        len = 0;
        tokstr[start][len++] = dict[start] & 0x7F;
        for (p = start + 1; p < ndict && len < 32; p++) {
            tokstr[start][len++] = dict[p] & 0x7F;
            if (dict[p] >= 0x80) break;
        }
        toklen[start] = len;
        if (len >= 2 && tok_code(start) && !map_get(&tokmap, tokstr[start], len))
            map_put(&tokmap, tokstr[start], len)->val = tok_code(start); // offset 127: no code
    }
}


// ---------------------------------------------------------------- prepare

static void prepare(void) {
    long i = 0;
    prep = xalloc((rawn + 1) * sizeof(int));
    seg = xalloc(rawn + 1);
    esc_at = xalloc((rawn + 1) * sizeof(long));
    esc_len = xalloc((rawn + 1) * sizeof(int));

    while (i < rawn) {
        int b = raw[i];
        if (!reclaim && !remap && b == 13) {
            prep[plen] = CR_MAP;
            seg[plen++] = (u8)CR_MAP;
            i++;
        } else if (!reclaim && !remap && b == 10) {
            prep[plen] = NL_MAP;
            seg[plen++] = (u8)NL_MAP;
            i++;
        } else if (b >= 0x80 || (!reclaim && !remap && b <= NL_MAP)) {
            int slen = utf8_seq_len(b);
            if (i + slen > rawn) slen = (int)(rawn - i);
            esc_at[nesc] = i;
            esc_len[nesc] = slen;
            prep[plen] = (int)(-nesc - 1);
            nesc++;
            seg[plen++] = 0xFF;
            i += slen;
        } else {
            prep[plen] = b;
            seg[plen++] = (u8)b;
            i++;
        }
    }
}

// Sample: whole input, or SLICES slices spread over it.
static void make_sample(void) {
    long slice_sz, step, k, take;
    if (!sample_cap || plen <= sample_cap) {
        train = seg;
        tlen = plen;
        return;
    }
    slice_sz = sample_cap / SLICES;
    if (!slice_sz) slice_sz = 1024;
    step = plen / SLICES;
    train = xalloc(SLICES * (slice_sz + 1));
    tlen = 0;
    for (k = 0; k < SLICES; k++) {
        if (k > 0) train[tlen++] = 0xFF;
        take = slice_sz;
        if (k * step + take > plen) take = plen - k * step;
        if (take > 0) {
            memcpy(train + tlen, seg + k * step, take);
            tlen += take;
        }
    }
}


// ---------------------------------------------------------------- training

static Map rawf;  // substring counts (>= 3), keys in train
static const u8 *pool_s[POOL_MAX];
static int pool_l[POOL_MAX];
static long pool_f[POOL_MAX];
static int npool;
static Map poolmap;  // string -> pool index

static long raw_freq(const u8 *s, int len) {
    Ent *e = map_get(&rawf, s, len);
    return e ? e->val : 0;
}

// Substring counts, one length at a time: a string of length L is
// only counted when its L-1 prefix and suffix occur >= 3 times.
static void count_substrings(void) {
    Map prev = {0}, cnt, keep;
    int L;
    long pos, i;
    map_init(&rawf, 1 << 16);
    for (L = 2; L <= MAXW; L++) {
        map_init(&cnt, 1 << 16);
        for (pos = 0; pos + L <= tlen; pos++) {
            const u8 *s = train + pos;
            if (memchr(s, 0xFF, L)) continue;
            if (L > 2 && !(map_get(&prev, s, L - 1) && map_get(&prev, s + 1, L - 1))) continue;
            map_put(&cnt, s, L)->val++;
        }
        map_init(&keep, 1 << 12);
        for (i = 0; i < cnt.cap; i++)
            if (cnt.e[i].k && cnt.e[i].val >= 3)
                map_put(&keep, cnt.e[i].k, cnt.e[i].len)->val = cnt.e[i].val;
        map_free(&cnt);
        if (!keep.n) { map_free(&keep); break; }
        for (i = 0; i < keep.cap; i++)
            if (keep.e[i].k)
                map_put(&rawf, keep.e[i].k, keep.e[i].len)->val = keep.e[i].val;
        if (prev.cap) map_free(&prev);
        prev = keep;
    }
    if (prev.cap) map_free(&prev);
}

static int cmp_pool(const void *x, const void *y) {
    const Ent *a = *(const Ent * const *)x, *b = *(const Ent * const *)y;
    long sa = (a->len - 1) * a->val, sb = (b->len - 1) * b->val;
    if (sa != sb) return sa > sb ? -1 : 1;
    return bcmp2(a->k, a->len, b->k, b->len);
}

static void make_pool(void) {
    Ent **all = xalloc((rawf.n + 1) * sizeof(Ent *));
    long i, n = 0;
    for (i = 0; i < rawf.cap; i++)
        if (rawf.e[i].k) all[n++] = &rawf.e[i];
    qsort(all, n, sizeof(Ent *), cmp_pool);
    npool = n > POOL_MAX ? POOL_MAX : (int)n;
    map_init(&poolmap, 4096);
    for (i = 0; i < npool; i++) {
        pool_s[i] = all[i]->k;
        pool_l[i] = all[i]->len;
        pool_f[i] = all[i]->val;
        map_put(&poolmap, pool_s[i], pool_l[i])->val = i;
    }
    free(all);
}

// Greedy longest-match over the sample: bytes saved, covered mask.
static long eval_sample_savings(u8 *mask) {
    long cov = 0, tok = 0, p = 0;
    memset(mask, 0, tlen);
    while (p < tlen) {
        int hlen = 0, L, max_t;
        if (train[p] == 0xFF) { p++; continue; }
        max_t = tlen - p < MAXW ? (int)(tlen - p) : MAXW;
        for (L = max_t; L >= 2; L--)
            if (map_get(&tokmap, train + p, L)) { hlen = L; break; }
        if (hlen >= 2) {
            memset(mask + p, 1, hlen);
            cov += hlen;
            tok++;
            p += hlen;
        } else {
            p++;
        }
    }
    return cov - tok;
}

typedef struct {
    long gain;
    int cand;
    int upg;
    int ntrial;
    Word trial[256];
} Move;

static int cmp_move(const void *x, const void *y) {
    const Move *a = x, *b = y;
    if (a->gain != b->gain) return a->gain > b->gain ? -1 : 1;
    return bcmp2(pool_s[a->cand], pool_l[a->cand], pool_s[b->cand], pool_l[b->cand]);
}

static int contains(const u8 *h, int hl, const u8 *n, int nl) {
    int i;
    for (i = 0; i + nl <= hl; i++)
        if (!memcmp(h + i, n, nl)) return 1;
    return 0;
}

static void train_dict(void) {
    u8 *covered = xalloc(tlen + 1), *mask = xalloc(tlen + 1), *best_mask = xalloc(tlen + 1);
    long *ufreq = xalloc(POOL_MAX * sizeof(long));
    Move *moves = xalloc(POOL_MAX * sizeof(Move));
    long cum_saved_est = 0;
    int step = 0;
    char buf[512];

    fprintf(stderr, "Training on %ld B sample (full: %ld B)... Press ^C anytime to finish early.\n",
        tlen, rawn);

    while (!interrupted && ndict < MAX_DICT) {
        long pos, cur_sample_sav, best_delta = 0, est_tot, step_sav;
        int c, i, nmoves = 0, best = -1;

        // Uncovered counts of pool candidates
        memset(ufreq, 0, POOL_MAX * sizeof(long));
        for (pos = 0; pos < tlen; pos++) {
            int L;
            if (train[pos] == 0xFF || covered[pos]) continue;
            for (L = 2; L <= MAXW; L++) {
                Ent *e;
                if (pos + L > tlen) break;
                if (train[pos + L - 1] == 0xFF) break;
                if (covered[pos + L - 1]) break;
                e = map_get(&poolmap, train + pos, L);
                if (e) ufreq[e->val]++;
            }
        }

        // Score every candidate: add, or upgrade words it contains
        for (c = 0; c < npool; c++) {
            const u8 *cs = pool_s[c];
            int cl = pool_l[c], subs[256], nsubs = 0, allsp = 1;
            long u_hits, trial_bytes = 0, d_bytes, old_sav = 0, h_gain;
            int prev_last = -1, first_sub;
            Move *m = &moves[nmoves];

            if (map_get(&tokmap, cs, cl)) continue;
            for (i = 0; i < nchosen; i++)
                if (contains(cs, cl, chosen[i].s, chosen[i].len)) subs[nsubs++] = i;
            for (i = 0; i < cl; i++)
                if (cs[i] != ' ') allsp = 0;
            if (nsubs && allsp) continue;

            u_hits = ufreq[c];
            if (!nsubs && u_hits < 3) continue;

            m->ntrial = 0;
            if (nsubs) {
                int s = 0;
                first_sub = subs[0];
                for (i = 0; i < nchosen; i++) {
                    if (i == first_sub) {
                        memcpy(m->trial[m->ntrial].s, cs, cl);
                        m->trial[m->ntrial++].len = cl;
                    } else {
                        int dropped = 0;
                        for (s = 0; s < nsubs; s++)
                            if (subs[s] == i) dropped = 1;
                        if (!dropped) m->trial[m->ntrial++] = chosen[i];
                    }
                }
            } else {
                for (i = 0; i < nchosen; i++) m->trial[m->ntrial++] = chosen[i];
                memcpy(m->trial[m->ntrial].s, cs, cl);
                m->trial[m->ntrial++].len = cl;
            }

            for (i = 0; i < m->ntrial; i++) {
                int ov = (prev_last >= 0 && prev_last == m->trial[i].s[0]) ? 1 : 0;
                trial_bytes += m->trial[i].len - ov;
                prev_last = m->trial[i].s[m->trial[i].len - 1];
            }
            if (trial_bytes > MAX_DICT) continue;

            d_bytes = trial_bytes - ndict;
            for (i = 0; i < nsubs; i++)
                old_sav += (chosen[subs[i]].len - 1) * raw_freq(chosen[subs[i]].s, chosen[subs[i]].len);
            h_gain = nsubs
                ? (cl - 1) * raw_freq(cs, cl) - old_sav - (d_bytes > 0 ? d_bytes : 1)
                : (cl - 1) * u_hits - d_bytes;

            if (h_gain > 2) {
                m->gain = h_gain;
                m->cand = c;
                m->upg = nsubs ? 1 : 0;
                nmoves++;
            }
        }

        // Try the best few for real on the sample
        qsort(moves, nmoves, sizeof(Move), cmp_move);
        if (nmoves > MOVES) nmoves = MOVES;
        cur_sample_sav = (long)(cum_saved_est / scale_factor);
        for (i = 0; i < nmoves; i++) {
            long delta;
            pack_words(moves[i].trial, moves[i].ntrial);
            rebuild_lookup();
            delta = eval_sample_savings(mask) - cur_sample_sav;
            if (delta > best_delta) {
                u8 *t = best_mask;
                best_delta = delta;
                best = i;
                best_mask = mask;
                mask = t;
            }
        }

        if (best < 0) {
            pack_words(chosen, nchosen);
            rebuild_lookup();
            break;
        }

        // Take it
        nchosen = moves[best].ntrial;
        memcpy(chosen, moves[best].trial, nchosen * sizeof(Word));
        pack_words(chosen, nchosen);
        rebuild_lookup();
        memcpy(covered, best_mask, tlen);

        step++;
        est_tot = (long)((cur_sample_sav + best_delta) * scale_factor);
        step_sav = est_tot - cum_saved_est;
        cum_saved_est = est_tot;

        fprintf(stderr, "[%2d] dict=%3d/127B  +%6ldB (tot=%7ldB)  est=%5.1f%%  %s \"%s\"\n",
            step, ndict, step_sav, cum_saved_est,
            100.0 * (rawn - cum_saved_est + HDR_SIZE) / (rawn ? rawn : 1),
            moves[best].upg ? "UPG" : "ADD",
            fmt_c(pool_s[moves[best].cand], pool_l[moves[best].cand], buf));
    }
    free(covered);
    free(mask);
    free(best_mask);
    free(ufreq);
    free(moves);
}


// ---------------------------------------------------------------- pairs

// Pair = two atoms (literal < 0x80 or dict token), its text, its code.
typedef struct { int a, b; } Pk;
typedef struct { u8 s[2 * 32]; int len; int code; } Bi;

static Pk top[MAXBIS];
static int top_codes[MAXBIS];
static int ntop;

static int atom_str(int t, u8 *out) {
    if (t < 0x80 && !is_ext(t)) { out[0] = (u8)t; return 1; }
    memcpy(out, str_for_tok[tok_off(t)], len_for_tok[tok_off(t)]);
    return len_for_tok[tok_off(t)];
}

static Bi make_bi(Pk pk, int code) {
    Bi bi;
    bi.len = atom_str(pk.a, bi.s);
    bi.len += atom_str(pk.b, bi.s + bi.len);
    bi.code = code;
    return bi;
}

// Pair counts and their "a,b" names: perl sorts ties by that string.
static long pf[256][256];

static int cmp_pk_str(Pk x, Pk y) {
    char a[16], b[16];
    sprintf(a, "%d,%d", x.a, x.b);
    sprintf(b, "%d,%d", y.a, y.b);
    return strcmp(a, b);
}

static int cmp_pk_freq(const void *x, const void *y) {
    const Pk *a = x, *b = y;
    long fa = pf[a->a][a->b], fb = pf[b->a][b->b];
    if (fa != fb) return fa > fb ? -1 : 1;
    return cmp_pk_str(*a, *b);
}

// Top n pairs by count (>= 4), not taken; returns how many.
static int top_pairs(Pk *out, int n, const Pk *taken, int ntaken) {
    static Pk all[65536];
    int a, b, k, i, nall = 0;
    for (a = 0; a < 256; a++)
        for (b = 0; b < 256; b++) {
            int t = 0;
            if (pf[a][b] < 4) continue;
            for (i = 0; i < ntaken; i++)
                if (taken[i].a == a && taken[i].b == b) t = 1;
            if (t) continue;
            all[nall].a = a;
            all[nall++].b = b;
        }
    qsort(all, nall, sizeof(Pk), cmp_pk_freq);
    k = nall < n ? nall : n;
    memcpy(out, all, k * sizeof(Pk));
    return k;
}


// ---------------------------------------------------------------- squeeze

// --squeeze: DP-aware pair pick on the whole file.
// - candidates: top BI_CANDS adjacent atom pairs of the current parse
// - incremental trials: from every match of a changed pair string the
//   DP is redone backwards until the cost diff is the same for WIN
//   positions; beyond that every cost is just shifted by that diff
// - parse: sq_cost, sq_step, sq_emit (0 literal/ESC, code, dict token)
static int *sq_cost;
static u8 *sq_step, *sq_emit;
static unsigned short *dmask;
static int sq_lit[256];

// --remap codes and table
static int rm_code_of_char[256], rm_char_at[256], rm_fin[256];
static u8 rm_tab[256];

// Trial scratch, valid where ncgen[p] == gen
static int *ncv;
static unsigned *ncgen, gen;
static u8 *nsv, *nev;

// Pairs grouped by first char, in list order
static int bf_n[256], bf_i[256][MAXBIS];
static const Bi *bf_bis;

static void by_first(const Bi *bis, int n) {
    int i;
    memset(bf_n, 0, sizeof bf_n);
    bf_bis = bis;
    for (i = 0; i < n; i++) {
        int c = bis[i].s[0];
        bf_i[c][bf_n[c]++] = i;
    }
}

#define COST_AT(x) (use_nc && ncgen[x] == gen ? ncv[x] : sq_cost[x] - d)

// Best choice at p: returns cost, sets length and emit byte.
static int sq_eval(long p, int use_nc, int d, int *bl, int *be) {
    int ch = seg[p], best, L, m, i;
    best = sq_lit[ch] + COST_AT(p + 1);
    *bl = 1;
    *be = 0;
    if (ch == 0xFF) return best;

    m = dmask[p];
    for (L = 2; m >> L; L++) {
        int c;
        if (!((m >> L) & 1)) continue;
        c = 1 + COST_AT(p + L);
        if (c <= best) {
            best = c;
            *bl = L;
            *be = tok_of(seg + p, L);
        }
    }
    for (i = 0; i < bf_n[ch]; i++) {
        const Bi *bi = &bf_bis[bf_i[ch][i]];
        int c;
        if (p + bi->len > plen || memcmp(seg + p, bi->s, bi->len)) continue;
        c = 1 + COST_AT(p + bi->len);
        if (c < best || (c == best && bi->len > *bl)) {
            best = c;
            *bl = bi->len;
            *be = bi->code;
        }
    }
    return best;
}

// Match positions of up to 2 strings, descending, unique.
static long *mt;
static long nmt;

static int cmp_desc(const void *x, const void *y) {
    long a = *(const long *)x, b = *(const long *)y;
    return (a < b) - (a > b);
}

static void sq_matches(const u8 *s1, int l1, const u8 *s2, int l2) {
    static long cap;
    const u8 *ss[2];
    int ls[2], k;
    long i, j, n;
    ss[0] = s1; ls[0] = l1;
    ss[1] = s2; ls[1] = l2;
    nmt = 0;
    for (k = 0; k < 2; k++) {
        if (!ss[k]) continue;
        for (i = 0; i + ls[k] <= plen; i++) {
            const u8 *f = memchr(seg + i, ss[k][0], plen - i);
            if (!f) break;
            i = f - seg;
            if (i + ls[k] > plen) break;
            if (memcmp(seg + i, ss[k], ls[k])) continue;
            if (nmt == cap) {
                cap = cap ? cap * 2 : 4096;
                mt = realloc(mt, cap * sizeof(long));
            }
            mt[nmt++] = i;
        }
    }
    qsort(mt, nmt, sizeof(long), cmp_desc);
    for (i = j = 0, n = nmt; i < n; i++)
        if (!j || mt[j - 1] != mt[i]) mt[j++] = mt[i];
    nmt = j;
}

// Incremental trial of pair list bis at the match positions mt.
static long sq_trial(const Bi *bis, int n) {
    long low = plen, q, p = 0;
    int d = 0, k;
    by_first(bis, n);
    gen++;
    for (k = 0; k < nmt; k++) {
        int run = 0, last = 0, has = 0;
        q = mt[k];
        if (q >= low) continue;
        for (p = q; p >= 0; p--) {
            int bl, be, c = sq_eval(p, 1, d, &bl, &be), diff;
            ncv[p] = c;
            ncgen[p] = gen;
            nsv[p] = (u8)bl;
            nev[p] = (u8)be;
            diff = sq_cost[p] - c;
            if (has && diff == last) run++;
            else { run = 1; last = diff; has = 1; }
            if (run >= WIN) break;
        }
        low = p;
        d = last;
    }
    return ncgen[0] == gen ? sq_cost[0] - ncv[0] : d;
}

static void sq_apply(const Bi *bis, int n) {
    long p;
    int d = 0;
    sq_trial(bis, n);
    for (p = plen - 1; p >= 0; p--) {
        if (ncgen[p] == gen) {
            d = sq_cost[p] - ncv[p];
            sq_cost[p] = ncv[p];
            sq_step[p] = nsv[p];
            sq_emit[p] = nev[p];
        } else if (d) {
            sq_cost[p] -= d;
        }
    }
}

// Count adjacent atom pairs of the current parse into pf.
static void sq_count(void) {
    long p;
    int prev = -1;
    memset(pf, 0, sizeof pf);
    for (p = 0; p < plen; p += sq_step[p]) {
        int e = sq_emit[p], ch = seg[p];
        int a = (ch == 0xFF || is_pair(e)) ? -1 : e ? e : is_ext(ch) ? -1 : ch;
        if (prev >= 0 && a >= 0) pf[prev][a]++;
        prev = a;
    }
}

static void squeeze_pairs(void) {
    time_t t0 = time(0);
    static Bi bis[MAXBIS], trial[MAXBIS];
    static Pk pks[MAXBIS], cands[BI_CANDS];
    int nb = 0, ncand, i, k;
    long p;
    char b1[256], b2[256];

    // Dict matches per position, as bits 2..12
    dmask = xalloc((plen + 1) * sizeof(unsigned short));
    for (p = 0; p < plen; p++) {
        int L, max_t, m = 0;
        if (prep[p] < 0) continue;
        max_t = plen - p < MAXW ? (int)(plen - p) : MAXW;
        for (L = 2; L <= max_t; L++) {
            if (prep[p + L - 1] < 0) break;
            if (map_get(&tokmap, seg + p, L)) m |= 1 << L;
        }
        dmask[p] = (unsigned short)m;
    }

    // Parse with no pairs
    sq_cost = xalloc((plen + 1) * sizeof(int));
    sq_step = xalloc(plen + 1);
    sq_emit = xalloc(plen + 1);
    ncv = xalloc((plen + 1) * sizeof(int));
    ncgen = xalloc((plen + 1) * sizeof(unsigned));
    nsv = xalloc(plen + 1);
    nev = xalloc(plen + 1);
    by_first(bis, 0);
    for (p = plen - 1; p >= 0; p--) {
        int bl, be, d = 0;
        sq_cost[p] = sq_eval(p, 0, d, &bl, &be);
        sq_step[p] = (u8)bl;
        sq_emit[p] = (u8)be;
    }
    fprintf(stderr, "Bigrams: --squeeze on whole file, no bigrams %d B (%lds)\n",
        sq_cost[0], (long)(time(0) - t0));

    // --reclaim: codes 0x01..'@', least frequent first. Trial = ESC
    // every use of the code + best pair in its slot; stop when that
    // saves nothing.
    if (reclaim) {
        long cnt[256] = {0};
        int order[RC_CODES], j;
        for (p = 0; p < rawn; p++) cnt[raw[p]]++;
        for (i = 0; i < RC_CODES; i++) order[i] = i + 1;
        for (i = 1; i < RC_CODES; i++)
            for (j = i; j > 0 && (cnt[order[j - 1]] > cnt[order[j]]
                    || (cnt[order[j - 1]] == cnt[order[j]] && order[j - 1] > order[j])); j--) {
                int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t;
            }

        for (j = 0; j < RC_CODES; j++) {
            int code = order[j], best = -1;
            long best_g = 0;
            u8 cc = (u8)code;
            Bi bb;
            if (interrupted) break;
            sq_count();
            ncand = top_pairs(cands, BI_CANDS, pks, nb);
            sq_lit[code] = 2;
            for (k = 0; k < ncand; k++) {
                long g;
                if (cands[k].a == 0) continue;  // first byte 0 = literal
                memcpy(trial, bis, nb * sizeof(Bi));
                trial[nb] = make_bi(cands[k], code);
                sq_matches(trial[nb].s, trial[nb].len, &cc, 1);
                g = sq_trial(trial, nb + 1);
                if (g > best_g) { best_g = g; best = k; }
            }
            if (best < 0) {
                sq_lit[code] = 1;
                fprintf(stderr, "[code %02X] count %ld: no pair saves, stop (%lds)\n",
                    code, cnt[code], (long)(time(0) - t0));
                break;
            }
            bb = make_bi(cands[best], code);
            bis[nb] = bb;
            pks[nb++] = cands[best];
            sq_matches(bb.s, bb.len, &cc, 1);
            sq_apply(bis, nb);
            fprintf(stderr, "[code %02X %-4s] count %6ld -%6ldB (total %7dB) \"%s\" (%lds)\n",
                code, fmt_c(&cc, 1, b1), cnt[code], best_g, sq_cost[0],
                fmt_c(bb.s, bb.len, b2), (long)(time(0) - t0));
        }
    }

    // --remap: the chars of 0x01..L that occur each need a slot (any
    // slot: remapped), or get ESC'd. Pairs take the free slots. Then,
    // rarest char first: ESC it + best pair in its slot, while that
    // saves bytes. Pairs get ids X+1.. now, their codes at the end.
    if (remap) {
        long cnt[256] = {0};
        int kept[256], nkept = 0, kh = 0, nfree, id = XD + 1, j, ch;
        int used[256] = {0}, next = XD + 1;

        for (p = 0; p < rawn; p++) cnt[raw[p]]++;
        for (ch = 1; ch <= LIM; ch++)
            if (cnt[ch]) kept[nkept++] = ch;
        for (i = 1; i < nkept; i++)
            for (j = i; j > 0 && (cnt[kept[j - 1]] > cnt[kept[j]]
                    || (cnt[kept[j - 1]] == cnt[kept[j]] && kept[j - 1] > kept[j])); j--) {
                int tt = kept[j]; kept[j] = kept[j - 1]; kept[j - 1] = tt;
            }
        nfree = (LIM - XD) - nkept;

        // Too many chars for the slots: ESC the rarest
        while (nfree < 0) {
            u8 cc;
            ch = kept[kh++];
            cc = (u8)ch;
            sq_lit[ch] = 2;
            sq_matches(&cc, 1, 0, 0);
            sq_apply(bis, nb);
            nfree++;
            fprintf(stderr, "[esc  %02X %-4s] count %6ld (total %7dB) no slot\n",
                ch, fmt_c(&cc, 1, b1), cnt[ch], sq_cost[0]);
        }

        // Pairs: a free slot, else the rarest char's slot
        while (!interrupted) {
            int best = -1, give = -1;
            long best_g = 0;
            u8 cc = 0;
            Bi bb;
            char what[64];
            if (nfree <= 0) {
                if (kh >= nkept) break;
                give = kept[kh];
                cc = (u8)give;
            }
            sq_count();
            ncand = top_pairs(cands, BI_CANDS, pks, nb);
            if (give >= 0) sq_lit[give] = 2;
            for (k = 0; k < ncand; k++) {
                long g;
                if (cands[k].a == 0) continue;  // first byte 0 = literal
                memcpy(trial, bis, nb * sizeof(Bi));
                trial[nb] = make_bi(cands[k], id);
                sq_matches(trial[nb].s, trial[nb].len, give >= 0 ? &cc : 0, 1);
                g = sq_trial(trial, nb + 1);
                if (g > best_g) { best_g = g; best = k; }
            }
            if (give >= 0) sprintf(what, "char %02X count %ld", give, cnt[give]);
            else strcpy(what, "free slot");
            if (best < 0) {
                if (give >= 0) sq_lit[give] = 1;
                fprintf(stderr, "[pair %02X] %s: no pair saves, stop (%lds)\n", id, what, (long)(time(0) - t0));
                break;
            }
            bb = make_bi(cands[best], id);
            bis[nb] = bb;
            pks[nb++] = cands[best];
            sq_matches(bb.s, bb.len, give >= 0 ? &cc : 0, 1);
            sq_apply(bis, nb);
            if (give >= 0) sprintf(what, "esc %02X x%ld", give, cnt[give]);
            fprintf(stderr, "[pair %02X] %-16s -%6ldB (total %7dB) \"%s\" (%lds)\n", id, what,
                best_g, sq_cost[0], fmt_c(bb.s, bb.len, b1), (long)(time(0) - t0));
            if (give >= 0) kh++;
            else nfree--;
            id++;
        }

        // Codes: kept chars keep their own code when it is a slot, the
        // others (in 0x01..X) and then the pairs take free codes in order.
        for (i = 0; i < 256; i++) rm_code_of_char[i] = rm_char_at[i] = -1;
        for (ch = XD + 1; ch <= LIM; ch++)
            for (i = kh; i < nkept; i++)
                if (kept[i] == ch) { rm_code_of_char[ch] = ch; used[ch] = 1; }
        for (ch = 1; ch <= XD; ch++)
            for (i = kh; i < nkept; i++)
                if (kept[i] == ch) {
                    while (used[next]) next++;
                    used[next] = 1;
                    rm_code_of_char[ch] = next;
                }
        for (i = 0; i < nb; i++) {
            while (used[next]) next++;
            used[next] = 1;
            rm_fin[bis[i].code] = next;
        }
        for (i = 0; i < nb; i++) bis[i].code = rm_fin[bis[i].code];
        for (ch = XD + 1; ch <= LIM; ch++) {
            rm_tab[(ch - XD - 1) * 2] = 0;
            rm_tab[(ch - XD - 1) * 2 + 1] = (u8)ch;  // unused: the code itself
        }
        for (ch = 0; ch < 256; ch++)
            if (rm_code_of_char[ch] >= 0) {
                rm_tab[(rm_code_of_char[ch] - XD - 1) * 2 + 1] = (u8)ch;
                rm_char_at[rm_code_of_char[ch]] = ch;
            }
        for (i = 0; i < nb; i++) {
            rm_tab[(bis[i].code - XD - 1) * 2] = (u8)pks[i].a;
            rm_tab[(bis[i].code - XD - 1) * 2 + 1] = (u8)pks[i].b;
        }
    }

    // Plain --squeeze: slots 1..29
    for (i = 1; !reclaim && !remap && i <= MAX_BIGRAMS; i++) {
        int best = -1;
        long best_g = 0, cnt_best;
        Bi bb;
        if (interrupted) break;
        sq_count();
        ncand = top_pairs(cands, BI_CANDS, pks, nb);
        for (k = 0; k < ncand; k++) {
            long g;
            memcpy(trial, bis, nb * sizeof(Bi));
            trial[nb] = make_bi(cands[k], i);
            sq_matches(trial[nb].s, trial[nb].len, 0, 0);
            g = sq_trial(trial, nb + 1);
            if (g > best_g) { best_g = g; best = k; }
        }
        if (best < 0) break;
        cnt_best = pf[cands[best].a][cands[best].b];
        bb = make_bi(cands[best], i);
        bis[nb] = bb;
        pks[nb++] = cands[best];
        sq_matches(bb.s, bb.len, 0, 0);
        sq_apply(bis, nb);
        fprintf(stderr, "[bi %2d] -%6ldB (total %7dB, count %6ld) \"%s\" (%lds)\n",
            i, best_g, sq_cost[0], cnt_best, fmt_c(bb.s, bb.len, b1), (long)(time(0) - t0));
    }

    // Swap pass: retry every slot against fresh candidates
    for (k = 1; swap_on && !reclaim && !remap && k <= 3; k++) {
        int swaps = 0, s;
        for (s = 0; s < nb; s++) {
            int best = -1, c;
            long best_g = 0;
            Bi old, nw;
            if (interrupted) break;
            sq_count();
            ncand = top_pairs(cands, BI_CANDS, pks, nb);
            for (c = 0; c < ncand; c++) {
                long g;
                memcpy(trial, bis, nb * sizeof(Bi));
                trial[s] = make_bi(cands[c], s + 1);
                sq_matches(bis[s].s, bis[s].len, trial[s].s, trial[s].len);
                g = sq_trial(trial, nb);
                if (g > best_g) { best_g = g; best = c; }
            }
            if (best < 0) continue;
            old = bis[s];
            nw = make_bi(cands[best], s + 1);
            bis[s] = nw;
            pks[s] = cands[best];
            sq_matches(old.s, old.len, nw.s, nw.len);
            sq_apply(bis, nb);
            swaps++;
            fprintf(stderr, "[swap %d] slot %2d \"%s\" -> \"%s\" -%ldB (total %7dB) (%lds)\n",
                k, s + 1, fmt_c(old.s, old.len, b1), fmt_c(nw.s, nw.len, b2),
                best_g, sq_cost[0], (long)(time(0) - t0));
        }
        if (!swaps) break;
    }

    ntop = nb;
    for (i = 0; i < nb; i++) {
        top[i] = pks[i];
        top_codes[i] = bis[i].code;
    }
}


// ---------------------------------------------------------------- stage 1 + counted pairs

// Greedy longest match with the dict (optimal: suffix-closed dict).
static int *s1;
static long ns1;

static void stage1(void) {
    long pos = 0;
    s1 = xalloc((plen + 1) * sizeof(int));
    while (pos < plen) {
        int val = prep[pos], L, avail = 0, max_t, t;
        if (val < 0) { s1[ns1++] = val; pos++; continue; }
        max_t = plen - pos < MAXW ? (int)(plen - pos) : MAXW;
        while (avail < max_t && prep[pos + avail] >= 0) avail++;
        for (L = avail; L >= 2; L--)
            if ((t = tok_of(seg + pos, L))) break;
        if (L >= 2) {
            s1[ns1++] = t;
            pos += L;
        } else {
            s1[ns1++] = val;
            pos++;
        }
    }
}

// Counted pairs: most frequent non-overlapping pair, one slot at a time.
static void counted_pairs(void) {
    int *bs, *used, slot;
    long bs_len = 0, k, p, step = 1, win = ns1;
    int sampled = sample_cap && ns1 > 65536;

    if (sampled) {
        step = ns1 / SLICES;
        win = 2048;
    }
    bs = xalloc((ns1 + SLICES + 1) * sizeof(int));
    if (!sampled) {
        memcpy(bs, s1, ns1 * sizeof(int));
        bs_len = ns1;
    } else {
        for (k = 0; k < SLICES; k++) {
            if (k > 0) bs[bs_len++] = -1;
            memcpy(bs + bs_len, s1 + k * step, win * sizeof(int));
            bs_len += win;
        }
    }
    used = xalloc((bs_len + 1) * sizeof(int));

    for (slot = 1; slot <= MAX_BIGRAMS; slot++) {
        Pk best;
        int a, b, found = 0;
        memset(pf, 0, sizeof pf);
        for (p = 0; p < bs_len - 1; p++) {
            if (used[p] || used[p + 1]) continue;
            if (bs[p] < 0 || bs[p + 1] < 0) continue;
            pf[bs[p]][bs[p + 1]]++;
        }
        for (a = 0; a < 256; a++)
            for (b = 0; b < 256; b++) {
                Pk c;
                if (pf[a][b] < 4) continue;
                c.a = a;
                c.b = b;
                if (!found || cmp_pk_freq(&c, &best) < 0) { best = c; found = 1; }
            }
        if (!found) break;
        top[ntop] = best;
        top_codes[ntop++] = slot;
        for (p = 0; p < bs_len - 1; p++)
            if (!used[p] && !used[p + 1] && bs[p] == best.a && bs[p + 1] == best.b) {
                used[p] = used[p + 1] = 1;
                p++;
            }
    }
    free(bs);
    free(used);
}


// ---------------------------------------------------------------- encode

static Bytes enc;
static u8 bigram_bytes[2 * 0x80];

static void emit_esc(int v) {
    long i;
    bput(&enc, ESC);
    for (i = 0; i < esc_len[-v - 1]; i++) bput(&enc, raw[esc_at[-v - 1] + i]);
}

// Optimal parse: literals, dict tokens, pair strings, all 1 byte.
static void final_dp(void) {
    static Bi bis[MAXBIS];
    int *cost = xalloc((plen + 1) * sizeof(int));
    int *stp = xalloc((plen + 1) * sizeof(int));
    int *emt = xalloc((plen + 1) * sizeof(int));
    long p;
    int k;

    for (k = 0; k < ntop; k++) bis[k] = make_bi(top[k], k + 1);
    by_first(bis, ntop);

    for (p = plen - 1; p >= 0; p--) {
        int best = 1 + cost[p + 1], bl = 1, be = 0, L, max_t, i, t;
        if (prep[p] >= 0) {
            max_t = plen - p < MAXW ? (int)(plen - p) : MAXW;
            for (L = 2; L <= max_t; L++) {
                int c;
                if (prep[p + L - 1] < 0) break;
                if (!(t = tok_of(seg + p, L))) continue;
                c = 1 + cost[p + L];
                if (c <= best) { best = c; bl = L; be = t; }
            }
            for (i = 0; i < bf_n[seg[p]]; i++) {
                const Bi *bi = &bis[bf_i[seg[p]][i]];
                int c;
                if (p + bi->len > plen || memcmp(seg + p, bi->s, bi->len)) continue;
                c = 1 + cost[p + bi->len];
                if (c < best || (c == best && bi->len > bl)) { best = c; bl = bi->len; be = bi->code; }
            }
        }
        cost[p] = best;
        stp[p] = bl;
        emt[p] = be;
    }
    for (p = 0; p < plen; p += stp[p]) {
        if (emt[p]) bput(&enc, emt[p]);
        else if (prep[p] < 0) emit_esc(prep[p]);
        else bput(&enc, prep[p]);
    }
    free(cost);
    free(stp);
    free(emt);
}

// --greedy: pair up stage 1 tokens left to right.
static void greedy_pairs(void) {
    static int slot_of[256][256];
    long i = 0;
    int k;
    for (k = 0; k < ntop; k++) slot_of[top[k].a][top[k].b] = top_codes[k];
    while (i < ns1) {
        int v = s1[i];
        if (v < 0) { emit_esc(v); i++; }
        else if (i + 1 < ns1 && s1[i + 1] >= 0 && slot_of[v][s1[i + 1]]) {
            bput(&enc, slot_of[v][s1[i + 1]]);
            i += 2;
        } else {
            bput(&enc, v);
            i++;
        }
    }
}

// --remap: the squeeze parse, pair ids -> codes, kept chars -> their
// slot code, ESC'd chars get ESC.
static void remap_emit(void) {
    long p;
    for (p = 0; p < plen; p += sq_step[p]) {
        int e = sq_emit[p], v = prep[p];
        if (is_pair(e)) bput(&enc, rm_fin[e]);
        else if (e) bput(&enc, e);
        else if (v < 0) emit_esc(v);
        else if (sq_lit[v] == 2) { bput(&enc, ESC); bput(&enc, v); }
        else bput(&enc, rm_code_of_char[v] >= 0 ? rm_code_of_char[v] : v);
    }
}

// --reclaim: the squeeze parse as is; reclaimed codes get ESC.
static void reclaim_emit(void) {
    long p;
    for (p = 0; p < plen; p += sq_step[p]) {
        int e = sq_emit[p], v = prep[p];
        if (e) bput(&enc, e);
        else if (v < 0) emit_esc(v);
        else if (sq_lit[v] == 2) { bput(&enc, ESC); bput(&enc, v); }
        else bput(&enc, v);
    }
}


// ---------------------------------------------------------------- stats

static void expand_pair(int idx, Bytes *out) {
    expand_atom(top[idx].a, dict, ndict, out);
    expand_atom(top[idx].b, dict, ndict, out);
}

static void stats(void) {
    long direct[256] = {0}, total[256] = {0}, bf[256] = {0};
    long n, i, orig = rawn, tot = HDR_SIZE + enc.n, bits = 0, rows = 0;
    int off, k, nby = 0, by[256], len[256] = {0}, maxl = 0, pair_at[256], nun = 0, nrare = 0;
    double h = 0, huff, blk;
    const char *rsep = "NUL";
    char buf[1024], nm[1100];
    Bytes ex = {0};

    for (i = 0; i < enc.n; i++) {
        int b = enc.a[i];
        if ((b >= 0x80 && b < ESC) || is_ext(b)) {
            direct[b]++;
            total[b]++;
        } else if (b >= 1 && b <= MAX_BIGRAMS) {
            int o = (b - 1) * 2, s;
            direct[b]++;
            for (s = 0; s < 2; s++)
                if ((bigram_bytes[o + s] >= 0x80 && bigram_bytes[o + s] < ESC) || is_ext(bigram_bytes[o + s]))
                    total[bigram_bytes[o + s]]++;
        }
    }

    fprintf(stderr, "--- Used High-Bit Dictionary Offsets (0x80..0xFE, aligned suffixes) ---\n");
    for (off = 0; off < ndict; off++) {
        int tok = tok_code(off), ind;
        if (!tok || !total[tok]) continue;
        ex.n = 0;
        expand_atom(tok, dict, ndict, &ex);
        ind = off - (wstart[off] >= 0 ? wstart[off] : off);
        fprintf(stderr, "off=%3d (0x%02X) hits=%6ld (dir=%6ld) len=%2ld : %*s\"%s\"\n",
            off, tok, total[tok], direct[tok], ex.n, ind, "", fmt_c(ex.a, (int)ex.n, buf));
    }

    fprintf(stderr, "--- Top Token-Pair Bigrams (0x01..0x%02X) ---\n", MAX_BIGRAMS);
    for (k = 0; k < ntop; k++) {
        int slot = top_codes[k];
        if (!direct[slot]) continue;
        ex.n = 0;
        expand_pair(k, &ex);
        fprintf(stderr, "slot=%2d (0x%02X) [0x%02X+0x%02X] hits=%6ld len=%2ld : \"%s\"\n",
            slot, slot, top[k].a, top[k].b, direct[slot], ex.n, fmt_c(ex.a, (int)ex.n, buf));
    }

    // Payload byte stats
    for (i = 0; i < enc.n; i++) bf[enc.a[i]]++;
    n = enc.n ? enc.n : 1;
    for (k = 0; k < 256; k++)
        if (bf[k]) h -= (double)bf[k] / n * log((double)bf[k] / n) / log(2);
    for (k = 0; k < 256; k++) {
        if (!bf[k]) nun++;
        else if (bf[k] < 50) nrare++;
    }
    fprintf(stderr, "Payload bytes: %d codes used, %d unused, %d rare (<50)\n", 256 - nun, nun, nrare);
    fprintf(stderr, "Unused:");
    for (k = 0, i = 0; k < 256; k++)
        if (!bf[k]) fprintf(stderr, i++ ? " %02X" : " %02X", k);
    fprintf(stderr, "\n");
    fprintf(stderr, "Order-0 entropy: %.3f bits/B -> %ld B (%.1f%% of orig) with ideal entropy coding\n",
        h, (long)(h * n / 8), 100.0 * (h * n / 8 + HDR_SIZE) / (orig ? orig : 1));

    // Frequency table, most used first
    for (k = 0; k < 256; k++) pair_at[k] = -1;
    for (k = 0; k < ntop; k++) pair_at[top_codes[k]] = k;
    for (k = 0; k < 256; k++)
        if (bf[k]) by[nby++] = k;
    for (k = 1; k < nby; k++) {
        int j, t;
        for (j = k; j > 0 && (bf[by[j - 1]] < bf[by[j]]
                || (bf[by[j - 1]] == bf[by[j]] && by[j - 1] > by[j])); j--) {
            t = by[j]; by[j] = by[j - 1]; by[j - 1] = t;
        }
    }
    fprintf(stderr, "--- Output code frequencies (code, expansion, count, %%) ---\n");
    for (k = 0; k < nby; k++) {
        int c = by[k];
        if (c == ESC) strcpy(nm, "ESC");
        else if (remap && rm_char_at[c] >= 0) {
            u8 cc = (u8)rm_char_at[c];
            sprintf(nm, "=%s", fmt_c(&cc, 1, buf));
        } else {
            ex.n = 0;
            if (pair_at[c] >= 0 && (reclaim ? bigram_bytes[(c - 1) * 2] : 1)) expand_pair(pair_at[c], &ex);
            else expand_atom(c, dict, ndict, &ex);
            sprintf(nm, "\"%s\"", fmt_c(ex.a, (int)ex.n, buf));
            if (strlen(nm) > 10) strcpy(nm + 9, ">");
        }
        fprintf(stderr, "%02X %-10s %7ld %5.2f%%%s", c, nm, bf[c], 100.0 * bf[c] / n,
            (k % 4 == 3 || k == nby - 1) ? "\n" : "  ");
    }

    // --huff estimate: Huffman over the output codes, 128 B table;
    // restarts pad to a byte boundary (avg 4 bits).
    {
        long qw[256];
        int qs[256][256], qn[256], nq = 0, x, y, a, b;
        for (k = 0; k < 256; k++)
            if (bf[k]) {
                qw[nq] = bf[k];
                qs[nq][0] = k;
                qn[nq++] = 1;
            }
        while (nq > 1) {
            // two lightest, ties by first symbol
            for (a = 0; a < nq; a++)
                for (b = a + 1; b < nq; b++)
                    if (qw[b] < qw[a] || (qw[b] == qw[a] && qs[b][0] < qs[a][0])) {
                        long tw = qw[a]; int tn = qn[a], ts[256];
                        memcpy(ts, qs[a], tn * sizeof(int));
                        qw[a] = qw[b]; qn[a] = qn[b]; memcpy(qs[a], qs[b], qn[b] * sizeof(int));
                        qw[b] = tw; qn[b] = tn; memcpy(qs[b], ts, tn * sizeof(int));
                    }
            x = 0;
            y = 1;
            for (a = 0; a < qn[x]; a++) len[qs[x][a]]++;
            for (a = 0; a < qn[y]; a++) len[qs[y][a]]++;
            qw[x] += qw[y];
            memcpy(qs[x] + qn[x], qs[y], qn[y] * sizeof(int));
            qn[x] += qn[y];
            for (a = y; a < nq - 1; a++) {
                qw[a] = qw[a + 1];
                qn[a] = qn[a + 1];
                memcpy(qs[a], qs[a + 1], qn[a + 1] * sizeof(int));
            }
            nq--;
            // merged node goes last, like perl's push
            {
                long tw = qw[0]; int tn = qn[0], ts[256];
                memcpy(ts, qs[0], tn * sizeof(int));
                for (a = 0; a < nq - 1; a++) {
                    qw[a] = qw[a + 1];
                    qn[a] = qn[a + 1];
                    memcpy(qs[a], qs[a + 1], qn[a + 1] * sizeof(int));
                }
                qw[nq - 1] = tw;
                qn[nq - 1] = tn;
                memcpy(qs[nq - 1], ts, tn * sizeof(int));
            }
        }
        for (k = 0; k < 256; k++) {
            bits += bf[k] * len[k];
            if (len[k] > maxl) maxl = len[k];
        }
    }
    huff = (double)((bits + 7) / 8 + 128);
    for (i = 0; i < rawn; i++) rows += raw[i] == 0;
    if (!rows) {
        for (i = 0; i < rawn; i++) rows += raw[i] == 10;
        rsep = "NL";
    }
    blk = (double)((n + 255) / 256);
#define PCT(x) (100.0 * ((x) + HDR_SIZE) / (orig ? orig : 1))
    if (rows) sprintf(nm, ", every %s: %.1f%%", rsep, PCT(huff + rows / 2.0));
    else strcpy(nm, ", no rows");
    fprintf(stderr, "--huff estimate: %.1f%% -> %.1f%% (restart every 256 codes: %.1f%%%s) %.2f bits/code, max len %d%s\n",
        PCT((double)n), PCT(huff), PCT(huff + blk / 2), nm,
        (double)bits / n, maxl, maxl > 15 ? " (needs length limit)" : "");

    fprintf(stderr, "Orig: %ld B | Hdr: %d B | Payload: %ld B (%.1f%%) | Total: %ld B (%.1f%%)\n",
        orig, HDR_SIZE, enc.n, 100.0 * enc.n / (orig ? orig : 1), tot, 100.0 * tot / (orig ? orig : 1));
    free(ex.a);
}


// ---------------------------------------------------------------- main

#ifndef MAIN
int main(int argc, char **argv) {
    Bytes in = {0};
    const char *file = 0;
    int i, c = 0;
    long k;

    // Flags
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--nonl")) ignore_nl = 1;
        else if (!strcmp(a, "--reclaim")) reclaim = squeeze = 1;
        else if (!strcmp(a, "--greedy")) greedy = 1;
        else if (!strcmp(a, "--swap")) swap_on = 1;
        else if (!strcmp(a, "--squeeze")) squeeze = 1;
        else if (!strcmp(a, "--remap")) remap = 1;
        else if (!strcmp(a, "-xdict") || !strcmp(a, "--xdict")) { remap = xd_search = 1; XD = 0; }
        else if (!strncmp(a, "-xdict=", 7) || !strncmp(a, "--xdict=", 8)) {
            remap = 1;
            xd_search = 0;
            XD = atoi(strchr(a, '=') + 1);
        }
        else if (!strcmp(a, "-xbi") || !strcmp(a, "--xbi")) { remap = 1; LIM = 0x7F; }
        else if (!strcmp(a, "-x") || !strcmp(a, "--x")) { remap = xd_search = 1; LIM = 0x7F; XD = 0; }
        else if (!strncmp(a, "-x=", 3) || !strncmp(a, "--x=", 4)) {
            remap = 1;
            xd_search = 0;
            LIM = 0x7F;
            XD = atoi(strchr(a, '=') + 1);
        }
        else if (!strncasecmp(a, "--sample=", 9) && a[9]) {
            const char *v = a + 9;
            char *e;
            long n;
            if (!strcasecmp(v, "all") || !strcmp(v, "0")) sample_cap = 0;
            else {
                n = strtol(v, &e, 10);
                if (e != v && (*e == 'k' || *e == 'K') && !e[1]) sample_cap = n * 1024;
                else if (e != v && (*e == 'm' || *e == 'M') && !e[1]) sample_cap = n * 1024 * 1024;
                else if (e != v && !*e) sample_cap = n;
            }
        }
        else if (a[0] != '-') file = a;
    }

    if (remap) squeeze = 1;
    if (XD > LIM) { fprintf(stderr, "-xdict=%d: more than the %d slot codes\n", XD, LIM); return 1; }

    // -xdict search: run once per N (0, 8, 16 .. up to the last slot
    // code), keep the smallest output. Each run is an -xdict=N run.
    if (xd_search) {
        char tmp[512], cmd[8192], f[600], buf[1 << 16];
        const char *in_path = file;
        long best = -1;
        int best_n = 0, n, j;
        size_t got;
        FILE *fp;
        snprintf(tmp, sizeof tmp, "%s/pagez.%d", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", (int)getpid());
        if (!in_path) {
            snprintf(f, sizeof f, "%s.in", tmp);
            fp = fopen(f, "wb");
            while ((got = fread(buf, 1, sizeof buf, stdin)) > 0) fwrite(buf, 1, got, fp);
            fclose(fp);
            in_path = strdup(f);
        }
        for (n = 0; n <= LIM; n += 8) {
            struct stat st;
            char *o = cmd;
            o += sprintf(o, "'%s'", argv[0]);
            for (j = 1; j < argc; j++)
                if (strcmp(argv[j], "-xdict") && strcmp(argv[j], "--xdict") && strcmp(argv[j], "-x")
                        && strcmp(argv[j], "--x") && !(file && !strcmp(argv[j], file)))
                    o += sprintf(o, " '%s'", argv[j]);
            if (LIM == 0x7F) o += sprintf(o, " '--xbi'");
            o += sprintf(o, " '-xdict=%d' '%s' > '%s.%d' 2> '%s.%d.err'", n, in_path, tmp, n, tmp, n);
            if (system(cmd)) { fprintf(stderr, "%s failed\n", cmd); return 1; }
            snprintf(f, sizeof f, "%s.%d", tmp, n);
            stat(f, &st);
            fprintf(stderr, "[xdict %3d] %ld B\n", n, (long)st.st_size);
            if (best < 0 || st.st_size < best) {
                if (best >= 0) {
                    snprintf(f, sizeof f, "%s.%d", tmp, best_n); unlink(f);
                    snprintf(f, sizeof f, "%s.%d.err", tmp, best_n); unlink(f);
                }
                best = st.st_size;
                best_n = n;
            } else {
                unlink(f);
                snprintf(f, sizeof f, "%s.%d.err", tmp, n); unlink(f);
            }
        }
        for (j = 0; j < 2; j++) {
            snprintf(f, sizeof f, j ? "%s.%d" : "%s.%d.err", tmp, best_n);
            fp = fopen(f, "rb");
            while ((got = fread(buf, 1, sizeof buf, fp)) > 0) fwrite(buf, 1, got, j ? stdout : stderr);
            fclose(fp);
            unlink(f);
        }
        fprintf(stderr, "best: -xdict=%d\n", best_n);
        snprintf(f, sizeof f, "%s.in", tmp);
        unlink(f);
        return 0;
    }

    // Input: FILE argument is mmap'ed, else stdin
    if (file) {
        int fd = open(file, O_RDONLY);
        struct stat st;
        if (fd < 0 || fstat(fd, &st)) { perror(file); return 1; }
        in.n = st.st_size;
        in.a = in.n ? mmap(0, in.n, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0) : 0;
        if (in.a == MAP_FAILED) { perror(file); return 1; }
        close(fd);
    } else {
        u8 buf[1 << 16];
        size_t got;
        while ((got = fread(buf, 1, sizeof buf, stdin)) > 0)
            for (k = 0; k < (long)got; k++) bput(&in, buf[k]);
    }
    (void)c;
    if (reclaim) {
        MAX_DICT = RC_DICT;
        MAX_BIGRAMS = RC_CODES;
        HDR_SIZE = RC_HDR;
        CR_MAP = NL_MAP = -1;
    }
    if (remap) {
        MAX_DICT = RM_DICT + XD;
        MAX_BIGRAMS = LIM;
        HDR_SIZE = 3 + RM_DICT + XD + 2 * (LIM - XD);
        CR_MAP = NL_MAP = -1;
    }
    if (in.n >= 3 && in.a[0] == 0x02) { decode(in.a, in.n); return 0; }
    if (in.n >= RC_HDR && in.a[0] == 0x01) { decode(in.a, in.n); return 0; }
    if (in.n >= HDR_SIZE && in.a[0] == 0x00) { decode(in.a, in.n); return 0; }

    if (ignore_nl) {
        long j = 0;
        for (k = 0; k < in.n; k++)
            if (in.a[k] != 13 && in.a[k] != 10) in.a[j++] = in.a[k];
        in.n = j;
    }
    raw = in.a ? in.a : (u8 *)"";
    rawn = in.n;

    signal(SIGINT, on_int);
    for (i = 0; i < 256; i++) sq_lit[i] = 1;
    map_init(&tokmap, 1024);

    // Dictionary
    prepare();
    make_sample();
    scale_factor = (double)plen / (tlen ? tlen : 1);
    count_substrings();
    make_pool();
    train_dict();
    for (i = 0; i < ndict; i++)
        if (toklen[i] >= 2 && tok_code(i) && tok_of(tokstr[i], toklen[i]) == tok_code(i)) {
            str_for_tok[i] = tokstr[i];
            len_for_tok[i] = toklen[i];
        }

    // Pairs
    if (squeeze && !greedy) squeeze_pairs();
    else {
        stage1();
        counted_pairs();
    }
    for (k = 0; k < ntop; k++) {
        bigram_bytes[(top_codes[k] - 1) * 2] = (u8)top[k].a;
        bigram_bytes[(top_codes[k] - 1) * 2 + 1] = (u8)top[k].b;
    }

    // Encode
    if (remap) remap_emit();
    else if (reclaim) reclaim_emit();
    else if (!greedy) final_dp();
    else greedy_pairs();

    // Output: header, dict (padded), pair table, payload
    if (remap) {
        putchar(0x02);
        putchar(XD);
        putchar(LIM);
        for (i = 0; i < MAX_DICT; i++) putchar(i < ndict ? dict[i] : 0);
        for (i = 0; i < 2 * (LIM - XD); i++) putchar(rm_tab[i]);
    } else {
        putchar(reclaim ? 0x01 : 0x00);
        for (i = 0; i < MAX_DICT; i++) putchar(i < ndict ? dict[i] : 0);
        for (i = 0; i < MAX_BIGRAMS * 2; i++) putchar(bigram_bytes[i]);
    }
    fwrite(enc.a, 1, enc.n, stdout);
    fflush(stdout);

    stats();
    return 0;
}
#endif
