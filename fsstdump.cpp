// fsstdump.cpp - FSST's symbol table for a file, with uses per symbol.
//
// Builds the table like FSST's own fsst tool (fsst.cpp): the file as
// one string per <= 4 MB block, fsst_create; then compresses it and
// counts how often each code is used.
//
// Prints one symbol per line, most bytes saved first:
//   code  len  uses  saved  "symbol"
// saved = uses * (len - 1); escapes (code 255 + byte) cost 2 B.
//
// Needs FSST from the parallel checkout ../fsst (github.com/cwida/fsst).
// Build: g++ -std=c++17 -O2 -I../fsst -o fsstdump.x fsstdump.cpp
//          ../fsst/libfsst.cpp ../fsst/fsst_avx512.cpp -lpthread

#include "fsst.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <algorithm>

static void quote(const unsigned char *b, int n) {
    putchar('"');
    for (int k = 0; k < n; k++) {
        int c = b[k];
        if (c == '\n') fputs("\\n", stdout);
        else if (c == '\r') fputs("\\r", stdout);
        else if (c == '\t') fputs("\\t", stdout);
        else if (c == '"') fputs("\\\"", stdout);
        else if (c == '\\') fputs("\\\\", stdout);
        else if (c >= 32 && c < 127) putchar(c);
        else printf("\\x%02x", c);
    }
    putchar('"');
}

int main(int argc, char **argv) {
    if (argc != 2) { fputs("usage: fsstdump.x FILE\n", stderr); return 1; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END);
    size_t n = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::vector<unsigned char> in(n);
    if (fread(in.data(), 1, n, f) != n) { perror(argv[1]); return 1; }
    fclose(f);
    if (n > (4u << 20)) fprintf(stderr, "note: > 4 MB, the fsst tool would use several tables; this is one\n");

    // Table, as the fsst tool builds it
    size_t len = n;
    const unsigned char *str = in.data();
    fsst_encoder_t *enc = fsst_create(1, &len, &str, 0);
    fsst_decoder_t dec = fsst_decoder(enc);

    // Compress, count code uses
    std::vector<unsigned char> out(2 * n + 4096);
    size_t lenOut;
    unsigned char *strOut;
    fsst_compress(enc, 1, &len, &str, out.size(), out.data(), &lenOut, &strOut);
    long uses[256] = {0}, esc = 0;
    for (size_t i = 0; i < lenOut; i++) {
        int c = strOut[i];
        if (c == 255) { esc++; i++; }
        else uses[c]++;
    }

    // Symbols, most bytes saved first
    int nsym = 0, bylen[9] = {0};
    std::vector<int> idx;
    for (int c = 0; c < 255; c++)
        if (dec.len[c]) { idx.push_back(c); nsym++; bylen[dec.len[c]]++; }
    std::sort(idx.begin(), idx.end(), [&](int a, int b) {
        long sa = uses[a] * (dec.len[a] - 1), sb = uses[b] * (dec.len[b] - 1);
        return sa != sb ? sa > sb : a < b;
    });
    printf("# %s: %zu B -> %zu B payload (%.1f%%), %d symbols, %ld escapes\n",
        argv[1], n, lenOut, 100.0 * lenOut / n, nsym, esc);
    printf("# symbols by length:");
    for (int l = 1; l <= 8; l++) printf(" %d:%d", l, bylen[l]);
    printf("\n# code len   uses   saved  symbol\n");
    for (int c : idx) {
        unsigned char s[8];
        memcpy(s, &dec.symbol[c], 8);
        printf("  %3d  %d %7ld %7ld  ", c, dec.len[c], uses[c], uses[c] * (dec.len[c] - 1));
        quote(s, dec.len[c]);
        putchar('\n');
    }
    fsst_destroy(enc);
    return 0;
}
