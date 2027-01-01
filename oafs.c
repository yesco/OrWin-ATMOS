// OAFS - Object    Atomic      File System
//        Ordered   Amorphic    
//                  Associative
//                  Attribute
//                  Array
//
// (C) 2026 Jonas S Karlsson jsk@yesco.org
//
// A "SmallTable" implementation optimized for 8-bitters
//
// Features:
// - "simple"
// - ordered by multi-compont composite binary keys <= 80 chars
// - page oriented index
// - inline small data (<= 80 chars)
// - file prefix recursive meta forwarding index entries! (=> log n!)
// - delete thombstone allows "versioning"
// - design for idempotency
// - "safe" (optionally log-based)
// - optionally transactional for several entries "appends" (log file at end/beginning)

// It's designed to execute as part of OrWIN ATMOS windowing
// multi-concurrent actor system. OrWIN Actor, lol

// If the key is plain ASCI: and maybe starts with '/'
// it's just a filesystem path. End with <$00> <page:offset> !
//
// TODO: maybe use a different delimiter, and possibly prefix subpath names
// with 0xFF to that they sort later?
//
// Problem:
//
//    /foo/bar/abba.txt
//    /foo/bar/fie/fum.txt
//    /foo/bar/fie/... 1 million files ...
//    /foo/bar/gurka
//
// So a prefix scan on /foo/bar/ would have to scan all sub dirs
// to get to see all the file names.
//
// Solution:
//
//    replace by 0xFF     _ Last / is repolace by 0x00
//      /        /       /
//    <FF> foo <FF> bar <00> abba.txt         FILE
//    <FF> foo <FF> bar <00> fie              DIR <----! NEW!
//    <FF> foo <FF> bar <00> gurka            FILE 
//    <FF> foo <FF> bar <FF> fie <00> fum.txt FILE
//    <FF> foo <FF> bar <FF> fie <00> ... 1 million files ...
//
// Path keys as a soaq string (oaq.c, SOAQ.md), still ordered:
// the leading FF is escaped FE FF (FF alone is NULL), a 00 is a
// zero run 00 FF. 00 FF still sorts below FF: a directory's files
// before its subdirectories.
//
//
// When it comes to keyvalues being multiattribute, maybe they
// could be prefixed with its inherent encoding:
//
// <tablename>
//     <$80> "bwLws" <byte> <word> <long:Reverse> <word> <string>
//
// L: indicates long reverse (descending) encoding and sort order
// h: could be a pointer to <len><string> (a bin variant of Hollerith)
// a: could be follows by byte indicate number of bytes
//
// no need delimiting items
//
// since [ <tablename> <$80> "bwLws" ] is invariant it'll prefcode
// away mostly in practice!
//
// [tablename] [$80] <table_meta...>               ; Table Info
// [tablename] [$81] "w" [u_i_d + $80]             ; Col 1: Name ends with high-bit set!
// [tablename] [$82] "L" [t_i_m_e_s_t_a_m_p + $80] ; Col 2: Name ends with high-bit set!
// ...
// [tablename] [$BF] "wL" <data_payload_1>         ; First Data Row
// [tablename] [$BF] "wL" <data_payload_2>         ; Second Data Row

/*

For now actors have their own state, support unix pipes. For a train
of processes w pipes, there is only one active LINE being passed
around - a pointer. The receiver owns the heap allocated LINE. If it
needs to pass it on it needs to take it's own copy.

They could be more structured by having an "train" ENV with named
variables set to native #var for number and $var for strings. That is
not yet implemented.

For now, reading a diskblock can return a sequence of linked
diskblocks without knowing any much more of the data (just a first two
byte marker and 4 bytes next sector), the consumer backtracks by
returning null and the trainrunner backs up to the producer. This
would allow ls to parse the blocks of the index:

`oafs-start 'key' | oafs-next-block | oafs-parse | grep fish | more`


 */


// TODO: read:
//
// - https://wiki.defence-force.org/doku.php?id=oric:hardware:dsk_disk_format
//
// - https://osdk.org/index.php?page=documentation&subpage=floppybuilder
//
// RocksDB user defined timestamps:
// - https://github.com/facebook/rocksdb/wiki/User-defined-Timestamp
//
// RocksDB atomic update functions:
// - https://github.com/facebook/rocksdb/wiki/Merge-Operator
// Transactions
// - https://github.com/facebook/rocksdb/wiki/Transactions

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>

#include "qputs.c"

#if defined(__CC65__) || defined(OSCAR64)

#include "getline.c"

#endif



// OSCAR64 being strict, ptr isn't bool
#define assertptr(p) assert(p!=NULL)


// Bytes are unsigned everywhere (as oaq.c): plain char is signed
// on x86 and Apple's arm64, gcc and clang alike
#ifndef UCHAR
  #define UCHAR
  typedef unsigned char uchar;
  typedef uint16_t word;
#endif // UCHAR


#ifdef OSCAR64
#ifndef STRDUP

char* strdup(char* s) {
  char* r;
  if (!s) return 0;
  if (!(r= calloc(strlen(s)+1, 1))) return 0;
  return strcpy(r, s);
}

#endif // STRDUP
#endif // OSCAR64


FILE* oaf= 0;

#ifdef __ATMOS__

char* readsector(char* buff, word n) {
  return 0;
  (void)buff; (void)n;
}

char* writesector(char* buff, word n) {
  return 0;
  (void)buff; (void)n;
}

//#TODO: Add ORIC ATMOS disk read asm code

#else

// Simulate the filesystem in a file

#ifdef __CC65__

// cc65 has no fseek: a directory of sector files, OAFS/secNNNNN.
// (The stub stays here: defined for the host too it replaced
// libc's fseek, readsector never seeked.)
#ifndef SEEK_SET
  #define SEEK_SET 1
#endif

int fseek(FILE* f, long pos, int whence) {
  return -1;
}

char* readsector(char* buff, word n) {
  char* b= buff? buff: (char*)calloc(256, 1);
  char fn[32];
  char x= sprintf(fn, "OAFS/sec%05u", n);
  FILE* f= fopen(fn, "r");
  size_t rd= b? fread(b, 256, 1, oaf): 0;

  printf("RD %zu: ", rd); fputqsn(b, 256, stdout); nl();

  if (!rd && !buff) { free(b); b= 0; }
  fclose(f);
  return b;
}

char* writesector(char* buff, word n) {
  char fn[32];
  char x= sprintf(fn, "OAFS/sec%05u", n);
  FILE* f= fopen(fn, "r");
  size_t wr= buff? fwrite(buff, 256, 1, oaf): 0;

  printf("WR %zu: " , wr); fputqsn(buff, 256, stdout); nl();

  fclose(f);
  return wr? buff: 0;
}

#else

// TODO: read "any size"? (smaller bigger)
char* readsector(char* buff, word n) {
  char* b= buff? buff: (char*)calloc(256, 1);
  int fs= fseek(oaf, 256*n, SEEK_SET);
  size_t rd= b? fread(b, 256, 1, oaf): 0;
  printf("RD %zu: ", rd); fputqsn(b, 256, stdout); nl();
  if (!rd && !buff) { free(b); b= NULL; }
  return b;
}

char* writesector(char* buff, word n) {
  int fs= fseek(oaf, 256*n, SEEK_SET);
  size_t wr= buff? fwrite(buff, 256, 1, oaf): 0;
  printf("WR %zu: " , wr); fputqsn(buff, 256, stdout); nl();
  return wr? buff: 0;
}

#endif // __CC65__

#endif // __ATMOS__

// TODO: silly
#ifndef MAIN
#define OAFSMAIN
#define MAIN
#endif // MAIN

#define OAQ_U32
#include "oaq.c"

// TODO: silly
#ifdef OAFSMAIN
#undef MAIN
#endif // MAIN

// sectors: (* 2 80 19) = 3040 max?
//  .words: 2433 pages! (3253 if have word's)
//
// prefix compression => 72% (saved 28)

// The sector allocator: the next free sector (FSnewsector).
// Reserve first 64KB lol (cc65 gives much code)
word next_sector= 256;


// TODO: make it "near"
word FSnewsector(word cur) {
  return next_sector++;
  (void)cur;
}


// TODO: redundant, just do it!
#define DELETED(p,a)   ((p)[(a)+1] & 0x80)

// An entry, as parseentry found it (see ENTRY DOCUMENTATION).
// The offsets are into the page: a page is 256 bytes, they're
// bytes.
struct OAFSentry {
  uchar    skipoff;  // the next entry's offset, 0: END
  uchar    prefix;   // bytes shared with the previous key
  uchar    dataoff;  // the timestamp's offset (the key ends), 0: no
                     // data, no timestamp (it's there iff data is)

  // decoded
  uchar    deleted;
  
  uint32_t ts;       // the timestamp (stored reversed: ~ts)

  uchar    klen;     // the whole key: prefix + the suffix here
  char*    key;      // the suffix, in the page

  uchar    dlen;     // inline data: < 256 by design
  char*    data;     // in the page, after the timestamp
} entry;


#ifndef __CC65__

  #define bzero(a, z) memset(a, 0, z)

#endif

// parseentry: decode the entry at page offset o into entry.
//
// Returns: the next entry's offset.
//   0 at the END marker
uchar parseentry(char* page, uchar o) { 
  uchar *p= (uchar*)page + o, kend;
  uint32_t ts;

  bzero(&entry, sizeof(entry));

  // END ?
  if (!(entry.skipoff= *p++)) return 0;

  if ((entry.prefix= *p++) & 0x80) {
    entry.prefix&= 0x7f; entry.deleted= 1;
  }
  entry.dataoff= *p++;

  // the key: up to the timestamp, or the next entry
  kend= entry.dataoff? entry.dataoff: entry.skipoff;
  entry.key= (char*)p;
  entry.klen= entry.prefix + kend - (o + 3);

  // the timestamp (reversed), the data
  if (entry.dataoff) {
    entry.data= (char*)qaoq((uchar*)page + entry.dataoff, &ts);
    entry.ts= ~ts;
    entry.dlen= page + entry.skipoff - entry.data;
  }

  return entry.skipoff;
}


char parsepage(char* page) {
  // 4 byte header
  uchar i= 4;
  char key[128]= {0};
  
  printf("--- ParsePage\n");
  
  prhexdump(page, 128, 16);
  
  // TODO: 255 if error? lol
  if (page[0] != '$'+128) return 0;
  if (page[1] != 'I'+128) return 0;
  
  // page[2..3]: the next sector in the keys' order (not the
  // allocator's next_sector)
  printf("next sector: %u\n", (uchar)page[2] + ((uchar)page[3] << 8));
  
  while(i) {
    uchar o= i;
    i= parseentry(page, i);

    // reconstitute key
    memcpy(key + entry.prefix, entry.key, entry.klen - entry.prefix);
      
    printf("%3s%02x-%02x p%02u @%02X  ",
      entry.deleted?"DEL":"",
      o, entry.skipoff,
      entry.prefix, entry.dataoff);
    
    printf("  ts%x kL%3u > ",
      entry.ts, entry.klen);
    fputqsn(key, entry.prefix, stdout);
    fputqsn(entry.key, entry.klen-entry.prefix, stdout);
    printf("\t: data[%u] = ", entry.dlen);
    fputqsn(entry.data, entry.dlen, stdout);

    putchar('\n');

    //if (entry.data) prhexline(entry.data, 0, 16, 16);

  }

  putchar('\n');
  putchar('\n');
  
  return 1;
}

// ENTRY DOCUMENATION
// ==================
//
// Minimal key only entry size: 4 bytes!
//   (possible for first "" or key that differ one char from prefix)
//
// Minimal key+data entry size: 5 bytes!
//   (timestamp; if not used and is 0x00 - 1 extra byte)
//   (0 bytes data, minimal, but storing it, lol NULL/VS "")
//
// Maximal overhead: 3 + bytes for timestamp (1, 2-5)
//
// KeyLength : limited to like 80 chars (or TODO: 127?)
// DataLength: inline <= 42 (lol)
// Timestamp : optional (0 growing), always stored if there is data
//
// Generic size formula:nn
//
//    bytes= 3 + keylen [ + timestamplen + datalen]
//
// --- ENTRY LAYOUT
//
// @skipoffset:
//   <skipoffset> <prefixlen> <dataoffset>
//        1 B        1 B          1 B      
//
//(@key:)
//   ...keysuffix
//        1 B
//
// @dataoffset:
//   <timestamp> <data>
//       OAQ      N bytes
//      1-9 B
//
// skipoffset: page index location of next record, 0 indicates END
// prefixlen:  0..80 shared bytes w previous key, hibit == DELETED!
// dataoffset: offset (and end) of key data, 0 means no timestamp/data
//
// timestamp: monotonically increasing number (DESCENDING sort order)
//  OAQ: encoding, if just using overwrite/timstamp==0 reversed encodes
//    as one byte 0xff. Other values at least 2 bytes.
//    the timestamp is never reaching 0, so no conflict with delete marker...
//
// LOGICAL SORT ORDER
// ---- KEY [TIMESTAMP DESCENDING optional] !deleted
//
// KEY: binary bytes
//   prefixlen: how many bytes to take from previous entry key
//   keysuffix: and add these bytes to it to form the current
//
//   NOTE: key reconstituted is: ROW (coloffset-skipoffset) COL
//
// DATA: binary bytes, length= skipoffset-dataoffset
//
// ???? (* 42 2 256 19) = 4MB max?
//



// Max buffered writes? this can be very costly
// useful for "transactions" and (secondary) index updates
#define MAX_KEYS 255

//#define MAX_KEYS 16

//#define MAX_KEYS (256 / 4) // (/ 256 4) = 64 max entries per page


// simplest hack
// TODO: make dynamic/growing?

// The write buffer: entries kept sorted in memory, packed into
// pages when full (several pages: packpage, until all are out).
//   maybe used then to update many pages?
typedef struct Buffer {
  uchar    n;        // entries, <= MAX_KEYS
  uchar    maxklen;  // the longest key

  // the buffer's totals, over all its entries (several pages'
  // worth): for printPage's estimate. Not stored
  word     totklen;
  word     totdlen;

  // ordered keys
  // terrible for resize and moving around
  // TODO: make array of struct? (bad access)
  uchar    klen[MAX_KEYS];
  char*    keys[MAX_KEYS];

  uint32_t ts  [MAX_KEYS];

  uchar    dlen[MAX_KEYS]; // inline data: < 256 by design
  char*    data[MAX_KEYS];
} Buffer;

Buffer buffer = {0};


Buffer* FSinsert
(size_t klen, char* key,
 uint32_t ts, char type,
 size_t dlen, char* data)
{
  int z;
  uchar i= 0, l= klen;
  uchar len;
  signed char r;

  // TODO: handle overflow
  if (buffer.n >= MAX_KEYS) return 0;
    
  // simple insert sort
  while(i < buffer.n) {
    len= buffer.klen[i];
    if (len < (l= klen)) l= len;

    // TODO: need to be MORE advanced
    // TODO: include opt timestamp, or default to 0
    
    if ((r= memcmp(key, buffer.keys[i], l)) < 0) break;
    if (r==0 && klen < len) break;

    // if (buffer.ts[i]      <=> ...)
    // if (buffer.deleted[i] <=> ...)

    ++i;
  }
  // insert at i location
  // TODO: irritating, use array of struct?
  z= buffer.n-i;
  memmove(buffer.klen + i + 1, buffer.klen + i, sizeof(buffer.klen[i])*z);
  memmove(buffer.keys + i + 1, buffer.keys + i, sizeof(buffer.keys[i])*z);
  memmove(buffer.ts   + i + 1, buffer.ts   + i, sizeof(buffer.ts  [i])*z);
  //memmove(buffer.type + i + 1, buffer.type + i, sizeof(buffer.type[i])*z);
  memmove(buffer.dlen + i + 1, buffer.dlen + i, sizeof(buffer.dlen[i])*z);
  memmove(buffer.data + i + 1, buffer.data + i, sizeof(buffer.data[i])*z);
  
  buffer.klen[i]= klen;
  buffer.keys[i]= key;
  buffer.ts  [i]= ts;
  //buffer.type[i]= type;
  buffer.dlen[i]= dlen;
  buffer.data[i]= data;

  if (buffer.maxklen < klen) buffer.maxklen= klen;
  buffer.totklen+= klen;
  buffer.totdlen+= dlen;
  ++buffer.n;

  return &buffer;
  (void)type;
}

// packpage: pack buffered entries into a page, from start.
//   page   256 bytes
//   start  the buffer index to begin at: the entries an earlier
//          page had no room for
//
// Returns: the buffer index of the first entry that didn't fit
//   (the next page's start), 0 if all are packed
uchar packpage(char* page, uchar start) {
  uchar towrite_skipoff = 0, towrite_dataoff= 0, dataoff= 0,
    z= 0, n= 0, plen= 0, flen= 0, j, tslen;
  char *pkey= 0, *firstKey= 0;
  uchar ts[5];
  word saved= 0;
  
  bzero(page, 256);
  
  // header: page[2..3] is the next sector in the keys' order,
  // TODO: not known until the pages are written (0)
  page[z++]= '$'+128;
  page[z++]= 'I'+128;
  z+= 2;

  printf("--- Packer\n");
  for(j=start; j<buffer.n; ++j) {
    uchar prefix= 0; // This works, but TODO: compress
    char* key= buffer.keys[j];
    uchar klen= buffer.klen[j];
    // data: then a timestamp too, at least one byte (fe: ts 0)
    uchar data= buffer.dlen[j] != 0;
    int need;

    // TODO: LevelDB allows a (single) empty key! 
    if (!key || !klen) { printf("  %%NO KEY: %u %p %u\n", j, key, klen); continue; }

    // the timestamp's bytes (reversed: the newest first)
    tslen= data? (uchar*)qoaq(ts, ~buffer.ts[j]) - ts: 0;
    need= 3 + klen + tslen + buffer.dlen[j];
    
    // max of prev and current key len
    if (klen <= plen) plen= klen;
    //    if (pkey) while(prefix < plen && pkey[prefix]==key[prefix]) ++prefix;
    if (pkey) while(prefix < plen && pkey[prefix]==key[prefix]) ++prefix;
    need-= prefix;

    // one byte kept for the END marker
    if (255-z < need) { printf(" =NEED : %3u\n", need); break; }

    towrite_skipoff= z;
    page[z++]= 0; // <skipoff>

    // TODO: delete marker - set hi bit!
    page[z++]= prefix; // <prefixlen>

    towrite_dataoff= z;
    page[z++]= 0; // dataoff
    
    memcpy(page + z, buffer.keys[j] + prefix, buffer.klen[j] - prefix);
    z+= buffer.klen[j] - prefix;

    // --- DATAOFF (or keyend)
    // - timestamp
    dataoff= 0;

    if (data) {
      printf("DATA!!![ %u %u %p]", buffer.ts[j], buffer.dlen[j], buffer.data[j]);
      dataoff= z;
      memcpy(page + z, ts, tslen); // REVERSE ORDER!
      z+= tslen;

      // - typedatalen 0 if deleted ??? TODO:
      //assert(buffer.dlen[j] < 42); // LOL, unless we have stream-multipages
      //p= woaq(page + z, buffer.dlen[j] + 1); // typedatalen TODO: buffer.type type

      // - actual data
      memcpy(page + z, buffer.data[j], buffer.dlen[j]);
      z+= buffer.dlen[j];
    }

    // Update forward pointers
    page[towrite_skipoff]= z;
    page[towrite_dataoff]= dataoff;

    // store previous
    if (pkey != firstKey) free(pkey);
    plen= klen; pkey= key;

    // set first
    if (!firstKey) { firstKey= key; flen= klen; }

    ++n;
    
    printf("  %3d: %02x-%02x %3d   p%2u %2d ", j,
	   towrite_skipoff, z,z-towrite_skipoff, prefix, klen);
    { uchar i= prefix; while(i--) putchar('.'); }
    fputqsn(key+prefix, klen-prefix, stdout);
    printf("\t  @%02x DATA[%u]: ", dataoff, buffer.dlen[j]);
    fputqsn(buffer.data[j], buffer.dlen[j], stdout);
    nl();

    saved+= prefix;

    // cleanup
    buffer.keys[j]= NULL;
    free(buffer.data[j]); buffer.data[j]= NULL;
  }

  // END marker (should already be 0!)
  page[z]= 0;

  // TODO: 2 byte CRC of the page, add 2 bytes at end to make it 0x0000

  // return inext index to process, or 0 if done
  j= (j >= buffer.n)? 0: j;

  // - print stats
  // TODO: add to "super index"
  printf(" =USED : %3u\n =SAVED: %3u\n =COUNT: %3u\n =FIRST: ",
    z, saved, n); fputqsn(firstKey, flen, stdout);
  printf("\n =LAST : "); fputqsn(pkey, plen, stdout);
  printf("\n =INEXT: %3u\n\n", j);
  
  // cleanup
  free(firstKey);
  if (pkey != firstKey) free(pkey);
  // TODO: really needed?
  if (j) buffer.keys[j-1]= NULL;

  return j;
}

void printPage() {
  uchar i;
  // overestimate; gives some slack!
  int z= buffer.totdlen + buffer.totklen + buffer.n * (256 / MAX_KEYS) + 4;
  printf("==== OAFS PAGE: n: %2d maxklen: %2d totklen: %3d totdlen: %3d est: %3d\n",
	 buffer.n, buffer.maxklen, buffer.totklen, buffer.totdlen, z);
  for(i=0; i<buffer.n; ++i) {
    printf("%2d:", buffer.klen[i]);
    fputqsnw(buffer.keys[i], buffer.klen[i], stdout, 20);
    //printf("  %5x %02x  %2d:", buffer.ts  [i], buffer.type[i], buffer.dlen[i] );
    printf("  %5x %2d:", buffer.ts[i], buffer.dlen[i] );
    fputqsnw(buffer.data[i], buffer.dlen[i], stdout, 20);
    nl();
  }
}
  

// Assummes:
//  "KEY DATA....\n"
//
// NOTE: No space in KEY, and no \n in DATA. lol
// Returns: number of page
unsigned int insertlines(char* name) {
  FILE* f= strcmp(name, "-")==0? stdin: fopen(name, "r");
  char type= 0, *s= 0;
  size_t z= 0;
  word npages= 0;
  int len;
  char *data, *ks, *ds;
  word ts;
  
  //assertptr(f);
  //printf("file=%s\n", name);
  //f= strcmp(name, "-")==0? stdin: fopen(name, "r");
  //printf("file=%s p=%x\n", name, f);
  do {
    // TODO: nono on cc65
    //printf("getline>>>\n");
    len= getline(&s, &z, f);
    //printf("<<<getline\n");
    // truncate ending \n
    if (len >=0 && s[len-1]==10) s[--len]= 0;

    data= strchr(s, ' ');
    if (data) *data++= 0;
    
    // data now points to char after ' ' or '\0'

    ts= 0;
    type= 0;

    // TODO: inserting NULL is same a delete? THINK!
    ks= len>=0? strdup(s): NULL;
    ds= len>=0 && data && *data? strdup(data? data: ""): NULL;

    //printf("%3ld:KEY=%s\t%3ld:DATA=%s\n", ks? strlen(ks): 0, ks, ds? strlen(ds): 0, ds);
    printf("%3d:KEY=%s\t%3d:DATA=%s\n", (int)(ks? strlen(ks): -1), ks, (int)(ds? strlen(ds): -1), ds);

  retry:
    
    if (len < 0 || !FSinsert(strlen(s), ks, ts, type, ds? strlen(ds): 0, ds)) {
      char* page= calloc(256, 1);
      word inext;

      printf("\n%%Overflow - FLUSH buffer\n");

      inext= 0;
      do {
        // always packs a page
        inext= packpage(page, inext);
        ++npages;

        // try to parse
        printf(">>>>>> PAGE\n");
        parsepage(page);
        
        // no more
      } while (inext);

      // TODO: instead of looping till none, shift them up, and refill
      
      buffer.n= 0;

      // TODO: save "page"
      
      free(page);

      if (len < 0) break;

      // TODO: limit?
      // Need to retry
      goto retry;
    }

  } while(1);

  free(s);
  //  if (f != stdin) fclose(f);

  return npages;
}

#ifdef OAFS_TEST

// oafs_check: pack the buffer into pages, parse them back.
//
// Returns: the FAILs.
//
// Each entry parsed must be the buffer's next one (the buffer is
// sorted): the same key, the same data. The pages are counted in
// oafs_npages.
word oafs_npages= 0;

long oafs_check(void) {
  // the buffer's entries, copied: packpage frees them
  static char* ekey[MAX_KEYS], * edata[MAX_KEYS];
  static word eklen[MAX_KEYS], edlen[MAX_KEYS];
  static uint32_t ets[MAX_KEYS];
  char page[256], key[256];
  word n= buffer.n, i, k= 0, inext= 0;
  long nbad= 0;

  for(i= 0; i < n; ++i) {
    eklen[i]= buffer.klen[i];
    ekey[i]= malloc(eklen[i] + 1);
    memcpy(ekey[i], buffer.keys[i], eklen[i]);
    ets[i]= buffer.ts[i];
    edlen[i]= buffer.dlen[i];
    edata[i]= malloc(edlen[i] + 1);
    memcpy(edata[i], buffer.data[i]? buffer.data[i]: "", edlen[i]);
  }

  do {
    uchar o, next;

    inext= packpage(page, inext);
    ++oafs_npages;

    // each entry: the key reconstituted, the data
    for(o= 4; (next= parseentry(page, o)); o= next, ++k) {
      memcpy(key + entry.prefix, entry.key, entry.klen - entry.prefix);
      if (k < n && entry.klen == eklen[k] && !memcmp(key, ekey[k], eklen[k])
          && entry.ts == ets[k] && entry.dlen == edlen[k]
          && !memcmp(entry.data, edata[k], edlen[k]))
        continue;

      if (++nbad <= 5) {
        fprintf(stderr, "  FAIL page %u @%02x entry %u: key[%u] ", oafs_npages, o, k, entry.klen);
        fputqsn(key, entry.klen, stderr);
        fprintf(stderr, " ts %x data[%u] ", entry.ts, entry.dlen);
        fputqsn(entry.data, entry.dlen, stderr);
        if (k < n) {
          fprintf(stderr, "\n    want key[%u] ", eklen[k]);
          fputqsn(ekey[k], eklen[k], stderr);
          fprintf(stderr, " ts %x data[%u] ", ets[k], edlen[k]);
          fputqsn(edata[k], edlen[k], stderr);
        }
        fprintf(stderr, "\n");
      }
    }
  } while(inext);

  // every entry, once
  if (k != n) {
    fprintf(stderr, "  FAIL %u entries parsed, %u packed\n", k, n);
    ++nbad;
  }

  for(i= 0; i < n; ++i) { free(ekey[i]); free(edata[i]); }
  buffer.n= 0;
  return nbad;
}

// The test: ./oafs-test (oafs-orders.txt: TPC-H orders, 300 rows,
// "orderkey custkey|status|price|date", keys as text).
//
// No timestamps (0, one byte fe: a meaning may come later). Every
// 7th has no data, so no timestamp: a key only.
int main(int argc, char** argv) {
  FILE* f= fopen(argc > 1? argv[1]: "oafs-orders.txt", "r");
  char* s= 0, * data;
  size_t z= 0;
  long nbad= 0, nent= 0;
  int len;

  assertptr(f);
  while((len= getline(&s, &z, f)) >= 0) {
    if (len && s[len-1] == '\n') s[--len]= 0;
    if ((data= strchr(s, ' '))) *data++= 0;
    ++nent;
    if (!(nent % 7)) data= 0;

    // full: check it, empty it
    while(!FSinsert(strlen(s), strdup(s), 0, 0,
                    data? strlen(data): 0, data? strdup(data): 0))
      nbad+= oafs_check();
  }
  nbad+= oafs_check();

  fprintf(stderr, "oafs: %ld entries, %u pages, %ld FAILs\n", nent, oafs_npages, nbad);
  free(s);
  fclose(f);
  return nbad != 0;
}

#else // OAFS_TEST

#ifndef MAIN


#ifdef OSCAR64

// It gives me 0 for vic64...

//#pragma heapsize(4096)
#pragma heapsize(0)

int main(void) {
  int argc = 2;
  static const char* argv[] = { "oafs", "FIL.OAFS", NULL }; 

#else

int main(int argc, char** argv) {
  
#endif
// { // local start of function!
  word npages;
  char *xs;
  
#ifdef OSCAR64
  char* p= malloc(1);
  printf("Allocated 1 byte: %u\n", p);
  printf("Free Heap: %d bytes\n", heapfree()); 
#endif


  // also not on sim
  //dio_read(7, 42, argv);
	   
  printf("1111\n");
  assert(argc);
  printf("11212112\n");
#if 0

  oaf= fopen(argv[1], "r");

  printf("22222\n");
  assertptr(oaf);
  printf("333\n");

  xs= readsector(0, 0);
  printf("4444\n");
  
  printPage();
#endif
  printf("555\n");
  
  printf("argv %s\n", argv[2]);
  npages= insertlines(argc>2? (char*)argv[2]: "-");
  printf("pages= %u\n", npages);
    
  printf("666\n");
  
  //printPage();
  
  if (oaf) fclose(oaf);
  return 0;
}

#endif // OAFS_TEST
#endif // !MAIN
