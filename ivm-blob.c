// ivm-blob.c - the .ivm blob header: ONE definition for every reader and
// writer. Don't copy it, don't read it by byte offsets: #include this.
//   ivm.c        load_blob(), relocate(), the VM
//   ivm-gen.c    build_blob() writes it
//   ivm-print.c  ivm_dump_blob()
//   ivm-jit.c    sim_run_blob()
//   ivm-image.c  host_image()
//
// #include "ivm-blob.c" where needed (include guarded; needs uchar, word)

#ifndef IVM_BLOB_C
#define IVM_BLOB_C

// Adding a field: where it goes depends on what it is.
//
// relocate() walks words from &main on, adding the load base to each,
// until a 0000. That run is main..data, then the call vectors (right after
// this struct), then the string consts.
//
// - a count / plain value: before main (like memsz, pvec). After data it
//   would be relocated: pvec 0xff would become base + 0xff.
// - an offset into the blob: anywhere in main..data. Never 0.
//
// Nothing else to change: all the users above read this struct.
//
// (pvec went in before main, as it should. But ivm-print and the jit had
// their own copies then, and read every later field one word off.)
// flags: what the program needs of a backend
// - BLOB_SAFE: lisp tagged values (l.bnf SAFE): t is 1, car / cdr of t
//   must read nil (arm: not only cbz)
#define BLOB_SAFE 1
// - BLOB_SIGNED: math is signed (parse.x -DIVM_SIGNED, a grammar's
//   #signed: sql.bnf always). The tagged \ ops (\x \d \m \] \.) are
//   signed then, else unsigned; the arm JIT's plain < > } / % too
//   (TODO: the 6502 JIT's plain ones)
#define BLOB_SIGNED 2
// - BLOB_TYPED: car / cdr only ever of a cons or nil (a grammar's
//   #typed: hs.bnf, its types say so): no SAFE number / t test (arm:
//   the cbz and the ldr alone)
#define BLOB_TYPED 4

// Calls: 0xC0 + v, one byte, vectors 0..62. IVM_CALLX nn: a call of
// vector nn (2 bytes), nn < IVM_XVEC for now. Later nn could be the
// slots' 1-2 byte value: more functions (the JITs: 4095 in principle)
#define IVM_CALLX 0xFF
#define IVM_XVEC  240

typedef struct BlobHeader {
  // file identity (not relocated)
  char magic[4]; // "IVM\0"
  word len;      // total image size in bytes

  // counts (not relocated): before the reloc words
  word memsz;
  word constidx;
  word pvec;     // the one tail/recurse-proxy vector (T/R); 0xff: unused
  word flags;    // BLOB_SAFE ...

  // relocated offsets: the call table follows this struct in the image
  word main;
  word code;
  word call;
  word fp;
  word con;
  word data;
  word dataw;    // the data's word arrays: an offset, from it to len the
                 // GC scans by slot (strings, :char arrays, atoms before
                 // it: not; the atoms by their chain)
  word bssw;     // the bss's word arrays: an offset past len, as the
                 // array consts (ivm-gen.c bss_words_at). Its :char
                 // arrays below it (no values: the GC skips them)
} BlobHeader;

#endif // IVM_BLOB_C
