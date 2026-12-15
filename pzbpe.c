// pzbpe.c - pure recursive pair coding (byte pair encoding), static.
//
// No suffix dictionary: only pairs, and pairs of pairs.
// - start: codes the input never uses are free, one is ESC
// - round: the most frequent adjacent pair of symbols gets a new
//   code, every (non-overlapping) occurrence is replaced
// - no free code: steal the rarest char, its uses become ESC + char;
//   only while the pair saves more than the ESCs + its 2 table bytes;
//   a char that is an atom of an existing pair can't be stolen
//
// Format: 0x03, ESC code, 32 B bitmap of pair codes, 2 B per pair
// code (ascending code order), then the payload. Decoder expands
// every code once (recursively), then copies.
//
// An experiment next to pagez (not part of its parity).
// Build: cc -O2 -o pzbpe.x pzbpe.c
//
// Usage: pzbpe.x [-l N] [-d N] [-e W] FILE > FILE.pb   encode
//        pzbpe.x FILE.pb > FILE                  decode (starts with 0x03)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef unsigned char u8;

#define FMT    0x03
#define HDR    (2 + 32)       // format, ESC, pair bitmap
#define ESCSYM 256            // symbols >= ESCSYM: ESC'd char (sym - ESCSYM)
#define FAST   16             // decode: one 16 B copy per code
#define OUTBUF (1 << 20)      // decode buffer, flushed when full

// Pair limits (0 = none), -l N / -d N override:
// - MAXLEN: longest expansion of a code, like FSST's 8 B symbols
// - MAXDEPTH: nesting depth stays below this (6502 decode stack)
#define MAXLEN   8
#define MAXDEPTH 32

// Steal weight, -e W: an ESC counts W bytes when deciding to steal a
// char (1 = size only; more = fewer ESCs, decode stays on the fast
// path, the output may grow a little). Default 2: SHERLOCK 74% fewer
// ESCs for +0.12 points (W = 3 adds little more).
#define ESCW     2.0

static int maxlen = MAXLEN, maxdepth = MAXDEPTH;
static double escw = ESCW;

static long pf[256][256];

static void *xalloc(size_t n) {
    void *p = calloc(1, n ? n : 1);
    if (!p) { fputs("out of memory\n", stderr); exit(1); }
    return p;
}

static u8 *slurp(const char *path, long *n) {
    FILE *f = fopen(path, "rb");
    u8 *b;
    if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END);
    *n = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = xalloc(*n + 1);
    if (fread(b, 1, *n, f) != (size_t)*n) { perror(path); exit(1); }
    fclose(f);
    return b;
}


// ---------------------------------------------------------------- decode

static u8 *ex[256];
static int exl[256], isp[256];
static u8 tab[256][2];

static void expand(int c) {
    int a, b;
    if (ex[c]) return;
    if (!isp[c]) {
        ex[c] = xalloc(1);
        ex[c][0] = (u8)c;
        exl[c] = 1;
        return;
    }
    a = tab[c][0];
    b = tab[c][1];
    expand(a);
    expand(b);
    exl[c] = exl[a] + exl[b];
    ex[c] = xalloc(exl[c]);
    memcpy(ex[c], ex[a], exl[a]);
    memcpy(ex[c] + exl[a], ex[b], exl[b]);
}

static void decode(const u8 *in, long n) {
    int esc = in[1], c, k = 0;
    long i;
    const u8 *p = in + HDR;
    for (c = 0; c < 256; c++) {
        isp[c] = (in[2 + c / 8] >> (c % 8)) & 1;
        if (isp[c]) {
            tab[c][0] = p[0];
            tab[c][1] = p[1];
            p += 2;
            k++;
        }
    }
    for (c = 0; c < 256; c++) expand(c);

    // Flat table: one blind FAST byte copy per code (slow path for
    // longer ones), decoded into a buffer flushed when full
    {
        static u8 fast[256][FAST];
        u8 *out = xalloc(OUTBUF + 2 * FAST), *o = out;
        for (c = 0; c < 256; c++) memcpy(fast[c], ex[c], exl[c] < FAST ? exl[c] : FAST);
        for (i = p - in; i < n; i++) {
            c = in[i];
            if (c == esc && i + 1 < n) *o++ = in[++i];
            else {
                memcpy(o, fast[c], FAST);
                if (exl[c] > FAST) {
                    fwrite(out, 1, o - out, stdout);  // long one: write it as is
                    fwrite(ex[c], 1, exl[c], stdout);
                    o = out;
                } else {
                    o += exl[c];
                }
            }
            if (o - out >= OUTBUF) {
                fwrite(out, 1, o - out, stdout);
                o = out;
            }
        }
        fwrite(out, 1, o - out, stdout);
    }
}


// C style quoted, into out (room for 4 * MAXSHOW + 32).
#define MAXSHOW 200  // longer expansions are cut, with their length

static char *quote(const u8 *b, int n, char *out) {
    char *o = out;
    int k, m = n > MAXSHOW ? MAXSHOW : n;
    *o++ = '"';
    for (k = 0; k < m; k++) {
        int c = b[k];
        if (c == '\n')      { *o++ = '\\'; *o++ = 'n'; }
        else if (c == '\r') { *o++ = '\\'; *o++ = 'r'; }
        else if (c == '\t') { *o++ = '\\'; *o++ = 't'; }
        else if (c == '"')  { *o++ = '\\'; *o++ = '"'; }
        else if (c == '\\') { *o++ = '\\'; *o++ = '\\'; }
        else if (c >= 32 && c < 127) *o++ = (char)c;
        else o += sprintf(o, "\\x%02x", c);
    }
    *o++ = '"';
    if (n > MAXSHOW) o += sprintf(o, "...(%d B)", n);
    *o = 0;
    return out;
}

// Expansion of code c as it is now (a stolen code gets a new one).
static void set_ex(int c) {
    free(ex[c]);
    ex[c] = 0;
    expand(c);
}


// ---------------------------------------------------------------- encode

static int *s;      // symbols: 0..255 codes, >= ESCSYM ESC'd chars
static long ns;
static long cnt[256];
static int used_as_atom[256];
static int clen[256], cdep[256];  // expansion length, nesting depth per code

static int pair_ok(int a, int b) {
    if (maxlen && clen[a] + clen[b] > maxlen) return 0;
    if (maxdepth && 1 + (cdep[a] > cdep[b] ? cdep[a] : cdep[b]) >= maxdepth) return 0;
    return 1;
}

// Count adjacent pairs of codes; a run "aaa" counts (a,a) once.
static void count_pairs(void) {
    long i, last = -2;
    memset(pf, 0, sizeof pf);
    for (i = 0; i + 1 < ns; i++) {
        int a = s[i], b = s[i + 1];
        if (a >= ESCSYM || b >= ESCSYM) continue;
        if (a == b && last == i - 1) { last = -2; continue; }
        pf[a][b]++;
        last = a == b ? i : -2;
    }
}

// Replace (a,b) by code c, left to right, non-overlapping.
static long replace(int a, int b, int c) {
    long i, j = 0, r = 0;
    for (i = 0; i < ns; i++) {
        if (i + 1 < ns && s[i] == a && s[i + 1] == b) {
            s[j++] = c;
            i++;
            r++;
        } else {
            s[j++] = s[i];
        }
    }
    ns = j;
    return r;
}

// Best pair, optionally ignoring pairs with char x; its count.
static long best_pair(int x, int *pa, int *pb) {
    long best = 0;
    int a, b;
    for (a = 0; a < 256; a++)
        for (b = 0; b < 256; b++)
            if (pf[a][b] > best && a != x && b != x && pair_ok(a, b)) {
                best = pf[a][b];
                *pa = a;
                *pb = b;
            }
    return best;
}

static void encode(const u8 *in, long n) {
    time_t t0 = time(0);
    int esc = -1, c, npairs = 0, nsteal = 0, freec[256], nfree = 0, k;
    long i, size;
    u8 *out;

    // Free codes: the bytes the input never uses; one is ESC
    for (i = 0; i < n; i++) cnt[in[i]]++;
    for (c = 255; c >= 0; c--)
        if (!cnt[c]) {
            if (esc < 0) esc = c;
            else freec[nfree++] = c;
        }
    s = xalloc(n * sizeof(int) + 1);
    if (esc < 0) {
        // every byte used: the rarest becomes ESC, its uses ESC'd
        esc = 0;
        for (c = 1; c < 256; c++)
            if (cnt[c] < cnt[esc]) esc = c;
    }
    for (i = 0; i < n; i++) s[i] = in[i] == esc ? ESCSYM + in[i] : in[i];
    ns = n;
    for (c = 0; c < 256; c++) clen[c] = 1;

    for (;;) {
        int a = 0, b = 0, steal = -1;
        long f, r, gain;
        count_pairs();

        if (nfree) {
            f = best_pair(-1, &a, &b);
            gain = f - 2;
            if (gain <= 0) break;
            c = freec[--nfree];
        } else {
            // steal the rarest char that no pair uses as an atom
            for (c = 0; c < 256; c++) cnt[c] = 0;
            for (i = 0; i < ns; i++)
                if (s[i] < ESCSYM) cnt[s[i]]++;
            for (c = 0; c < 256; c++)
                if (c != esc && !isp[c] && !used_as_atom[c] && cnt[c]
                        && (steal < 0 || cnt[c] < cnt[steal])) steal = c;
            if (steal < 0) break;
            f = best_pair(steal, &a, &b);
            gain = (long)(f - 2 - escw * cnt[steal]);
            if (gain <= 0) break;
            for (i = 0; i < ns; i++)
                if (s[i] == steal) s[i] = ESCSYM + steal;
            c = steal;
            nsteal++;
        }

        r = replace(a, b, c);
        isp[c] = 1;
        tab[c][0] = (u8)a;
        tab[c][1] = (u8)b;
        used_as_atom[a] = used_as_atom[b] = 1;
        clen[c] = clen[a] + clen[b];
        cdep[c] = 1 + (cdep[a] > cdep[b] ? cdep[a] : cdep[b]);
        npairs++;

        // Show it: code = a b "expansion of a" "expansion of b"
        {
            static char qa[4 * MAXSHOW + 32], qb[4 * MAXSHOW + 32];
            expand(a);
            expand(b);
            set_ex(c);
            fprintf(stderr, "[%3d] %02X = ^%d %02X %02X x%ld : %s\t%s\t%s\n",
              npairs, c, cdep[c], a, b, r,
              quote(ex[a], exl[a], qa), quote(ex[b], exl[b], qb),
              steal >= 0 ? " (stolen)" : "");
        }
    }

    // Output: header, pair table, payload
    size = HDR + 2 * npairs;
    for (i = 0; i < ns; i++) size += s[i] >= ESCSYM ? 2 : 1;
    out = xalloc(size);
    out[0] = FMT;
    out[1] = (u8)esc;
    k = HDR;
    for (c = 0; c < 256; c++)
        if (isp[c]) {
            out[2 + c / 8] |= 1 << (c % 8);
            out[k++] = tab[c][0];
            out[k++] = tab[c][1];
        }
    for (i = 0; i < ns; i++) {
        if (s[i] >= ESCSYM) {
            out[k++] = (u8)esc;
            out[k++] = (u8)(s[i] - ESCSYM);
        } else {
            out[k++] = (u8)s[i];
        }
    }
    fwrite(out, 1, size, stdout);
    fprintf(stderr, "pairs %d (stolen %d), ESC %02X, maxlen %d maxdepth %d escw %g | Orig: %ld B | Hdr: %d B | Total: %ld B (%.1f%%) (%lds)\n",
        npairs, nsteal, esc, maxlen, maxdepth, escw, n, HDR + 2 * npairs, size, 100.0 * size / (n ? n : 1), (long)(time(0) - t0));
}


#ifndef MAIN
int main(int argc, char **argv) {
    long n;
    u8 *in;
    const char *file = 0;
    int i;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-l") && i + 1 < argc) maxlen = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-d") && i + 1 < argc) maxdepth = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-e") && i + 1 < argc) escw = atof(argv[++i]);
        else file = argv[i];
    }
    if (!file) {
        fputs("usage: pzbpe.x [-l maxlen] [-d maxdepth] [-e escweight] FILE > OUT  (0 = no limit; decodes when FILE starts with 0x03)\n", stderr);
        return 1;
    }
    in = slurp(file, &n);
    if (n >= HDR && in[0] == FMT) decode(in, n);
    else encode(in, n);
    return 0;
}
#endif
