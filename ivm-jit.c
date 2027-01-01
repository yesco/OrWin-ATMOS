// JIT — load-time 6502 emitter
//
// switch(bytecode) → 6502 bytes into out[]. No intermediate ISA.
//
// ACC: A=lo X=hi (cc65 style). Y is temp.
// Pointer walks with op=*p++; PAR advances. No pc++ / pc+=2.
// JSR helpers share symbols with ivm-vm.asm / C.
//
// Opcode naming: base mnemonic + suffix
//   (none) abs   N imm   Z zp   X abs,X   Y abs,Y   A accumulator
//   ZX zp,X   ZY zp,Y   IX (zp,X)   IY (zp),Y   I (abs) indirect
//   Exception: the plain abs forms of AND/INC/DEC are AND_ INC_ DEC_
//
#ifdef VERBOSE
  #define JIT_TRACE 1   // per-op trace + disassembly; comment out for quiet
#endif


/*

INSTRUCTIONS: Keeps this section but keep updated for status

### Status

| Feature                  | Status |
|--------------------------|--------|
| Calls (vector table)     | **Done** — JMP + word table at start, JSR abs |
| Call frame               | **Done** — fixed addresses from frame_base, AX stored at fp+FR_ACC on entry |
| Compares `<` `=` `>`     | **Done** — boolean in ACC, UNSIGNED (needs testing) |
| Loops `t` / `n` / `B` | **Present** — unsigned. `t` closed by a `B` back to it (`while (v <= lim)`, i_exit_b): rotated too, the `B` has the test (loop_close), AX = v in the body and after. Stride loop (is_stride: body ends `U v s; B`): `U` leaves Y = lo, A = hi, the `B` tests those (`cmp/cpy`), body start has v in Y/A (lc_yas: `[` `]` index), `t` sets Y/A then JMPs to the test. Closed by `n`, rotated: `t` = JMP to the test in `n` (patched there, lc_loop[]), one compare per loop. The test always leaves the loop var in AX (cheaper: high byte first), so the body's load of it / `[` index is free; a `B` back to the body start loads it first (lc_ksa[]) |
| `G`                      | **Done** — keeps AX (CPX #$80 / TAY / CPX #0), as the contract says |
| `U`                      | Present |
| `+` `-` `&` `\|` `^`      | **Done** — const hi byte 0: `adc #n; bcc; inx` (`sbc`/`dex`, `and #n; ldx #0`, `ora`/`eor` lo only). Followed by `S d`: each byte straight into d, leaves Y = lo, A = hi (lc_yah): no TAY/TXA/TAX/TYA |
| `i` `j` `H`              | **Done** — char ++ --: INC / DEC lo only (a char var's hi byte is always 0); int* ++: += 2 |
| `u`                      | **Done** — like `t` but `<`: `for (i = a; i < n; i++)` without the n-1 temp (and right for n == 0) |
| Array `(` `)`            | Present (needs testing) |
| / * %                    | JSR helpers in **ivm-lib.asm**: ACC in $FE/$FF (tmp1/tmp2), the other operand in AX, result in AX; a const goes in AX (`*`: the multiplier, fewer rounds) |
| `A` array swap           | **Done** — `t = a[i]; a[i] = a[j]; a[j] = t;` (int*): AS ($FA/$FB) = &a[j], AI = &a[i] (cache), 2 x 3 (zp),Y moves; AX = old a[i] for the `S t` |
| Element cache            | **Done** — `( ) [ ]` use their own zp pointer arrayindexing ($FC/$FD). AI = &base[idx] is kept while base / idx are not written (no label, call, loop op between); `a[j+1]` after `L j + c S t` reuses it with Y + 2c (word arrays) |
| ZP optimisation          | **Done, one place** — emop2() + zpmap[] (see below) |
| Branch emit              | **Done** — emrel/empatch (local), emjump (bytecode target); forward short by estimate (JIT_BC_SCALE), retry if too far |
| ACC state                | **Done** — lc_axs: slot physically in AX while ACC is pending (`[` `]` index). acc_x0 (X = 0) / acc_z (Z = ACC==0, next op): zjp `beq`, G `bne`. acc_at AX/PEND/LOST + acc_s (slot AX equals) + acc_k (const). Every op declares its ivm-walk.c contract: acc_need (in: loads a pending const/slot, error if LOST), acc_keep, acc_drop/acc_lost, acc_ax, acc_ax_slot, acc_pk/acc_ps (lazy const/slot), acc_write. Undeclared op → `ACC use not declared`. Labels (prescan, lc_lbl) flush. Pending users: `+ - & \| ^` load from the source (no TXA), const folding (also `~`), `)` `]` store from the source. acc_dead(): KEEP ops (N O F) don't save a dead ACC. -z pointer ops `r w ' , @ !` use (slot),Y directly. Contract breaks fixed: Z N O G F s w , ! ; m |
| Runtime library          | **Done (untested)** — ivm-lib.asm: op* helpers, putchar/getchar trampolines, bump heap, opmemset (self-modified STA abs,Y; `m` with count > 256 or not const, const 1..256 is inline). Generated code calls ONLY these (+ zp), never cc65 lib |
| `-z[XX]` mem in zp       | **Done (untested)** — mem[] at XX, default: ends at target zp top |
| `-a XXXX` code org       | **Done (untested)** — implies -j (can't run code built for another address) |
| `-o file` save           | **Done (untested)** — [hdr][ivm-lib][mem image][strings][gap][JIT code], implies -j |
| `-t target`              | **Done (untested)** — sim6502 (sim65 hdr), atmos (.tap autorun), raw |
| zjp 0x80+rel             | **Done (untested)** — jump if ACC == 0; replaces the old 0x80..0xBF one-byte slot load |
| HOSTSIM (host)           | **Done** — not cc65: code runs in cpu6502.c (cycle exact), lib routines are C traps (0 cycles); sim_run_blob() |

### Zero page

No lc_zp flag any more. Every abs-form instruction goes through
emop2(op, addr): if addr < 256 and zpmap[op] != 0 the zero-page opcode
is emitted (2 bytes), else the absolute form (3 bytes).  zpmap[] is a
256 slot table indexed by the abs opcode, filled in zpmap_init().
Only plain abs → zp is mapped; abs,X / abs,Y are NOT (zp,X wraps at
$FF, abs,X does not).

### Branches

Sizes vary (zp/abs), so never hard-code a skip distance across an
emop2()/emit_alub() instruction.

  fix = emrel(BNE); ...variable size code...; empatch(fix);
      Local forward skip inside one op's template. Short branch,
      range checked (lc_err if > 127; cannot happen for templates).

  emjump(BNE, bc_target);  emjump(JMP, bc_target);
      Jump to a BYTECODE pc.
      - target already emitted (backward, i.e. loop close): exact
        distance known → short branch if it fits, else reversed
        branch + JMP abs. Unconditional is JMP abs. No fixup.
      - target not emitted yet (forward): short branch if the bytecode
        distance * JIT_BC_SCALE fits, else long form (reversed branch
        over a JMP abs); patched at the end (lc_fix). A short one that
        doesn't fit marks its op in lc_long[] ("this one failed") and
        ivm_jit() runs ivm_jit1() again. JMP stays JMP.

### Call vectors

Simplyfy function calling code:
- WHOLE code should start with NOP till you get odd address
- emit a JMP (opocode, single byte)
- now mark this location as subroutine addresses
- each 2 bytes is a jump vector directly to each funciton
- this is patched as we compie them in order, except the 0th which
  is the "main"
- for now, ingore the Pascall assign return value, but the slot is
  still there
- we don't need the fp, no need to save/restore, as we transpilie the
  code knowing the fp already!
- first in funciton: store AX to it's accumulator (fp+ accpos), fixed addresss
- codes '1'..'7' can be resolved directly,to addresses,
  as is '8' to first arg location
- function use JSR (mark+2*vector)

- implement '<' '=' and '>' please. '=' is trivial. '<' and '>' is just
  subtraction and test not ==

*/

#ifdef JIT

#include <stdio.h>
#include <string.h>
#include <ctype.h>

#include "ivm-walk.c"     // ivm_oplen, ivm_jump: label prescan

// the 6502 code's buffer (the host's, -o an image too): repl.l is 19K
#ifndef JIT_OUT_MAX
  #define JIT_OUT_MAX 32768
#endif

// HOSTSIM: not built by cc65 (host): the generated code runs in cpu6502.c,
// and the ivm-lib.asm routines are traps implemented in C (see the end of
// this file: sim_run_blob). -DNOHOSTSIM turns it off.
// (Not "SIM": that is the sim65 target in ivm-lib.asm.)
#if !defined(__CC65__) && !defined(NOHOSTSIM)
  #ifndef HOSTSIM
  #define HOSTSIM
  #endif
#endif

// INSTRUCTION: Keep all OPS defined on 6502 here
//   Don't randomly remove because not used "today"
//   Example: DEX you removed, why?
// Complete documented NMOS 6502 set. No raw opcode bytes in the code below.

// ADC
#define ADCN  0x69
#define ADCZ  0x65
#define ADCZX 0x75
#define ADC   0x6D
#define ADCX  0x7D
#define ADCY  0x79
#define ADCIX 0x61
#define ADCIY 0x71
// AND
#define ANDN  0x29
#define ANDZ  0x25
#define ANDZX 0x35
#define AND_  0x2D
#define ANDX  0x3D
#define ANDY  0x39
#define ANDIX 0x21
#define ANDIY 0x31
// ASL
#define ASLA  0x0A
#define ASLZ  0x06
#define ASLZX 0x16
#define ASL   0x0E
#define ASLX  0x1E
// branches
#define BCC   0x90
#define BCS   0xB0
#define BEQ   0xF0
#define BMI   0x30
#define BNE   0xD0
#define BPL   0x10
#define BVC   0x50
#define BVS   0x70
// BIT
#define BITZ  0x24
#define BIT   0x2C
// BRK
#define BRK   0x00
// flags
#define CLC   0x18
#define CLD   0xD8
#define CLI   0x58
#define CLV   0xB8
#define SEC   0x38
#define SED   0xF8
#define SEI   0x78
// CMP
#define CMPN  0xC9
#define CMPZ  0xC5
#define CMPZX 0xD5
#define CMP   0xCD
#define CMPX  0xDD
#define CMPY  0xD9
#define CMPIX 0xC1
#define CMPIY 0xD1
// CPX / CPY
#define CPXN  0xE0
#define CPXZ  0xE4
#define CPX   0xEC
#define CPYN  0xC0
#define CPYZ  0xC4
#define CPY   0xCC
// DEC / DEX / DEY
#define DECZ  0xC6
#define DECZX 0xD6
#define DEC_  0xCE
#define DEC_X 0xDE
#define DEX   0xCA
#define DEY   0x88
// EOR
#define EORN  0x49
#define EORZ  0x45
#define EORZX 0x55
#define EOR   0x4D
#define EORX  0x5D
#define EORY  0x59
#define EORIX 0x41
#define EORIY 0x51
// INC / INX / INY
#define INCZ  0xE6
#define INCZX 0xF6
#define INC_  0xEE
#define INC_X 0xFE
#define INX   0xE8
#define INY   0xC8
// JMP / JSR
#define JMP   0x4C
#define JMPI  0x6C
#define JSR   0x20
// LDA
#define LDAN  0xA9
#define LDAZ  0xA5
#define LDAZX 0xB5
#define LDA   0xAD
#define LDAX  0xBD
#define LDAY  0xB9
#define LDAIX 0xA1
#define LDAIY 0xB1
// LDX
#define LDXN  0xA2
#define LDXZ  0xA6
#define LDXZY 0xB6
#define LDX   0xAE
#define LDXY  0xBE
// LDY
#define LDYN  0xA0
#define LDYZ  0xA4
#define LDYZX 0xB4
#define LDY   0xAC
#define LDYX  0xBC
// LSR
#define LSRA  0x4A
#define LSRZ  0x46
#define LSRZX 0x56
#define LSR   0x4E
#define LSRX  0x5E
// NOP
#define NOP   0xEA
// ORA
#define ORAN  0x09
#define ORAZ  0x05
#define ORAZX 0x15
#define ORA   0x0D
#define ORAX  0x1D
#define ORAY  0x19
#define ORAIX 0x01
#define ORAIY 0x11
// stack
#define PHA   0x48
#define PHP   0x08
#define PLA   0x68
#define PLP   0x28
// ROL
#define ROLA  0x2A
#define ROLZ  0x26
#define ROLZX 0x36
#define ROL   0x2E
#define ROLX  0x3E
// ROR
#define RORA  0x6A
#define RORZ  0x66
#define RORZX 0x76
#define ROR   0x6E
#define RORX  0x7E
// RTI / RTS
#define RTI   0x40
#define RTS   0x60
// SBC
#define SBCN  0xE9
#define SBCZ  0xE5
#define SBCZX 0xF5
#define SBC   0xED
#define SBCX  0xFD
#define SBCY  0xF9
#define SBCIX 0xE1
#define SBCIY 0xF1
// STA
#define STAZ  0x85
#define STAZX 0x95
#define STA   0x8D
#define STAX  0x9D
#define STAY  0x99
#define STAIX 0x81
#define STAIY 0x91
// STX
#define STXZ  0x86
#define STXZY 0x96
#define STX   0x8E
// STY
#define STYZ  0x84
#define STYZX 0x94
#define STY   0x8C
// transfers
#define TAX   0xAA
#define TAY   0xA8
#define TSX   0xBA
#define TXA   0x8A
#define TXS   0x9A
#define TYA   0x98

// Branch conditions come in pairs differing by this bit (BNE<->BEQ etc).
#define BRFLIP 0x20

#ifndef HOSTSIM
extern ivmvar ivm_acc;                // jit_puts
#endif



// TODO: emit as native asm to USR using tmp1 as first arg, ACC as second
//   result in ACC: * / % outputnum

#ifndef HOSTSIM
extern void opputnum(void); // print AX; AX kept. there is like a 30 B variant!
extern void opmul(void);    // $FE/$FF OP AX -> AX
extern void opdiv(void);
extern void opmod(void);

// ivm-lib.asm: generated code must only call these (they are inside the
// image saved by -o). putchar/getchar trampolines hide the target.
extern void opputchar(void);  // A = char; A X Y preserved
extern void opgetchar(void);  // AX = char, $FFFF = EOF
extern void opputs(void);     // print string at AX; AX kept
extern void opprintstr(void); // JSR + inline string + 0; AX preserved
extern void opmalloc(void);   // AX = bytes -> AX = zeroed ptr (bump)
extern void opfree(void);     // AX = ptr (no-op)
extern void opcons(void);     // JT = car, AX = cdr -> AX = the cell
extern void opnth(void), opnthcdr(void);     // JT = n, AX = list -> AX
extern void opnthy(void), opnthcdry(void);   // the same, n in Y
extern void oplength(void);                  // AX = list -> AX
extern void opmember(void), opassoc(void);   // JT = item / key, AX = list
extern void opequal(void);                   // JT = a, AX = b -> t / nil
extern void opintern(void);   // JT = the anchor, AX = name -> AX (SAFE)
extern void opprin1(void);    // AX = a value, printed (SAFE)
extern void opreadline(void); // JT = buf, AX = size -> AX = its length
extern void opclomake(void);  // closures: args in ivmlib_args -> AX
// opclock opclocku: AX = ms / us (x 1, XY_CLOCK): ivm.c declares them
// (ivm_clock)
extern void opgc(void);       // x 2 (XY_GC): a collection -> AX = live cells
extern void opcloin(void), oprcin(void), opcloout(void);
extern void opmemset(void);   // A = fill, X = pages, Y = rest; see 'm'
extern uchar opmemset_adr[];  // its STA $xxxx,Y operand (self-modified)
// strings / memory (V $ x y): arguments in ivmlib_args (a0 a1 a2), AX out
extern uchar ivmlib_args[];
extern word ivmlib_libv[];    // x / y id 16 on: the routines' addresses
extern void opmove(void), opstrlen(void), opstrcmp(void), opstrncmp(void),
  opmemcmp(void), opstrchr(void), opmemchr(void), opstrcpy(void),
  opstrncpy(void);
#endif

// TODO: word oprandom(void): see my parse.asm in Meteoric C compiler


// TODO: this should be in asm,
//   this could be the base routine used by printinlinedstring
//   the asm should use ACC to be printing advancing it at END
//   it holds next byte, or for printinlined string,
//   the return address
#ifndef HOSTSIM
void jit_puts(void) {
  // print the string at ivm_acc (set by the P emitter)
  unsigned char *s = (unsigned char *)(unsigned)ivm_acc;
  if (!s) return;
  while (*s) putchar(*s++);
}


// JSR target. Return address on stack points at last byte of the JSR;
// the inline string follows. Walk it, print, then JMP to the byte after 0.
// Uses ZP $fe/$ff (same as tmp1/tmp2 in the emitter).
void printinlinedstring(void) {
  __asm__ ("pla");
  __asm__ ("sta $fe");
  __asm__ ("pla");
  __asm__ ("sta $ff");
  __asm__ ("inc $fe");
  __asm__ ("bne %g", pis_noinc);
  __asm__ ("inc $ff");
pis_noinc:
  __asm__ ("ldy #0");
  __asm__ ("lda ($fe),y");
  __asm__ ("beq %g", pis_done);
  __asm__ ("jsr _putchar");
  __asm__ ("inc $fe");
  __asm__ ("bne %g", pis_noinc);
  __asm__ ("inc $ff");
  __asm__ ("bne %g", pis_noinc);
pis_done:
  __asm__ ("inc $fe");
  __asm__ ("bne %g", pis_out);
  __asm__ ("inc $ff");
pis_out:
  __asm__ ("jmp ($fe)");
}
#endif // !HOSTSIM


#ifndef HOSTSIM
extern char* disasm(char* mc, char* end, char indent);
#endif


extern ivmvar ivm_zalloc(ivmvar n);
extern void   ivm_free(ivmvar p);


#ifdef HOSTSIM
  #include "cpu6502.c"

  // ivm-lib routines: trap addresses (cpu_trap runs them in C)
  enum {
    SIM_opputnum = 0xFF00, SIM_opmul, SIM_opdiv, SIM_opmod,
    SIM_opputchar, SIM_opgetchar, SIM_opputs, SIM_opprintstr,
    SIM_opmalloc, SIM_opfree, SIM_optimed,
    SIM_opmove, SIM_opstrlen, SIM_opstrcmp, SIM_opstrncmp, SIM_opmemcmp,
    SIM_opstrchr, SIM_opmemchr, SIM_opstrcpy, SIM_opstrncpy, SIM_opwrite,
    SIM_opcsvread, SIM_opcsvprint, SIM_opcsvopen,
    SIM_opcons, SIM_opnth, SIM_opnthy, SIM_opnthcdr, SIM_opnthcdry,
    SIM_oplength, SIM_opmember, SIM_opassoc, SIM_opequal,
    SIM_opintern, SIM_opprin1, SIM_opreadline,
    SIM_opclomake, SIM_opcloin, SIM_oprcin, SIM_opcloout,
    SIM_opclock, SIM_opgc, SIM_opclocku, SIM_opwb, SIM_opwbone,
    SIM_end
  };
  #define SIM_ivmlib_args  0xFDF0        // their arguments (a0 a1 a2)
  // opmemset is real 6502 code (its loop costs cycles): sim_memset[] at
  // $FE00, below the traps. Same bytes as _opmemset in ivm-lib.asm.
  #define SIM_opmemset     0xFE00
  #define SIM_opmemset_adr 0xFE06
  // writing an image (ivm-image.c, -o): the lib's addresses in the
  // image, from ivm-lib-TARGET.bin (hl_ref: also notes it's needed); else
  // the traps
  static uchar *hl_lib;
  static word hl_sym(const char *name);
  static word hl_ref(const char *name);
  static uchar hl_has(const char *name);         // the lib has it
  static uchar hl_in(const char *name);          // the image has it
  static word hl_at(word a);                      // lib address a: needed
  static word hl_vec(const char *name, uchar i);   // word i of a lib table
  #define REF(f) (hl_lib ? hl_ref("_" #f) : (word)SIM_##f)
  char *disasm(char *mc, char *end, char indent);   // HOSTSIM: cpu6502.c
#else
  #define REF(f) ((word)(unsigned long)(void *)(f))
#endif

// zero-page scratch word (lo at tmp1, hi at tmp2) — single named base, not magic 0xfe elsewhere
static uchar tmp1 = 0xfe;
static uchar tmp2 = 0xff;
// zero-page array element pointer ( ) [ ]: only these use it, so it
// survives lib calls and shifts (the element cache, lc_ai_*)
static uchar arrayindexing = 0xfc;
#define AI   arrayindexing
#define _AIZ  "\xFC"                     // AI, AI + 1 in templates
#define _AIZ1 "\xFD"
// second element pointer: 'A' (array swap) a[j]
static uchar arrayswap = 0xfa;
#define AS   arrayswap
#define ZPTOP 0xfa          // -z: mem[] ends below this

// element cache: AI == &base[idx] (kind 'w': word ops ( ), Y = 2*off;
// 'b': byte ops [ ], ptr = (idx lo, base hi + idx hi), Y = base lo).
// Dropped at labels, calls, loop ops and writes to base or idx.
// lc_rel: slot t == mem[src] + c ("L j + c S t": a[j+1] is a[j], Y + 2c)
static uchar lc_ai_kind, lc_ai_base, lc_ai_idx;
static uchar lc_rel_t = 0xff, lc_rel_src, lc_rel_c;
static uchar lc_plus_src = 0xff, lc_plus_c;   // ACC == mem[src] + c (this op)

static uchar *lc_out;
static word   lc_at, lc_max;
static word  *lc_map, lc_mapn, lc_mem;
static uchar  lc_err;         // set when a short branch is out of range

// forward branch: short if the target looks near, estimated as bytecode
// distance * JIT_BC_SCALE code bytes. A short one that doesn't fit when
// patched marks its op in lc_long[] and the whole JIT runs again.
#define JIT_BC_SCALE 4

typedef struct { word at, bc_target, bc_from; uchar sh; } LcFix;

// forward branches to patch: the host's as many as repl.l needs
#ifdef __CC65__
  #define LC_NFIX 256
#else
  #define LC_NFIX 4096
#endif
static LcFix lc_fix[LC_NFIX];
static word  lc_nfix;
static word  lc_bc;           // bytecode pc of the current op
static const uchar *lc_code;  // the bytecode
static word lc_len;           // its length
static uchar *lc_long;        // ops whose forward branches must be long
#define IS_LONG(bc) (lc_long && (lc_long[(bc) >> 3] & (1 << ((bc) & 7))))

// jump vector table at start of code (word per vector)
static word  lc_vecmark;      // offset in out[] of vector table
static word  lc_main_at;      // output offset where main trampoline landed
static word  lc_exit_at;      // the exit stub (a q below main), 0xffff: none
static word  lc_main_bc;      // bytecode offset of main (set by caller)
static word  lc_jmp_at;       // output offset of the startup JMP operand
static word  lc_out_org;      // absolute base of out[]
static uchar lc_ncall;
static uchar lc_cur_frame;    // frame_base of function being compiled
static const uchar *lc_fbase; // frame_base[v]
static uchar lc_pvec;         // the proxy vector (T uses it; see h.pvec)
static uchar lc_semi;         // a ; in the code: FR_VAL is read
static uchar lc_rs[16][4], lc_nrs; // R's saves waiting for their call: fsz nn frame push
#ifdef JIT_R_SWAP
static uchar lc_rpush;        // R saves whose args S pushes (proxy -> stack)
#endif
static const word  *lc_vec_bc;// bytecode entry pc per vector


// abs opcode → zero-page opcode, indexed by opcode. 0 = no zp variant.
static uchar zpmap[256];

static void zpmap_init(void) {
  if (zpmap[LDA]) return;     // already done
  zpmap[ORA]  = ORAZ;
  zpmap[ASL]  = ASLZ;
  zpmap[BIT]  = BITZ;
  zpmap[AND_] = ANDZ;
  zpmap[ROL]  = ROLZ;
  zpmap[EOR]  = EORZ;
  zpmap[LSR]  = LSRZ;
  zpmap[ADC]  = ADCZ;
  zpmap[ROR]  = RORZ;
  zpmap[STY]  = STYZ;
  zpmap[STA]  = STAZ;
  zpmap[STX]  = STXZ;
  zpmap[LDY]  = LDYZ;
  zpmap[LDA]  = LDAZ;
  zpmap[LDX]  = LDXZ;
  zpmap[CPY]  = CPYZ;
  zpmap[CMP]  = CMPZ;
  zpmap[DEC_] = DECZ;
  zpmap[CPX]  = CPXZ;
  zpmap[SBC]  = SBCZ;
  zpmap[INC_] = INCZ;
}

static void em(uchar b) {
  if (lc_at < lc_max) lc_out[lc_at] = b;
  lc_at++;
}
static void em2(uchar a, uchar b) { em(a); em(b); }

// forced absolute form (JSR / JMP and anything without a zp variant)
static void ema(uchar op, word addr) {
  em(op);
  em((uchar)(addr & 0xff));
  em((uchar)(addr >> 8));
}

// op + address: abs opcode given; zero-page form used when addr is 0..255
// and the opcode has one.
static void emop2(uchar op, word addr) {
  uchar z = zpmap[op];
  if (z && addr < 256) em2(z, (uchar)addr);
  else ema(op, addr);
}

// Reverse a branch opcode (flip the condition bit).
static uchar rev_branch(uchar bop) { return (uchar)(bop ^ BRFLIP); }

// ---- local forward branch (inside one op's template) -------------------
//   fix = emrel(BNE);  ...code of any size...;  empatch(fix);
static word emrel(uchar bop) {
  em(bop); em(0);
  return (word)(lc_at - 1);          // offset of the operand byte
}
static void empatch(word fix) {
  word d = (word)(lc_at - fix - 1);  // distance from after the operand
  if (d > 127) { lc_err = 1; return; }
  if (fix < lc_max) lc_out[fix] = (uchar)d;
}

// ---- jump to a bytecode pc ---------------------------------------------
// bop = a branch opcode, or JMP for unconditional.
// Already-emitted target (loop close): exact, short if it fits, no fixup.
// Not emitted yet (forward): long form, absolute address patched at the end.
static void ksa_check(word bc_target);
static void emjump(uchar bop, word bc_target) {
  word t = (bc_target < lc_mapn) ? lc_map[bc_target] : 0xffff;
  word at;
  LcFix *f;

  ksa_check(bc_target);

  if (t != 0xffff) {
    if (bop == JMP) { ema(JMP, (word)(lc_out_org + t)); return; }
    {
      int off = (int)t - (int)(lc_at + 2);
      if (off >= -128 && off <= 127) { em2(bop, (uchar)off); return; }
    }
    em2(rev_branch(bop), 3);                  // far: skip over the JMP
    ema(JMP, (word)(lc_out_org + t));
    return;
  }

  // a fixup: patched at the end
  if (lc_nfix >= LC_NFIX) {
    if (!lc_err) printf("%%JIT: too many forward branches (LC_NFIX)\n");
    lc_err = 1;
    return;
  }
  f = &lc_fix[lc_nfix++];
  f->bc_target = bc_target;
  f->bc_from = lc_bc;

  // short: the offset patched
  if (bop != JMP && !IS_LONG(lc_bc) &&
      (long)(bc_target - lc_bc) * JIT_BC_SCALE <= 127) {
    em2(bop, 0);
    f->at = (word)(lc_at - 1);
    f->sh = 1;

  // long: the opposite cond skips a JMP, its address patched
  } else {
    if (bop != JMP) em2(rev_branch(bop), 3);
    em(JMP);
    at = lc_at;
    em(0); em(0);
    f->at = at;
    f->sh = 0;
  }
}


// consts are not in an image's mem[] (from lc_kcut on: their values are
// immediates); a read of one from memory sets lc_kread: lay out again with them
static uchar lc_kcut = 0xff, lc_kread;

// closures: the regions' descriptors (their descriptor value, address)
#define LC_NCLO 8
static uchar lc_nclo;
static word lc_clod[LC_NCLO], lc_cloa[LC_NCLO];

static word slotlo(uchar s) {
  if (s >= lc_kcut) lc_kread = 1;
  return (word)(lc_mem + ((word)s << 1));
}
static word slothi(uchar s) { return (word)(slotlo(s) + 1); }

static uchar lc_constidx;     // first constant slot (255 = none)
static word *lc_constmem;     // mem array with constant values filled

static int is_const(uchar s) {
  return lc_constidx != 255 && s >= lc_constidx && lc_constmem;
}

static word const_val(uchar s) { return lc_constmem[s]; }

// byte slots: hi byte always 0. A slot is a byte slot unless some op
// writes a word to it (S I J U C M H ' , t), or it is a frame header
// (call: ret, prev, ACC). Only 's' 'i' 'j' 'Z' 'Y' 'F' write them. Prescan.
static uchar lc_wword[32];
static void wword(uchar s) { lc_wword[s >> 3] |= (uchar)(1 << (s & 7)); }
static int is_byte(uchar s) {
  return !is_const(s) && !(lc_wword[s >> 3] & (1 << (s & 7)));
}
// mem[s] < 256 for sure
static int hi0(uchar s) {
  return is_const(s) ? const_val(s) < 256 : is_byte(s);
}


// ACC = constant. Equal bytes (0, $FFFF, $0101...) → LDA #; TAX.
static void emit_load_const(word v) {
  uchar lo = (uchar)(v & 0xff), hi = (uchar)(v >> 8);
  em2(LDAN, lo);
  if (lo == hi) em(TAX); else em2(LDXN, hi);
}

// ---- templates: 6502 code as data (see "rules" below) -------------
//
// emit_tpl interprets one; TPL(t, slots) emits a template t (a string
// literal) on the slot operands slots, TPLOP the same for an ALU op.
static void emit_tpl(const uchar *t, uchar len, const uchar *p, uchar op);
// template inputs from C: Y offsets (R_YK R_YJ), the zp pointer at the
// start (R_ZAI / R_ZAS change it), the bytecode target (R_BRD)
static uchar lc_ty0, lc_ty1, lc_tzp = 0xfc;
static word  lc_tdest;
#define TPL(t, p)       emit_tpl((const uchar *)(t), sizeof(t) - 1, p, 0)
#define TPLOP(t, p, op) emit_tpl((const uchar *)(t), sizeof(t) - 1, p, op)

// opcodes as strings: templates are concatenated string literals
#define _ADC    "\x6D"
#define _ADCN   "\x69"
#define _ASLA   "\x0A"
#define _BEQ    "\xF0"
#define _CPX    "\xEC"
#define _CPY    "\xCC"
#define _CMP    "\xCD"
#define _BCC    "\x90"
#define _BCS    "\xB0"
#define _BNE    "\xD0"
#define _CLC    "\x18"
#define _CMPN   "\xC9"
#define _DEC    "\xCE"
#define _DEX    "\xCA"
#define _DEY    "\x88"
#define _EORN   "\x49"
#define _INC    "\xEE"
#define _INX    "\xE8"
#define _INY    "\xC8"
#define _JSR    "\x20"
#define _LDA    "\xAD"
#define _LDAIY  "\xB1"
#define _LDAAY  "\xB9"
#define _LDXAY  "\xBE"
#define _LDAN   "\xA9"
#define _LDAZ   "\xA5"
#define _CPXN   "\xE0"
#define _LDXZ   "\xA6"
#define _LDY    "\xAC"
#define _LSRZ   "\x46"
#define _ROLZ   "\x26"
#define _LSRA   "\x4A"
#define _RORA   "\x6A"
#define _RTS    "\x60"
#define _SBC    "\xED"
#define _SEC    "\x38"
#define _LDX    "\xAE"
#define _LDXN   "\xA2"
#define _ANDN   "\x29"
#define _LDYN   "\xA0"
#define _ORAZ   "\x05"
#define _PHA    "\x48"
#define _PLA    "\x68"
#define _ROLA   "\x2A"
#define _STA    "\x8D"
#define _STAIY  "\x91"
#define _STAAY  "\x99"
#define _STAZ   "\x85"
#define _STX    "\x8E"
#define _STXZ   "\x86"
#define _STY    "\x8C"
#define _STYZ   "\x84"
#define _TAX    "\xAA"
#define _TAY    "\xA8"
#define _TXA    "\x8A"
#define _JMP    "\x4C"
#define _TYA    "\x98"
#define _TMP1   "\xFE"                    // zp tmp1 / tmp2 (operands)
#define _TMP2   "\xFF"
// slot specs (after an abs op or R_ALU): which slot, lo / hi
#define RLO1    "\x01"                    // slot operand 1: lo / hi
#define RHI1    "\x11"
#define RLO2    "\x02"                    // slot operand 2
#define RHI2    "\x12"
#define RLOV    "\x03"                    // return value cell (FR_VAL)
#define RHIV    "\x13"
#define RS_HI   0x10                      // spec: hi byte
#define RS_VAL  3                         // spec: the return value cell
#define RLOA    "\x04"                    // the pending ACC (const / slot)
#define RHIA    "\x14"
#define RS_ACC  4
#define RLOM    "\x05"                    // opmemset_adr: the routine's STA
#define RHIM    "\x15"                    // operand (+ 1)
#define RS_MSA  5
#define RKA1    "\x06"                    // (abs,Y) address: slot 1's const
#define RKK     "\x07"                    // abs address: slot 1 + slot 2,
#define RS_KK   7                         // both consts (a[k])
#define RKW     "\x08"                    // ... slot 1 + 2 * slot 2 (word
#define RKWH    "\x18"                    // a[k], a static struct's s.f)
#define RS_KW   8
#define RKA3    "\x09"                    // slot 1 + 1's const as the address
#define RS_KA3  9                         // (abs,Y too: a striped hi)
#define RK32    "\x0A"                    // that + slot 2, consts (the hi
#define RS_K32  10                        // byte of a striped a[k])
#define RKA     "\x0B"                    // abs address: slot 1's const
#define RKAH    "\x1B"                    // (+ 1: its hi), poke(k, v)
#define RS_KA   11

// library routines (JSR n, rule_ref)
#define LIB_PUTCHAR 0
#define LIB_PUTNUM  1
#define LIB_PUTS    2
#define LIB_FREE    3
#define LIB_MALLOC  4
#define LIB_MUL     5
#define LIB_DIV     6
#define LIB_MOD     7
#define LIB_PRINTSTR 8
#define LIB_MEMSET  10
#define LIB_GETCHAR 11
#define LIB_TIMED   9
#define LIB_MULDIV  0xFF                  // MUL / DIV / MOD by the op
#define L_PUTCHAR   "\x00"
#define L_PUTNUM    "\x01"
#define L_PUTS      "\x02"
#define L_FREE      "\x03"
#define L_MALLOC    "\x04"
#define L_MUL       "\x05"
#define L_PRINTSTR  "\x08"
#define L_MEMSET    "\x0A"
#define L_GETCHAR   "\x0B"
#define L_TIMED     "\x09"
#define L_MULDIV    "\xFF"

// actions: the opcodes a 6502 does not have (columns 2, 3, F; not LDX #)
#define A_ALU    0x0F                     // ALU op of the op, + slot spec
#define A_PEND0  0x02                     // LDA lo / hi of the pending ACC
#define A_PEND1  0x12
#define A_PTR    0x22                     // zp pointer = mem[slot 1]
#define A_INC1   0x32                     // mem[slot 1]++
#define A_PATCH  0x42                     // the forward branch lands here
#define A_ELW    0x52                     // AI = &slot1[slot2], word
#define A_ELB    0x62                     // ... uchar
#define A_YK0    0x72                     // LDY #lc_ty0 / #lc_ty0 + 1
#define A_YK1    0x82
#define A_TOP    0x92                     // loop top ...
#define A_BACK   0xB2                     // ... branch back to it: + brop
#define A_STR    0xC2                     // the inline string, 0 too
#define A_PATCHU 0xD2                     // A_PATCH the one under the top
#define A_LD2    0xE2                     // AX = mem[slot 2] (emit_load_slot)
#define A_LDO    0xF2                     // LDA #operand byte 1
#define A_NOW    0x03                     // acc_need() here
#define A_LD1    0x13                     // AX = mem[slot 1]
#define A_REP    0x23                     // next len bytes, lc_rn times
#define A_SUB8   0x33                     // lc_rn -= 8
#define A_LDYRN  0x43                     // LDY #lc_rn
#define A_YJ0    0x53                     // LDY #lc_ty1 / #lc_ty1 + 1
#define A_YJ1    0x63
#define A_ZAI    0x73                     // (zp),Y / zp ops: on AI / AS
#define A_ZAS    0x83
#define A_BRD    0x93                     // emjump(op, lc_tdest): + op
#define A_FOLD   0xA3                     // ACC = const ACC op const slot 1
#define A_CARRY  0xB3                     // CLC for +, SEC for -
#define A_ELBK   0xC3                     // Y = idx lo, A = idx hi + base hi
                                          // -> the next abs,Y's hi (STA)
// ... the same as template strings
#define R_ALU    "\x0F"
#define R_PEND0  "\x02"
#define R_PEND1  "\x12"
#define R_PTR    "\x22"
#define R_INC1   "\x32"
#define R_PATCH  "\x42"
#define R_ELW    "\x52"
#define R_ELB    "\x62"
#define R_YK0    "\x72"
#define R_YK1    "\x82"
#define R_TOP    "\x92"
#define R_BACK   "\xB2"
#define R_STR    "\xC2"
#define R_PATCHU "\xD2"
#define R_LD2    "\xE2"
#define R_LDO    "\xF2"
#define R_NOW    "\x03"
#define R_LD1    "\x13"
#define R_REP    "\x23"
#define R_SUB8   "\x33"
#define R_LDYRN  "\x43"
#define R_YJ0    "\x53"
#define R_YJ1    "\x63"
#define R_ZAI    "\x73"
#define R_ZAS    "\x83"
#define R_BRD    "\x93"
#define R_FOLD   "\xA3"
#define R_CARRY  "\xB3"
#define R_ELBK   "\xC3"
#define _TZP     "\x00"                   // zp op on the pointer (zp), + 1
#define _TZP1    "\x01"

static void emit_load_slot(uchar s) {
  if (is_const(s)) { emit_load_const(const_val(s)); return; }
  emop2(LDA, slotlo(s));
  emop2(LDX, slothi(s));
}
static void emit_store_slot(uchar s) { TPL(_STA RLO1 _STX RHI1, &s); }
static void emit_load0(void) { em2(LDAN, 0); em(TAX); }


#ifdef JIT_TAIL_PHA
// emit_tail_unstack — emit the shared T-tailcall argument unstacker.
// Pops nn pushed words off the hardware stack into nn consecutive
// mem[] slots, from the last pushed down to the first.
//
// Returns: its own address (out_org-relative), for the JSR at each
// call site.
//
// Entry (set by the caller, see case 'T'): tmp1/tmp2 = address of the
// first destination slot; Y = 2*nn-1 (the last slot's hi-byte offset).
// Each push was lo then hi (PHA; TXA; PHA), so pops come back hi
// first, in reverse order — matching Y counting down by 2 per slot.
//
// JSR itself pushed a return address on top of the caller's pushed
// args (lo on top, then hi): stash it first so the pops below see
// the real args, and restore it (hi then lo, so RTS finds lo on top
// again) right before returning. arrayindexing's cells: free here,
// never live across a tailcall.
static word emit_tail_unstack(void) {
  word at = (word)(lc_out_org + lc_at), loop_at, b;
  uchar r1 = arrayindexing, r2 = (uchar)(arrayindexing + 1);

  em(PLA);
  em2(STAZ, r1);
  em(PLA);
  em2(STAZ, r2);

  loop_at = lc_at;
  em(PLA);
  em2(STAIY, tmp1);
  em(DEY);
  em(PLA);
  em2(STAIY, tmp1);
  em(DEY);
  b = lc_at;
  em(BPL);
  em((uchar)(loop_at - b - 2));

  em2(LDAZ, r2);
  em(PHA);
  em2(LDAZ, r1);
  em(PHA);
  em(RTS);
  return at;
}
#endif

// abs opcode → immediate form, 0 if none. Column D: imm = abs - 4
// (not STA); LDY CPY CPX (AC CC EC): - 12; LDX: LDXN
static uchar immop(uchar ins) {
  switch (ins & 15) {
  case 0xD: return (uchar)(ins == STA ? 0 : ins - 4);
  case 0xC: return (uchar)(ins >= LDY ? ins - 12 : 0);
  case 0xE: return (uchar)(ins == LDX ? LDXN : 0);
  }
  return 0;
}

// ACC = ACC OP mem[s]  (ADC/SBC/AND/ORA/EOR abs).
// CLC/SEC emitted by caller when needed (+/-). Reuse for logical ops too.
static void emit_alub(uchar ins, uchar s, uchar hi);

// mem[s]++ (word)
static void emit_inc(uchar s) { TPL(_INC RLO1 _BNE _INC RHI1 R_PATCH, &s); }

// zp pointer holding mem[s] for (zp),Y: with -z the slot itself, else a
// copy in tmp1/tmp2 (clobbers A)
static uchar emit_ptr(uchar s) {
  if (slotlo(s) < 0xff) return (uchar)slotlo(s);
  emop2(LDA, slotlo(s)); em2(STAZ, tmp1);
  emop2(LDA, slothi(s)); em2(STAZ, tmp2);
  return tmp1;
}

// reg OP (lo or hi byte of mem[s]); const-aware. For ADC/SBC/AND/ORA/EOR
// (on A) and CMP (A) / CPX (X). CLC/SEC by caller.
static void emit_alub(uchar ins, uchar s, uchar hi) {
  if (is_const(s) && immop(ins)) {
    word v = const_val(s);
    em2(immop(ins), (uchar)(hi ? (v >> 8) : (v & 0xff)));
  } else {
    emop2(ins, hi ? slothi(s) : slotlo(s));
  }
}

// UNSIGNED 16-bit compare: C = (mem[lim] >= mem[slot]).
// CMP on the low byte starts the carry chain (same as SEC;SBC, 1 byte
// shorter), SBC on the high byte finishes it. Only A is clobbered.
// after a compare: [? ...] then zjp or G, no label between, ACC read by
// neither path? -> the branch target, *skip = bytes to eat, *brc = the
// branch on C = !cond (BCS: jump if !cond, BCC: if cond); else 0xffff
static int acc_unread(word bc);
static int is_label(word bc);
static word fuse_branch(word nb, uchar *skip, uchar *brc) {
  const uchar *c = lc_code;
  word i = nb, t;
  uchar k = 0, jz;
  while (i < lc_len && c[i] == '?' && k < 3) {
    if (is_label(i)) return 0xffff;
    i++; k++;
  }
  if (i >= lc_len || is_label(i)) return 0xffff;
  if ((uchar)(c[i] - 0x80) < 64) { jz = 1; *skip = (uchar)(i - nb + 1); }
  else if (c[i] == 'G' && i + 1 < lc_len) { jz = 0; *skip = (uchar)(i - nb + 2); }
  else return 0xffff;
  t = ivm_jump(c + i, i);
  if (t >= lc_len || !acc_unread((word)(nb + *skip)) || !acc_unread(t))
    return 0xffff;
  // value = cond if k even; zjp jumps if value == 0, G if value != 0
  *brc = (uchar)((jz ^ (k & 1)) ? BCS : BCC);
  return t;
}

// flags of a - b (C = a >= b): A only, consts as immediates
static void emit_sub_flags(uchar a, uchar b) {
  uchar sa[2];
  sa[0] = a; sa[1] = b;
  TPL(_LDA RLO1 _CMP RLO2 _LDA RHI1 _SBC RHI2, sa);
}

// for-loop test (in 'n' only, 't' jumps to it): branch back to bytecode
// pc body while mem[slot] <= lim, else fall through (loop done). UNSIGNED.
// ax = 0: lim - slot (10 cycles), AX not touched.
// ax = 1: the body starts by reading the loop var: AX = mem[slot] first,
//   then CPX/CMP, which only read A and X (13-14 cycles, the body's load
//   is free):  CPX hi; BNE t; CMP lo; t:   C = AX >= lim, Z = AX == lim
//   Const lim: i <= lim  <=>  i < lim+1 (folded here): emit_below_const.
// 't' closed by a 'B' back to it (while (v <= lim)): its exit, else 0xffff.
// Rotated like the for loop ('n'), the 'B' has the test (no increment).
#define IS_LOOP(o) ((o) == 't' || (o) == 'u')     // u: < (exclusive)
static word i_exit_b(word i) {
  const uchar *c = lc_code;
  word t = ivm_jump(c + i, i);
  if (t >= 2 && t <= lc_len && c[t - 2] == 'B' && (word)(t - c[t - 1]) == i)
    return t;
  return 0xffff;
}

// t / u at i a loop head? Closed by an 'n' or a 'B' back to it. Else it
// is an if (l < r) / while with a mark before it: compare and branch
static int is_loop_head(word i) {
  const uchar *c = lc_code;
  word ex = ivm_jump(c + i, i);
  if (ex < 2 || ex > lc_len) return 0;
  if (c[ex - 2] == 'n' && (word)(ex - c[ex - 1]) == i) return 1;
  return i_exit_b(i) == ex;
}

// stride loop: 't' at ibc closed by "U v s; B" (v its loop var, the 'B' no
// jump target): 'U' leaves Y = lo, A = hi, the 'B' tests those
static int is_label(word bc);
static int is_stride(word ibc) {
  const uchar *c = lc_code;
  word ex = i_exit_b(ibc);
  return ex != 0xffff && ex >= ibc + 9 && c[ex - 5] == 'U' &&
         c[ex - 4] == c[ibc + 1] && !is_label((word)(ex - 2));
}

// reg hi / reg lo < v (const): to body (backward). Common case first:
//   v lo == 0:  CPhi #h; BCC body                      (5 c, 4 B)
//   v hi == 0:  CPhi #0; BNE exit; CPlo #l; BCC body   (hi below: never)
//   near body:  CPhi #h; BCC body; BNE exit; CPlo #l; BCC body  (5 c, 10 B)
//   far body:   CPhi #h; BCC go; BNE exit; CPlo #l; BCS exit; go: JMP body
static void emit_below_const(uchar cphi, uchar cplo, word v, word body) {
  word t = body < lc_mapn ? lc_map[body] : 0xffff, fx, fgo, fx2;
  em2(cphi, (uchar)(v >> 8));
  if (!(uchar)v) { emjump(BCC, body); return; }
  if (!(v >> 8)) {
    fx = emrel(BNE);
    em2(cplo, (uchar)v);
    emjump(BCC, body);
    empatch(fx);
    return;
  }
  if (t != 0xffff && (int)t - (int)(lc_at + 8) >= -128) {   // both short
    emjump(BCC, body);
    fx = emrel(BNE);
    em2(cplo, (uchar)v);
    emjump(BCC, body);
    empatch(fx);
    return;
  }
  fgo = emrel(BCC);
  fx = emrel(BNE);
  em2(cplo, (uchar)v);
  fx2 = emrel(BCS);
  empatch(fgo);
  emjump(JMP, body);
  empatch(fx); empatch(fx2);
}

// Y = lo, A = hi of the loop var: to body while <= lim (as emit_loop_test)
// excl ('u'): while < lim
static void emit_loop_test_ya(uchar lim, word body, uchar excl) {
  if (is_const(lim)) {
    word v = const_val(lim);
    if (excl) { if (v) emit_below_const(CMPN, CPYN, v, body); return; }
    if (v == 0xffff) { emjump(JMP, body); return; }   // always true
    emit_below_const(CMPN, CPYN, (word)(v + 1), body);
  } else {
    TPL(_CMP RHI1 _BNE _CPY RLO1 R_PATCH, &lim);
    if (!excl) emjump(BEQ, body);
    emjump(BCC, body);
  }
}

static void emit_loop_test(uchar slot, uchar lim, word body, uchar ax,
                           uchar excl) {

  if (!ax) {
    if (excl) { emit_sub_flags(slot, lim); emjump(BCC, body); }
    else      { emit_sub_flags(lim, slot); emjump(BCS, body); }
    return;
  }
  emit_load_slot(slot);
  if (is_const(lim)) {
    word v = const_val(lim);
    if (excl) { if (v) emit_below_const(CPXN, CMPN, v, body); return; }
    if (v == 0xffff) { emjump(JMP, body); return; }   // always true
    emit_below_const(CPXN, CMPN, (word)(v + 1), body);
  } else {
    TPL(_CPX RHI1 _BNE _CMP RLO1 R_PATCH, &lim);
    if (!excl) emjump(BEQ, body);                     // == (Z only if hi ==)
    emjump(BCC, body);                                // <
  }
}

// open loops: 't' emits "JMP test" with an empty operand, its 'n' patches
// it (loops nest, so this is a stack). ibc = bytecode pc of the 't'.
#define MAX_LOOPS 8
typedef struct { word ibc, at; uchar ax; } LcLoop;
static LcLoop lc_loop[MAX_LOOPS];
static uchar lc_nloop;

// patch the JMP of the open loop at 't' ibc to here (its test); its ax
static uchar loop_close(word ibc) {
  uchar k;
  LcLoop *l;
  for (k = lc_nloop; k-- > 0; ) {
    l = &lc_loop[k];
    if (l->ibc != ibc) continue;

    // its JMP: to here
    if (l->at + 1 < lc_max) {
      word abs = (word)(lc_out_org + lc_at);
      lc_out[l->at]     = (uchar)(abs & 0xff);
      lc_out[l->at + 1] = (uchar)(abs >> 8);
    }
    lc_nloop = k;
    return l->ax;
  }
  return 0;
}

// open the loop at 't' ibc: its JMP's address is at lc_at
static void loop_open(word ibc, uchar ax) {
  LcLoop *l;
  if (lc_nloop == MAX_LOOPS) { printf("%%JIT: loops nested too deep\n"); return; }
  l = &lc_loop[lc_nloop++];
  l->ibc = ibc; l->at = lc_at; l->ax = ax;
}

// "AX == mem[slot]" at a label. lc_ksa[]: such labels; every jump there
// makes it true, so the load at the label is free:
// - loop body start: only entered from the 'n' test, which leaves the loop
//   var in AX ('t' adds these)
// - a label starting with a slot load, reached only by fall-through and
//   'B' (a while head), if the fall-in has AX == slot: each 'B' loads it
//   unless AX already has it (prescan adds, the label keeps or drops them)
typedef struct { word bc; uchar slot, b; } LcKsa;          // b: by 'B'
static LcKsa lc_ksa[MAX_LOOPS * 4];
static uchar lc_nksa;

// a new "AX == mem[slot]" label (the caller checks there is room)
static void ksa_add(word bc, uchar slot, uchar b) {
  LcKsa *q = &lc_ksa[lc_nksa++];
  q->bc = bc; q->slot = slot; q->b = b;
}
// the one at bc, 0 if none
static LcKsa *ksa_at(word bc) {
  uchar k;
  for (k = 0; k < lc_nksa; k++) if (lc_ksa[k].bc == bc) return &lc_ksa[k];
  return 0;
}


// Byte element pointer like emit_belem_ptr, index in Y (lo) and A (hi)
//   T_BTAIL: AI hi = base hi + index hi, Y = base lo (slot 1: base)
#define T_BTAIL _CLC _ADC RHI1 _STAZ _AIZ1 _LDY RLO1
static void emit_belem_ptr_ya(uchar base) { TPL(_STYZ _AIZ T_BTAIL, &base); }

// Byte element pointer like emit_belem_ptr, index already in AX
static void emit_belem_ptr_ax(uchar base) {
  TPL(_STAZ _AIZ _TXA T_BTAIL, &base);
}

// Word indexing address calculation
//
// AI = mem[base] + 2*mem[idx]   (clobbers A, X, Y)
// TODO: this is very expensive, we should pass in the size
//   if we know it, also, have a byte operator. If size < 256 bytes
//   then we can simplify to simple LDA (base),Y !
static void emit_elem_ptr_zp(uchar zp, uchar base, uchar idx);
static void emit_elem_ptr(uchar base, uchar idx) {
  emit_elem_ptr_zp(AI, base, idx);
}
// the same into any zp pointer
static void emit_elem_ptr_zp(uchar zp, uchar base, uchar idx) {
  uchar sa[2];
  if (is_const(idx)) {
    // constant index folds into one add
    word v = (word)(const_val(idx) << 1);
    emit_load_slot(base);
    em(CLC);
    em2(ADCN, (uchar)(v & 0xff)); em2(STAZ, zp);
    em(TXA);
    em2(ADCN, (uchar)(v >> 8));   em2(STAZ, zp + 1);
    return;
  }
  // idx*2 (lo kept in Y, hi in zp + 1), then + base
  sa[0] = base; sa[1] = idx;
  lc_tzp = zp;
  TPL(_LDA RLO2 _ASLA _TAY _LDA RHI2 _ROLA _STAZ _TZP1
      _CLC _TYA _ADC RLO1 _STAZ _TZP _LDAZ _TZP1 _ADC RHI1 _STAZ _TZP1, sa);
  lc_tzp = AI;
}

// Byte indexing address calculation
//
// (AI),Y == &((uchar*)mem[base])[mem[idx]]   (clobbers A, Y; X kept)
// ptr = (idx_lo, base_hi+idx_hi), Y = base_lo: the indexed mode does the
// lo add + carry for free.
static void emit_belem_ptr(uchar base, uchar idx) {
  uchar sa[2];
  sa[0] = base; sa[1] = idx;
  TPL(_LDA RLO2 _STAZ _AIZ _LDA RHI2 T_BTAIL, sa);
}

// ---- ACC state: where the IVM ACC is, and what is known about it --------
// Per op contract: ivm-walk.c "ACC contract" (in / KEEP SLOT NEW UNDEF).
//
//   acc_at  ACC_AX    ACC is in A/X
//           ACC_PEND  not loaded yet: it is the const acc_k (acc_hk), or
//                     mem[acc_s]. acc_need() emits the load, only if asked.
//           ACC_LOST  an op destroyed it (UNDEF): acc_need() reports it
//   acc_hk/acc_k  ACC == const acc_k        (in AX or pending)
//   acc_s         ACC == mem[acc_s], 0xff = no
//
// Every op says what it does with ACC; nothing is special-cased in the loop:
//   in:  acc_need()         ACC must be in A/X now (loads a pending one)
//        or look at acc_at / acc_hk / acc_s and do better (immediates...)
//   out: acc_keep()         unchanged: a pending ACC stays pending
//        acc_drop()         about to be overwritten: pending load not emitted
//        acc_ax()           new value in A/X, nothing known about it
//        acc_ax_slot(s)     new value in A/X, == mem[s]
//        acc_pk(v)          new value: the const v (load later, if needed)
//        acc_ps(s)          new value: mem[s] (load later, if needed)
//        acc_lost()         destroyed (UNDEF)
//   acc_write(s)  before the op writes mem[s]: a pending mem[s] is loaded
//                 first, and "ACC == mem[s]" is forgotten
// Labels (jump targets, function entries): acc_label() emits a pending load
// BEFORE the label (so only fall-through runs it), then ACC is in AX with
// nothing known. lc_lbl[] has every label (prescan, ivm-walk.c ivm_jump).
// Stores through pointers ( ! , w ) ] m ) keep what is known about ACC:
// they store ACC itself. With & of a variable (` in the code: lc_alias)
// they may hit mem[]: the element cache goes (its idx), m A forget ACC.
// An op that calls none of these is reported ("ACC not declared").
enum { ACC_AX, ACC_PEND, ACC_LOST };
static uchar acc_at, acc_hk, acc_s;
// with ACC in AX: acc_x0  X == 0 (ACC is a byte), kept by KEEP ops
//                 acc_z   Z == (ACC == 0): set by an op for the NEXT op only
//                 (lc_z: taken over at the start of each op). 2: X is NOT
//                 set (byte in A only): next op is a zjp after which ACC
//                 is dead, it uses BEQ and then drops ACC
static uchar acc_x0, acc_z, lc_z;
// lc_axs: the slot physically in AX at this op's start, also when ACC is
// pending elsewhere (a const after 't': AX still = the loop var). Valid
// while no code is emitted after it was taken (lc_axs_at), 0xff unknown.
static uchar lc_axs;
static word  lc_axs_at;
// stride loop (while ... { body; U v s; B }): the test is on Y = lo, A = hi
// of v, as left by the 'U'. lc_yas: the slot in Y/A at this op's start
// (the body start, lc_ya_bc), valid like lc_axs while no code is emitted.
static uchar lc_yas, lc_ya_next;
static word  lc_yas_at, lc_ya_bc;
// Y = lo, A = hi of slot lc_yah ("op v; S d" leaves them), valid while no
// code is emitted (lc_yah_at == lc_at) and the op is not a label
static uchar lc_yah = 0xff;
static word  lc_yah_at = 0xffff;

// ---- element cache (AI) -------------------------------------------------
static void ai_drop(void) { lc_ai_kind = 0; lc_rel_t = 0xff; }
static uchar lc_alias;      // ` in the code: & of a variable (prescan)
// AI == &base[idx] already? -> its Y offset (0 or, via lc_rel, 2*c), else
// 0xff
static uchar ai_hit(uchar kind, uchar base, uchar idx) {
  if (lc_ai_kind != kind || lc_ai_base != base) return 0xff;
  if (lc_ai_idx == idx) return 0;
  if (kind == 'w' && idx == lc_rel_t && lc_rel_src == lc_ai_idx)
    return (uchar)(lc_rel_c << 1);
  return 0xff;
}
// AI = &((word*)base)[idx] (or a cached one): its Y offset
static uchar ai_word(uchar base, uchar idx) {
  uchar y = ai_hit('w', base, idx);
  if (y != 0xff) return y;
  emit_elem_ptr(base, idx);
  if (!is_const(idx)) { lc_ai_kind = 'w'; lc_ai_base = base; lc_ai_idx = idx; }
  else lc_ai_kind = 0;
  return 0;
}
// (AI),Y = &((uchar*)base)[idx]: the pointer (or cached), then Y
static void ai_byte(uchar base, uchar idx) {
  if (ai_hit('b', base, idx) == 0xff) {             // the helpers set Y
    if (lc_axs == idx) emit_belem_ptr_ax(base);       // index in AX
    else if (lc_yas == idx) emit_belem_ptr_ya(base);  // in Y/A (stride)
    else emit_belem_ptr(base, idx);
    if (!is_const(idx)) { lc_ai_kind = 'b'; lc_ai_base = base; lc_ai_idx = idx; }
    else lc_ai_kind = 0;
    return;
  }
  if (is_const(base)) em2(LDYN, const_val(base));
  else                emop2(LDY, slotlo(base));
}

static word  acc_k;
static uchar lc_acc_said;   // acc_* calls by the current op
static uchar lc_op;         // current op (messages)
static uchar *lc_lbl;       // label bitmap, one bit per bytecode pc

static int is_label(word bc);
static int yah_is(uchar s) {
  return lc_yah == s && lc_yah_at == lc_at && !is_label(lc_bc);
}
// a jump lands on bc (a loop back, a branch), not only a call: every
// function's entry is a label (is_label), this is the real join
static uchar is_jump_to(const uchar *code, word len, word bc) {
  word i, n, t;

  for (i = 0; i < len; i += n) {
    if (!(n = ivm_oplen(code + i))) n = 1;
    t = IS_LOOP(code[i]) && is_loop_head(i) ? (word)(i + 4)
        : code[i] == 'n' ? 0xffff : ivm_jump(code + i, i);
    if (t == bc) return 1;
  }
  return 0;
}

static int is_label(word bc) {
  return lc_lbl != 0 && (lc_lbl[bc >> 3] & (1 << (bc & 7)));
}

// emit a pending load (no message if lost)
#ifdef HOSTSIM
static uchar lc_arm;          // the arm codegen (ivm-jit.c's end) uses this
static void arm_acc_load(void);
#endif
static void acc_flush(void) {
  #ifdef HOSTSIM
  if (lc_arm) {                                    // arm: into x0
    if (acc_at == ACC_PEND) { arm_acc_load(); acc_at = ACC_AX; acc_x0 = 0; }
    return;
  }
  #endif
  if (acc_at == ACC_PEND) {
    if (!acc_hk && yah_is(acc_s)) { em(TAX); em(TYA); }    // Y/A: 4c, 2 B
    else if (acc_hk) emit_load_const(acc_k); else emit_load_slot(acc_s);
    acc_at = ACC_AX; acc_x0 = 0;
  }
}
static void acc_need(void) {
  lc_acc_said++;
  if (acc_at == ACC_LOST) {
    printf("%%JIT: '%c' at bc %u needs ACC, but it was lost\n",
      lc_op, (unsigned)lc_bc);
    acc_at = ACC_AX; acc_x0 = 0;
  }
  acc_flush();
}
static void acc_keep(void) { lc_acc_said++; }
static void acc_drop(void) {
  lc_acc_said++;
  acc_at = ACC_LOST; acc_hk = 0; acc_s = 0xff;
}
static void acc_lost(void) { acc_drop(); }
static void acc_ax(void) {
  lc_acc_said++;
  acc_at = ACC_AX; acc_hk = 0; acc_s = 0xff; acc_x0 = 0;
}
// AX = a byte result, X = 0 (z: and Z == (ACC == 0) for the next op)
static void acc_ax_byte(uchar z) { acc_ax(); acc_x0 = 1; acc_z = z; }
static void acc_ax_slot(uchar s) {
  acc_ax();
  acc_s = s;
  if (is_const(s)) { acc_hk = 1; acc_k = const_val(s); }
}
static void acc_pk(word v) {
  lc_acc_said++;
  acc_at = ACC_PEND; acc_hk = 1; acc_k = v; acc_s = 0xff;
}
static void acc_ps(uchar s) {
  lc_acc_said++;
  if (acc_at == ACC_AX && acc_s == s) return;     // already in AX
  if (is_const(s)) { acc_pk(const_val(s)); return; }
  acc_at = ACC_PEND; acc_hk = 0; acc_s = s;
}
static void acc_write(uchar s) {
  lc_acc_said++;
  if (acc_s != s) return;
  if (acc_at == ACC_PEND && !acc_hk) acc_flush();  // old mem[s] into AX
  acc_s = 0xff;
}
static void emit_acc_double(void);
static void emit_lda_pend(uchar hi);
static int jit_rule_k(uchar rop, uchar op, const uchar *p);
static uchar lc_rn;            // the rules' shift count (0xff: a variable)
static uchar lc_rskip;         // bytecode bytes a rule ate after its op
static word  lc_libtop;        // the highest lib routine a JSR went to
static uchar lc_signed;        // BLOB_SIGNED: the tagged \ ops signed
static uchar aj_signed;        // BLOB_SIGNED, arm: signed math (\ tagged, the
                               // plain < > } / %, . prints signed)
#ifdef JIT_TAIL_PHA
static word  lc_tail_sub;      // the shared tail-unstack routine; 0xffff: unused
#endif
static word  lc_apply_jmp;     // e f: JMP (tmp1), 0xffff: unused
static word  lc_apply_ptab;    // ... each vector's first earlier param's address
static word  lc_apply_vtab;    // ... each vector's entry: out[] offset (filled at the end)
// main's global inits done at JIT time (init_fold): into lc_initmem,
// the mem[] the program starts with (the -o image, the simulator's); 0: not
static word *lc_initmem;
static uchar lc_ifold, lc_ifk; // folding; ACC known: lc_ifv
static uchar lc_main_vec;      // main's vector if it folds, else 0xff
static word  lc_ifv;
// ACC <<= n / >>= n, n const. NEW. Folded, by 0, by 16+, << 1 here,
// else the { } rules, by lc_rn = n
static void emit_shift(uchar right, uchar n) {
  uchar sa[1];

  // const: fold
  if (acc_at == ACC_PEND && acc_hk) {
    acc_pk(n > 15 ? 0 : right ? (word)(acc_k >> n) : (word)(acc_k << n));
    return;
  }

  // by 0, by 16+: 0, << 1: ACC + ACC
  if (!n) { acc_need(); return; }
  if (n > 15) { acc_drop(); emit_load0(); acc_ax(); acc_x0 = 1; return; }
  if (n == 1 && !right) { emit_acc_double(); return; }

  // the rules
  lc_rn = n; sa[0] = 0;
  jit_rule_k(right ? '}' : '{', right ? '}' : '{', sa);
}
// n if v == 1 << n, else 0xff
static uchar log2w(word v) {
  uchar n;
  for (n = 0; n < 16; n++) if (v == (word)(1u << n)) return n;
  return 0xff;
}

// ACC *= 2 (i+i, i*2, 2*i): from the pending slot, or in AX. NEW
static void emit_acc_double(void) {
  if (acc_at == ACC_PEND && !acc_hk)
    TPL(_LDA RLO1 _ASLA _TAY _LDA RHI1 _ROLA _TAX _TYA, &acc_s);
  else {
    acc_need();
    TPL(_ASLA _TAY _TXA _ROLA _TAX _TYA, 0);
  }
  acc_ax();
}

static void acc_label(void) {
  acc_flush();
  acc_at = ACC_AX; acc_hk = 0; acc_s = 0xff; acc_x0 = 0;
}

// a jump to a while head (lc_ksa, b) must arrive with AX == its slot. Catches
// a jump op the prescan (ivm-walk.c ivm_jump) does not know.
static void ksa_check(word bc_target) {
  LcKsa *q = ksa_at(bc_target);
  if (q && q->b && !(acc_at == ACC_AX && acc_s == q->slot))
    printf("%%JIT: jump to bc %u without AX == slot %u\n",
           (unsigned)bc_target, q->slot);
}

// ACC is not read from bc on: an op that sets it comes first (ivm-walk.c
// contract: "- SLOT/NEW/UNDEF"), a KEEP op needn't save a dead ACC.
//
// Ops that neither read nor set it are walked over, _ and B followed
// (the exit of a loop: "primes: ", the jump over an else). W is not one:
// the JITs print it from ACC's register.
static int acc_unread(word bc) {
  uchar op, k;
  word n;

  for (k = 0; k < 64 && bc < lc_len; k++) {      // (B loops: give up)
    op = lc_code[bc];
    if (op < 32 || strchr("09Q12345678@r'l([aKLCUIJijH;tuvnV$D", op)) return 1;
    if (op == '_' || op == 'B') { bc = ivm_jump(lc_code + bc, bc); continue; }
    if (!strchr(" \x7fNOYZ\"", op) || !(n = ivm_oplen(lc_code + bc))) return 0;
    bc += n;
  }
  return 0;
}
static int acc_dead(word bc) {
  return bc < lc_len && !is_label(bc) && acc_unread(bc);
}
static int is_fn_entry(word bc);
// label whose first op doesn't read ACC (not a function entry: that one
// stores AX): jumps to it and code falling into it needn't load ACC
static int acc_free_label(word bc) {
  return !is_fn_entry(bc) && bc != lc_main_bc && acc_unread(bc);
}

// lo / hi byte of a pending ACC (const or slot) into A: LDA #k / LDA slot
static void emit_lda_pend(uchar hi) {
  if (acc_hk) em2(LDAN, (uchar)(hi ? acc_k >> 8 : acc_k));
  else        emop2(LDA, hi ? slothi(acc_s) : slotlo(acc_s));
}

// mem[s] usable as a zero-page pointer: (zp),Y straight on the slot

static int is_fn_entry(word bc) {
  word k;
  if (!lc_vec_bc) return 0;
  for (k = 0; k < lc_ncall; k++)
    if (lc_vec_bc[k] == bc) return 1;
  return 0;
}

// Layout at out_org:
//   NOPs until odd address
//   JMP + vec[0..n)   ; JMP operand is vec[0] (main), filled at main entry
//   code...
// No forward calls / recursion: callee is compiled first, so vec[v] is already set.
// Call = JSR abs from vec[v]. No call fixup list.
// Frames: frame_base[v] known at transpile; entry stores AX to fp+FR_ACC.
#define FR_ACC 3
#ifndef FR_VAL
#define FR_VAL 1
#endif
#ifndef FR_RET
#define FR_RET  0
#define FR_PREV 2
#endif

// JSR to vector v's function (its entry patched into lc_vecmark)
static void emit_jsr_vec(uchar v) {
  word dest = 0;
  if (lc_vecmark + v * 2 + 1 < lc_max)
    dest = (word)(lc_out[lc_vecmark + v * 2]
               | (lc_out[lc_vecmark + v * 2 + 1] << 8));
  if (!dest)
    printf("%%JIT: call vec %u before definition\n", v);
  ema(JSR, dest);
}

// R: frame slot v is saved (not FR_RET FR_PREV: JSR's return is on
// the stack; FR_VAL only if a ; reads it)
static int r_keep(uchar v) {
  return v != FR_RET && v != FR_PREV && (v != FR_VAL || lc_semi);
}

// R: slot s onto the stack / back. Lo then hi, a byte slot's hi (0)
// not at all. A only
static void emit_rpush(uchar s) {
  emop2(LDA, slotlo(s)); em(PHA);
  if (!is_byte(s)) { emop2(LDA, slothi(s)); em(PHA); }
}
static void emit_rpop(uchar s) {
  if (!is_byte(s)) { em(PLA); emop2(STA, slothi(s)); }
  em(PLA); emop2(STA, slotlo(s));
}

// R's save, self: is slot s read after its call (bytecode from: just
// past the call)? Then it's saved, else it needn't be.
//
// Conservative: the code from the call to the function's end, from a
// loop's start if a jump back crosses the call. A read: a short load
// of it, 8 1..7 ;, a slot operand naming it (IVM_EACH_SLOT; not the
// slot S Z Y s write, not C's target), a T or an R call for the
// proxy's slots (they read it). & of a variable anywhere: every slot
// (a pointer may read it).
static int r_live(word from, uchar s, uchar pfp) {
  word pc, n, e, st = from, t;
  const uchar *q;
  uchar op, w;
  if (lc_alias) return 1;
  for (e = from; e < lc_len && !is_fn_entry(e); e++) ;

  // in a loop: from its start
  for (pc = from; pc < e; pc += n) {
    if (!(n = ivm_oplen(lc_code + pc))) n = 1;
    t = ivm_jump(lc_code + pc, pc);
    if (t < st) st = t;
  }

  // the reads
  for (pc = st; pc < e; pc += n) {
    op = lc_code[pc];
    if (!(n = ivm_oplen(lc_code + pc))) n = 1;
    if (op < 32) { if (op == s) return 1; continue; }
    if (op >= 0x80 || op == '"') continue;
    if (op == '8' || (op >= '1' && op <= '7'))
      { if (s == (uchar)(lc_cur_frame + FR_ACC + (op == '8' ? 0 : op - '0'))) return 1; continue; }
    if (op == ';') { if (s == (uchar)(lc_cur_frame + FR_VAL)) return 1; continue; }
    if ((op == 'T' || (op == 'R' && (lc_code[pc + 1] & 0x80))) &&
        s > pfp + FR_ACC && s <= pfp + FR_ACC + 8) return 1;
    if ((op == 'e' || op == 'f') && lc_fbase &&
        s > lc_fbase[lc_code[pc + 2]] + FR_ACC &&
        s <= lc_fbase[lc_code[pc + 2]] + FR_ACC + 8) return 1;
    if (op == 'y' && (lc_code[pc + 1] == XY_APPLY || lc_code[pc + 1] == XY_RCALL)) return 1;
    w = (uchar)(strchr("SZYsC", op) != 0);          // its first: written
    IVM_EACH_SLOT(lc_code + pc, q,
      if (w) w = 0; else if (*q == s) return 1);
  }
  return 0;
}

// R's save at bc (its operands at p): just past its call (saves and
// calls nest)
static word r_call_end(const uchar *p) {
  word bc = (word)(p - lc_code - 1), n;
  uchar d = 0;
  for (; bc < lc_len; bc += n) {
    if (!(n = ivm_oplen(lc_code + bc))) n = 1;
    if (lc_code[bc] != 'R') continue;
    if (!(lc_code[bc + 1] & 0x80)) d++;
    else if (!--d) return (word)(bc + n);
  }
  return lc_len;
}

// R's save: frame sfp's kept slots (fsz), then the proxy's nn - 1
// staged args (an outer call's, nested); self (sfp the current
// frame): only the ones read after the call (r_live, from). A only:
// AX kept (Y holds A)
static void emit_rsave(uchar sfp, uchar fsz, uchar pfp, uchar nn, word from) {
  uchar k, y = acc_at == ACC_AX, self = sfp == lc_cur_frame, any = 0;
  for (k = 0; k < fsz; k++)
    if (r_keep(k) && (!self || r_live(from, (uchar)(sfp + k), pfp))) any = 1;
  for (k = 0; (uchar)(k + 1) < nn; k++)
    if (!self || r_live(from, (uchar)(pfp + FR_ACC + 1 + k), pfp)) any = 1;
  if (!any) return;
  if (y) em(TAY);
  for (k = 0; k < fsz; k++)
    if (r_keep(k) && (!self || r_live(from, (uchar)(sfp + k), pfp))) emit_rpush((uchar)(sfp + k));
  for (k = 0; (uchar)(k + 1) < nn; k++)
    if (!self || r_live(from, (uchar)(pfp + FR_ACC + 1 + k), pfp)) emit_rpush((uchar)(pfp + FR_ACC + 1 + k));
  if (y) em(TYA);
}
// ... its restore after the call, the reverse. AX the result (Y holds A)
static void emit_rrest(uchar sfp, uchar fsz, uchar pfp, uchar nn, word from) {
  uchar k, self = sfp == lc_cur_frame, any = 0;
  for (k = 0; k < fsz; k++)
    if (r_keep(k) && (!self || r_live(from, (uchar)(sfp + k), pfp))) any = 1;
  for (k = 0; (uchar)(k + 1) < nn; k++)
    if (!self || r_live(from, (uchar)(pfp + FR_ACC + 1 + k), pfp)) any = 1;
  if (!any) return;
  em(TAY);
  for (k = (uchar)(nn ? nn - 1 : 0); k--; )
    if (!self || r_live(from, (uchar)(pfp + FR_ACC + 1 + k), pfp)) emit_rpop((uchar)(pfp + FR_ACC + 1 + k));
  for (k = fsz; k--; )
    if (r_keep(k) && (!self || r_live(from, (uchar)(sfp + k), pfp))) emit_rpop((uchar)(sfp + k));
  em(TYA);
}

#ifdef JIT_R_SWAP
// R's save at bc (its operands at p): does its call have |$40 (args in
// the frame already)? The matching call: saves and calls nest
static int r_call_infr(const uchar *p) {
  word bc = (word)(p - lc_code - 1), n;
  uchar d = 0;
  for (; bc < lc_len; bc += n) {
    n = ivm_oplen(lc_code + bc);
    if (!n) n = 1;
    if (lc_code[bc] != 'R') continue;
    if (!(lc_code[bc + 1] & 0x80)) d++;
    else if (!--d) return lc_code[bc + 1] & 0x40;
  }
  return 1;
}

// a proxy arg slot (S into it pushes while an R is pending)
static int r_isarg(uchar s) {
  uchar a = (uchar)(lc_fbase[lc_pvec] + FR_ACC + 1);
  return s >= a && s < a + 8;
}
#endif

static uchar lc_retry;        // a short forward branch didn't fit

// A taken branch to another page costs +1 cycle: a loop whose closing
// branch crosses a page gets its body moved to one page on the next run,
// with NOPs after the 't' JMP (never executed: costs bytes, no cycles).
#define JIT_ALIGN_LOOPS 0     // 1: pad innermost loops (sieve: avg -0.1%, +0..37 B)
typedef struct { word ibc, len; } LcAl;
static LcAl lc_al[8];                       // loops to align, body length
static uchar lc_nal;
// the one for the loop at ibc, 0 if none
static LcAl *al_at(word ibc) {
  uchar k;
  for (k = 0; k < lc_nal; k++) if (lc_al[k].ibc == ibc) return &lc_al[k];
  return 0;
}

// 't' after its JMP: pad if the body (len, from a previous run) would
// straddle a page
static void loop_pad(word ibc) {
  LcAl *q = al_at(ibc);
  word a = (word)((lc_out_org + lc_at) & 0xff);
  if (q && a + q->len > 0x100)
    for (a = (word)(0x100 - a); a; a--) em(NOP);
}

// after the closing test of the loop at ibc (innermost loops only: they
// run most, and are short): does its short branch back to the body cross
// a page? note it and run again
static void loop_align_check(word ibc) {
  word body = lc_map[ibc + 4], len = (word)(lc_at - body), b;
  LcAl *q;
  if (!JIT_ALIGN_LOOPS || body == 0xffff || len >= 128) return;
  for (b = (word)(ibc + 4); b < lc_bc; b += ivm_oplen(lc_code + b))
    if ((IS_LOOP(lc_code[b]) && is_loop_head(b)) ||
        !ivm_oplen(lc_code + b)) return;                    // not innermost
  if (lc_at >= 3 && lc_out[lc_at - 3] == JMP) return;   // long form
  if (((lc_out_org + body) ^ (lc_out_org + lc_at)) >> 8 == 0) return;
  // note it (padded already: can't help)
  if ((q = al_at(ibc)) == 0) {
    if (lc_nal == 8) return;
    q = &lc_al[lc_nal++];
  } else if (q->len == len) return;
  q->ibc = ibc; q->len = len;
  lc_retry = 1;
}

// ---- rules: ops as data ---------------------------------------------
//
// Like a peephole code generator: an op, a guard (when this rule may be
// used: the first rule of the op whose guard holds wins), what it does
// with ACC before and after, and a template of 6502 bytes.
//
// The template is 6502 code where the addressing mode of each opcode says
// what follows it, and the opcodes a 6502 does not have (columns 2, 3, F)
// are the actions:
//
//   abs op  spec   (columns C D E) a slot operand: emop2(op, its address),
//                  zp form if it fits, #imm if a constant (and op has it).
//                  spec 1 / 2 = lo of slot operand 1 / 2, 3 = of the
//                  return value cell (FR_VAL), 4 = of the pending ACC,
//                  5 = opmemset_adr (absolute), +16 = hi
//   R_ALU   spec   ($0F) the same with the ALU op of the op (+ ADC, - SBC,
//                  & AND, | ORA, ^ EOR)
//   (zp),Y op      on the pointer (R_PTR R_ELW R_ELB R_ZAI R_ZAS): no
//                  operand
//   branch op      forward branch (emrel): R_PATCH lands it (a stack),
//                  R_PATCHU the one under it
//   JSR n          library routine n (rule_ref; $FF: * / % by the op)
//   #imm / zp op n emitted as they are, n included; others one byte
//
//   R_PEND0 / 1    emit_lda_pend: LDA lo / hi of the pending ACC
//   R_PTR          zp pointer = mem[slot 1] (emit_ptr)
//   R_ELW / R_ELB  AI = &((word / uchar *)slot 1)[slot 2], y its offset
//   R_YK0 / 1      LDY #lc_ty0 / #lc_ty0 + 1 (R_ELW sets it)
//   R_YJ0 / 1      LDY #lc_ty1 / #lc_ty1 + 1
//   R_ZAI / R_ZAS  the pointer: AI / AS (at the start: lc_tzp)
//   zp op _TZP     _TZP / _TZP1 as its operand: the pointer / + 1
//   R_BRD op       emjump(op, lc_tdest): to a bytecode target
//   R_FOLD         ACC = the pending const ACC op the const slot 1
//   R_CARRY        CLC for +, SEC for - (nothing for & | ^)
//   R_ELBK         static array (slot 1 a const), any index (slot 2): Y =
//                  index lo, then A = index hi + base hi into the hi byte
//                  of the next abs,Y (self-modifying): base + index with
//                  no pointer
//   abs,Y op spec  RKA1 / RKA3: slot 1's / 1 + 1's const as the address
//                  (+ an R_ELBK's hi)
//   abs op RKW     RKWH: slot 1's const + 2 * slot 2's (a word a[k])
//   R_INC1         mem[slot 1]++ (emit_inc)
//   R_NOW          acc_need() here (a pending const / slot into AX)
//   R_LD1 / R_LD2  AX = mem[slot 1 / 2] (const: LDA #lo, TAX if hi == lo)
//   R_STR          the inline string operand, its 0 too
//   R_LDO          LDA #operand 1 (a byte, not a slot)
//   R_TOP          a loop starts here, R_BACK brop: branch back to it
//   R_REP len      the next len bytes, lc_rn times (the shift count)
//   R_SUB8         lc_rn -= 8
//   R_LDYRN        LDY #lc_rn
//
// Guard: flags (all must hold) and a class (below). Op: the op, or the
// keys BINOP, MULDIV below.
// ACC before (any of): R_NEED load into AX, R_DROP not needed, R_WRITE it
// may be slot 1 (acc_write, before the guards: all rules of the op).
// After: R_SLOT = mem[slot 1] (pending), R_AXSLOT in AX and = mem[slot 1],
// R_LOST, R_AX, R_AXBZ / R_AXB a byte in AX (X = 0, Z of it valid / not),
// R_AXCOPY in AX and = mem[slot 1] = mem[slot 2], R_SETS = mem[slot 1]
// too, R_AXZ in A only (X junk) with Z of it, R_FUSED "op v; S d": mem[d]
// pending, the S eaten (lc_rskip), else kept. R_AGAIN: then
// match the key again, in the new ACC state (a rule that only moves ACC
// to where another rule wants it).
// flags (all set ones must hold): the state of ACC, X, the next op
#define G_ACC_PEND 0x0001         // ACC pending
#define G_ACC_AX   0x0002         // ACC not pending (in AX, or lost)
#define G_ACC_LIVE 0x0004         // ACC not lost
#define G_ACC_K    0x0008         // ACC a pending const
#define G_ACC_BYTE 0x0010         // ACC < 256: byte pending / AX with X = 0
#define G_ACC_IS1  0x0020         // ACC == mem[slot 1] (+ G_ACC_AX: in AX)
#define G_ACC_IS2  0x0040         // ACC == mem[slot 2]
#define G_X_0      0x0080         // X == 0 known
#define G_NEXT_S   0x0100         // next op "S d", not a label
#define G_ZJP_DEAD 0x0200         // next: zjp, ACC not read after it
// class (one, the top 6 bits): like a type signature (%d %D %v ... of
// old), of slot 1 (2), the shift count lc_rn, ACC, what comes after
#define GC(n)      ((word)(n) << 10)
#define G_S1_ZP    GC(1)          // slot 1 in zp
#define G_S1_VAR   GC(2)          // slot 1 not a const (a variable)
#define G_S1_K     GC(3)          // slot 1 a const
#define G_S1_BYTE  GC(4)          // slot 1 < 256: const < 256 / byte slot
#define G_S1_HIFF  GC(5)          // slot 1 a const with hi byte $FF
#define G_N_1TO4   GC(6)          // count 1..4
#define G_N_7      GC(7)          // count 7
#define G_N_8UP    GC(8)          // count 8..15
#define G_N_LT8    GC(9)          // count 0..7 (in a byte)
#define G_N_K      GC(10)         // count a const
#define G_ACC_K0   GC(11)         // ACC the pending const 0
#define G_ACC_K256 GC(12)         // ACC a pending const 1..256
#define G_DEAD     GC(13)         // ACC is not read after this op
#define G_K1_B2    GC(14)         // slot 1 a const (a static array), slot
                                  // 2 < 256 (a byte index)
#define G_K1_K2    GC(17)         // slot 1 and 2 consts (a[k])
#define G_AI_WORD  GC(15)         // &slot1[slot2] (word) in AI already
#define G_AI_BYTE  GC(16)         // the same, uchar
#define G_ZP_K2    GC(18)         // slot 1 in zp, slot 2 a const < 128
#define G_SIM      GC(19)         // HOSTSIM, running in cpu6502.c (no image)
#define G_A_IMM1   GC(20)         // arm: slot 1 a number const < 4096 (#imm12)
#define G_A_REG1   GC(21)         // arm: slot 1 in a register (-Or)
#define G_A_K1     GC(22)         // arm: slot 1 a number const
#define G_A_IMM2   GC(23)         // arm: slot 2 a number const < 4096
#define G_A_R1I2   GC(24)         // arm: slot 1 in a register, 2 an #imm12
#define G_A_REG2   GC(25)         // arm: slot 2 in a register
#define G_A_R2I1   GC(26)         // arm: slot 2 in a register, 1 an #imm12
#define G_A_POW2   GC(27)         // arm: slot 1 a const 2^k
#define G_A_POW2N1 GC(28)         // arm: slot 1 a const 2^k, k > 0
#define G_A_MASK   GC(29)         // arm: slot 1 a const 2^m - 1, m > 0
#define G_A_M2S1   GC(30)         // arm: slot 1 a const 2^s + 1, s > 0
#define G_A_APOW2  GC(31)         // arm: ACC a pending const 2^k
#define G_A_AM2S1  GC(32)         // arm: ACC a pending const 2^s + 1, s > 0
#define G_A_REG3   GC(33)         // arm: slot 3 in a register
#define G_A_NADD   GC(34)         // arm: next op + a const (not a label): madd
                                  // (p->f: (zp),Y with Y = 2k)
#define R_NEED  0x01
#define R_DROP  0x02
#define R_WRITE 0x04
#define R_AGAIN 0x08
#define R_SLOT  0x10
#define R_LOST  0x20
#define R_AX    0x30
#define R_AXBZ  0x40
#define R_AXB   0x50
#define R_AXSLOT 0x60
#define R_AXCOPY 0x70
#define R_SETS  0x80
#define R_AXZ   0x90
#define R_FUSED 0xA0
#define R_KEEPS 0xB0              // arm: kept, and = mem[slot 1] if in x0
#define R_FUSED3 0xC0             // arm: R_FUSED, d slot 3 (op b i; S d)
#define R_AXSKIP 0xD0             // arm: R_AX, the next op eaten (* v; + c)
// rule keys: the op ($20..$7F), BINOP, MULDIV: not bytecode ops ($80..
// are zjp / calls, but those never get here: only the switch's default
// and the C below look rules up)
#define RULE(op, g, acc, t) { op, acc, g, sizeof(t) - 1, t }
#define BINOP   1                         // any of + - & | (^: as |)
#define MULDIV  0x81                      // * / % (not by a power of 2)
typedef struct {
  uchar op, acc; word g; uchar len; const char *t;
} JitRule;
static const JitRule jit_rules[] = {
  // ---- + - & | ^ (C before: the a[j+c] relation, the commutative
  // swap). R_CARRY: CLC for +, SEC for -. In order: const OP const,
  // i + i, operand < 256 or ACC < 256, "op v; S d", ACC pending in a
  // slot, & $FFxx, any
  RULE(BINOP, G_ACC_K | G_S1_K, 0, R_FOLD),
  RULE('+', G_ACC_PEND | G_ACC_IS1, R_AX,
    _LDA RLO1 _ASLA _TAY _LDA RHI1 _ROLA _TAX _TYA),
  RULE('+', G_ACC_AX | G_ACC_IS1, R_NEED | R_AX,
    _ASLA _TAY _TXA _ROLA _TAX _TYA),
  RULE('+', G_S1_BYTE | G_ACC_LIVE, R_NEED | R_AX,
    R_CARRY R_ALU RLO1 _BCC _INX R_PATCH),
  RULE('-', G_S1_BYTE | G_ACC_LIVE, R_NEED | R_AX,
    R_CARRY R_ALU RLO1 _BCS _DEX R_PATCH),
  RULE('&', G_S1_BYTE | G_ACC_LIVE, R_NEED | R_AX, R_ALU RLO1 _LDXN "\0"),
  RULE('|', G_S1_BYTE | G_ACC_LIVE, R_NEED | R_AX, R_ALU RLO1),
  RULE('+', G_ACC_BYTE | G_ACC_PEND, R_AX,
    R_CARRY R_PEND0 R_ALU RLO1 _LDX RHI1 _BCC _INX R_PATCH),
  RULE('+', G_ACC_BYTE | G_ACC_AX, R_AX,
    R_CARRY R_ALU RLO1 _LDX RHI1 _BCC _INX R_PATCH),
  RULE('&', G_ACC_BYTE | G_ACC_PEND, R_AX,
    R_PEND0 R_ALU RLO1 _LDXN "\0"),
  RULE('&', G_ACC_BYTE | G_ACC_AX, R_AX, R_ALU RLO1),
  RULE('|', G_ACC_BYTE | G_ACC_PEND, R_AX, R_PEND0 R_ALU RLO1 _LDX RHI1),
  RULE('|', G_ACC_BYTE | G_ACC_AX, R_AX, R_ALU RLO1 _LDX RHI1),
  // op v; S d: each byte straight into d, no TAX / TYA. Leaves Y = lo,
  // A = hi (lc_yah), ACC = mem[d] pending, the S eaten
  RULE(BINOP, G_NEXT_S | G_ACC_PEND, R_FUSED, R_CARRY
    R_PEND0 R_ALU RLO1 _STA RLO2 _TAY R_PEND1 R_ALU RHI1 _STA RHI2),
  RULE(BINOP, G_NEXT_S | G_ACC_AX | G_ACC_LIVE, R_FUSED, R_CARRY
    R_ALU RLO1 _STA RLO2 _TAY _TXA R_ALU RHI1 _STA RHI2),
  RULE(BINOP, G_ACC_PEND | G_S1_VAR, R_AX, R_CARRY
    R_PEND0 R_ALU RLO1 _TAY R_PEND1 R_ALU RHI1 _TAX _TYA),
  RULE('&', G_S1_HIFF, R_NEED | R_AX, R_ALU RLO1),
  RULE(BINOP, 0, R_NEED | R_AX,
    R_CARRY R_ALU RLO1 _TAY _TXA R_ALU RHI1 _TAX _TYA),

  // I: INC lo; BNE +; INC hi
  RULE('I', 0, R_DROP | R_SLOT, _INC RLO1 _BNE _INC RHI1 R_PATCH),
  // J: LDA lo; BNE +; DEC hi; + DEC lo
  RULE('J', 0, R_DROP | R_SLOT,
    _LDA RLO1 _BNE _DEC RHI1 R_PATCH _DEC RLO1),
  // i j: char ++ --: the hi byte of a char var is always 0
  RULE('i', 0, R_DROP | R_SLOT, _INC RLO1),
  RULE('j', 0, R_DROP | R_SLOT, _DEC RLO1),
  // H: int* ++ (word += 2): LDA; CLC; ADC #2; STA; BCC +; INC hi
  RULE('H', 0, R_DROP | R_SLOT,
    _LDA RLO1 _CLC _ADCN "\x02" _STA RLO1 _BCC _INC RHI1 R_PATCH),
  // Z: LDY #0; STY lo; STY hi (AX untouched)
  RULE('Z', 0, R_WRITE, _LDYN "\0" _STY RLO1 _STY RHI1),
  RULE('Y', 0, R_WRITE, _LDYN "\1" _STY RLO1 _DEY _STY RHI1),
  // F: free(mem[s]); mem[s] = 0
  RULE('F', 0, R_DROP | R_LOST,
    _LDA RLO1 _LDX RHI1 _JSR L_FREE _LDYN "\0" _STY RLO1 _STY RHI1),
  // M: mem[s] = malloc(ACC)
  RULE('M', 0, R_NEED | R_WRITE | R_AXSLOT,
    _JSR L_MALLOC _STA RLO1 _STX RHI1),
  // E . P: putchar / print number / string (ACC kept)
  RULE('E', 0, R_NEED, _JSR L_PUTCHAR),
  RULE('.', 0, R_NEED, _JSR L_PUTNUM),
  RULE('P', 0, R_NEED, _JSR L_PUTS),
  // K: ACC = getchar() ($FFFF: EOF)
  RULE('K', 0, R_DROP | R_AX, _JSR L_GETCHAR),
  // l: ACC = lo(mem[s]): LDX #0; LDA lo
  RULE('l', 0, R_DROP | R_AXBZ, _LDXN "\0" _LDA RLO1),
  // s: mem[s] = lo(ACC), hi 0. Pending: from where it is (stays pending)
  RULE('s', G_ACC_PEND, R_WRITE, R_PEND0 _STA RLO1 _LDYN "\0" _STY RHI1),
  RULE('s', 0, R_WRITE | R_NEED, _STA RLO1 _LDYN "\0" _STY RHI1),
  // r: ACC = *(uchar*)mem[s]. A const address (peek(k), MEMPTR(k)):
  // absolute (no pointer: a const isn't in the image's mem[])
#ifndef __CC65__             // ivm-jit.sim: no room (as RS_KA)
  RULE('r', G_S1_K, R_DROP | R_AXBZ, _LDXN "\0" _LDA RKA),
#endif
  RULE('r', 0, R_DROP | R_AXBZ, R_PTR _LDYN "\0" _LDXN "\0" _LDAIY),
  // ': ACC = *(uchar*)ptr; ptr++
  RULE('\'', 0, R_DROP | R_AXB, R_PTR _LDYN "\0" _LDAIY _LDXN "\0" R_INC1),
  // w ,: *(uchar*)ptr = ACC (, then ptr++). AX saved if the pointer is
  // copied (not in zp)
#ifndef __CC65__
  RULE('w', G_ACC_PEND | G_S1_K, 0, R_PEND0 _STA RKA),
  RULE('w', G_S1_K,   R_NEED, _STA RKA),
#endif
  RULE('w', G_ACC_PEND, 0,      R_PTR R_PEND0 _LDYN "\0" _STAIY),
  RULE('w', G_S1_ZP,  R_NEED, R_PTR _LDYN "\0" _STAIY),
  RULE('w', 0,      R_NEED, _PHA R_PTR _PLA _LDYN "\0" _STAIY),
  RULE(',', G_ACC_PEND, R_WRITE, R_PTR R_PEND0 _LDYN "\0" _STAIY R_INC1),
  RULE(',', G_S1_ZP,  R_WRITE | R_NEED, R_PTR _LDYN "\0" _STAIY R_INC1),
  RULE(',', 0,      R_WRITE | R_NEED,
    _PHA R_PTR _PLA _LDYN "\0" _STAIY R_INC1),
  // @: ACC = *(word*)mem[s]: hi first, then lo
  RULE('@', 0, R_DROP | R_AX,
    R_PTR _LDYN "\x01" _LDAIY _TAX _DEY _LDAIY),
  // !: *(word*)mem[s] = ACC
  RULE('!', G_ACC_PEND, 0,
    R_PTR _LDYN "\x01" R_PEND1 _STAIY _DEY R_PEND0 _STAIY),
  RULE('!', 0, R_NEED,
    _PHA R_PTR _TXA _LDYN "\x01" _STAIY _PLA _DEY _STAIY),
  // ( bb ii: ACC = ((word*)base)[idx]: hi first, then lo. A static
  // array / struct at a const index: absolute
  RULE('(', G_K1_K2, R_DROP | R_AX, _LDA RKW _LDX RKWH),
  RULE('(', 0, R_DROP | R_AX, R_ELW R_YK1 _LDAIY _TAX _DEY _LDAIY),
  // ) bb ii: ((word*)base)[idx] = ACC. A static one at a const index:
  // absolute. Pending: from where it is; AI there already, or the
  // pointer in zp at a const index: AX kept as is; else: AX saved over
  // the AI setup
  RULE(')', G_ACC_PEND | G_K1_K2, 0,      R_PEND0 _STA RKW R_PEND1 _STA RKWH),
  RULE(')', G_K1_K2,              R_NEED, _STA RKW _STX RKWH),
  RULE(')', G_ACC_PEND, 0,
    R_ELW R_YK1 R_PEND1 _STAIY _DEY R_PEND0 _STAIY),
  RULE(')', G_AI_WORD, R_NEED,
    R_ELW R_YK0 _STAIY _PHA _TXA _INY _STAIY _PLA),
  RULE(')', G_ZP_K2, R_NEED,
    R_ELW R_YK0 _STAIY _PHA _TXA _INY _STAIY _PLA),
  RULE(')', 0, R_NEED,
    _PHA _TXA _PHA R_ELW _PLA R_YK1 _STAIY _TAX _PLA _DEY _STAIY),
  // ] bb ii: ((uchar*)base)[idx] = ACC. A static array (base a const):
  // a const index: STA base+k; a byte index: STA base,Y (Y = idx); else
  // self-modifying (R_ELBK)
  RULE(']', G_ACC_PEND | G_K1_K2, 0,      R_PEND0 _STA RKK),
  RULE(']', G_K1_K2,              R_NEED, _STA RKK),
  RULE(']', G_ACC_PEND | G_K1_B2, 0,      _LDY RLO2 R_PEND0 _STAAY RKA1),
  RULE(']', G_K1_B2,              R_NEED, _LDY RLO2 _STAAY RKA1),
  RULE(']', G_ACC_PEND | G_S1_K,  0,      R_ELBK R_PEND0 _STAAY RKA1),
  RULE(']', G_S1_K,               R_NEED, _PHA R_ELBK _PLA _STAAY RKA1),
  // else via AI: pending: from where it is; AI there already; AX saved
  RULE(']', G_ACC_PEND, 0,     R_ELB R_PEND0 _STAIY),
  RULE(']', G_AI_BYTE, 0,      R_ELB _STAIY),
  RULE(']', 0,     R_NEED, _PHA R_ELB _PLA _STAIY),
  // a ll ii: ACC = striped word: lo[i] | hi[i] << 8 (an array of structs'
  // field, lo: const ll, hi: const ll + 1, i < N <= 254: Y = its lo).
  // b: stored
  RULE('a', G_K1_K2, R_DROP | R_AX, _LDA RKK _LDX RK32),
  RULE('a', 0,       R_DROP | R_AX, _LDY RLO2 _LDAAY RKA1 _LDXAY RKA3),
  RULE('b', G_ACC_PEND | G_K1_K2, 0,      R_PEND0 _STA RKK R_PEND1 _STA RK32),
  RULE('b', G_K1_K2,              R_NEED, _STA RKK _STX RK32),
  RULE('b', G_ACC_PEND, 0,
    _LDY RLO2 R_PEND0 _STAAY RKA1 R_PEND1 _STAAY RKA3),
  RULE('b', 0,          R_NEED,
    _LDY RLO2 _STAAY RKA1 _PHA _TXA _STAAY RKA3 _PLA),
  // [ bb ii: ACC = ((uchar*)base)[idx]; a zjp next and ACC dead after
  // it: only A (Z), else LDA last: Z == (ACC == 0). A static array: LDA
  // base,Y (as for ])
  RULE('[', G_ZJP_DEAD | G_K1_K2, R_DROP | R_AXZ,  _LDA RKK),
  RULE('[', G_K1_K2,              R_DROP | R_AXBZ, _LDXN "\0" _LDA RKK),
  RULE('[', G_ZJP_DEAD | G_K1_B2, R_DROP | R_AXZ,  _LDY RLO2 _LDAAY RKA1),
  RULE('[', G_K1_B2,              R_DROP | R_AXBZ,
    _LDY RLO2 _LDXN "\0" _LDAAY RKA1),
  RULE('[', G_ZJP_DEAD | G_S1_K,  R_DROP | R_AXZ,  R_ELBK _LDAAY RKA1),
  RULE('[', G_S1_K,               R_DROP | R_AXBZ, R_ELBK _LDXN "\0" _LDAAY RKA1),
  RULE('[', G_ZJP_DEAD, R_DROP | R_AXZ,  R_ELB _LDAIY),
  RULE('[', 0,     R_DROP | R_AXBZ, R_ELB _LDXN "\0" _LDAIY),
  // N / O c: putchar('\n' / c), A X Y kept: AX saved in Y if read later
  RULE('N', G_ACC_AX | G_ACC_LIVE | G_DEAD, R_LOST, _LDAN "\x0A" _JSR L_PUTCHAR),
  RULE('N', G_ACC_AX | G_ACC_LIVE, 0, _TAY _LDAN "\x0A" _JSR L_PUTCHAR _TYA),
  RULE('N', 0, 0, _LDAN "\x0A" _JSR L_PUTCHAR),
  RULE('O', G_ACC_AX | G_ACC_LIVE | G_DEAD, R_LOST, R_LDO _JSR L_PUTCHAR),
  RULE('O', G_ACC_AX | G_ACC_LIVE, 0, _TAY R_LDO _JSR L_PUTCHAR _TYA),
  RULE('O', 0, 0, R_LDO _JSR L_PUTCHAR),
  // * / % (C before: by a power of 2, by 2): ivm-lib, the first in
  // tmp1 / tmp2, the second in AX, result AX. const * x: x first, the
  // const as the multiplier (AX): fewer rounds
  RULE('*', G_ACC_K | G_S1_VAR, R_AX, _LDA RLO1 _STAZ _TMP1
    _LDA RHI1 _STAZ _TMP2 R_NOW _JSR L_MUL),
  RULE(MULDIV, G_ACC_PEND, R_AX, R_PEND0 _STAZ _TMP1 R_PEND1 _STAZ _TMP2
    R_LD1 _JSR L_MULDIV),
  RULE(MULDIV, 0, R_NEED | R_AX, _STAZ _TMP1 _STXZ _TMP2
    R_LD1 _JSR L_MULDIV),
  // " text 0: print it (JSR + the string inline; A X kept)
  RULE('"', 0, 0, _JSR L_PRINTSTR R_STR),
#ifdef IVM_LISP
  // #: a lisp number, ACC & ~1 (#TIMED is x 0 name: case 'x')
  RULE('#', 0, R_NEED | R_AX, _ANDN "\xFE"),
#endif
  // m ptr val: memset(mem[ptr], val, ACC). A pending count stays pending.
  // 1..256: inline (LDY #n: 256 is 0, DEY wraps); else opmemset: its STA
  // operand = ptr + X * 256 (the last page), Y = count lo, X = count hi
  #define T_MSET _LDA RLO1 _STA RLOM _TXA _CLC _ADC RHI1 _STA RHIM _LDA RLO2
  RULE('m', G_ACC_K0, 0, ""),
  RULE('m', G_ACC_K256, 0,
    R_PTR _LDY RLOA _LDA RLO2 R_TOP _DEY _STAIY R_BACK _BNE),
  RULE('m', G_ACC_PEND, 0, _LDX RHIA T_MSET _LDY RLOA _JSR L_MEMSET),
  RULE('m', 0, R_NEED | R_LOST, _TAY T_MSET _JSR L_MEMSET),
  // ~: ACC = ~ACC (a pending const: folded, in C)
  RULE('~', 0, R_NEED | R_AX,
    _EORN "\xFF" _TAY _TXA _EORN "\xFF" _TAX _TYA),
  // q X: return ACC, Q: return 0, ;: return the return value cell
  RULE('q', 0, R_NEED | R_AX, _RTS),
  RULE('X', 0, R_NEED | R_AX, _RTS),
  RULE('Q', 0, R_DROP | R_AX, _LDAN "\0" _TAX _RTS),
  RULE(';', 0, R_DROP | R_AX, _LDA RLOV _LDX RHIV _RTS),
  // S: mem[s] = ACC (in AX after); not if it is mem[s] already
  RULE('S', G_ACC_IS1, R_NEED, ""),
  RULE('S', 0, R_NEED | R_SETS, _STA RLO1 _STX RHI1),
  // C d s: mem[d] = mem[s], ACC = it
  RULE('C', G_ACC_AX | G_ACC_IS2, R_AXCOPY, _STA RLO1 _STX RHI1),
  RULE('C', 0, R_DROP | R_AXCOPY, R_LD2 _STA RLO1 _STX RHI1),
  // U a b: mem[a] += mem[b] byte by byte, ACC = mem[a] left pending
  // (C before: the stride loop form)
  RULE('U', G_ACC_AX | G_ACC_IS1, R_SLOT,
    _CLC _ADC RLO2 _STA RLO1 _TXA _ADC RHI2 _STA RHI1),
  RULE('U', 0, R_DROP | R_SLOT,
    _CLC _LDA RLO1 _ADC RLO2 _STA RLO1 _LDA RHI1 _ADC RHI2 _STA RHI1),
  // =: ACC = ACC == mem[s]: CMP lo, CPX hi; X = 0
  RULE('=', 0, R_NEED | R_AXB, _CMP RLO1 _BNE _CPX RHI1 _BNE
    _LDAN "\x01" _BNE R_PATCHU R_PATCHU _LDAN "\0" R_PATCH _LDXN "\0"),
  // { }: ACC <<= / >>= n. Const n (lc_rn, C before: fold, 0, 16+, << 1)
  // 8..15: a byte move, the rest in A; 7: a byte move, one bit back;
  // 1..4: ASL A; ROL tmp2 (X in tmp2); 5 6: that as a loop on Y
  RULE('{', G_ACC_PEND | G_N_8UP, R_AX,
    R_PEND0 R_SUB8 R_REP "\x01" _ASLA _TAX _LDAN "\0"),
  RULE('{', G_N_8UP, R_NEED | R_AX,
    R_SUB8 R_REP "\x01" _ASLA _TAX _LDAN "\0"),
  RULE('{', G_ACC_PEND | G_N_7, R_AX,
    R_PEND1 _LSRA R_PEND0 _RORA _TAX _LDAN "\0" _RORA),
  RULE('{', G_N_7, R_NEED | R_AX,
    _TAY _TXA _LSRA _TYA _RORA _TAX _LDAN "\0" _RORA),
  RULE('{', G_N_1TO4, R_NEED | R_AX,
    _STXZ _TMP2 R_REP "\x03" _ASLA _ROLZ _TMP2 _LDXZ _TMP2),
  RULE('{', G_N_K, R_NEED | R_AX, _STXZ _TMP2 R_LDYRN R_TOP
    _ASLA _ROLZ _TMP2 _DEY R_BACK _BNE _LDXZ _TMP2),
  // >>: a byte ACC: 8..15: 0, 7: the top bit, else A only (a pending
  // one: in AX first);
  // 8..15: the hi byte (to AX first), then as a byte
  RULE('}', G_ACC_BYTE | G_N_8UP, R_DROP | R_AXB, _LDAN "\0" _TAX),
  RULE('}', G_ACC_PEND | G_ACC_BYTE | G_N_LT8, R_AXB | R_AGAIN, R_PEND0 _LDXN "\0"),
  RULE('}', G_ACC_BYTE | G_N_7, R_AXBZ, _ASLA _LDAN "\0" _ROLA),
  RULE('}', G_ACC_BYTE | G_N_LT8, R_AXB, R_REP "\x01" _LSRA),
  RULE('}', G_ACC_PEND | G_N_8UP, R_AXB | R_AGAIN, R_PEND1 _LDXN "\0" R_SUB8),
  RULE('}', G_N_8UP, R_NEED | R_AXB | R_AGAIN, _TXA _LDXN "\0" R_SUB8),
  RULE('}', G_ACC_PEND | G_N_7, R_AX,
    R_PEND0 _ASLA R_PEND1 _ROLA _LDXN "\0" _BCC _INX R_PATCH),
  RULE('}', G_N_7, R_NEED | R_AX,
    _ASLA _TXA _ROLA _LDXN "\0" _BCC _INX R_PATCH),
  RULE('}', G_N_1TO4, R_NEED | R_AX,
    _STXZ _TMP2 R_REP "\x03" _LSRZ _TMP2 _RORA _LDXZ _TMP2),
  RULE('}', G_N_K, R_NEED | R_AX, _STXZ _TMP2 R_LDYRN R_TOP
    _LSRZ _TMP2 _RORA _DEY R_BACK _BNE _LDXZ _TMP2),
  // a variable n: a loop on Y (n may be 0)
  RULE('{', 0, R_NEED | R_AX, _STXZ _TMP2 _LDY RLO1 _BEQ R_TOP
    _ASLA _ROLZ _TMP2 _DEY R_BACK _BNE R_PATCH _LDXZ _TMP2),
  RULE('}', 0, R_NEED | R_AX, _STXZ _TMP2 _LDY RLO1 _BEQ R_TOP
    _LSRZ _TMP2 _RORA _DEY R_BACK _BNE R_PATCH _LDXZ _TMP2),
  // ?: ACC = !ACC  (A = lo | hi; CMP #1: C = ACC != 0; A = !C, X = 0)
  RULE('?', G_X_0 | G_ACC_AX, R_NEED | R_AXBZ,
    _CMPN "\x01" _LDAN "\0" _TAX _ROLA _EORN "\x01"),
  RULE('?', 0, R_NEED | R_AXBZ, _STXZ _TMP1 _ORAZ _TMP1
    _CMPN "\x01" _LDAN "\0" _TAX _ROLA _EORN "\x01"),
  { 0, 0, 0, 0, 0 }
};

// library routine n (LIB_...): its address
static word rule_ref(uchar n) {
  switch (n) {
  case LIB_PUTCHAR: return REF(opputchar);
  case LIB_PUTNUM:  return REF(opputnum);
  case LIB_PUTS:    return REF(opputs);
  case LIB_FREE:    return REF(opfree);
  case LIB_MALLOC:  return REF(opmalloc);
  case LIB_MUL:     return REF(opmul);
  case LIB_DIV:     return REF(opdiv);
  case LIB_MOD:     return REF(opmod);
  case LIB_MEMSET:  return REF(opmemset);
  case LIB_GETCHAR: return REF(opgetchar);
  #ifdef HOSTSIM
  case LIB_TIMED:   return REF(optimed);
  #endif
  }
  return REF(opprintstr);
}

// JSR lib routine n (LIB_...): the image needs it (lc_libtop)
static void em_lib(uchar n) {
  word a = rule_ref(n);
  if (a > lc_libtop) lc_libtop = a;
  ema(JSR, a);
}

// AX = -AX (two's complement; Y lost). The \ ops
static void emit_neg_ax(void);

// op (LDA LDX LDY CMP SBC EOR, abs) on mem[s]'s lo / hi: a const as #imm
// (the image has no consts in mem[]): the \\ ops
static void em_slot(uchar op, uchar s, uchar hi) {
  if (is_const(s)) em2(immop(op), (uchar)(hi ? const_val(s) >> 8 : const_val(s)));
  else emop2(op, hi ? slothi(s) : slotlo(s));
}

static void emit_neg_ax(void) {
  em2(EORN, 0xFF); em(CLC); em2(ADCN, 1); em(TAY);
  em(TXA); em2(EORN, 0xFF); em2(ADCN, 0); em(TAX); em(TYA);
}

// arm (HOSTSIM): its own rules (arm_rules) and templates (arm_tpl), the
// same matcher and guards. The 6502 build: jit_rules only
#ifdef HOSTSIM
static const JitRule *lc_arm_rules;
static int arm_k(uchar s);
static unsigned long arm_kv(uchar s);
static int arm_inreg(uchar s);
static int arm_kform(uchar s, uchar f);
static int arm_accform(uchar f);
static void arm_tpl(const uchar *t, uchar len, const uchar *p, uchar op);
#define RULES (lc_arm ? lc_arm_rules : jit_rules)
#else
#define RULES jit_rules
#endif

static uchar lc_nofuse;     // 1: no G_NEXT_S (x 3's +: the S is after it)
static int rule_guard(word g, const uchar *p) {
  uchar s = p[0];
  word nb = 0, t;                                // the next op's bc
  if ((g & (G_NEXT_S | G_ZJP_DEAD)) || g >= G_DEAD)  // (classes from G_DEAD)
    nb = (word)(lc_bc + ivm_oplen(lc_code + lc_bc));

  // flags
  if ((g & G_ACC_PEND) && acc_at != ACC_PEND) return 0;
  if ((g & G_ACC_AX) && acc_at == ACC_PEND) return 0;
  if ((g & G_ACC_LIVE) && acc_at == ACC_LOST) return 0;
  if ((g & G_ACC_K) && !(acc_at == ACC_PEND && acc_hk)) return 0;
  if ((g & G_ACC_BYTE) && !((acc_at == ACC_PEND &&
                             (acc_hk ? acc_k < 256 : is_byte(acc_s))) ||
                            (acc_at == ACC_AX && acc_x0))) return 0;
  if ((g & G_ACC_IS1) && acc_s != s) return 0;
  if ((g & G_ACC_IS2) && acc_s != p[1]) return 0;
  if ((g & G_X_0) && !acc_x0) return 0;
  if ((g & G_NEXT_S) && (lc_nofuse || !(lc_code[nb] == 'S' && !is_label(nb)))) return 0;
  #ifdef JIT_R_SWAP
  if ((g & G_NEXT_S) && lc_rpush && r_isarg(lc_code[nb + 1])) return 0;
  #endif
  if ((g & G_ZJP_DEAD) &&
      !(nb + 1 < lc_len && (uchar)(lc_code[nb] - 0x80) < 64 &&
        !is_label(nb) && acc_unread((word)(nb + 1)) &&
        (t = ivm_jump(lc_code + nb, nb)) < lc_len && acc_unread(t)))
    return 0;

  // class
  switch (g >> 10) {
  case G_S1_ZP >> 10:    return slotlo(s) < 0xff;
  case G_S1_VAR >> 10:   return !is_const(s);
  case G_S1_K >> 10:     return is_const(s);
  case G_S1_BYTE >> 10:  return hi0(s);
  case G_S1_HIFF >> 10:  return is_const(s) && (const_val(s) >> 8) == 0xff;
  case G_N_1TO4 >> 10:   return (uchar)(lc_rn - 1) < 4;
  case G_N_7 >> 10:      return lc_rn == 7;
  case G_N_8UP >> 10:    return (uchar)(lc_rn - 8) < 8;
  case G_N_LT8 >> 10:    return lc_rn < 8;
  case G_N_K >> 10:      return lc_rn != 0xff;
  case G_ACC_K0 >> 10:   return acc_at == ACC_PEND && acc_hk && !acc_k;
  case G_ACC_K256 >> 10: return acc_at == ACC_PEND && acc_hk && acc_k - 1 < 256;
  case G_DEAD >> 10:     return acc_dead(nb);
  case G_K1_B2 >> 10:   return is_const(s) && hi0(p[1]);
  case G_K1_K2 >> 10:   return is_const(s) && is_const(p[1]);
  case G_ZP_K2 >> 10:    return is_const(p[1]) && const_val(p[1]) < 128 &&
                                !is_const(s) && slotlo(s) < 0xff;
  case G_AI_WORD >> 10:  return ai_hit('w', s, p[1]) != 0xff;
#ifdef HOSTSIM
  case G_SIM >> 10:      return !hl_lib;
  case G_A_IMM1 >> 10:   return arm_k(s) && arm_kv(s) < 4096;
  case G_A_REG1 >> 10:   return arm_inreg(s);
  case G_A_K1 >> 10:     return arm_k(s);
  case G_A_IMM2 >> 10:   return arm_k(p[1]) && arm_kv(p[1]) < 4096;
  case G_A_R1I2 >> 10:   return arm_inreg(s) && arm_k(p[1]) && arm_kv(p[1]) < 4096;
  case G_A_REG2 >> 10:   return arm_inreg(p[1]);
  case G_A_R2I1 >> 10:   return arm_inreg(p[1]) && arm_k(s) && arm_kv(s) < 4096;
  case G_A_POW2 >> 10:   return arm_kform(s, 'p');
  case G_A_POW2N1 >> 10: return arm_kform(s, 'p') && arm_kv(s) > 1;
  case G_A_MASK >> 10:   return arm_kform(s, 'm');
  case G_A_M2S1 >> 10:   return arm_kform(s, 's');
  case G_A_APOW2 >> 10:  return arm_accform('p');
  case G_A_AM2S1 >> 10:  return arm_accform('s');
  case G_A_REG3 >> 10:   return arm_inreg(p[2]);
  case G_A_NADD >> 10: {
    word nb = (word)(lc_bc + ivm_oplen(lc_code + lc_bc));
    return nb + 1 < lc_len && lc_code[nb] == '+' && !is_label(nb)
    #ifndef ARM_MADDV
           && arm_k(lc_code[nb + 1])
    #endif
           ;
  }
#endif
  case G_AI_BYTE >> 10:  return ai_hit('b', s, p[1]) != 0xff;
  }
  return 1;
}

// emit the first rule of rop (see above) whose guard holds; op: the real
// op (R_ALU). p: its slot operands. 0: no rule
#define RMATCH(r) ((r) == rop || ((r) == BINOP && (rop == '+' || \
                   rop == '-' || rop == '&' || rop == '|')))
static int jit_rule_k(uchar rop, uchar op, const uchar *p) {
  const JitRule *r;                  // a pointer: no index * 7 per use
  uchar b, a;

  // first rule of the key; a write of slot 1 first (it may flush ACC):
  // then the guards see the ACC as the template will
  for (r = RULES; (b = r->op) != 0 && !RMATCH(b); r++) ;
  if (!b) return 0;
  if (r->acc & R_WRITE) {
    // R_DROP too (U): ACC's old value is never read, nothing to save
    if (r->acc & R_DROP) acc_drop(); else acc_write(p[0]);
  }

  // the first rule whose guard holds (R_AGAIN: from the first again)
again:
  for (r = RULES; (b = r->op) != 0; r++)
    if (RMATCH(b) && rule_guard(r->g, p)) break;
  if (!b) return 0;

  // ACC before
  a = r->acc;
  if (a & R_NEED) acc_need();
  else if (a & R_DROP) acc_drop();

  // the template
  #ifdef HOSTSIM
  if (lc_arm) arm_tpl((const uchar *)r->t, r->len, p, op); else
  #endif
  emit_tpl((const uchar *)r->t, r->len, p, op);

  // ACC after
  switch (r->acc & 0xF0) {
  // R_SLOT: the op wrote mem[a], so AX's "== mem[a]" (U from AX) is old
  case R_SLOT:   acc_s = 0xff; acc_ps(p[0]); break;
  case R_LOST:   acc_lost(); break;
  case R_AX:     acc_ax(); break;
  case R_AXBZ:   acc_ax_byte(1); break;
  case R_AXB:   acc_ax_byte(0); break;
  case R_AXSLOT: acc_ax_slot(p[0]); break;
  case R_AXCOPY:                             // C d s: = mem[s] too
    acc_ax_slot(p[0]);
    if (is_const(p[1])) { acc_hk = 1; acc_k = const_val(p[1]); }
    break;
  case R_SETS:   acc_keep(); acc_s = p[0]; break;
  case R_AXZ:    acc_ax(); acc_z = 2; break;
#ifdef HOSTSIM
  case R_KEEPS:  acc_keep(); if (acc_at == ACC_AX) acc_s = p[0]; break;
  case R_FUSED3: acc_drop(); acc_ps(p[2]); lc_rskip = 2; break;
  case R_AXSKIP: acc_ax(); lc_rskip = 2; break;
#endif
  case R_FUSED:                              // op v; S d: d pending, Y A
    acc_drop(); acc_ps(p[1]);
    lc_yah = p[1]; lc_yah_at = lc_at;
    lc_rskip = 2;                            // the S eaten
    break;
  default:       acc_keep();
  }

  // ACC moved for another rule: match again
  if (r->acc & R_AGAIN) goto again;
  return 1;
}
// emit_wb: the GC's write barrier after a word store through zero page
// pointer zp (Y at the word, A its lo byte: every store path leaves it):
// "bit _opwbone; beq; jsr _opwb, .byte zp" (ivm-lib.asm, GC_STICKY).
// Only when the image's lib has it (a sticky lib); the host
// simulator's (no lib): none
//
// - a number or nil stored (bit 0 clear): the beq skips the call, 7
//   cycles
// - a pending const one: no barrier at all
// - _opwb keeps A X (ACC), not Y P: the JIT keeps neither across an op
static void emit_wb(uchar zp) {
  #ifdef HOSTSIM
  static uchar has = 2;                  // 2: not asked yet

  if (!hl_lib) return;
  if (has == 2) has = hl_has("_opwb");
  if (!has) return;

  // a const number or nil: never a pointer
  if (acc_at == ACC_PEND && acc_hk && !(acc_k & 1)) return;

  // a pointer only: the call
  ema(BIT, REF(opwbone));
  em2(BEQ, 4);                           // over the jsr and its byte
  ema(JSR, REF(opwb));
  em(zp);
  #else
  (void)zp;
  #endif
}

// emit template t (len bytes) on the slot operands p; op: for A_ALU,
// LIB_MULDIV
static void emit_tpl(const uchar *t, uchar len, const uchar *p, uchar op) {
  const uchar *e, *rs = 0, *re = 0;
  uchar b, c, a, zp = lc_tzp, rn = 0, sti = 0;
  word fx[4], top = 0, smfix = 0, a16;
  uchar nfx = 0;

  // by the opcode's column (lo nibble c)
  for (e = t + len; t < e; ) {
    b = *t++;
    c = b & 15;

    // abs op / A_ALU (columns C D E F): + slot spec
    if (c >= 12) {
      c = *t++;
      if (b == A_ALU)
        b = op == '+' ? ADC : op == '-' ? SBC : op == '&' ? AND_ :
            op == '|' ? ORA : EOR;
      a = c & 15;
      c &= RS_HI;

      // the pending ACC: a const as #imm, else its slot
      if (a == RS_ACC && acc_hk)
        em2(immop(b), (uchar)(c ? acc_k >> 8 : acc_k));

      // opmemset_adr: absolute
      else if (a == RS_MSA) ema(b, (word)(REF(opmemset_adr) + (c ? 1 : 0)));

      // a static array's element at a const index: absolute
      else if (a == RS_KK) ema(b, (word)(const_val(p[0]) + const_val(p[1])));
      else if (a == RS_KW)
        ema(b, (word)(const_val(p[0]) + (const_val(p[1]) << 1) + (c ? 1 : 0)));
      else if (a == RS_KA3) ema(b, const_val(p[0] + 1));
    #ifndef __CC65__          // ivm-jit.sim: no room (its heap, 64 KB)
      else if (a == RS_KA) ema(b, (word)(const_val(p[0]) + (c ? 1 : 0)));
    #endif
      else if (a == RS_K32) ema(b, (word)(const_val(p[0] + 1) + const_val(p[1])));

      // a slot
      else {
        a = a == RS_VAL ? (uchar)(lc_cur_frame + 1) :
            a == RS_ACC ? acc_s : p[a - 1];
        emit_alub(b, a, c);
      }

    // actions (columns 2, 3; not LDX #)
    } else if (c == 3 || (c == 2 && b != LDXN)) {
      switch (b) {
      case A_PEND0: case A_PEND1: emit_lda_pend(b >> 4); break;
      case A_PTR:   zp = emit_ptr(p[0]); break;
      case A_INC1:  emit_inc(p[0]); break;
      case A_PATCH: empatch(fx[--nfx & 3]); break;
      case A_PATCHU:                         // the one under the top
        nfx--;
        top = fx[(nfx - 1) & 3]; fx[(nfx - 1) & 3] = fx[nfx & 3];
        empatch(top);
        break;
      // a const index < 128 (p->f): the pointer itself, Y = 2k, no add
      case A_ELW:
        if (is_const(p[1]) && const_val(p[1]) < 128 && !is_const(p[0])) {
          zp = emit_ptr(p[0]);
          lc_ty0 = (uchar)(const_val(p[1]) << 1);
        } else {
          lc_ty0 = ai_word(p[0], p[1]);
          zp = AI;
        }
        break;
      case A_ELB:   ai_byte(p[0], p[1]); zp = AI; break;
      case A_YK0:   em2(LDYN, lc_ty0); break;
      case A_YK1:   em2(LDYN, (uchar)(lc_ty0 + 1)); break;
      case A_YJ0:   em2(LDYN, lc_ty1); break;
      case A_YJ1:   em2(LDYN, (uchar)(lc_ty1 + 1)); break;
      case A_ZAI:   zp = AI; break;
      case A_ZAS:   zp = AS; break;
      case A_BRD:   emjump(*t++, lc_tdest); break;
      case A_CARRY:
        if (op == '+') em(CLC); else if (op == '-') em(SEC);
        break;
      case A_ELBK:                           // Y = idx lo, A = idx hi
        if (lc_axs == p[1]) TPL(_TAY _TXA, 0);
        else if (lc_yas != p[1]) TPL(_LDY RLO2 _LDA RHI2, p);
        TPL(_CLC _ADC RHI1, p);              // + base hi: the abs,Y's hi
        em(STA); smfix = lc_at; em(0); em(0);
        break;
      case A_FOLD: {
        word k = const_val(p[0]);
        acc_pk((word)(op == '+' ? acc_k + k : op == '-' ? acc_k - k :
                      op == '&' ? (acc_k & k) : op == '|' ? (acc_k | k) :
                      (acc_k ^ k)));
        break;
      }
      case A_TOP:   top = lc_at; break;
      case A_BACK:  b = *t++; em2(b, (uchar)(top - (lc_at + 2))); break;
      case A_LD1:   emit_load_slot(p[0]); break;
      case A_LD2:   emit_load_slot(p[1]); break;
      case A_LDO:   em2(LDAN, p[0]); break;
      case A_NOW:   acc_need(); break;
      case A_STR:   c = 0; do em(p[c]); while (p[c++]); break;
      case A_REP:                            // next c bytes, lc_rn times
        c = *t++;
        if (lc_rn) { rs = t; re = t + c; rn = lc_rn; }
        else t += c;
        break;
      case A_SUB8:  lc_rn -= 8; break;
      case A_LDYRN: em2(LDYN, lc_rn); break;
      }

    // branch: forward, A_PATCH lands it
    } else if ((b & 0x10) && c == 0) fx[nfx++ & 3] = emrel(b);

    // abs,Y (column 9, odd rows) + RKA1 / RKA3: slot 1's / 1 + 1's const
    // as the address; an R_ELBK before stores into its hi
    else if (c == 9 && (b & 0x10)) {
      ema(b, const_val(p[0] + (*t++ == RS_KA3)));
      if (smfix) {
        lc_out[smfix]     = (uchar)(lc_out_org + lc_at - 1);
        lc_out[smfix + 1] = (uchar)((lc_out_org + lc_at - 1) >> 8);
        smfix = 0;
      }
    }

    // (zp),Y: on the pointer of A_PTR / A_ELW / A_ELB (a store: sti,
    // the barrier after a word store's rule)
    else if ((b & 0x10) && c == 1) {
      em2(b, zp);
      if (b == STAIY) sti = 1;
    }

    // JSR library routine
    else if (b == JSR) {
      c = *t++;
      if (c == LIB_MULDIV)
        c = op == '*' ? LIB_MUL : op == '/' ? LIB_DIV : LIB_MOD;
      a16 = rule_ref(c);
      if (a16 > lc_libtop) lc_libtop = a16;    // the lib the image needs
      ema(JSR, a16);
    }

    // BRK RTI RTS: one byte
    else if (c == 0 && !(b & 0x80)) em(b);

    // zp op on _TZP / _TZP1: the pointer
    else if (c >= 4 && c <= 6 && !(b & 0x10) && *t < 2) em2(b, zp + *t++);

    // #imm, zp, (zp,X): + its operand byte
    else if (c <= 2 || (c >= 4 && c <= 6) || c == 9) em2(b, *t++);

    // implied: one byte
    else em(b);

    // end of an R_REP body: again
    if (t == re && --rn) t = rs;
  }

  // a word stored through a pointer (")" "!"): the GC's barrier. A
  // static array's (absolute: no (zp),Y) needs none: a root
  if (sti && (op == ')' || op == '!')) emit_wb(zp);
}
static int jit_rule(uchar op, const uchar *p) { return jit_rule_k(op, op, p); }

// e f: Y = 2 * the vector in mem[v] (its index in the word tables)
static void emit_apply_y(uchar v) {
  if (is_const(v)) { em2(LDYN, (uchar)((const_val(v) & 0x3f) << 1)); return; }
  emop2(LDA, slotlo(v)); em2(ANDN, 0x3f); em(ASLA); em(TAY);
}

#ifdef IVM_LISP
// ---- lisp ops (ivm.c IVM_LISP) -----------------------------------------
// A cons: 2 words, car cdr, its address ...11 (ivm.c ivm_cons)
#define JW         2                      // the 6502's word: cdr's offset
#define CONS_TAG   3                      // address & 3 == 3: a cons
#define LISP_STEPS 16                     // max car / cdr steps of one op: nth 15

// AX = the word at AX + off (tmp1 / tmp2 = AX). Y lost
static void emit_word_at(uchar off) {
  em2(STAZ, tmp1); em2(STXZ, tmp2);
  em2(LDYN, (uchar)(off + 1)); em2(LDAIY, tmp1); em(TAX);
  em(DEY); em2(LDAIY, tmp1);
}

// $04 is always 0 (t's cdr's high byte, ivm-lib.asm _ivmlib_start),
// $05 free: ($04),Y with $05 = the page, Y = the low byte is AX itself
#define ZP04 0x04

// AX = car(AX): 10 B, not 12 (emit_word_at). Only on a cons: its cell
// never crosses a page ($XX03..$XXFB), so the iny can't wrap. Y lost
static void emit_car_ax(void) {
  em(TAY); em2(STXZ, ZP04 + 1);
  em(INY); em2(LDAIY, ZP04); em(TAX);
  em(DEY); em2(LDAIY, ZP04);
}

// a car / cdr step on AX
static void emit_lisp_step(uchar cdr) {
  if (cdr) emit_word_at(JW); else emit_car_ax();
}

// AX = the word at mem[s] + off, through slot s itself: -z, its slot in
// zero page is a pointer already. 7 B, no copy into tmp1 / tmp2.
//
// Returns:
//   1  done
//   0  s not in zero page (or a const): nothing emitted
static uchar emit_word_at_zp(uchar s, uchar off) {
  word a;

  if (s == 0xff || is_const(s)) return 0;
  a = slotlo(s);
  if (a > 0xfe) return 0;
  em2(LDYN, (uchar)(off + 1)); em2(LDAIY, (uchar)a); em(TAX);
  em(DEY); em2(LDAIY, (uchar)a);
  return 1;
}

// AX = the word at ACC + off (0 car, JW cdr; car: a cons, no page
// crossing). ACC a zero page slot
// (a pending load of it, or AX == it: stored there just now): through it
// (emit_word_at_zp), else ACC into AX first
static void emit_acc_word_at(uchar off) {
  if (((acc_at == ACC_PEND && !yah_is(acc_s)) || acc_at == ACC_AX) &&
      !acc_hk && emit_word_at_zp(acc_s, off)) {
    lc_acc_said++;
    return;
  }
  acc_need();
  emit_lisp_step(off);
}

// The car / cdr steps on AX: no cons test, nil's car and cdr are the
// 0s at $00-$03, t's (t = 1) at $01-$04 (ivm-lib.asm _ivmlib_start).
//   cdr   n steps: 0 car, 1 cdr
//   n     how many
//
// The first step from ACC (emit_acc_word_at: a zp slot used in place).
// n 0: ACC into AX only
static void emit_lisp_steps(const uchar *cdr, uchar n) {
  uchar i;

  if (!n) { acc_need(); return; }
  emit_acc_word_at((uchar)(cdr[0] ? JW : 0));
  for (i = 1; i < n; i++) emit_lisp_step(cdr[i]);
}

// ACC = r(mem[s], ACC): JT ($FE / $FF) = mem[s] through Y, AX holds
// ACC, JSR r (ivm-lib: opcons, opnth ...)
static void emit_jt_call(uchar s, word r) {
  acc_need();
  if (is_const(s)) {
    em2(LDYN, (uchar)const_val(s)); em2(STYZ, tmp1);
    em2(LDYN, (uchar)(const_val(s) >> 8)); em2(STYZ, (uchar)(tmp1 + 1));
  } else {
    emop2(LDY, slotlo(s)); em2(STYZ, tmp1);
    emop2(LDY, slothi(s)); em2(STYZ, (uchar)(tmp1 + 1));
  }
  if (r > lc_libtop) lc_libtop = r;          // the lib the image needs
  ema(JSR, r);
  acc_ax();
}

// nth# nthcdr#: up to this many steps inline (cadr cddr: 12 B a step),
// more: ivm-lib's _opnthy _opnthcdry (ldy #n, jsr: 5 B)
#define LISP_INLINE 2

// : nn (: 7# vv), as ivm.c ivm_colon. p: at nn
static void emit_colon(const uchar *p) {
  uchar b = p[0], n = b & 0xf, cdr[LISP_STEPS], k = 0, i;

  // C....R: the steps from the top bit down, to the sentinel
  if (b & 0x80) {
    for (b = (uchar)(b << 1); b & 0x7f; b = (uchar)(b << 1))
      cdr[k++] = (uchar)(b >> 7);
    emit_lisp_steps(cdr, k);
    acc_ax();
    return;
  }

  switch (b >> 4) {

  // add#: + n, 0: - 1
  case 1:
    acc_need();
    if (n) { em(CLC); em2(ADCN, n); em2(BCC, 1); em(INX); }
    else { em(SEC); em2(SBCN, 1); em2(BCS, 1); em(DEX); }
    acc_ax();
    return;

  // shr# shl#: hi in tmp2
  case 2: case 3:
    acc_need();
    if (n) {
      em2(STXZ, tmp2);
      for (i = 0; i < n; i++)
        if (b >> 4 == 2) { em2(LSRZ, tmp2); em(RORA); }
        else { em(ASLA); em2(ROLZ, tmp2); }
      em2(LDXZ, tmp2);
    }
    acc_ax();
    return;

  // nth#: n cdrs then car; nthcdr#: n cdrs (past the end: nil)
  case 4: case 5:
    k = (uchar)(b >> 4 == 4 ? n + 1 : n);
    if (k > LISP_INLINE) {
      word r = b >> 4 == 4 ? REF(opnthy) : REF(opnthcdry);
      acc_need();
      em2(LDYN, n);
      if (r > lc_libtop) lc_libtop = r;
      ema(JSR, r);
    } else {
      for (i = 0; i < n; i++) cdr[i] = 1;
      cdr[n] = 0;
      emit_lisp_steps(cdr, k);
    }
    acc_ax();
    return;

  // slot-get#: the word n
  // (any pointer: a struct may cross a page, so not emit_car_ax)
  case 6:
    if (((acc_at == ACC_PEND && !yah_is(acc_s)) || acc_at == ACC_AX) &&
        !acc_hk && emit_word_at_zp(acc_s, (uchar)(n * JW)))
      lc_acc_said++;
    else {
      acc_need();
      emit_word_at((uchar)(n * JW));
    }
    acc_ax();
    return;

  // slot-set# vv: the word n of mem[vv] = ACC (kept)
  // (mem[vv] in zp: through it; a pending ACC from where it is, as ')')
  case 7:
    if (slotlo(p[1]) <= 0xfe && !is_const(p[1]) && acc_at == ACC_PEND) {
      em2(LDYN, (uchar)(n * JW + 1));
      emit_lda_pend(1); em2(STAIY, (uchar)slotlo(p[1])); em(DEY);
      emit_lda_pend(0); em2(STAIY, (uchar)slotlo(p[1]));
      emit_wb((uchar)slotlo(p[1]));              // the GC's barrier
      acc_keep();
      return;
    }
    acc_need();
    if (slotlo(p[1]) <= 0xfe && !is_const(p[1])) {
      em2(LDYN, (uchar)(n * JW)); em2(STAIY, (uchar)slotlo(p[1]));
      em(INY); em(PHA); em(TXA); em2(STAIY, (uchar)slotlo(p[1])); em(PLA);
      emit_wb((uchar)slotlo(p[1]));
      acc_keep();
      return;
    }
    if (is_const(p[1])) {
      em2(LDYN, (uchar)const_val(p[1])); em2(STYZ, tmp1);
      em2(LDYN, (uchar)(const_val(p[1]) >> 8)); em2(STYZ, tmp2);
    } else {
      emop2(LDY, slotlo(p[1])); em2(STYZ, tmp1);
      emop2(LDY, slothi(p[1])); em2(STYZ, tmp2);
    }
    em2(LDYN, (uchar)(n * JW)); em2(STAIY, tmp1);
    em(INY); em(PHA); em(TXA); em2(STAIY, tmp1); em(PLA);
    emit_wb(tmp1);
    acc_keep();
    return;
  }

  // 0#: nothing yet (as the VM)
  acc_keep();
}
#endif

// main's vector, if main runs once: _start's call (the first call op from
// lc_main_bc) is the only call of it, and no jump goes to its start. 0xff:
// not so
static uchar main_once(void) {
  word pc = lc_main_bc, k;
  uchar v = 0xff, n = 0, op;

  // _start calls it
  while (pc < lc_len && lc_code[pc] < 0xC0) {
    k = ivm_oplen(lc_code + pc);
    pc += k ? k : 1;
  }
  if (pc >= lc_len) return 0xff;
  v = IVM_CALL_VEC(lc_code + pc);
  if (!lc_vec_bc || v >= lc_ncall) return 0xff;

  // only there; no jump back to its start
  for (pc = 0; pc < lc_len; pc += k ? k : 1) {
    op = lc_code[pc];
    if (op >= 0xC0 && IVM_CALL_VEC(lc_code + pc) == v) n++;
    if (ivm_jump(lc_code + pc, pc) == lc_vec_bc[v]) return 0xff;
    k = ivm_oplen(lc_code + pc);
  }
  return n == 1 ? v : 0xff;
}

// One op of main's global inits, done now: C L S Z l s on mem[] and ACC.
// 0: not one of them (or ACC unknown for an S): the inits end here
static uchar init_fold(const uchar *p) {
  uchar op = p[0], d = p[1], k = lc_constidx;

  // a load: ACC = mem[s] (a const, or what the inits put there)
  if (op < 32 || op == 'L' || op == 'l' || op == 'C') {
    uchar s = op < 32 ? op : op == 'C' ? p[2] : d;
    lc_ifv = s >= k ? lc_constmem[s] : lc_initmem[s];
    if (op == 'l') lc_ifv &= 0xff;
    lc_ifk = 1;
    if (op != 'C') return 1;
  } else if (op == 'Z' || op == 'Y') {
    if (d >= k) return 0;
    lc_initmem[d] = op == 'Y';
    return 1;
  } else if ((op != 'S' && op != 's') || !lc_ifk) return 0;

  // a store: mem[d] = ACC (s: its lo, hi 0)
  if (d >= k) return 0;
  lc_initmem[d] = op == 's' ? (word)(lc_ifv & 0xff) : lc_ifv;
  return 1;
}

static word ivm_jit1(const uchar *code, word code_len,
  uchar *out, word out_max,
  word *map, word map_n,
  word mem_base,
  word out_org,
  const word *vec_bc, const uchar *frame_base, uchar ncall, uchar pvec)
{
  const uchar *p, *end;
  word i, bc_pc;
  uchar op;
  #ifdef JIT_TRACE
  word ostart;
  #endif

  if (!code || !out || !map || code_len > map_n) return 0;

  zpmap_init();

  lc_out = out; lc_at = 0; lc_max = out_max; lc_code = code; lc_len = code_len;
  lc_exit_at = 0xffff;
  lc_map = map; lc_mapn = map_n; lc_mem = mem_base;
  lc_nfix = 0;
  lc_nloop = 0;
  lc_nksa = 0;
  lc_err = 0;
  acc_at = ACC_AX; acc_hk = 0; acc_s = 0xff; acc_x0 = 0; acc_z = 0;
  lc_axs = 0xff; lc_axs_at = 0xffff;
  lc_yas = 0xff; lc_yas_at = 0xffff; lc_ya_bc = 0xffff;
  ai_drop(); lc_plus_src = 0xff;
  lc_out_org = out_org;
  lc_libtop = 0;
  #ifdef JIT_TAIL_PHA
  lc_tail_sub = 0xffff;
  #endif
  lc_kread = 0;
  lc_ifold = 0;
  lc_ncall = ncall;
  lc_fbase = frame_base;
  lc_pvec = pvec;
  lc_semi = 0; lc_nrs = 0;
  #ifdef JIT_R_SWAP
  lc_rpush = 0;
  #endif
  lc_vec_bc = vec_bc;
  lc_cur_frame = frame_base ? frame_base[0] : 0;
  lc_main_vec = lc_initmem ? main_once() : 0xff;

  for (i = 0; i < code_len; i++)
    map[i] = 0xffff;

  // labels: every jump target, loop body starts (n jumps there), function
  // entries and main's trampoline. 't' / 'n' rel are not used by the JIT.
  memset(lc_wword, 0, sizeof lc_wword);
  if (frame_base)
    for (i = 0; i < ncall; i++) {                  // call frame headers
      uchar f = frame_base[i], k;
      for (k = 0; k <= FR_ACC; k++) wword((uchar)(f + k));
    }
  lc_alias = 0;
  lc_lbl = (uchar *)calloc((code_len >> 3) + 1, 1);
  if (lc_lbl) {
    word t, n;
    #define LBL(x) if ((x) < code_len) lc_lbl[(x) >> 3] |= (uchar)(1 << ((x) & 7))
    for (i = 0; i < code_len; i += n) {
      n = ivm_oplen(code + i);
      if (!n) n = 1;
      if (code[i] == '`') lc_alias = 1;            // & of a variable
      if (code[i] == ';') lc_semi = 1;             // FR_VAL read (R saves it)
      if (strchr("SIJUCMH',tu", code[i]) && i + 1 < code_len)
        wword(code[i + 1]);                        // word write (byte slots)
      // e/f nn: its copy loop writes params 1..nn-1 of whichever
      // function it calls: any frame's
      if ((code[i] == 'e' || code[i] == 'f') && frame_base) {
        word f, k;
        for (f = 0; f < ncall; f++)
          for (k = 1; k < code[i + 1]; k++)
            wword((uchar)(frame_base[f] + FR_ACC + k));
      }
      // y 42 / y 43: as e (n: nn | tail | pv << 8), and the regions'
      // slots (swapped: words)
      if (code[i] == 'y' && (code[i + 1] == XY_APPLY || code[i + 1] == XY_RCALL) &&
          frame_base && lc_constmem) {
        word f, k, nv = const_val(code[i + 2]);
        for (f = 0; f < ncall; f++)
          for (k = 1; k < (nv & 0x7f); k++)
            wword((uchar)(frame_base[f] + FR_ACC + k));
      }
      if (((code[i] == 'x' && (code[i + 1] == XY_CLOSURE || code[i + 1] == XY_CLOCOPY)) ||
           (code[i] == 'y' && code[i + 1] == XY_RCALL)) && frame_base && lc_constmem) {
        word d = const_val(code[i + (code[i] == 'x' ? 2 : 3)]), k;
        uchar ve = (uchar)(d >> 8);
        word e = ve < ncall ? frame_base[ve] : lc_constidx;
        for (k = frame_base[d & 0xff]; k < e; k++) wword((uchar)k);
      }
      if (IS_LOOP(code[i]) && is_loop_head(i)) {
        LBL(i + 4);                                // body start
        continue;
      }
      if (code[i] == 'n') continue;
      t = ivm_jump(code + i, i);
      if (code[i] == 'B' && t < code_len && IS_LOOP(code[t]) &&
          i_exit_b(t) == i + 2)
        t = 0xffff;                // closes a rotated while: no jump to 't'
      if (t != 0xffff) LBL(t);
      // 'B' to a slot load: candidate "AX == slot" label
      if (code[i] == 'B' && t < code_len && lc_nksa < MAX_LOOPS * 4 &&
          (code[t] < 32 || code[t] == 'L') && !is_fn_entry(t) &&
          t != lc_main_bc) {
        ksa_add(t, code[t] < 32 ? code[t] : code[t + 1], 1);
      }
    }
    for (i = 0; vec_bc && i < ncall; i++) LBL(vec_bc[i]);
    LBL(lc_main_bc);
    #undef LBL
    // ... but not if any other jump goes there
    for (i = 0; i < code_len; i += n) {
      n = ivm_oplen(code + i);
      if (!n) n = 1;
      t = IS_LOOP(code[i]) && is_loop_head(i) ? (word)(i + 4)
          : code[i] == 'n' || code[i] == 'B'
          ? 0xffff : ivm_jump(code + i, i);
      if (t != 0xffff) {
        LcKsa *q;
        while ((q = ksa_at(t)) != 0) q->bc = 0xffff;
      }
    }
  }

  // NOP until odd absolute address
  while (((out_org + lc_at) & 1) == 0)
    em(NOP);

  // JMP + vector table: JMP uses first word (main = vector 0)
  em(JMP);
  lc_jmp_at = lc_at;            // operand starts here
  lc_vecmark = lc_at;
  for (i = 0; i < ncall; i++) {
    em(0); em(0); // patched at function entry
  }

  // the shared T-tailcall unstacker, right here: reached only by JSR
  // (nothing before it falls through), so no skip-jump needed. Not
  // emitted at all if this program has no T op.
  #ifdef JIT_TAIL_PHA
  {
    word si, sn;
    uchar tail_used = 0;
    for (si = 0; si < code_len; si += sn) {
      sn = ivm_oplen(code + si);
      if (!sn) sn = 1;
      if (code[si] == 'T') { tail_used = 1; break; }
    }
    if (tail_used) lc_tail_sub = emit_tail_unstack();
  }
  #endif

  // APPLY (e f), only if used, reached only by JSR / LDA abs,Y:
  //   JMP (tmp1)    e's call to the vector's entry (from the table above)
  //   a word each   the vector's first earlier param (frame + FR_ACC + 1)
  {
    word si, sn;
    uchar apply_used = 0;
    for (si = 0; si < code_len; si += sn) {
      sn = ivm_oplen(code + si);
      if (!sn) sn = 1;
      if (code[si] == 'e' || code[si] == 'f' ||
          (code[si] == 'y' && (code[si + 1] == XY_APPLY || code[si + 1] == XY_RCALL))) {
        apply_used = 1;
        break;
      }
    }
    lc_apply_jmp = lc_apply_ptab = lc_apply_vtab = 0xffff;
    if (apply_used) {
      lc_apply_jmp = (word)(lc_out_org + lc_at);
      em(JMPI); em(tmp1); em(0);
      lc_apply_ptab = (word)(lc_out_org + lc_at);
      for (i = 0; i < ncall; i++) {
        word a = frame_base ? slotlo((uchar)(frame_base[i] + FR_ACC + 1)) : 0;
        em((uchar)a); em((uchar)(a >> 8));
      }
      // the entries: a copy of the vector table (its word 0 becomes the
      // startup JMP's operand: main, not vector 0)
      lc_apply_vtab = lc_at;
      for (i = 0; i < ncall; i++) { em(0); em(0); }
    }
  }

  // closures: a descriptor per region (ivm-lib.asm _opclomake): its
  // address in mem[], its bytes, its owner (0)
  lc_nclo = 0;
  {
    word si, sn;
    uchar k;
    for (si = 0; si < code_len; si += sn) {
      word d;
      uchar ve;
      if (!(sn = ivm_oplen(code + si))) sn = 1;
      if (!((code[si] == 'x' && (code[si + 1] == XY_CLOSURE || code[si + 1] == XY_CLOCOPY)) ||
            (code[si] == 'y' && code[si + 1] == XY_RCALL))) continue;
      d = const_val(code[si + (code[si] == 'x' ? 2 : 3)]);
      for (k = 0; k < lc_nclo && lc_clod[k] != d; k++) ;
      if (k < lc_nclo) continue;
      if (lc_nclo == LC_NCLO || !frame_base) { lc_err = 1; break; }
      ve = (uchar)(d >> 8);
      lc_clod[k] = d;
      lc_cloa[k] = (word)(lc_out_org + lc_at);
      lc_nclo++;
      {
        word a = slotlo(frame_base[d & 0xff]);
        word e = ve < ncall ? slotlo(frame_base[ve]) : slotlo(lc_constidx);
        em((uchar)a); em((uchar)(a >> 8)); em((uchar)(e - a)); em(0); em(0);
      }
    }
  }

  p = code;
  end = code + code_len;

  #ifdef JIT_TRACE
  ostart = lc_at;
  #endif

  while (p < end) {
    bc_pc = (word)(p - code);

    // a label here: ACC is not what the previous op left on every path.
    // A pending load is emitted BEFORE map[bc_pc]: jumps here skip it.
    if (is_label(bc_pc)) {
      // lc_ksa: only worth it if the fall-in has AX == slot already
      // ('t': its JMP said so), else drop it: the 'B's come later
      LcKsa *q = ksa_at(bc_pc);
      if (q && !(acc_at == ACC_AX && acc_s == q->slot)) q->bc = 0xffff, q = 0;
      if (q) acc_ax_slot(q->slot);
      else if (bc_pc == lc_ya_bc) acc_lost();     // stride body: Y/A = var
      else if (acc_free_label(bc_pc)) acc_lost();
      else acc_label();
    }

    // Catch function entries (?)
    if (bc_pc <  lc_mapn)    lc_map[bc_pc] = lc_at;
    if (bc_pc == lc_main_bc) lc_main_at = lc_at;

    // _start: S into the exit stub's LDX # (the trampoline comes after
    // the functions, so a q below main has made the stub by now)
    if (bc_pc == lc_main_bc && lc_exit_at != 0xffff) {
      em(TSX);
      ema(STX, (word)(lc_out_org + lc_exit_at + 3));
      acc_lost();
    }

    // function entry: patch vector word, set frame, store AX to ACC home
    if (vec_bc && frame_base) {
      for (i = 0; i < ncall; i++) {
        if (vec_bc[i] == bc_pc) {
          word abs = (word)(out_org + lc_at);
          word at = (word)(lc_vecmark + i * 2);
          if (at + 1 < lc_max) {
            lc_out[at]     = (uchar)(abs & 0xff);
            lc_out[at + 1] = (uchar)(abs >> 8);
          }
          lc_cur_frame = frame_base[i];
          lc_nrs = 0;
          #ifdef JIT_R_SWAP
          lc_rpush = 0;
          #endif
          // first in function: mem[fp+FR_ACC] = AX (incoming arg / ACC home)
          emit_store_slot((uchar)(lc_cur_frame + FR_ACC));
          acc_ax_slot((uchar)(lc_cur_frame + FR_ACC));

          // a jump to the entry (lisp: a while first): it lands after
          // the store, not on it (that would store AX, its last param,
          // again each round). A join: as at a label above
          if (is_jump_to(code, code_len, bc_pc)) {
            if (bc_pc < lc_mapn) lc_map[bc_pc] = lc_at;
            if (acc_free_label(bc_pc)) acc_lost();
            else acc_label();
          }

          // main starts with the global inits: fold them (main_once)
          if (i == lc_main_vec) { lc_ifold = 1; lc_ifk = 0; }
          break;
        }
      }
    }

    // main's global inits: done now, into mem[]: no code. Until another
    // op or a label: then ACC is the pending const they left
    if (lc_ifold) {
      if ((bc_pc == lc_vec_bc[lc_main_vec] || !is_label(bc_pc)) &&
          init_fold(p)) {
        p += ivm_oplen(p);
        continue;
      }
      lc_ifold = 0;
      if (lc_ifk) acc_pk(lc_ifv);
    }

    // NEXT op
    op = *p++;
    lc_op = op; lc_bc = bc_pc; lc_acc_said = 0;

    // element cache: drop it at joins, calls ($C0+), jumps (n B k),
    // sys calls (x y z), returns (q X ; Q), tail calls (T), loop heads
    if (is_label(bc_pc) || op >= 0xC0 || strchr("nBkxyzqXTR;Qef", op) ||
        (IS_LOOP(op) && is_loop_head(bc_pc)))
      ai_drop();

    // a write of slot w: drops the cache if w is its base or idx, the
    // a[j+c] relation if w is t or src
    // & of a variable: a store through a pointer may write any slot
    else if (lc_alias && op >= 32 && strchr("!,w)]mAVxy:", op)) {
      ai_drop();
      if (op == 'm' || op == 'A') acc_s = 0xff;
    }
    else if (op >= 32 && strchr("SIJUCMH',sijZYF", op)) {
      uchar w = *p;
      if (lc_ai_kind && (w == lc_ai_base || w == lc_ai_idx)) lc_ai_kind = 0;
      if (w == lc_rel_t || w == lc_rel_src) lc_rel_t = 0xff;

      // new relation: S t after "+ c" (t = src + c), C t2 t (t2 too)
      if (op == 'S' && lc_plus_src != 0xff && lc_plus_src != w) {
        lc_rel_t = w; lc_rel_src = lc_plus_src; lc_rel_c = lc_plus_c;
      } else if (op == 'C' && p[1] == lc_rel_t && w != lc_rel_src) {
        lc_rel_t = w;
      }
    }
    if (op != 'S') lc_plus_src = 0xff;          // "+ c" only right before S

    // AX holds slot lc_axs (valid while no code is emitted, no label)
    if (acc_at == ACC_AX) { lc_axs = acc_s; lc_axs_at = lc_at; }
    else if (lc_at != lc_axs_at || is_label(bc_pc)) lc_axs = 0xff;

    // Y / A hold slot lc_yas (stride loop body)
    if (bc_pc == lc_ya_bc) { lc_yas = lc_ya_next; lc_yas_at = lc_at; }
    else if (lc_at != lc_yas_at) lc_yas = 0xff;

    // Z flag of the last op's ACC: for this op (not after a label)
    lc_z = (!is_label(bc_pc) && acc_at == ACC_AX) ? acc_z : 0; acc_z = 0;

    #ifdef JIT_TRACE
      printf("------- %02x '%c' %02x %02x %02x %02x ------\n",
        op, isprint(op) ? op : ' ', p[0], p[1], p[2], p[3]);
    #endif

    #ifdef JIT_R_SWAP
    // an R's arg (S proxy.k, an R pending): pushed, lo then hi (A kept
    // through Y, unless the next op doesn't read ACC)
    if (op == 'S' && lc_rpush && r_isarg(*p)) {
      acc_need();
      em(PHA);
      if (acc_unread((word)(bc_pc + 2))) { em(TXA); em(PHA); acc_lost(); }
      else { em(TAY); em(TXA); em(PHA); em(TYA); acc_ax(); }
      p++;
      goto report;
    }
    #endif

    // 0..31: fast load mem[op] (lazily; nothing if AX already holds it)
    if (op < 32) { acc_ps(op); goto report; }

    // hibit: vector call ($C0+) or zjp
    if (op & 0x80) {

      if (op < 0xC0) {

        // zjp 0x80+rel: jump forward rel if ACC == 0 (ACC kept)
        //   CMP #0; BNE skip; CPX #0; BEQ dest; skip:
        word dest = (word)((p - code) + (op & 0x3f));

        // ACC is mem[s]: test the slot, ACC stays (or becomes) pending
        //   pending:   LDA lo; ORA hi; BEQ dest        (no load)
        //   AX == it:  ORA hi; BEQ dest                (A gone, mem[s] not)
        // Only if dest doesn't read ACC: a label wants it in AX
        if (!lc_z && !acc_hk && acc_s != 0xff && acc_free_label(dest) &&
            (acc_at == ACC_PEND || (acc_at == ACC_AX && !acc_x0))) {
          uchar s = acc_s;
          if (acc_at == ACC_PEND) emop2(LDA, slotlo(s));
          emop2(ORA, slothi(s));
          emjump(BEQ, dest);
          acc_keep();
          acc_at = ACC_PEND; acc_s = s;
          goto report;
        }

        acc_need();                      // in, KEEP
        if (lc_z) {                                         // Z is ACC == 0
          emjump(BEQ, dest);
          if (lc_z == 2) { acc_lost(); goto report; }       // X never set
        }
        else if (acc_x0) { em2(CMPN, 0); emjump(BEQ, dest); }   // X == 0
        else {
          lc_tdest = dest;
          TPL(_CMPN "\0" _BNE _CPXN "\0" R_BRD _BEQ R_PATCH, 0);
        }

      } else {

        // A vector call: one byte, or IVM_CALLX v (2: p past v).
        // Only vectors that exist in the call table are real calls.
        //
        // v < IVM_XVEC (240) for now, as on the interpreters. The JITs
        // can go further later (the slots' 1-2 byte value after
        // IVM_CALLX: 4095 in principle), the interpreters need not
        // (CALLS-DESIGN.md "Calls past 64")
        uchar v = (uchar)(op - 0xC0);
        if (op == IVM_CALLX) v = *p++;
        acc_need();                      // arg in AX -> result in AX
        if (v < lc_ncall) emit_jsr_vec(v);
        else {
          // not a real call — dump context so we can see what this byte is
          word pc = (word)(p - code - 1);
          printf("%%JIT: not-a-call 0x%02X (vec %u) at bc %u  ctx:",
            op, v, (unsigned)pc);
          {
            int k;
            word kstart = pc > 4 ? pc - 4 : 0;
            word kstop  = pc + 5 < code_len ? pc + 5 : code_len;
            for (k = (int)kstart; k < (int)kstop; k++)
              printf(" %02X%s", code[k], k == (int)pc ? "*" : "");
          }
          printf("\n");
        }
        acc_ax();

      }
      goto report;
    }

    // PAR: one operand byte, advances p
    #define PAR (*p++)

    switch (op) {
    // control: q / X return ACC, Q returns 0, ; the return value cell

    // q: exit with ACC. The trampoline's (after main's call): RTS. Below
    // main: S back to _start's (the stub, the first q makes it), RTS
    //   stub: STX tmp2; LDX #S; TXS; LDX tmp2; RTS   (S: _start's TSX)
    case 'q':
      acc_need();
      if (bc_pc > lc_main_bc) em(RTS);
      else if (lc_exit_at != 0xffff) ema(JMP, (word)(lc_out_org + lc_exit_at));
      else {
        lc_exit_at = lc_at;
        em2(STXZ, tmp2); em2(LDXN, 0); em(TXS); em2(LDXZ, tmp2); em(RTS);
      }
      acc_ax();
      break;

    // constants: loaded only if an op needs them in AX
    case '0': acc_pk(0); break;
    case '9': acc_pk(0xffff); break;

    // load/store
    case 'L': acc_ps(PAR); break;
    // frame args: fixed addresses from frame_base (no runtime fp)
    // '8' = first arg / ACC home at fp+FR_ACC
    // '1'..'7' = fp+FR_ACC+(op-'0')
    case '8': acc_ps((uchar)(lc_cur_frame + FR_ACC)); break;
    case '1': case '2': case '3': case '4':
    case '5': case '6': case '7':
      acc_ps((uchar)(lc_cur_frame + FR_ACC + (op - '0')));
      break;

    // arith / logic: in, NEW
    case '+': case '-': case '&': case '|': case '^': {
      uchar s = PAR, sa[2];

      // the a[j+c] relation: "+ c" on a pending slot
      lc_plus_src = (op == '+' && acc_at == ACC_PEND && !acc_hk &&
                     is_const(s) && const_val(s) < 128) ? acc_s : 0xff;
      lc_plus_c = (uchar)(is_const(s) ? const_val(s) : 0);

      // commutative, AX already holds mem[s] (k = i + prime right after
      // S prime): mem[s] OP mem[x]
      if (acc_at == ACC_PEND && !acc_hk && lc_axs == s && acc_s != s &&
          op != '-') {
        uchar x = acc_s;
        acc_ax_slot(s);
        s = x;
      }

      // the rules ('^' as '|': R_ALU uses the op)
      sa[0] = s; sa[1] = p[1];
      lc_rskip = 0;
      jit_rule_k(op == '^' ? '|' : op, op, sa);
      p += lc_rskip;
      break;
    }

    // compares → boolean ACC (0 or 1), X = 0.  UNSIGNED.
    //   T_CMPS:  C = ACC >= mem (CMP lo; TXA; SBC hi)
    //   T_RSUBS: C = mem >= ACC (mem + ~ACC + 1)
    //   T_NOTC:  A = !C, X = 0
    #define T_CMPS  _CMP RLO1 _TXA _SBC RHI1
    #define T_RSUBS _SEC _EORN "\xFF" _ADC RLO1 _TXA _EORN "\xFF" _ADC RHI1
    #define T_NOTC  _LDAN "\0" _TAX _ROLA _EORN "\x01"
    // '<': ACC < mem  <=>  borrow in ACC - mem  <=>  !C
    case '<': case '>': {
      uchar s = PAR, skip, brc;
      word t = fuse_branch((word)(p - code), &skip, &brc);
      if (t != 0xffff) {
        // compare + [? ...] + zjp / G: just the branch, no 0/1. Flags
        // C = !cond: '<' a - s, '>' s - a (a > s <=> s < a)
        if (acc_at == ACC_PEND && !acc_hk) {
          if (op == '<') emit_sub_flags(acc_s, s); else emit_sub_flags(s, acc_s);
        } else if (op == '<') {
          acc_need();
          TPL(T_CMPS, &s);
        } else {
          acc_need();
          TPL(T_RSUBS, &s);
        }
        p += skip;
        emjump(brc, t);
        acc_lost();
        break;
      }
      if (op == '>') goto op_gt;
      acc_need();
      TPL(T_CMPS T_NOTC, &s);
      acc_ax_byte(1);
      break;
    }
    // '>': ACC > mem  <=>  mem - ACC borrows  <=>  !C of (mem + ~ACC + 1)
    op_gt: {
      uchar s = p[-1];
      acc_need();
      TPL(T_RSUBS T_NOTC, &s);
      acc_ax_byte(1);
      break;
    }

    // * / % — helpers as in ivm-vm.asm (ACC op PAR); TODO: PARAX into zp_par
    // \x: the extended ops (ivm.c's table), signed. Inline, on the lib's
    // * / % (unsigned): the signs around them. AX the result
    case '\\': {
      uchar x = *p++, s = 0, sa[1];
      word f, g;
      if (strchr("<>}/%*xdm]", x)) s = PAR;
      acc_need();
      switch (x) {
      case '-': case 'a':                       // AX = -AX (\a: if < 0)
        f = 0;
        if (x == 'a') { em2(CPXN, 0x80); f = emrel(BCC); }
        emit_neg_ax();
        if (f) empatch(f);
        break;
      case '<': case '>':                       // signed: N of a - b (V)
        if (x == '<') {                         // ACC - mem
          em_slot(CMP, s, 0); em(TXA); em_slot(SBC, s, 1);
        } else {                                // mem - ACC
          em2(STAZ, 0xFE); em2(STXZ, 0xFF);
          em_slot(LDA, s, 0); em2(CMPZ, 0xFE);
          em_slot(LDA, s, 1); em2(SBCZ, 0xFF);
        }
        em2(BVC, 2); em2(EORN, 0x80);           // N: less
        em(ASLA); em2(LDAN, 0); em(TAX); em(ROLA);
        acc_ax(); acc_x0 = 1;
        break;
      case '}': case ']':                       // >> mem[s] (its lo), sign
        em2(STAZ, 0xFE); em2(STXZ, 0xFF);
        em_slot(LDY, s, 0);
        f = emrel(BEQ);
        g = lc_at;
        if (x == ']' && !lc_signed) em2(LSRZ, 0xFF);   // unsigned
        else {
          em2(LDAZ, 0xFF); em2(CMPN, 0x80);     // C: the sign
          em2(RORZ, 0xFF);
        }
        em2(RORZ, 0xFE);
        em(DEY); em2(BNE, (uchar)(g - lc_at - 2));
        empatch(f);
        em2(LDAZ, 0xFE); em2(LDXZ, 0xFF);
        if (x == ']') em2(ANDN, 0xFE);
        acc_ax();
        break;
      case 'x':                                 // tagged: (AX >> 1) * mem
        em2(STAZ, 0xFE); em(TXA);
        if (lc_signed) { em2(CMPN, 0x80); em(RORA); } else em(LSRA);
        em(TAX); em2(RORZ, 0xFE); em2(LDAZ, 0xFE);
        /* fall through */
      case '*':
        acc_ax();
        sa[0] = s;
        if (!jit_rule_k('*', '*', sa)) jit_rule_k(MULDIV, '*', sa);
        break;
      case '/': case 'd': case '%': case 'm':   // |AX| op |mem|, the sign
        if (!lc_signed && (x == 'd' || x == 'm')) {   // unsigned: the lib's
          acc_ax();
          sa[0] = s;
          jit_rule_k(MULDIV, x == 'd' ? '/' : '%', sa);
          if (x == 'd') {
            acc_need();
            em(ASLA); em(TAY); em(TXA); em(ROLA); em(TAX); em(TYA);
          }
          break;
        }
        em2(STAZ, 0xFE); em2(STXZ, 0xFF);       // JT = ACC
        em(TXA);
        if (x == '/' || x == 'd') em_slot(EOR, s, 1);
        em(PHA);                                // the result's sign: bit 7
        em2(LDXZ, 0xFF); em2(CPXN, 0x80);       // JT = |JT|
        f = emrel(BCC);
        em(SEC); em2(LDAN, 0); em2(SBCZ, 0xFE); em2(STAZ, 0xFE);
        em2(LDAN, 0); em2(SBCZ, 0xFF); em2(STAZ, 0xFF);
        empatch(f);
        em_slot(LDA, s, 0); em_slot(LDX, s, 1);   // AX = |mem|
        em2(CPXN, 0x80);
        f = emrel(BCC);
        emit_neg_ax();
        empatch(f);
        em_lib(x == '/' || x == 'd' ? LIB_DIV : LIB_MOD);
        em(TAY); em(PLA);                       // the sign back
        f = emrel(BPL);
        em(TYA); emit_neg_ax(); em(TAY);
        empatch(f);
        em(TYA);
        if (x == 'd') { em(ASLA); em(TAY); em(TXA); em(ROLA); em(TAX); em(TYA); }
        break;
      case '.': {                               // tagged: number or string
        em(TAY); em(LSRA);
        f = emrel(BCS);                         // odd: a string
        em(TXA);
        if (lc_signed) { em2(CMPN, 0x80); em(RORA); } else em(LSRA);
        em(TAX); em(TYA); em(RORA);             // AX >> 1
        if (lc_signed) {
          em2(CPXN, 0x80);
          g = emrel(BCC);                       // < 0: a - first
          em2(STAZ, 0xFE); em2(STXZ, 0xFF);
          em2(LDAN, '-'); em_lib(LIB_PUTCHAR);
          em2(LDAZ, 0xFE); em2(LDXZ, 0xFF);
          emit_neg_ax();
          empatch(g);
        }
        em_lib(LIB_PUTNUM);
        em(CLC);
        g = emrel(BCC);                         // (always)
        empatch(f);
        em(TYA); em_lib(LIB_PUTS);
        empatch(g);
        acc_lost();
        break;
      }
      default: lc_err = 1;
      }
      if (x != '*' && x != 'x' && x != '<' && x != '>' && x != '.') acc_ax();
      break;
    }

    case '*': case '/': case '%': {
      uchar s = PAR, sa[1];
      uchar n = is_const(s) ? log2w(const_val(s)) : 0xff;
      if (n != 0xff) {                            // power of 2: no JSR
        if (op != '%') { emit_shift(op == '/', n); break; }
        if (acc_at == ACC_PEND && acc_hk) {       // const % const
          acc_pk((word)(acc_k & (const_val(s) - 1)));
          break;
        }
        if (n == 0) { acc_drop(); acc_pk(0); break; }
        if (n < 8) {                              // lo & mask, X = 0
          if (acc_at == ACC_PEND) emit_lda_pend(0); else acc_need();
          if (n) em2(ANDN, (uchar)((1 << n) - 1));
          em2(LDXN, 0);
          acc_ax(); acc_x0 = 1;
        } else if (n == 8) {                      // lo, X = 0
          if (acc_at == ACC_PEND) emit_lda_pend(0); else acc_need();
          em2(LDXN, 0);
          acc_ax(); acc_x0 = 1;
        } else {                                  // hi & mask
          uchar m = (uchar)((1 << (n - 8)) - 1);
          if (acc_at == ACC_PEND) {
            emit_lda_pend(1); em2(ANDN, m); em(TAX); emit_lda_pend(0);
          } else {
            acc_need();
            em(TAY); em(TXA); em2(ANDN, m); em(TAX); em(TYA);
          }
          acc_ax();
        }
        break;
      }
      if (op == '*' && is_const(s) && const_val(s) == 2) {   // i * 2
        emit_acc_double();
        break;
      }
      if (op == '*' && acc_at == ACC_PEND && acc_hk && acc_k == 2 &&
          !is_const(s)) {                                     // 2 * i
        acc_ps(s);
        emit_acc_double();
        break;
      }
      sa[0] = s;                           // ivm-lib: JSR
      if (!jit_rule_k(op, op, sa)) jit_rule_k(MULDIV, op, sa);
      break;
    }

    // I: INC lo; BNE skip; INC hi; reload ACC

    // i j: char ++ --: the hi byte of a char var is always 0 (all its
    //   stores are 's', 'i', 'j'), so only the lo byte changes


    // byte slot
    // A bb ii jj: swap ((word*)base)[i] and [j]; ACC = the old [i]
    //   AS = &base[j], AI = &base[i] (cached: stays valid after)
    case 'A': {                                    // -, NEW
      uchar base = PAR, i = PAR, j = PAR;
      uchar yi = ai_hit('w', base, i), yj = ai_hit('w', base, j);
      acc_drop();
      if (yi != 0xff && yj != 0xff) {
        // both off AI (a[j], a[j+1]: the cache): Y offsets, no AS. hi
        // via X, then lo via the stack
        lc_ty0 = yi; lc_ty1 = yj;
        TPL(R_YK1 _LDAIY _TAX R_YJ1 _LDAIY R_YK1 _STAIY R_YJ1 _TXA _STAIY
            R_YK0 _LDAIY _PHA R_YJ0 _LDAIY R_YK0 _STAIY R_YJ0 _PLA _STAIY, 0);
        acc_ax();                                  // A X = old [i]
        break;
      }
      emit_elem_ptr_zp(AS, base, j);
      if (ai_hit('w', base, i) != 0) {
        emit_elem_ptr(base, i);
        if (!is_const(i)) { lc_ai_kind = 'w'; lc_ai_base = base; lc_ai_idx = i; }
        else lc_ai_kind = 0;
      }
      // swap: hi via X, then lo via the stack
      TPL(_LDYN "\x01" _LDAIY _TAX R_ZAS _LDAIY R_ZAI _STAIY _TXA R_ZAS _STAIY
          _DEY R_ZAI _LDAIY _PHA R_ZAS _LDAIY R_ZAI _STAIY _PLA R_ZAS _STAIY,
          0);
      acc_ax();                                    // A X = old [i]
      break;
    }

    // ?: ACC = !ACC. Then zjp / G (after more ?s), ACC read by neither
    //   path: just the branch on Z of lo | hi (fuse_branch: C = !cond,
    //   here Z = (ACC == 0): BCS -> BEQ, BCC -> BNE)
    //   pending slot: LDA lo; ORA hi, no load (the 0/1 by the rules' tail)
    case '?': {
      uchar skip, brc;
      word t = fuse_branch((word)(p - 1 - code), &skip, &brc);
      if (t != 0xffff) {
        if (acc_at == ACC_PEND && !acc_hk) {
          emop2(LDA, slotlo(acc_s));
          emop2(ORA, slothi(acc_s));
        } else {
          acc_need();
          if (acc_x0) { if (!lc_z) em2(CMPN, 0); }
          else if (!acc_hk && acc_s != 0xff) emop2(ORA, slothi(acc_s));
          else TPL(_STXZ _TMP1 _ORAZ _TMP1, 0);
        }
        p += skip - 1;
        emjump(brc == BCS ? BEQ : BNE, t);
        acc_lost();
        break;
      }
      if (acc_at == ACC_PEND && !acc_hk) {
        emop2(LDA, slotlo(acc_s));
        emop2(ORA, slothi(acc_s));
        acc_ax();
        TPL(_CMPN "\x01" _LDAN "\0" _TAX _ROLA _EORN "\x01", 0);
        acc_ax_byte(1);
        break;
      }
      jit_rule(op, p);
      break;
    }

    // ~: ACC = ~ACC
    case '~':                                      // in, NEW
      if (acc_at == ACC_PEND && acc_hk) { acc_pk((word)~acc_k); break; }
      jit_rule(op, p);
      break;

    // G: if ((int16_t)ACC > 0) pc += rel8     (in, KEEP: AX not touched)
    case 'G': {
      word rel = PAR;
      word dest = (word)((p - code) + rel);

      // ACC is mem[s] (pending, or AX == it): the sign from its hi byte,
      // ACC stays (or becomes) pending. Only if the jump's target doesn't
      // read ACC (a label wants it in AX)
      if (!acc_hk && acc_s != 0xff && acc_at != ACC_LOST) {
        uchar s = acc_s;
        word bc0 = (word)(p - code), skip;
        word fix;

        // G over; _ skip; over: = jump to skip if ACC <= 0 (if (x > 0))
        //   LDA hi; BMI skip; ORA lo; BEQ skip
        if (rel == 2 && p[0] == '_' &&
            !is_label(bc0) && !is_label((word)(bc0 + 1))) {
          skip = (word)(bc0 + 2 + p[1]);
          if (acc_free_label(skip)) {
            emop2(LDA, slothi(s)); emjump(BMI, skip);
            emop2(ORA, slotlo(s)); emjump(BEQ, skip);
            p += 2;
            acc_keep(); acc_at = ACC_PEND; acc_s = s;
            break;
          }
        }

        // G dest: LDA hi; BMI no; ORA lo; BNE dest; no:
        if (acc_free_label(dest)) {
          emop2(LDA, slothi(s)); fix = emrel(BMI);
          emop2(ORA, slotlo(s)); emjump(BNE, dest);
          empatch(fix);
          acc_keep(); acc_at = ACC_PEND; acc_s = s;
          break;
        }
      }

      acc_need();
      if (acc_x0) {                       // X == 0: ACC > 0 <=> A != 0
        if (!lc_z) em2(CMPN, 0);
        emjump(BNE, dest);
        break;
      }
      // negative, == 0: no jump; lo != 0: > 0 (Y is scratch)
      lc_tdest = dest;
      TPL(_CPXN "\x80" _BCS _TAY _BNE _CPXN "\0" _BEQ
          R_PATCHU R_BRD _JMP R_PATCH R_PATCH, 0);
      break;
    }
    // _: unconditional forward  (KEEP)
    case '_': {
      word rel = PAR;
      word dest = (word)((p - code) + rel);
      if (!acc_free_label(dest)) acc_flush();  // label expects AX
      acc_keep();
      emjump(JMP, dest);
      break;
    }
    // B: unconditional back
    case 'B': {
      word rel = PAR;
      word dest = (word)((p - code) - rel);
      LcKsa *q;
      if (IS_LOOP(code[dest]) && i_exit_b(dest) == p - code &&
          is_stride(dest)) {
        acc_lost();                // stride: Y/A from the 'U' just before
        loop_close(dest);
        emit_loop_test_ya(code[dest + 2], (word)(dest + 4), code[dest] == 'u');
        loop_align_check(dest);
        break;                     // fell out: Y/A = var, ACC undefined
      }
      if (IS_LOOP(code[dest]) && i_exit_b(dest) == p - code) {
        acc_lost();                // closes a while: the test is here
        loop_close(dest);
        emit_loop_test(code[dest + 1], code[dest + 2], (word)(dest + 4), 1,
                       code[dest] == 'u');
        loop_align_check(dest);
        acc_ax_slot(code[dest + 1]);   // fell out: AX = the var
        break;
      }
      if (!acc_free_label(dest)) acc_flush();  // label expects AX
      acc_keep();
      // back to a loop body start that expects AX = its loop var
      if ((q = ksa_at(dest)) != 0) {
        if (!(acc_at == ACC_AX && acc_s == q->slot)) emit_load_slot(q->slot);
        acc_ax_slot(q->slot);
      }
      emjump(JMP, dest);
      acc_ax();
      break;
    }

    case ' ': acc_keep(); break; // spacer
    case 127: acc_keep(); break; // DEL: peephole filler (squeezed out by ivm-gen)

    // t: FOR slot lim skip -- rotated loop: the test is only in 'n'
    //   t:    JMP test          (operand patched by the matching 'n')
    //   body: ...               (AX = mem[slot] here, from the test)
    //   n:    INC slot; test: LDA/LDX slot; CPX/CMP lim; Bcc body
    //   exit:                   (falls out of the test: skip is not used)
    case 't': case 'u': {
      uchar slot = p[0], ax;
      if (!is_loop_head(bc_pc)) {
        // if (l < r) / (l <= r): to the body, else out. u: out if l >= r
        // (l - r: C), t: out if r < l (r - l: !C). -, UNDEF
        uchar l = p[0], r = p[1];
        word ex = ivm_jump(code + bc_pc, bc_pc);
        p += 3;
        acc_drop();
        if (op == 'u') { emit_sub_flags(l, r); emjump(BCS, ex); }
        else           { emit_sub_flags(r, l); emjump(BCC, ex); }
        acc_lost();
        break;
      }
      if (is_stride(bc_pc)) {      // test on Y/A: set them
        uchar lim = p[1];
        (void)lim;
        p += 3;
        if (yah_is(slot)) {
          // already: Y = lo, A = hi ("+ v; S slot")
        } else if (lc_axs == slot || (acc_at == ACC_AX && acc_s == slot)) {
          TPL(_TAY _TXA, 0);
        } else {
          TPL(_LDY RLO1 _LDA RHI1, &slot);
        }
        acc_lost();
        lc_ya_next = slot; lc_ya_bc = (word)(bc_pc + 4);
        em(JMP);
        loop_open(bc_pc, 0);
        em(0); em(0);
        loop_pad(bc_pc);
        break;
      }
      // The test always leaves the loop var in AX.
      // - the body may use it (also s = s + i: + is commutative)
      // - it's cheaper anyway: the high byte first, mostly done there
      //
      // Before, only when the body started with it (test-loop-*.c).
      ax = 1;
      if (ax) {                    // body start: AX = loop var (loop top)
        if (lc_nksa < MAX_LOOPS * 4) ksa_add((word)(bc_pc + 4), slot, 0);
      }
      p += 3;                      // slot lim skip: 'n' reads slot, lim
      if (ax) acc_ax_slot(slot);   // unreachable after the JMP: no fall-in
      else acc_lost();             // load at the body start. -, UNDEF
      em(JMP);
      loop_open(bc_pc, ax);
      em(0); em(0);
      loop_pad(bc_pc);
      break;
    }

    // v a #k skip: if (a == k), k a byte: past the body if not. -, UNDEF
    //   LDA a; CMP #k; BNE ex; LDA a+1; BNE ex   (k 0: no CMP)
    case 'v': {
      word ex = ivm_jump(code + bc_pc, bc_pc);
      acc_drop();
      TPL(_LDA RLO1, p);
      if (p[1]) em2(CMPN, p[1]);
      emjump(BNE, ex);
      TPL(_LDA RHI1, p);
      emjump(BNE, ex);
      p += 3;
      acc_lost();
      break;
    }

    // n: NEXT back
    // increment the loop slot (from the matching t), then the loop test
    // ('t' jumps here too): back to the body while <= lim, else fall out.
    case 'n': {
      uchar back = PAR;
      // the t is `back` bytes before this operand
      // t layout: slot, lim, skip — we need those
      const uchar *ip = p - back;       // operand_pos - back + 1
      word ibc;
      uchar ax;
      acc_lost();                  // -, UNDEF
      if (ip < code || !IS_LOOP(*ip)) {
        // can't find matching t; just consume
        break;
      }
      ibc = (word)(ip - code);
      // increment slot
      emit_inc(ip[1]);
      ax = loop_close(ibc);        // the t's JMP lands on the test
      // body = bc pc after the t (backward: short branch when it fits)
      emit_loop_test(ip[1], ip[2], (word)(ibc + 4), ax, *ip == 'u');
      loop_align_check(ibc);
      if (ax) acc_ax_slot(ip[1]);  // loop done: AX = the loop var
      break;
    }

    // U: mem[a] += mem[b]; ACC = result. Two slot operands.
    // `: ACC = &mem[s], a const here (zp with -z)        -, NEW
    case '`': {
      uchar s = PAR;
      acc_pk(slotlo(s));
      break;
    }

    // V dd ss zz
    // $ v 
    // x id a
    // y id a b
    //
    // Arguments are put into ivmlib_args.
    // (ACC, x y's last one: first, AX is used after)
    // JSR the routine (ivm-lib.asm cut 6)
    // result: in AX
    case 'V': case '$': case 'x': case 'y': {
      word args = REF(ivmlib_args), r = 0;
      uchar xy = op == 'x' || op == 'y', k;
      uchar ns = op == 'V' ? 3 : op == 'y' ? 2 : 1;      // slot operands
      const uchar *sl = xy ? p + 1 : p;

      // x 0 name: #TIMED. Host sim: JSR to a trap that prints the cycles
      // since the last one, the name's address after the JSR (0: none;
      // A X Y kept). Else nothing at all
    #ifdef IVM_LISP
      // x 32 a / x 33 a: (nth a ACC) (nthcdr a ACC), ivm-lib's _opnth
      // _opnthcdr: JT = a
      // x 34 .. x 37: length (a unused) member assoc equal, ivm-lisp.asm
      // x 38 .. x 40: intern (a: the anchor) prin1 (a unused) readline
      // (a: the buffer), ivm-lib.asm (l.bnf SAFE)
      // closures (ivm.c XY_CLOSURE), ivm-lib.asm's _opclomake _opcloin
      // _oprcin _opcloout, their args in ivmlib_args:
      // x 41 d / x 44 d: a0 = d's descriptor, a1 = 1: a copy; AX the
      //   vector -> AX the closure
      // y 42 n f: a0 = mem[f], a1 = the apply's param table -> A its
      //   vector (the call as e's), then out (AX kept)
      // y 43 n d: a0 = d's descriptor: a fresh one; d's first vector
      if ((op == 'x' && (p[0] == XY_CLOSURE || p[0] == XY_CLOCOPY)) ||
          (op == 'y' && (p[0] == XY_APPLY || p[0] == XY_RCALL))) {
        word d = 0, da = 0, rin, rout;
        uchar k, nn = 0, pv = 0, tail = 0, ds = p[op == 'x' ? 1 : 2];

        if (op == 'x' || p[0] == XY_RCALL) {
          d = const_val(ds);
          for (k = 0; k < lc_nclo && lc_clod[k] != d; k++) ;
          if (k == lc_nclo) { lc_err = 1; p += op == 'x' ? 2 : 3; break; }
          da = lc_cloa[k];
        }
        acc_need();
        if (op == 'x') {
          rin = REF(opclomake);
          if (rin > lc_libtop) lc_libtop = rin;
          em2(LDYN, (uchar)da); ema(STY, args);
          em2(LDYN, (uchar)(da >> 8)); ema(STY, (word)(args + 1));
          em2(LDYN, p[0] == XY_CLOCOPY); ema(STY, (word)(args + 2));
          ema(JSR, rin);
          acc_ax();
          p += 2;
          break;
        }
        nn = (uchar)(const_val(p[1]) & 0x7f);
        tail = (uchar)(const_val(p[1]) & Y_TAIL);
        pv = (uchar)(const_val(p[1]) >> 8);
        rout = REF(opcloout);
        if (rout > lc_libtop) lc_libtop = rout;
        em(PHA); em(TXA); em(PHA);
        if (p[0] == XY_APPLY) {
          rin = REF(opcloin);
          emop2(LDA, slotlo(p[2])); ema(STA, args);
          emop2(LDA, slothi(p[2])); ema(STA, (word)(args + 1));
          em2(LDAN, (uchar)lc_apply_ptab); ema(STA, (word)(args + 2));
          em2(LDAN, (uchar)(lc_apply_ptab >> 8)); ema(STA, (word)(args + 3));
        } else {
          rin = REF(oprcin);
          em2(LDAN, (uchar)da); ema(STA, args);
          em2(LDAN, (uchar)(da >> 8)); ema(STA, (word)(args + 1));
        }
        if (rin > lc_libtop) lc_libtop = rin;
        ema(JSR, rin);
        if (p[0] == XY_RCALL) em2(LDAN, (uchar)(d & 0xff));
        em(ASLA); ema(STA, (word)(args + 4));

        // as e: the earlier args into its params, its entry, AX back
        if (nn > 1) {
          word src = frame_base ? slotlo((uchar)(frame_base[pv] + FR_ACC + 1)) : 0;
          ema(LDY, (word)(args + 4));
          ema(LDAY, lc_apply_ptab); em2(STAZ, tmp1);
          ema(LDAY, (word)(lc_apply_ptab + 1)); em2(STAZ, tmp2);
          em2(LDYN, (uchar)(2 * (nn - 1) - 1));
          ema(LDAY, src); em2(STAIY, tmp1); em(DEY); em2(BPL, (uchar)-8);
        }
        ema(LDY, (word)(args + 4));
        ema(LDAY, (word)(lc_out_org + lc_apply_vtab)); em2(STAZ, tmp1);
        ema(LDAY, (word)(lc_out_org + lc_apply_vtab + 1)); em2(STAZ, tmp2);
        em(PLA); em(TAX); em(PLA);
        ema(JSR, lc_apply_jmp);
        ema(JSR, rout);
        acc_ax();
        if (tail) em(RTS);                  // (an X after it: never run)
        p += 3;
        break;
      }

      if (op == 'x' && p[0] >= XY_LISP) {
        word r = 0;
        switch (p[0]) {
        case XY_NTH:    r = REF(opnth); break;
        case XY_NTHCDR: r = REF(opnthcdr); break;
        case XY_LENGTH: r = REF(oplength); break;
        case XY_MEMBER: r = REF(opmember); break;
        case XY_ASSOC:  r = REF(opassoc); break;
        case XY_EQUAL:  r = REF(opequal); break;
        case XY_INTERN: r = REF(opintern); break;
        case XY_PRIN1:  r = REF(opprin1); break;
        case XY_READLINE: r = REF(opreadline); break;
        default:
          printf("%%JIT: no lisp function %u\n", p[0]);
          lc_err = 1;
        }
        if (p[0] == XY_LENGTH || p[0] == XY_PRIN1) {
          acc_need();
          if (r > lc_libtop) lc_libtop = r;
          ema(JSR, r);
          acc_ax();
        } else
          emit_jt_call(p[1], r);
        p += 2;
        break;
      }
    #endif

      // x 1 a: the clock, ACC = ms (a 0) / us: ivm-lib's _opclock /
      // _opclocku (cut 3; the host sim: its traps, the sim's cycles, /
      // 1000 for ms)
      // x 2 a: a collection (XY_GC), ACC its kind -> the live cells:
      // ivm-lib's _opgc (cut 4, with cons; the host sim: its trap, 0: no
      // GC there). ACC read (the kind)
      // x 3 a: ACC += mem[a] words (XY_PTR, 2 bytes): + a, twice (its
      // rules: a const as #imm)
      // (ids 1 2 3: one test)
      if (op == 'x' && (uchar)(p[0] - XY_CLOCK) < 3) {
        if (p[0] == XY_PTR) {
          lc_nofuse = 1;
          jit_rule('+', p + 1);
          jit_rule('+', p + 1);
          lc_nofuse = 0;
        } else {
          if (p[0] == XY_CLOCK) {
            r = p[1] == CLOCK_MS ? REF(opclock) : REF(opclocku);
            acc_drop();
          }
          else { r = REF(opgc); acc_need(); }
          if (r > lc_libtop) lc_libtop = r;
          ema(JSR, r);
          acc_ax();
        }
        p += 2;
        break;
      }

      if (op == 'x' && !p[0]) {
      #ifdef HOSTSIM
        if (!hl_lib) {
          word nm = is_const(p[1]) ? const_val(p[1]) : 0;
          ema(JSR, rule_ref(LIB_TIMED));
          em((uchar)nm);
          em((uchar)(nm >> 8));
        }
      #endif
        p += 2;
        break;
      }

      // write (x 23), its count unread, a lib with writeXY (sim65):
      // buf -> ptr1, the length (ACC) -> Y X, jsr writeXY. No args
      // buffer: the image needs cut 1 only
    #ifdef HOSTSIM
      if (op == 'x' && p[0] == 23 && hl_lib && hl_sym("_opwritexy") &&
          acc_unread((word)(lc_bc + 3))) {
        word wxy = hl_ref("_opwritexy"), z = hl_sym("_ivmlib_ptr1");
        acc_need();
        em(TAY);
        emop2(LDA, slotlo(p[1])); emop2(STA, z);
        emop2(LDA, slothi(p[1])); emop2(STA, (word)(z + 1));
        if (wxy > lc_libtop) lc_libtop = wxy;
        ema(JSR, wxy);
        acc_lost();
        p += 2;
        break;
      }
    #endif
      if (xy) {
        // the routine: from ivm-lib's vector (the simulator: its traps,
        // in the same order)
        uchar i = (uchar)(p[0] - 16);
        if (i < IVM_NLIB) {
        #ifdef HOSTSIM
          r = hl_lib ? hl_vec("_ivmlib_libv", i) : (word)(SIM_opstrcmp + i);
        #else
          r = ivmlib_libv[i];
        #endif
        }
        // 0: not in the lib (csv_read open: host / arm only)
        if (i >= IVM_NLIB || !r) {
          printf("%%JIT: no library function %u\n", p[0]);
          lc_err = 1;
        }
        acc_need();
        ema(STA, (word)(args + 2 * ns));
        ema(STX, (word)(args + 2 * ns + 1));
      } else {
        acc_drop();
        r = op == 'V' ? REF(opmove) : REF(opstrlen);
      }
      for (k = 0; k < ns; k++) {
        emit_load_slot(sl[k]);
        ema(STA, (word)(args + 2 * k));
        ema(STX, (word)(args + 2 * k + 1));
      }
      if (r > lc_libtop) lc_libtop = r;          // the lib the image needs
      ema(JSR, r);
      acc_ax();
      p += ivm_oplen(p - 1) - 1;
      break;
    }

    // U dd aa     ACC = dd += aa;
    case 'U': {                                    // -, SLOT (a)
      uchar a = PAR;
      p++;                                         // b: slot operand 2
      // stride loop: next is its closing 'B': leave Y = lo, A = hi
      if (p[0] == 'B') {
        word d = (word)((p + 2 - code) - p[1]);
        if (IS_LOOP(code[d]) && code[d + 1] == a &&
            i_exit_b(d) == (word)(p + 2 - code) &&
            is_stride(d)) {
          acc_drop();
          TPL(_CLC _LDA RLO1 _ADC RLO2 _STA RLO1 _TAY
              _LDA RHI1 _ADC RHI2 _STA RHI1, p - 2);
          acc_lost();              // -, SLOT: ACC unused, the 'B' follows
          break;
        }
      }
      jit_rule(op, p - 2);                         // byte by byte
      break;
    }

    // T nn fi — tailcall.
    // Copies the proxy's earlier params into fi's real ones.
    // Emits a JMP (not JSR) to fi's entry: no new native stack frame.
    //
    //   nn  parameter count of fi
    //   fi  target function's vector
    //
    // AX holds the last arg. The proxy vector isn't an operand — it's
    // one constant for the whole program (lc_pvec, read from the
    // blob header's h.pvec).
    //
    // Self-tail only for now, so fi is always the function being
    // compiled, and its entry was already patched into lc_vecmark by
    // the time we get here. nn/fi are bytecode-literal, so unlike the
    // interpreters' op_T (source of truth for the semantics; this is
    // its JIT-time equivalent), frame_base[fi]/[lc_pvec] and fi's
    // entry are all known right now — no runtime frame-pointer
    // bookkeeping.
    //
    // Two conventions, #ifdef JIT_TAIL_PHA picks which:
    // - default: an unrolled LDA/STA per earlier param.
    // - JIT_TAIL_PHA: push every param onto the real hardware stack
    //   (PHA lo; TXA; PHA hi — only sound because the JIT owns the
    //   CPU), then one shared JSR unstacks them all into fi's real
    //   params (emit_tail_unstack, emitted once, above). See its
    //   cost/benefit notes just below.
#ifdef JIT_TAIL_PHA
    // Measured (2026-11-29, test-fun-tail*.c): only pays off once
    // there's enough to amortize.
    //
    // The shared subroutine (emit_tail_unstack) costs ~23 bytes, once
    // per program. Per call site, it's cheaper than the default by
    // 3*(nn-1) bytes — real, but small for low-arity calls. One nn=2
    // and one nn=3 self-tail site (test-fun-tail.c) only save 9 bytes
    // total, short of that 23: the default path came out smaller
    // (916 vs 952 B on zsim) and faster (37,393 vs 47,178 cycles) —
    // a couple of unrolled stores beat a JSR + loop at this scale.
    // The nn=1 loop benchmark is worse still (344 vs 305 B, 7.8M vs
    // 2.2M cycles): nothing to amortize at all. Needs several call
    // sites and/or higher arity each to win on size or speed.
    //
    // Worth keeping anyway: pushing every arg (last one included)
    // through one shared routine, rather than threading each one
    // through ACC/AX by hand, is structurally safer against the
    // aliasing bugs nested calls-as-arguments invite — e.g.
    // foo(a, foo(b, foo(c, d))) — where ACC can get clobbered
    // between evaluating one argument and using it. Reconsider /
    // refine this path if that turns out to matter more than the
    // size cost once it's used for more than self-tail calls.
    case 'T': {
      uchar nn = PAR, fi = PAR, pv = lc_pvec, k;
      word pdst, dest;

      // the last arg must really be in AX
      acc_need();

      // push the last arg (AX) FIRST, before it's clobbered below —
      // then the earlier ones (from the proxy), in order. Pop order
      // is the reverse (earlier args high to low, last arg last),
      // which is exactly the destination order emit_tail_unstack
      // counts down through.
      em(PHA);
      em(TXA);
      em(PHA);
      if (nn > 1 && frame_base) {
        uchar sbase = (uchar)(frame_base[pv] + FR_ACC + 1);
        for (k = 0; (uchar)(k + 1) < nn; k++) {
          emit_load_slot((uchar)(sbase + k));
          em(PHA);
          em(TXA);
          em(PHA);
        }
      }

      // tmp1/tmp2 = fi's first param's address; Y = last word's hi offset
      if (frame_base) {
        pdst = slotlo((uchar)(frame_base[fi] + FR_ACC));
        em2(LDAN, (uchar)(pdst & 0xff));
        em2(STAZ, tmp1);
        em2(LDAN, (uchar)(pdst >> 8));
        em2(STAZ, tmp2);
      }
      em2(LDYN, (uchar)(2 * nn - 1));

      // JSR the shared unstacker. fi's entry prologue always re-stores
      // AX into FR_ACC (the normal calling convention), so reload the
      // last arg there now, or that prologue clobbers what the
      // unstacker just wrote with whatever's left in AX.
      if (lc_tail_sub != 0xffff)
        ema(JSR, lc_tail_sub);
      if (frame_base)
        emit_load_slot((uchar)(frame_base[fi] + FR_ACC));

      // JMP to fi's entry, already patched into lc_vecmark
      if (fi < lc_ncall) {
        dest = 0;
        if (lc_vecmark + fi * 2 + 1 < lc_max)
          dest = (word)(lc_out[lc_vecmark + fi * 2]
                     | (lc_out[lc_vecmark + fi * 2 + 1] << 8));
        if (!dest)
          printf("%%JIT: T to vec %u before definition\n", fi);
        ema(JMP, dest);
      } else
        printf("%%JIT: T to bad vec %u\n", fi);

      acc_lost();
      break;
    }
#else
    case 'T': {
      uchar nn = PAR, fi = PAR, pv = lc_pvec, k, stash;

      // the last arg must really be in AX
      acc_need();

      // copy pv's earlier params into fi's, via AX; stash AX (the
      // last arg) in the proxy's own otherwise-unused FR_ACC cell
      // first, since the copy needs AX as scratch, then reload it
      if (nn > 1 && frame_base) {
        uchar dbase = (uchar)(frame_base[fi] + FR_ACC + 1);
        uchar sbase = (uchar)(frame_base[pv] + FR_ACC + 1);
        stash = (uchar)(frame_base[pv] + FR_ACC);
        emit_store_slot(stash);
        for (k = 0; (uchar)(k + 1) < nn; k++) {
          emit_load_slot((uchar)(sbase + k));
          emit_store_slot((uchar)(dbase + k));
        }
        emit_load_slot(stash);
      }

      // AX -> fi's FR_ACC (same as a normal call's entry prologue)
      if (frame_base)
        emit_store_slot((uchar)(frame_base[fi] + FR_ACC));

      // JMP to fi's entry, already patched into lc_vecmark
      if (fi < lc_ncall) {
        word dest = 0;
        if (lc_vecmark + fi * 2 + 1 < lc_max)
          dest = (word)(lc_out[lc_vecmark + fi * 2]
                     | (lc_out[lc_vecmark + fi * 2 + 1] << 8));
        if (!dest)
          printf("%%JIT: T to vec %u before definition\n", fi);
        ema(JMP, dest);
      } else
        printf("%%JIT: T to bad vec %u\n", fi);

      acc_lost();
      break;
    }
#endif

    // R f nn fsz: R's save. R f|$80: its call (real recursion, a
    // nested call). R f|$C0: the same, f's args in its frame already
    // (a plain call's; the save was another function's frame)
    //
    // The save pushes the frame's slots and the proxy's staged args
    // (an outer call's); the call stages f's args (the proxy's, ACC
    // last: f's entry stores AX), JSRs, and pops them back. Saves
    // nest: lc_rs, a call takes the last one. Source of truth: op_R
    // in ivm.c.
    //
    // JIT_R_SWAP: the args are pushed instead (S proxy.k, see above);
    // the call swaps them with f's params on the stack, pushes the
    // rest of the frame, JSRs, and pops it all back.
    case 'R': {
      uchar f = PAR, v = (uchar)(f & 0x3f), nn, fsz, sfp, pfp, k;
      if (!lc_fbase || v >= lc_ncall) { lc_err = 1; break; }
      sfp = lc_fbase[v];
      pfp = lc_fbase[lc_pvec];

      // the save
      if (!(f & 0x80)) {
        nn = PAR; fsz = PAR;
        if (lc_nrs >= 16) { lc_err = 1; break; }
        lc_rs[lc_nrs][0] = fsz; lc_rs[lc_nrs][1] = nn; lc_rs[lc_nrs][2] = sfp;
        lc_rs[lc_nrs][3] = 0;
        #ifdef JIT_R_SWAP
        if (!r_call_infr(p - 3)) {
          lc_rs[lc_nrs++][3] = 1;
          lc_rpush++;
          acc_keep();
          break;
        }
        #endif
        lc_nrs++;
        emit_rsave(sfp, fsz, pfp, nn, r_call_end(p - 3));
        acc_keep();
        break;
      }

      // the call
      if (!lc_nrs) { lc_err = 1; break; }
      fsz = lc_rs[--lc_nrs][0]; nn = lc_rs[lc_nrs][1]; sfp = lc_rs[lc_nrs][2];
      acc_need();

      #ifdef JIT_R_SWAP
      // the args on the stack (k = 0 deepest, lo under hi): swapped
      // with f's params, so the old ones stay there. AX (the last arg)
      // in tmp1 tmp2 meanwhile (no args: A in Y); then the rest of the frame pushed, and
      // the proxy's nn - 1 (an outer T's or call's staged args)
      if (lc_rs[lc_nrs][3]) {
        uchar d = (uchar)(lc_fbase[v] + FR_ACC + 1), o;
        lc_rpush--;
        if (nn > 1) { em2(STAZ, tmp1); em2(STXZ, tmp2); em(TSX); }
        else em(TAY);
        for (k = 0; (uchar)(k + 1) < nn; k++) {
          o = (uchar)(2 * (nn - 2 - k) + 1);
          ema(LDAX, (word)(0x0101 + o)); emop2(LDY, slotlo((uchar)(d + k)));
          emop2(STA, slotlo((uchar)(d + k))); em(TYA); ema(STAX, (word)(0x0101 + o));
          ema(LDAX, (word)(0x0100 + o)); emop2(LDY, slothi((uchar)(d + k)));
          emop2(STA, slothi((uchar)(d + k))); em(TYA); ema(STAX, (word)(0x0100 + o));
        }
        for (k = 0; k < fsz; k++)
          if (r_keep(k) && (k <= FR_ACC || k >= FR_ACC + nn))
            emit_rpush((uchar)(sfp + k));
        for (k = 0; (uchar)(k + 1) < nn; k++) emit_rpush((uchar)(pfp + FR_ACC + 1 + k));
        if (nn > 1) { em2(LDAZ, tmp1); em2(LDXZ, tmp2); }
        else em(TYA);
        emit_jsr_vec(v);
        em(TAY);
        for (k = (uchar)(nn - 1); k--; ) emit_rpop((uchar)(pfp + FR_ACC + 1 + k));
        for (k = fsz; k--; )
          if (r_keep(k) && (k <= FR_ACC || k >= FR_ACC + nn))
            emit_rpop((uchar)(sfp + k));
        for (k = (uchar)(nn - 1); k--; ) {
          em(PLA); emop2(STA, slothi((uchar)(d + k)));
          em(PLA); emop2(STA, slotlo((uchar)(d + k)));
        }
        em(TYA);
        acc_ax();
        break;
      }
      #endif

      // f's args: the proxy's (A kept in Y), ACC last
      if (!(f & 0x40) && nn > 1) {
        uchar d = (uchar)(lc_fbase[v] + FR_ACC + 1);
        em(TAY);
        for (k = 0; (uchar)(k + 1) < nn; k++) {
          emop2(LDA, slotlo((uchar)(pfp + FR_ACC + 1 + k))); emop2(STA, slotlo((uchar)(d + k)));
          emop2(LDA, slothi((uchar)(pfp + FR_ACC + 1 + k))); emop2(STA, slothi((uchar)(d + k)));
        }
        em(TYA);
      }
      emit_jsr_vec(v);
      emit_rrest(sfp, fsz, pfp, nn, (word)(p - lc_code));
      acc_ax();
      break;
    }

    // { }: ACC <<= / >>= mem[s].
    // Const: emit_shift; else a loop on Y
    case '{': case '}': {                          // in, NEW
      uchar s = PAR;
      if (is_const(s)) {
        emit_shift(op == '}', (uchar)(const_val(s) > 15 ? 16 : const_val(s)));
        break;
      }
      lc_rn = 0xff;
      jit_rule(op, p - 1);                         // a loop on Y
      break;
    }

    // e nn pv v: APPLY (ivm.c op_e), a call of the function whose vector
    // is in mem[v]. Its earlier nn - 1 args: copied from pv's frame into
    // its params (lc_apply_ptab: their address), the last in AX (its
    // entry stores it). Then JSR JMP (tmp1), tmp1 = its entry (the
    // vector table). f: the same, a tail call: JMP (tmp1), it returns
    // to our caller
    case 'e': case 'f': {
      uchar nn = PAR, pv = PAR, v = PAR;
      word src = frame_base ? slotlo((uchar)(frame_base[pv] + FR_ACC + 1)) : 0;
      word vtab = (word)(lc_out_org + lc_apply_vtab);

      acc_need();
      em(PHA); em(TXA); em(PHA);

      // the earlier args: LDA src,Y; STA (tmp1),Y; DEY; BPL (-8)
      if (nn > 1) {
        emit_apply_y(v);
        ema(LDAY, lc_apply_ptab); em2(STAZ, tmp1);
        ema(LDAY, (word)(lc_apply_ptab + 1)); em2(STAZ, tmp2);
        em2(LDYN, (uchar)(2 * (nn - 1) - 1));
        ema(LDAY, src); em2(STAIY, tmp1); em(DEY); em2(BPL, (uchar)-8);
      }

      // its entry, AX back, the call
      emit_apply_y(v);
      ema(LDAY, vtab); em2(STAZ, tmp1);
      ema(LDAY, (word)(vtab + 1)); em2(STAZ, tmp2);
      em(PLA); em(TAX); em(PLA);
      if (op == 'e') { ema(JSR, lc_apply_jmp); acc_ax(); }
      else { em(JMPI); em(tmp1); em(0); acc_lost(); }
      break;
    }

    #ifdef IVM_LISP
    // c vv: ACC = cons(mem[vv], ACC): ivm-lib's _opcons, AX = cdr, the
    // car in JT ($FE / $FF)
    case 'c':
      emit_jt_call(PAR, REF(opcons));
      break;

    // d: ACC = cdr(ACC)   D vv: ACC = cdr(mem[vv]). No cons check
    case 'd':
      emit_acc_word_at(JW);
      acc_ax();
      break;

    // D vv: ACC holds mem[vv] already (S vv before): as d. zp (-z):
    // through the slot itself
    case 'D': {
      uchar s = PAR;
      if (acc_s == s && acc_at != ACC_LOST && !acc_hk) {
        emit_acc_word_at(JW);
        acc_ax();
        break;
      }
      acc_drop();
      if (!emit_word_at_zp(s, JW)) {
        emit_load_slot(s);
        emit_word_at(JW);
      }
      acc_ax();
      break;
    }

    // g oo: jump if ACC isn't a cons. AND #3; CMP #3: C = 1 only if
    // a cons (ACC kept in AX, Y lost)
    case 'g': {
      word rel = PAR;
      word dest = (word)((p - code) + rel);
      acc_need();
      em(TAY); em2(ANDN, CONS_TAG); em2(CMPN, CONS_TAG); em(TYA);
      emjump(BCC, dest);
      acc_keep();
      break;
    }

    // : nn (: 7# vv)
    case ':':
      emit_colon(p);
      p += (*p & 0xf0) == 0x70 ? 2 : 1;
      break;
    #endif

    // m: memset bytes. ACC = count, ptr slot, val slot (lo byte = fill).
    //   const 1..256: inline  LDY #n; LDA #v; l: DEY; STA (zp),Y; BNE l
    //   else: X = pages, Y = rest, the routine's STA $xxxx,Y operand =
    //   ptr + X*256 (last page), A = fill; JSR _opmemset (ivm-lib.asm):
    //   rest of the last page first, then full pages down. Max 32K (BPL).
    default:
      if (jit_rule(op, p)) { p += ivm_oplen(p - 1) - 1; break; }
      printf("%%ERROR: unimpl op 0x%02X '%c' at bc %u — continuing\n",
        op, (op >= 32 && op < 127) ? op : '.',
        (unsigned)(p - code - 1));
      acc_lost();
      break;

    }

    #undef PAR

  report:
    if (!lc_acc_said)
      printf("%%JIT: '%c' at bc %u: ACC use not declared\n", op, (unsigned)bc_pc);

  #ifdef JIT_TRACE
    disasm((char *)(lc_out + ostart), (char *)(lc_out + lc_at), 0);
    ostart= lc_at;
  #endif

  }

  free(lc_lbl);
  lc_lbl = NULL;

  if (lc_at > lc_max) {                 // em() dropped the rest
    printf("%%JIT: code buffer full (%u of %u bytes)\n", (unsigned)lc_at,
      (unsigned)lc_max);
    return 0;
  }
  if (lc_err) {
    printf("%%JIT: short branch out of range\n");
    return 0;
  }

  // e f's entry table: the vector table, all entries known now
  if (lc_apply_vtab != 0xffff && lc_apply_vtab + 2 * lc_ncall <= lc_max)
    memcpy(lc_out + lc_apply_vtab, lc_out + lc_vecmark, 2 * (size_t)lc_ncall);

  // patch forward jumps (G/i and any unmapped target). Calls need no fixups.
  for (i = 0; i < lc_nfix; i++) {
    LcFix *f = &lc_fix[i];
    word dest = f->bc_target;
    word mapped = 0xffff;
    word d;
    if (dest < lc_mapn) mapped = lc_map[dest];

    // mid-op target → snap forward to next op start
    if (mapped == 0xffff)
      for (d = dest; d < code_len && d < lc_mapn; d++)
        if (lc_map[d] != 0xffff) { mapped = lc_map[d]; break; }

    if (mapped == 0xffff) {
      printf("%%JIT: bad fixup %u\n", (unsigned)dest);
      return 0;
    }

    if (f->sh) {                            // short: rel8 from after it
      int off = (int)mapped - (int)(f->at + 1);
      if (off > 127) {                        // estimate too low: long next
        word b = f->bc_from;
        if (lc_long) lc_long[b >> 3] |= (uchar)(1 << (b & 7));
        lc_retry = 1;
      }
      lc_out[f->at] = (uchar)off;
      continue;
    }

    // write absolute JMP target (long form)
    if (f->at + 1 < lc_max) {
      word abs = (word)(lc_out_org + mapped);
      lc_out[f->at]     = (uchar)(abs & 0xff);
      lc_out[f->at + 1] = (uchar)(abs >> 8);
    }
  }

  return lc_at;
}

// ivm_jit1 again until every short forward branch fits
word ivm_jit(const uchar *code, word code_len,
  uchar *out, word out_max,
  word *map, word map_n,
  word mem_base,
  word out_org,
  const word *vec_bc, const uchar *frame_base, uchar ncall, uchar pvec)
{
  word r;
  uchar n = 0;
  lc_long = (uchar *)calloc((code_len >> 3) + 1, 1);
  lc_nal = 0;
  do {
    lc_retry = 0;
    r = ivm_jit1(code, code_len, out, out_max, map, map_n, mem_base,
                 out_org, vec_bc, frame_base, ncall, pvec);
    if (lc_retry) printf("%%JIT: again (short branch too far / loop align)\n");
  } while (lc_retry && r && ++n < 8);
  free(lc_long);
  lc_long = NULL;
  return lc_retry ? 0 : r;
}

#ifdef MEMMAP
// ---- memory map (-DMEMMAP) ---------------------------------------------
//
// The areas in address order and what's in them: slots (names, frames,
// consts), the library routines, strings, static arrays, the functions,
// the heap. Names from NAME.sym (parse -DSYMS) next to the .ivm, if there.
// The caller notes each area (mm_area), then mm_print.

const char *mm_ivm;                    // the .ivm file (the caller sets it)

enum { MM_SLOTS, MM_LIB, MM_IMG, MM_DATA, MM_BSS, MM_CODE, MM_HEAP, MM_N };
static const char *const mm_what[MM_N] = {
  "SLOTS mem[]", "ivm-lib", "MEM[] image", "DATA strings, init arrays",
  "BSS static arrays", "CODE", "HEAP"
};
static word  mm_at[MM_N], mm_len[MM_N];
static char *mm_slot[256];             // .sym: slot -> name
static uchar mm_arr[256];              // .sym: an array (its const slot)
static char *mm_fn[IVM_XVEC];          // .sym: vector -> function name

static void mm_area(uchar k, word at, word n) { mm_at[k] = at; mm_len[k] = n; }

// NAME.sym: "  ss  M  name ..." (A: an array), "aaaa  Vvv  name ..."
static char mm_path[128], mm_line[128], mm_name[64];   // not on the C stack
static void mm_syms(void) {
  char *path = mm_path, *line = mm_line, *name = mm_name, *dot = 0, *q;
  unsigned a, v;
  char tag;
  FILE *f;

  if (!mm_ivm || strlen(mm_ivm) > 120) return;
  strcpy(path, mm_ivm);
  for (q = path; *q; q++) if (*q == '.') dot = q;
  strcpy(dot ? dot : q, ".sym");
  if (!(f = fopen(path, "r"))) return;
  while (fgets(line, sizeof mm_line, f)) {
    if (line[0] == ' ' && sscanf(line, " %x %c %63s", &a, &tag, name) == 3 &&
        (tag == 'M' || tag == 'A') && a < 256 && !mm_slot[a]) {
      mm_slot[a] = strdup(name);
      mm_arr[a] = tag == 'A';
    } else if (sscanf(line, "%x V%x %63s", &a, &v, name) == 3 && v < IVM_XVEC)
      mm_fn[v] = strdup(name);
  }
  fclose(f);
}

// slot i: its name, a frame cell, or a const
static void mm_slotline(word at, uchar i, uchar memsz) {
  uchar v, fb, best = 0xff, k;
  static const char *const hd[4] = { "ret", "value", "prev fp", "last param" };

  printf("  $%04X  %02x  ", at, i);
  if (mm_slot[i]) printf("%s%s", mm_slot[i], mm_arr[i] ? "  (array)" : "");
  if (is_const(i)) {
    printf("%sconst $%04X", mm_slot[i] ? "  " : "", const_val(i));
    if (mm_len[MM_BSS] && const_val(i) == mm_at[MM_BSS] + mm_len[MM_BSS])
      printf("  (bss end)");
    printf("\n");
    return;
  }

  // the frame it's in: the highest base <= i
  for (v = 0; lc_fbase && v < lc_ncall; v++) {
    fb = lc_fbase[v];
    if (fb <= i && (best == 0xff || fb > lc_fbase[best])) best = v;
  }
  if (best != 0xff && !mm_slot[i]) {
    k = (uchar)(i - lc_fbase[best]);
    if (mm_fn[best]) printf("%s", mm_fn[best]); else printf("V%02x", best);
    if (k < 4) printf(" %s", hd[k]); else printf(" +%u", k);
  }
  printf("\n");
  (void)memsz;
}

// a list of named addresses, then printed by address, each with its size
// (to the next one; the last: to end)
#define MM_MAXL 80
static word  mm_la[MM_MAXL];
static const char *mm_ln[MM_MAXL];
static uchar mm_nl;
static char  mm_vn[IVM_XVEC][4];       // "V00" for unnamed functions

static void mm_add(word a, const char *n) {
  if (mm_nl < MM_MAXL) { mm_la[mm_nl] = a; mm_ln[mm_nl++] = n; }
}

static void mm_list(word end) {
  uchar k, m;
  word a;
  const char *n;

  // sort by address (insertion)
  for (k = 1; k < mm_nl; k++)
    for (m = k; m && mm_la[m - 1] > mm_la[m]; m--) {
      a = mm_la[m]; mm_la[m] = mm_la[m - 1]; mm_la[m - 1] = a;
      n = mm_ln[m]; mm_ln[m] = mm_ln[m - 1]; mm_ln[m - 1] = n;
    }
  for (k = 0; k < mm_nl; k++)
    printf("  $%04X  %-24s %5u bytes\n", mm_la[k], mm_ln[k],
           (word)((k + 1 < mm_nl ? mm_la[k + 1] : end) - mm_la[k]));
  mm_nl = 0;
}

// the lib's routines: who knows them lists them (the -o image: its
// .bin's symbols, ivm-image.c), else the simulator's below.
// mm_title: the map's name (the -o file), mm_head: what comes before
// the areas (the file, zero page)
static void (*mm_lib)(word beg, word end);
static const char *mm_title;
static void (*mm_head)(void);

static uchar mm_memsz;
static void mm_print(uchar n) {
  static const char *const lib[] = { "putchar", "putnum", "puts", "free",
    "malloc", "mul", "div", "mod", "printstr", "timed", "memset" };
  uchar k, j, done = 0, memsz;
  word i, w, end;

  mm_memsz = n;                        // (kept off the C stack)
  mm_syms();
  memsz = mm_memsz;
  printf("\n\n======== MEMMAP %s ========\n", mm_title ? mm_title :
         mm_ivm ? mm_ivm : (const char *)"");
  if (mm_head) mm_head();
  while (done != (1 << MM_N) - 1) {

    // the next area by address
    for (j = 0xff, k = 0; k < MM_N; k++)
      if (!(done & (1 << k)) && (j == 0xff || mm_at[k] < mm_at[j])) j = k;
    done |= (uchar)(1 << j);
    if (!mm_len[j]) continue;
    printf("$%04X --- %s (%u bytes) ---\n", mm_at[j], mm_what[j], mm_len[j]);
    end = (word)(mm_at[j] + mm_len[j]);

    switch (j) {

    // each slot: its name, a frame cell or a const
    case MM_SLOTS:
      for (i = 0; i < mm_len[j] / 2; i++)       // (consts: not in it)
        mm_slotline((word)(mm_at[j] + 2 * i), (uchar)i, memsz);
      break;

    // the routines (the startup before them)
    case MM_LIB:
      if (mm_lib) { mm_lib(mm_at[j], end); break; }
      #ifndef HOSTSIM
      mm_add(mm_at[j], "startup");
      #endif
      for (k = 0; k <= LIB_MEMSET; k++) {
        #ifndef HOSTSIM
        if (k == LIB_TIMED) continue;
        #endif
        if (rule_ref(k) < end) mm_add(rule_ref(k), lib[k]);   // (not cut)
      }
      mm_list(end);
      break;

    // the arrays in it (their const slots point here)
    case MM_DATA: case MM_BSS:
      for (i = 0; i < memsz; i++)
        if (mm_arr[i] && is_const((uchar)i) &&
            (w = const_val((uchar)i)) >= mm_at[j] && w - mm_at[j] < mm_len[j])
          mm_add(w, mm_slot[i]);
      mm_list(end);
      break;

    // the functions (their entries), _start
    case MM_CODE:
      mm_add(mm_at[j], "JMP _start, vectors");
      for (k = 0; lc_vec_bc && k < lc_ncall && k < IVM_XVEC; k++) {
        if (!mm_fn[k]) sprintf(mm_vn[k], "V%02x", k);
        mm_add((word)(lc_out_org + lc_map[lc_vec_bc[k]]),
               mm_fn[k] ? mm_fn[k] : mm_vn[k]);
      }
      if (lc_main_at)
        mm_add((word)(lc_out_org + lc_main_at), "_start (calls main)");
      mm_list(end);
      break;
    }
  }
  printf("\n");
}
#endif // MEMMAP

#ifdef HOSTSIM
// ---------------------------------------------------------------------------

// HOSTSIM: run on the host. sim_run_blob() lays an .ivm blob out in the 64K of
// cpu6502.c, JIT-compiles it there and runs it:
//
//   $0000-$00FF  zero page: -z mem[] (top down, below tmp1/tmp2 $FE/$FF)
//   $0300        mem[] (without -z), then the strings
//   org          JIT code ($1000 default, -a XXXX), then the heap to $F000
//   $FF00        ivm-lib traps (SIM_*), $FFF0 cpu_call sentinel
//
// Lib calls run in C and cost 0 cycles: cycle counts are the JIT code only.
// ---------------------------------------------------------------------------
static word sim_heap, sim_heapend;

// malloc on cpu_mem, as ivm-lib.asm _opmalloc: n bytes, zeroed, bumped
// down from the top, even. 0: none
static word sim_malloc(word n) {
  n = (word)((n + 1) & ~1);
  if (!n || n >= 0x8000 || (unsigned)sim_heap + n > sim_heapend) return 0;
  sim_heapend = (word)(sim_heapend - n);
  memset(cpu_mem + sim_heapend, 0, n);
  return sim_heapend;
}
static uchar sim_consp;                 // SIM_opcons: the page in use (0: none)
static unsigned long sim_traps;
static unsigned long sim_t_cyc, sim_t_xp;   // at the last #TIMED
static word sim_t_pc;                       // code after the last #TIMED

#define SIM_W(a)  (cpu_mem[(word)(a)] | (cpu_mem[(word)((a) + 1)] << 8))
#define SIM_SETW(a, v) (cpu_mem[(word)(a)] = (uchar)(v), \
                        cpu_mem[(word)((a) + 1)] = (uchar)((v) >> 8))
#define SIM_AX(c, v) ((c)->a = (uchar)(v), (c)->x = (uchar)((v) >> 8))

// JIT_TRACE and jit_compile use disasm() on out[]: copy the bytes to where
// they will run, and list them from there
char *disasm(char *mc, char *end, char indent) {
  word at = (word)(lc_out_org + (mc - (char *)lc_out)), stop;
  char buf[40];
  int i;

  memcpy(cpu_mem + at, mc, (size_t)(end - mc));
  stop = (word)(at + (end - mc));
  while (at < stop) {
    for (i = 0; i < indent + 3; i++) putchar(' ');
    printf("%04X %s\n", at, (cpu_dis(at, buf), buf));
    at = (word)(at + cpu_dis(at, buf));
  }
  return end;
}

// (equal a b) on cpu_mem, as ivm-lisp.asm _opequal
static word sim_equal(word a, word b) {
  while (a != b) {
    if ((a & 3) != 3 || (b & 3) != 3) return 0;
    if (!sim_equal((word)SIM_W(a), (word)SIM_W(b))) return 0;
    a = (word)SIM_W(a + 2);
    b = (word)SIM_W(b + 2);
  }
  return 1;
}

// closures, as ivm-lib.asm's _opclomake ..: a region's descriptor (the
// JIT's): its address in mem[], its bytes, its owner (the block it
// holds now, 0: none). A block: the descriptor, then its copy. The
// calls' records: here, a stack (the owner before, the descriptor, the
// callee's frame and its bytes kept, the region's copy then the frame's)
#define SIM_NREC 256
#define SIM_RECB 512
static struct { word owner, desc, cfrom; uchar cn; uchar d[SIM_RECB]; } sim_rec[SIM_NREC];
static word sim_nrec;
static void sim_copy(word dst, word src, word n) {
  while (n--) cpu_mem[(word)dst++] = cpu_mem[(word)src++];
}

static int sim_trap(Cpu6502 *c) {
  word ax = (word)(c->a | (c->x << 8)), jt = (word)SIM_W(0xFE), t;
  int ch;

  if (c->pc >= SIM_end) return 0;
  sim_traps++;
  switch (c->pc) {
  case SIM_opputchar: putchar(c->a); break;           // A X Y kept
  case SIM_opgetchar:
    ch = getchar();
    t = (word)(ch == EOF ? 0xffff : ch);
    SIM_AX(c, t);
    break;
  case SIM_opputnum: printf("%u", ax); break;              // AX kept
  case SIM_opputs:
    for (t = ax; t && cpu_mem[t]; t++) putchar(cpu_mem[t]);
    break;
  case SIM_opprintstr:
    // the string follows the JSR: print it, return after its 0
    t = cpu_mem[0x101 + c->s];
    t |= (word)(cpu_mem[0x102 + c->s] << 8);
    while (cpu_mem[++t]) putchar(cpu_mem[t]);
    cpu_mem[0x101 + c->s] = (uchar)t;                 // RTS: t + 1
    cpu_mem[0x102 + c->s] = (uchar)(t >> 8);
    break;
  // $FE/$FF OP AX -> AX; /0: AX = $FE/$FF (as the VM: ACC unchanged)
  case SIM_opmul: SIM_AX(c, (word)(jt * ax)); break;
  case SIM_opdiv: SIM_AX(c, ax ? (word)(jt / ax) : jt); break;
  case SIM_opmod: SIM_AX(c, ax ? (word)(jt % ax) : jt); break;
  // AX = bytes -> ptr, bumped down from the top (as ivm-lib.asm)
  // - even: the size rounded up
  // - 0, 32K+ or no room: 0
  case SIM_opmalloc:
    t = sim_malloc(ax);
    SIM_AX(c, t);
    break;
  case SIM_opfree: break;

  // x 41 x 44: a0 the descriptor, a1 1: a copy; AX the vector
  case SIM_opclomake: {
    word dsc = (word)SIM_W(SIM_ivmlib_args), a = (word)SIM_W(dsc), b, cl;
    uchar nb = cpu_mem[(word)(dsc + 2)], cp = cpu_mem[SIM_ivmlib_args + 2];
    b = cp ? 0 : (word)SIM_W(dsc + 3);
    if (!b) {
      if (!(b = sim_malloc((word)(nb + 2)))) { SIM_AX(c, 0); break; }
      SIM_SETW(b, dsc);
      if (cp) sim_copy((word)(b + 2), a, nb);
      else SIM_SETW(dsc + 3, b);
    }
    if (!(cl = sim_malloc(4))) { SIM_AX(c, 0); break; }
    SIM_SETW(cl, ax);
    SIM_SETW(cl + 2, b);
    SIM_AX(c, cl);
    break;
  }
  // y 42: a0 a closure (a vector: nothing), a1 the apply's param table
  // -> AX its vector. y 43: a0 the descriptor, a fresh one
  case SIM_opcloin: case SIM_oprcin: {
    word f = (word)SIM_W(SIM_ivmlib_args), b = 0, dsc, a, own, fr, v = 0;
    uchar nb;
    if (sim_nrec == SIM_NREC) { printf("%%JIT sim: closures too deep\n"); return 0; }
    if (c->pc == SIM_opcloin && f < 256) {
      sim_rec[sim_nrec++].desc = 0;
      SIM_AX(c, f);
      break;
    }
    if (c->pc == SIM_opcloin) {
      v = (word)SIM_W(f);
      b = (word)SIM_W(f + 2);
      dsc = (word)SIM_W(b);
    } else dsc = f;
    a = (word)SIM_W(dsc); nb = cpu_mem[(word)(dsc + 2)]; own = (word)SIM_W(dsc + 3);
    sim_rec[sim_nrec].owner = own;
    sim_rec[sim_nrec].desc = dsc;
    sim_rec[sim_nrec].cfrom = 0;
    if (own) sim_copy((word)(own + 2), a, nb);
    else memcpy(sim_rec[sim_nrec].d, cpu_mem + a, nb);
    if (b) {
      sim_copy(a, (word)(b + 2), nb);
      fr = (word)(SIM_W((word)SIM_W(SIM_ivmlib_args + 2) + 2 * v) - 2 * (FR_ACC + 1));
      sim_rec[sim_nrec].cfrom = fr;
      sim_rec[sim_nrec].cn = (uchar)(a + nb - fr);
      memcpy(sim_rec[sim_nrec].d + nb, cpu_mem + fr, sim_rec[sim_nrec].cn);
    }
    SIM_SETW(dsc + 3, b);
    sim_nrec++;
    SIM_AX(c, v);
    break;
  }
  // after the call: the region to its owner (the callee's frame in it
  // as before), the one before back. AX kept
  case SIM_opcloout: {
    word dsc, a, cur;
    uchar nb, i;
    if (!sim_nrec) break;
    i = (uchar)--sim_nrec;
    if (!(dsc = sim_rec[i].desc)) break;
    a = (word)SIM_W(dsc); nb = cpu_mem[(word)(dsc + 2)]; cur = (word)SIM_W(dsc + 3);
    if (cur) {
      sim_copy((word)(cur + 2), a, nb);
      if (sim_rec[i].cfrom)
        memcpy(cpu_mem + (word)(cur + 2 + sim_rec[i].cfrom - a), sim_rec[i].d + nb, sim_rec[i].cn);
    }
    SIM_SETW(dsc + 3, sim_rec[i].owner);
    if (sim_rec[i].owner) sim_copy(a, (word)(sim_rec[i].owner + 2), nb);
    else memcpy(cpu_mem + a, sim_rec[i].d, nb);
    break;
  }

// TODO: cons algorithm is in how many places, I mean ivm.cis ok and
//   then asm lib, but here is a third?

  // JT = car, AX = cdr -> AX = the cell, as ivm-lib.asm _opcons (ivm-gc.c's
  // pages): 60 cells a page, $XX0F + 4k up (k: the bump at $XX03), a new
  // page (from the bottom, its header $00-$0E zeroed) when one is used up.
  // No GC here: no memory, the dummy cell $0103
  //
  // The third cons: ivm.c / ivm-gc.c (the VMs, the reference), ivm-lib.asm
  // (the 6502 images), this (the host simulator: ptest's jit zit rows run
  // the lib's routines here, in C). TODO: call ivm-gc.c on cpu_mem
  // instead, then this one is the reference too (GC-DESIGN.md NEXT)
  case SIM_opcons:
    if (!sim_consp || cpu_mem[sim_consp << 8 | 3] >= 60) {
      if ((sim_heap >> 8) + 1 <= (sim_heapend >> 8)) {
        sim_consp = (uchar)(sim_heap >> 8);
        sim_heap = (word)(sim_heap + 256);
        memset(cpu_mem + (sim_consp << 8), 0, 15);
      } else sim_consp = 0;
    }
    t = sim_consp ? (word)(sim_consp << 8 | (0x0F + 4 * cpu_mem[sim_consp << 8 | 3]++))
                  : 0x0103;
    cpu_mem[t] = (uchar)jt;
    cpu_mem[t + 1] = (uchar)(jt >> 8);
    cpu_mem[t + 2] = (uchar)ax;
    cpu_mem[t + 3] = (uchar)(ax >> 8);
    SIM_AX(c, t);
    break;
  // (nth n l) (nthcdr n l): JT = n (y: Y), AX = the list, as ivm-lib.asm
  // _opnth: past the end nil, nil's cdr the 0s at $02-$03
  case SIM_opnth: case SIM_opnthy: case SIM_opnthcdr: case SIM_opnthcdry:
    t = c->pc == SIM_opnthy || c->pc == SIM_opnthcdry ? c->y : jt;
    while (t--) ax = (word)SIM_W(ax + 2);
    if (c->pc <= SIM_opnthy) ax = (word)SIM_W(ax);
    SIM_AX(c, ax);
    break;
  // length member assoc: down the conses (ivm-lisp.asm); equal: sim_equal
  case SIM_oplength: case SIM_opmember: case SIM_opassoc:
    for (t = 0; (ax & 3) == 3; ax = (word)SIM_W(ax + 2), t++) {
      word p = (word)SIM_W(ax);
      if (c->pc == SIM_opmember && p == jt) break;
      if (c->pc == SIM_opassoc && (p & 3) == 3 && SIM_W(p) == jt) { ax = p; break; }
    }
    if (c->pc == SIM_oplength) ax = t;
    else if ((ax & 3) != 3) ax = 0;
    SIM_AX(c, ax);
    break;
  case SIM_opequal:
    t = sim_equal(jt, ax);
    SIM_AX(c, t);
    break;
  // intern prin1 readline (l.bnf SAFE): ivm-lisp-safe.c on cpu_mem
  case SIM_opintern:
    t = lisp_intern(cpu_mem, jt, ax, sim_malloc);
    SIM_AX(c, t);
    break;
  case SIM_opprin1: lisp_prin1(cpu_mem, ax); break;           // AX kept
  case SIM_opreadline:
    t = lisp_readline(cpu_mem, jt, ax);
    SIM_AX(c, t);
    break;
  // strings / memory, their arguments at SIM_ivmlib_args (the JIT put
  // them there): memmove strlen, the x / y ones (ivm.c ivm_lib) on cpu_mem
  case SIM_opmove:
    t = (word)SIM_W(SIM_ivmlib_args);
    memmove(cpu_mem + t, cpu_mem + (word)SIM_W(SIM_ivmlib_args + 2),
            (word)SIM_W(SIM_ivmlib_args + 4));
    SIM_AX(c, t);
    break;
  case SIM_opstrlen:
    t = (word)strlen((char *)cpu_mem + (word)SIM_W(SIM_ivmlib_args));
    SIM_AX(c, t);
    break;
  case SIM_opstrcmp: case SIM_opstrncmp: case SIM_opmemcmp: case SIM_opstrchr:
  case SIM_opmemchr: case SIM_opstrcpy: case SIM_opstrncpy: case SIM_opwrite:
  case SIM_opcsvread: case SIM_opcsvprint: case SIM_opcsvopen:
    t = ivm_lib(cpu_mem, (uchar)(16 + c->pc - SIM_opstrcmp),
                (word)SIM_W(SIM_ivmlib_args), (word)SIM_W(SIM_ivmlib_args + 2),
                (word)SIM_W(SIM_ivmlib_args + 4));
    SIM_AX(c, t);
    break;
  // x 1: the clock, the sim's cycles / 1000: ms (as sim65's _opclock);
  // x 1 1 its cycles: us (_opclocku)
  case SIM_opclock:
    SIM_AX(c, (word)(c->cycles / 1000));
    break;
  case SIM_opclocku:
    SIM_AX(c, (word)c->cycles);
    break;
  // x 2: a collection: the host sim's cons has no GC, its live cells 0
  case SIM_opgc:
    SIM_AX(c, 0);
    break;
  case SIM_optimed: {                                 // JSR + name's address
    // since the last #TIMED (or the start): cycles without this JSR's 6,
    // code bytes from the end of the last one to this JSR
    //   =======      4711c    32B - name   (+ page-crossing cycles if any)
    // no name (bare #TIMED): print nothing, just start counting here
    unsigned long now = c->cycles - 6;
    word nm;
    t = cpu_mem[0x101 + c->s];
    t |= (word)(cpu_mem[0x102 + c->s] << 8);
    nm = (word)(cpu_mem[t + 1] | cpu_mem[t + 2] << 8);
    if (nm) {
      printf("\n\n======= %9luc %5uB - ", now - sim_t_cyc,
        (unsigned)(word)(t - 2 - sim_t_pc));
      while (cpu_mem[nm]) putchar(cpu_mem[nm++]);
      if (c->xpage - sim_t_xp) printf("  +%luc page", c->xpage - sim_t_xp);
      putchar('\n');
    }
    t += 2;                                           // past the address
    sim_t_pc = (word)(t + 1);
    cpu_mem[0x101 + c->s] = (uchar)t;                 // RTS: t + 1
    cpu_mem[0x102 + c->s] = (uchar)(t >> 8);
    sim_t_cyc = c->cycles;
    sim_t_xp = c->xpage;
    break;
  }
  default: return 0;
  }
  return 1;
}

// JIT-compile and run an un-relocated blob (as load_blob reads it on the
// host). zp: -z (zp_at 0 = top down), org: -a (0 = $1000). Returns AX.
word sim_run_blob(uchar *blob, uchar zp, uchar zp_at, word org) {
  const BlobHeader *bh = (const BlobHeader *)blob;  // ivm-blob.c
  lc_signed = (uchar)(bh->flags & BLOB_SIGNED);
  word len = bh->len, memsz = bh->memsz, cidx = bh->constidx;
  word hpvec = bh->pvec, hmain = bh->main, hcode = bh->code, hcall = bh->call;
  word hfp = bh->fp, hcon = bh->con, hdata = bh->data;
  // mem[] without the consts (immediates; lc_kcut checks)
  word membytes = (word)((cidx < memsz ? cidx : memsz) * 2);
  word mem_base, data, code_len, size, i, w;
  word bss_n = 0, bss;
  word vec_bc[IVM_XVEC], *map, *img;
  uchar ncall = (uchar)((hcon - hcall) / 2), seen0 = 0, *out;
  Cpu6502 cpu;
  int r;

  if (ncall > IVM_XVEC) ncall = IVM_XVEC;
  memset(cpu_mem, 0, sizeof(cpu_mem));

  // mem[]
  if (zp) {
    if (!zp_at) zp_at = (uchar)(ZPTOP - membytes);
    if (membytes > ZPTOP || zp_at + membytes > ZPTOP) {
      printf("%%SIM: -z: mem[] %u bytes does not fit in zp\n", membytes);
      return 0;
    }
    mem_base = zp_at;
    data = 0x0300;
  } else {
    mem_base = 0x0300;
    data = (word)((mem_base + membytes + 1) & ~1);
  }
  if (!org) org = 0x1000;
  if (data + (len - hdata) > org) {
    printf("%%SIM: mem[]+strings reach $%04X, past code org $%04X\n",
      (unsigned)(data + len - hdata), (unsigned)org);
    return 0;
  }

  // static arrays (bss): reloc words past the blob's end; the largest is
  // the end marker. A page aligned, zeroed bss right below $F000 (the code
  // size isn't known yet)
  for (i = 0; cidx + i < memsz; i++) {
    w = (word)(blob[hcon + 2 * i] | (blob[hcon + 2 * i + 1] << 8));
    if (!w) break;
    if (w >= len && (word)(w - len) > bss_n) bss_n = (word)(w - len);
  }
  bss = (word)((0xF000 - bss_n) & 0xFF00);

  // strings, then the mem[] image: consts from the pool; string words are
  // blob offsets (before the 0) -> their address here
  memcpy(cpu_mem + data, blob + hdata, len - hdata);
  img = (word *)calloc(memsz ? memsz : 1, sizeof(word));
  for (i = 0; cidx + i < memsz; i++) {
    w = (word)(blob[hcon + 2 * i] | (blob[hcon + 2 * i + 1] << 8));
    if (!w) seen0 = 1;
    else if (!seen0)
      w = w >= len ? (word)(bss + (w - len)) : (word)(data + (w - hdata));
    img[cidx + i] = w;
  }
  // JIT (folds _start's global inits into img)
  for (i = 0; i < ncall; i++)
    vec_bc[i] = (word)((blob[hcall + 2 * i] | (blob[hcall + 2 * i + 1] << 8)) - hcode);
  code_len = (word)((hdata > hcode ? hdata : len) - hcode);
  map = (word *)calloc(code_len ? code_len : 1, sizeof(word));
  out = (uchar *)malloc(JIT_OUT_MAX);
  lc_main_bc = (word)(hmain - hcode);
  lc_main_at = 0;
  lc_constidx = (uchar)cidx;
  lc_constmem = img;
  lc_initmem = img;
  lc_kcut = (uchar)(cidx < memsz ? cidx : 0xff);
  size = ivm_jit(blob + hcode, code_len, out, JIT_OUT_MAX, map, code_len,
                 mem_base, org, vec_bc, blob + hfp, ncall, (uchar)hpvec);
  TIMING("jit", tclk);
  for (i = 0; i < membytes / 2; i++) SIM_SETW(mem_base + 2 * i, img[i]);
  if (lc_kread) {
    printf("%%SIM: JIT code reads a const from mem[]\n");
    size = 0;
  }
  if (!size || org + size > bss) {
    printf("%%SIM: JIT failed (%u bytes)\n", (unsigned)size);
    free(img); free(map); free(out);
    return 0;
  }
  if (lc_main_at) {                       // startup JMP -> _start of the blob
    out[lc_jmp_at]     = (uchar)(org + lc_main_at);
    out[lc_jmp_at + 1] = (uchar)((org + lc_main_at) >> 8);
  }
  memcpy(cpu_mem + org, out, size);
  {                                       // _opmemset, as in ivm-lib.asm
    static const uchar sim_memset[] = {
      0xC0, 0x00,        //       CPY #0
      0xF0, 0x06,        //       BEQ page
      0x88,              // loop: DEY
      0x99, 0xFF, 0xFF,  //       STA $FFFF,Y   (SIM_opmemset_adr)
      0xD0, 0xFA,        //       BNE loop
      0xCE, 0x07, 0xFE,  // page: DEC SIM_opmemset_adr+1
      0xCA,              //       DEX
      0x10, 0xF4,        //       BPL loop
      0x60               //       RTS
    };
    memcpy(cpu_mem + SIM_opmemset, sim_memset, sizeof(sim_memset));
  }

  TIMING("setup", tclk);
#ifdef MEMMAP
  mm_area(MM_SLOTS, mem_base, membytes);
  mm_area(MM_DATA, data, (word)(len - hdata));
  mm_area(MM_BSS, bss, bss_n);
  mm_area(MM_CODE, org, size);
  mm_area(MM_HEAP, (word)((org + size + 0xFF) & ~0xFF),
          (word)(bss - ((org + size + 0xFF) & ~0xFF)));
  mm_area(MM_LIB, SIM_opmemset, (word)(SIM_opputnum + 0x10 - SIM_opmemset));
                                          // C traps (memset is 6502)
  mm_print((uchar)memsz);
#endif
  if (bss_n)
    printf("--- SIM: static arrays $%04X-$%04X ---\n", (unsigned)bss,
           (unsigned)(bss + bss_n - 1));
  printf("--- SIM: mem[] $%04X (%u B), strings $%04X, code $%04X-$%04X"
         " (%u B), heap $%04X ---\n", (unsigned)mem_base, (unsigned)membytes,
         (unsigned)data, (unsigned)org, (unsigned)(org + size - 1),
         (unsigned)size, (unsigned)((org + size + 0xFF) & ~0xFF));
  TIMING_SKIP("print", tclk);

  // run
  sim_heap = (word)((org + size + 0xFF) & ~0xFF);   // page: data alignment
                                          // must not change with code size
  sim_heapend = bss;                      // static arrays above
  sim_consp = 0;
  sim_traps = 0;
  sim_t_cyc = sim_t_xp = 0;
  sim_t_pc = org;
  cpu_trap = sim_trap;
  cpu_trap_lo = SIM_opputnum;
  memset(&cpu, 0, sizeof(cpu));
  memset(cpu_xpage_at, 0, sizeof(cpu_xpage_at));
  cpu.s = 0xff;
  cpu.p = 0x24;
  r = cpu_call(&cpu, org, 0);
  TIMING_SKIP("run", tclk);
  if (r < 0) {
    char buf[40];
    cpu_dis(cpu.pc, buf);
    printf("\n%%SIM: undocumented opcode at $%04X: %s\n", (unsigned)cpu.pc, buf);
  }
  printf("\n--- SIM: %lu cycles, %lu lib calls, AX = %u ---\n",
    cpu.cycles, sim_traps, (unsigned)(cpu.a | (cpu.x << 8)));
  if (cpu.xpage) {                     // layout: branches across a page
    unsigned long n = 0; word at = 0; long k;
    for (k = 0; k < 65536L; k++)
      if (cpu_xpage_at[k] > n) { n = cpu_xpage_at[k]; at = (word)k; }
    printf("--- SIM: page-crossing branches cost %lu (most: $%04X"
      " %lu times) ---\n", cpu.xpage, (unsigned)at, n);
  }

  free(img); free(map); free(out);
  return (word)(cpu.a | (cpu.x << 8));
}

#endif // HOSTSIM

// =====================================================================
// AArch64 (-tarm): the codegen. ivm-image.c makes the image around it
// (the RW layout, .sym types, the lib cut, the ELF) and runs the
// passes: arm_scan once, arm_pick before pass 1, arm_gen each pass.
// HOSTSIM only: the 6502 build never has it.
// =====================================================================
#ifdef HOSTSIM

#ifndef FR_VAL
#define FR_VAL 1
#endif
#ifndef FR_RET
#define FR_RET  0
#define FR_PREV 2
#endif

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
// - x20 the GC's state (ivm-lib-arm.asm _opgcinit: _start calls it in
//   a program that conses; _opcons _opgc use it)
//
// A word is 8 bytes on arm (no 2 byte type): pointers are real
// addresses, word arrays step by 8 (H too).
//
// Consts are slots like the rest: mem[] is in the RW segment with
// their values. A small number is still an immediate (movz, add #k),
// an address (relocated) is loaded from its slot.

// encodings the C uses (the rules' templates have their own: E_* _AW)
#define AR_PUSH  0xA9BF7BFDu           // stp x29, x30, [sp, #-16]!
#define AR_POP   0xA8C17BFDu           // ldp x29, x30, [sp], #16
#define AR_RET   0xD65F03C0u           // ret
#define AR_NOP   0xD503201Fu           // nop
#define ARM_LOOPALIGN 16               // loop heads (arm_gen)
#define AR_MOV   0xD2800000u           // movz xd, #imm16 (| d)
#define AR_MOVK  0xF2800000u           // movk xd, #imm16, lsl hw * 16
#define AR_MOVR  0xAA0003E0u           // mov xd, xm  (| m << 16 | d)
#define AR_BL    0x94000000u           // bl  imm26
#define AR_B     0x14000000u           // b   imm26
#define AR_LDR   0xF9400260u           // ldr xd, [x19, #s * 8]  (| d, s << 10)
#define AR_STR   0xF9000260u           // str xd, [x19, #s * 8]  (| d, s << 10)
#define AR_ADRP  0x90000013u           // adrp x19, page  (| imm lo << 29, hi << 5)
#define AR_ADD19 0x91000273u           // add x19, x19, #lo12  (| lo << 10)
#define AR_ADR   0x91000260u           // add x0, x19, #s * 8  (| s * 8 << 10)

// _AALU's ops: x0 = x0 op x9 (arm_tpl puts in its registers)
#define AR_ADD   0x8B090000u
#define AR_SUB   0xCB090000u
#define AR_AND   0x8A090000u
#define AR_ORR   0xAA090000u
#define AR_EOR   0xCA090000u
#define AR_MUL   0x9B097C00u           // madd x0, x0, x9, xzr
#define AR_LSL   0x9AC92000u           // lslv
#define AR_LSR   0x9AC92400u           // lsrv
#define AR_ASR   0x9AC92800u           // asrv (\})
#define AR_MVN   0xAA2003E0u           // mvn x0, x0
#define AR_ADDI  0x91000000u           // add x0, x0, #imm12
#define AR_SUBI  0xD1000000u           // sub x0, x0, #imm12

// R: the frame saved on sp (imm12 << 10)
#define AR_SUBSP 0xD10003FFu           // sub sp, sp, #imm
#define AR_ADDSP 0x910003FFu           // add sp, sp, #imm
#define AR_LDRSP 0xF94003E9u           // ldr x9, [sp, #imm*8]
#define AR_STRSP 0xF90003E9u           // str x9, [sp, #imm*8]
#define AR_STPSP 0xA90003E0u           // stp xt, xt2, [sp, #imm7*8]
#define AR_LDPSP 0xA94003E0u           // ldp xt, xt2, [sp, #imm7*8]
#define AR_IMM7  (0x7Fu << 15)         // stp / ldp's offset field (in 8s)
#define AR_MAXP7 504                   // its largest offset (bytes)

// compares, branches: one word each (the same size in every pass)
#define AR_CMP   0xEB09001Fu           // cmp x0, x9
#define AR_CMP0  0xF100001Fu           // cmp x0, #0
#define AR_CMPI  0xF100001Fu           // cmp x0, #imm12  (| imm << 10)
#define AR_BC    0x54000000u           // b.cond imm19  (| cond)
#define AR_CBZ   0xB4000000u           // cbz x0, imm19
#define AR_CBNZ  0xB5000000u           // cbnz x0, imm19
#define C_EQ 0
#define C_NE 1
#define C_HS 2
#define C_LO 3
#define C_HI 8
#define C_LS 9
#define C_LT 11
#define C_GT 12

static void arm_mov(word imm) { arm_em(AR_MOV | ((unsigned)imm << 5)); }

// Registers for the hottest slots: whole program, for good.
//
// Slot numbers are already placed by the call tree (frames live at
// the same time don't overlap), so a register per slot number is as
// safe as the memory slot: no saving around calls. The lib uses x0-x4
// x8-x12 only (and the GC's x20, not in this list). Not mapped: a slot whose address is taken (`). R saves
// its frame through these too.
//
// A number const: only if it is built (movz) in a loop (a score of 20
// up: its uses as an immediate don't count). Then loaded once
// (_start), its uses its register.
//
// The score: each load / store of the slot, 20^loop depth x its
// function's weight (its calls' sites, the same way down from main).
#define ARM_NREG 16
static const uchar arm_regs[ARM_NREG] =
  { 21, 22, 23, 24, 25, 26, 27, 28, 13, 14, 15, 16, 17, 5, 6, 7 };
int arm_nregs = 0;                     // -Or[N]: N of them (-Or: all)
int arm_gcsum = 0;                     // -G: the GC's summary at exit
int arm_consb = 0;                     // -Cb: cons by a bump, no GC
// The cons: a mark word's free cells in x27 (a 1 bit free), its cell 0
// in x28 (the lib's _opconsw fills them). Where a site's weight (its
// loop depth's, its function's: arm_curw) is ARM_CONSW up: inline (8
// instructions, no call), else bl _opconsi (the same, a call). -CiN:
// N the weight (-Ci: 0, every site), -Co: off (bl _opcons, x27 x28
// slots'). Only a program with a c op: x27 x28 the cons's then
#define ARM_CONSW 20
int arm_consi = 1;                     // -Co: 0
// -Oz: the smallest: no output buffer (ivm-lib-arm-z.bin: a write
// each), no cons inline. -Ob: the buffer again (the default)
int arm_outbuf = 1;
double arm_consw = ARM_CONSW;          // -CiN: inline from weight N
static uchar aj_cop;                   // the program has a c op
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
  if (k) {
    arm_score[s] += arm_curw;                      // a register would do
    if (arm_reg[s]) return arm_reg[s];
    arm_movx(d, imm);
    return d;
  }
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

// the image at ARM_VADDR (file offset 0): one RWX segment, the text
// then the RW part at ARM_DATA + its file offset (ivm-image.c's layout)
#define ARM_VADDR 0x200000u
#define ARM_DATA  ARM_VADDR

// the output buffer: the RW segment's bss reaches it, when the image
// has _opflush (ivm-lib-arm.asm's ARM_OUTBUF ARM_OUTSZ: the same
// values). Its size there: OUT_N; its count and mode: ARM_OUTHDR
// bytes below it
#define ARM_OUTBUF 0x18000000u
#define ARM_OUTSZ  0x1000u
#define ARM_OUTHDR 16u

// K V $ x y: their lib routine (x y: by id, as ivm_libv[]: the same
// order, IVM_NLIB of them)
static const char *arm_lib(uchar op, uchar id) {
  static const char *xy[] = {
    "_opstrcmp", "_opstrncmp", "_opmemcmp", "_opstrchr", "_opmemchr",
    "_opstrcpy", "_opstrncpy", "_opwrite",
#ifdef CSV_READ
    "_opcsvread", "_opcsvprint", "_opcsvopen",
#else
    "_ivmlib_exit", "_opcsvprint", "_ivmlib_exit",
#endif
  };
  typedef char xy_as_ivm_libv[sizeof xy / sizeof xy[0] == IVM_NLIB ? 1 : -1];
  if (op == 'K') return "_opgetchar";
  if (op == 'V') return "_opmove";
  if (op == '$') return "_opstrlen";
#ifdef IVM_LISP
  // the lisp lib (nth nthcdr: inline, no routine)
  if (id == XY_CLOSURE || id == XY_CLOCOPY) return "_opclomake";
  if (id == XY_APPLY || id == XY_RCALL) return "_opcloout";
  if (id >= XY_LENGTH && id <= XY_LAST) {
    static const char *lisp[] = {
      "_oplength", "_opmember", "_opassoc", "_opequal",
      "_opintern", "_opprin1", "_opreadline" };
    return lisp[id - XY_LENGTH];
  }
#endif
  return id >= 16 && id < 16 + IVM_NLIB ? xy[id - 16] : "_ivmlib_exit";
}

// the program (ivm-image.c sets it): the blob, its code, vectors,
// consts (aj_img: their values, addresses relocated in the last pass;
// aj_rel: an address)
static const BlobHeader *aj_bh;
static const uchar *aj_blob, *aj_code, *aj_rel;
static const unsigned long *aj_img;
static word aj_len, aj_main, aj_ncall, aj_vec[IVM_XVEC], aj_cidx, aj_memsz;

// closures (ivm.c XY_CLOSURE): the lib's _opclomake _opcloin _oprcin
// _opcloout. A region's hdr (base | size << 8) from its descriptor
// here; a call's record on sp (aj_clorec bytes); X4 the owners, a word
// per base after the RW segment's end (aj_own, ivm-image.c)
static uchar aj_clo;                    // the program has closures
static unsigned aj_clorec, aj_own;
static unsigned aj_rwsz;                // the RW segment's bytes: the GC's roots
#define AR_SUBSP   0xD10003FFu            // sub sp, sp, #imm12  (| imm << 10)
#define AR_ADDSP   0x910003FFu            // add sp, sp, #imm12  (| imm << 10)
#define AR_MOVX10SP 0x910003EAu           // mov x10, sp
#define AR_MOVZ    0xD2800000u            // movz xd, #imm16  (| imm << 5 | d)
#define AR_MOVK16  0xF2A00000u            // movk xd, #imm16, lsl #16
#define AR_ADDX4   0x8B040264u            // add x4, x19, x4

// region descriptor d (vf | ve << 8) -> its hdr: its frames, in mem[]
static unsigned arm_hdr(word d) {
  uchar vf = (uchar)d, ve = (uchar)(d >> 8);
  unsigned base = aj_blob[aj_bh->fp + vf];
  unsigned end = ve < aj_ncall ? aj_blob[aj_bh->fp + ve] : aj_cidx;
  return base | (end - base) << 8;
}

static void arm_movi(uchar d, unsigned v) {
  arm_em(AR_MOVZ | (v & 0xffff) << 5 | d);
  if (v >> 16) arm_em(AR_MOVK16 | ((v >> 16) & 0xffff) << 5 | d);
}

// x4 = the owners
static void arm_owners(void) {
  arm_movi(4, aj_own);
  arm_em(AR_ADDX4);
}

// arm_scan's analysis: labels (file offsets), function entries (| 2:
// it calls), jump targets, loop depth, function weights
static unsigned *aj_lab;
static unsigned *aj_flab;     // a function's entry (its prologue): calls
static uchar *aj_fn, *aj_tgt, *aj_dep, *aj_lbl, aj_bad;
static double *aj_fw, *aj_nfw, aj_pw[8];
static uchar aj_fp;                    // the frame base of the function
static uchar aj_semi;                  // a ; in the code: FR_VAL is read
static uchar aj_rs[16][4], aj_nrs;     // R's saves waiting for their call: fsz nn frame at
static unsigned aj_rsa, aj_rbase;      // R's save area (bytes), its offset on sp
static word  aj_ent;                   // the function's entry (its weight)

static void arm_free(void) {
  free(aj_lab); free(aj_flab); free(aj_fn); free(aj_tgt); free(aj_dep); free(aj_fw); free(aj_nfw);
  free(aj_lbl);
  aj_lab = aj_flab = NULL; aj_fn = aj_tgt = aj_dep = aj_lbl = NULL; aj_fw = aj_nfw = NULL;
}

// The prescan: functions, jump targets, loop depth, weights, and what
// the lib must keep: the highest routine called (0: out of memory)
static word arm_scan(void) {
  word i, n, v, w, top, floor;
  word need_putchar = 0, need_printstr = 0, need_putnum = 0;
  word need_memset = 0, need_malloc = 0, need_lib = 0;
  unsigned k;

  memset(arm_reg, 0, sizeof arm_reg);
  memset(arm_noreg, 0, sizeof arm_noreg);
  memset(arm_score, 0, sizeof arm_score);
  aj_bad = 0; aj_fp = 0; aj_ent = 0; aj_semi = 0; aj_nrs = 0;

  // functions: fn[entry] = 1, | 2 when it calls (then it saves x30)
  aj_lab = calloc((size_t)aj_len + 1, sizeof *aj_lab);
  aj_flab = calloc((size_t)aj_len + 1, sizeof *aj_flab);
  aj_fn = calloc((size_t)aj_len + 1, 1);
  aj_tgt = calloc((size_t)aj_len + 5, 1);
  aj_dep = calloc((size_t)aj_len + 1, 1);
  aj_fw = calloc((size_t)aj_len + 1, sizeof *aj_fw);
  aj_nfw = calloc((size_t)aj_len + 1, sizeof *aj_nfw);
  aj_lbl = calloc((size_t)(aj_len >> 3) + 1, 1);
  if (!aj_lab || !aj_flab || !aj_fn || !aj_tgt || !aj_dep || !aj_fw || !aj_nfw || !aj_lbl)
    return 0;
  aj_fn[aj_main] = 1;
  for (v = 0; v < aj_ncall; v++)
    if (aj_vec[v] < aj_len) aj_fn[aj_vec[v]] = 1;

  // lib cut: what the code calls
  for (i = 0, w = 0; i < aj_len; i += n) {
    uchar op = aj_code[i];
    n = ivm_oplen(aj_code + i);
    if (!n) n = 1;
    if (aj_fn[i]) w = i;

    // jump targets: where dead code ends (n: its loop's body too)
    v = ivm_jump(aj_code + i, i);
    if (v <= aj_len) aj_tgt[op == 'n' ? v + 4 : v] = 1;

    // a jump back: its loop, one deeper (n: from its t / u). Its target
    // a loop head (aj_tgt | 2: aligned)
    if (v < i) {
      for (k = v; k <= i; k++) if (aj_dep[k] < 7) aj_dep[k]++;
      aj_tgt[op == 'n' ? v + 4 : v] |= 2;
    }

    if (op == '"' || op == 'P') need_printstr = 1;
    if (op == 'N' || op == 'E' || op == 'O') need_putchar = 1;
    if (op == '.' || op == 'W') need_putnum = 1;
    if (op == 'm') need_memset = 1;
    if (op == 'M') need_malloc = 1;
    #ifdef IVM_LISP
    #endif
    if (op && strchr("KV$xy", op)) {
      v = hl_sym(arm_lib(op, aj_code[i + 1]));
      if (v > need_lib) need_lib = v;
    }
    if (op == '\\' && aj_code[i + 1] == '.') {      // \.: as x 25's
      v = hl_sym("_opcsvprint");
      if (v > need_lib) need_lib = v;
    }
    if (op == '.' && aj_signed) {                    // . signed
      v = hl_sym("_opputsnum");
      if (v > need_lib) need_lib = v;
    }
    if ((op && strchr("\"PNEO.WMmRKV$xyce", op)) || op >= 0xC0)
      aj_fn[w] |= 2;
  }
  // closures: their regions' slots in mem[] (swapped), the biggest
  // one's record
  aj_clo = 0; aj_clorec = 0;
  for (i = 0; i < aj_len; i += n) {
    uchar op = aj_code[i], id = aj_code[i + 1];
    unsigned h, b, z;
    if (!(n = ivm_oplen(aj_code + i))) n = 1;
    if (!((op == 'x' && (id == XY_CLOSURE || id == XY_CLOCOPY)) ||
          (op == 'y' && id == XY_RCALL))) {
      if (op == 'y' && id == XY_APPLY) aj_clo = 1;
      continue;
    }
    aj_clo = 1;
    h = arm_hdr((word)aj_img[aj_code[i + (op == 'x' ? 2 : 3)]]);
    b = h & 0xff; z = h >> 8;
    for (k = b; k < b + z && k < 256; k++) arm_noreg[k] = 1;
    if (32 + 16 * z > aj_clorec) aj_clorec = (32 + 16 * z + 15) & ~15u;
  }

  // labels (is_label): jump targets, function entries. lc_alias: & of
  // a variable somewhere
  lc_alias = 0;
  for (i = 0; i < aj_len; i++) {
    if (aj_tgt[i] || aj_fn[i]) aj_lbl[i >> 3] |= (uchar)(1 << (i & 7));
    if (aj_code[i] == '`') lc_alias = 1;
    if (aj_code[i] == ';') aj_semi = 1;
  }

  // function weights: 1 + its call sites' (caller's weight x 20^depth),
  // a few rounds down the call tree (recursion: capped)
  for (k = 0, aj_pw[0] = 1; k < 7; k++) aj_pw[k + 1] = aj_pw[k] * 20;
  for (v = 0; v < 8; v++) {
    for (i = 0; i < aj_len; i++) aj_nfw[i] = aj_fn[i] ? 1 : 0;
    for (i = 0, w = 0; i < aj_len; i += n) {
      uchar op = aj_code[i];
      word c = 0xffff;
      n = ivm_oplen(aj_code + i);
      if (!n) n = 1;
      if (aj_fn[i]) w = i;
      if (op >= 0xC0 && IVM_CALL_VEC(aj_code + i) < aj_ncall)
        c = aj_vec[IVM_CALL_VEC(aj_code + i)];
      if (op == 'T' && aj_code[i + 2] < aj_ncall) c = aj_vec[aj_code[i + 2]];
      if (op == 'R' && (aj_code[i + 1] & 0x80) && (aj_code[i + 1] & 0x3f) < aj_ncall)
        c = aj_vec[aj_code[i + 1] & 0x3f];
      if (c < aj_len && (aj_nfw[c] += aj_fw[w] * aj_pw[aj_dep[i]]) > 1e15) aj_nfw[c] = 1e15;
    }
    memcpy(aj_fw, aj_nfw, (size_t)aj_len * sizeof *aj_fw);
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
  return top;
}

// Before pass 1: the slots scored (pass 0), the best get a register
static void arm_pick(void) {
  word v;

    uchar r, best;
    double bs;
    printf("--- JIT arm: regs:");
    for (r = 0; r < arm_nregs && r < ARM_NREG; r++) {
      // x27 x28 the cons's (a mark word's free cells, its cell 0)
      if (arm_consi && !arm_consb && aj_cop &&
          arm_regs[r] >= 27 && arm_regs[r] <= 28)
        continue;
      for (v = 0, best = 0, bs = 0; v < aj_memsz; v++)
        if (!arm_reg[v] && !arm_noreg[v] &&
            !(v >= aj_cidx && !aj_rel[v] && arm_score[v] < 20) &&
            arm_score[v] > bs) { best = (uchar)v; bs = arm_score[v]; }
      if (!bs) break;
      arm_reg[best] = arm_regs[r];
      printf(" x%u=%02x", arm_regs[r], best);
    }
    printf(" ---\n");
}

// slot s: a number const (an immediate), not an address
// (it may have a register too: then that, where it would be built)
static int arm_k(uchar s) { return s >= aj_cidx && !aj_rel[s]; }

// its value (a const)
static unsigned long arm_kv(uchar s) { return aj_img[s]; }
// in a register (-Or), not a number const
static int arm_inreg(uchar s) { return !arm_k(s) && arm_reg[s]; }

// v's form: 'p' 2^k, 'm' 2^m - 1 (m > 0), 's' 2^s + 1 (s > 0)
static int arm_form(unsigned long v, uchar f) {
  if (f == 'p') return v && !(v & (v - 1));
  if (f == 'm') return v && !(v & (v + 1));
  return v > 2 && !((v - 1) & (v - 2));
}
static int arm_kform(uchar s, uchar f) { return arm_k(s) && arm_form(arm_kv(s), f); }

// ACC a pending number const of form f (its value: arm_accv)
static unsigned long arm_accv(void) { return acc_hk ? acc_k : arm_kv(acc_s); }
static int arm_accform(uchar f) {
  return acc_at == ACC_PEND && (acc_hk || arm_k(acc_s)) && arm_form(arm_accv(), f);
}

// log2 of 2^k
static unsigned arm_log2(unsigned long v) { unsigned k = 0; while (v > 1) v >>= 1, k++; return k; }


// xd = mem[s]: the const, its register, or from mem[]
static void arm_load(uchar d, uchar s) {
  if (!arm_k(s) || arm_reg[s]) { arm_ld(d, s); return; }
  arm_score[s] += arm_curw;                        // a register would do
  arm_movx(d, aj_img[s]);
}

// acc_flush (ivm-jit.c's ACC tracking) on arm: the pending ACC into x0
static void arm_acc_load(void) {
  if (acc_hk) arm_movx(0, acc_k); else arm_load(0, acc_s);
}

// ACC as an operand: its register if it is a pending slot in one (it
// stays pending), else in x0 (loaded if pending)
static uchar arm_acc(void) {
  if (acc_at == ACC_PEND && !acc_hk && arm_reg[acc_s]) {
    lc_acc_said++;
    arm_score[acc_s] += arm_curw;
    return arm_reg[acc_s];
  }
  acc_need();
  return 0;
}

// ---- arm rules ----------------------------------------------------------
//
// The same RULE(op, guard, acc, template) as the 6502's jit_rules, the
// same matcher (jit_rule_k) and guards. A template: instruction classes,
// each with its operand specs; arm_tpl makes the 32-bit words.
//
// Classes:
//   _AALU  d n m   d = n op m: the op's (+ - & | ^ * { } ~), d n m specs
//   _AALUI d n k   d = n op #k (+ -)
//   _ACMP  n m     cmp n, m
//   _ACMP0 n       cmp n, #0
//   _AST   r k     slot operand k (1..3) = r (its register, else str)
//   _ALD   d k     xd = slot operand k (a const: movz ..., else ldr / mov)
//   _AE    w d n x the encoding w (4 bytes, little endian), its fields
//                  from specs, in this order: Rd, Rn, x: Rm (a register
//                  spec) or imm12 (RK1 RK2 RO1). ANONE: the field as is
//   _AW    w       a fixed instruction: its 4 bytes, little endian
//   _ABL   n       bl the lib routine n (ARM_LIB_*)
//   _ABLX          bl the x / y lib routine (operand 1: its id)
//   _AMOVO         movz x9, #operand 1 (O: a char)
//   _APS2          ACC = slot operand 2, pending (C)
//   _AMADD d n m a madd d, n, m, a: d = n * m + a
//   _ASH   f d n   by a const (slot 1's; f upper case: ACC's, a pending
//                  one): f 'r' lsr #k (/ 2^k), 'l' lsl #k (* 2^k), 'm'
//                  and #2^k - 1 (% 2^k), 'a' and #c (& 2^m - 1), 'x' add
//                  d, n, n, lsl #s (* 2^s + 1)
// Specs (each resolved once, in order: the loads they need come first):
//   "\0" .. "\x1f"  that register (x0, x9, xzr ...)
//   RACC           ACC: its register (pending in one), else x0 (loaded)
//   RACCZ          RACC, or xzr if ACC is a pending 0 (a store's source
//                  only: as a base or an ALU's n, 31 is sp)
//   RS1 RS2 RS3    slot operand 1 2 3: its register, else x9 x10 x11
//   RT2            slot operand 2, else x9
//   RS1W           RS1, and stored back after (a pointer it steps)
//   RPREV          the register the spec before was
//   RK1 RK2        slot 1 / 2's const, an immediate
//   RO1            slot 1's offset in mem[] (ldrb from x19), an immediate
#define _AALU  "\xF0"
#define _AALUI "\xF1"
#define _ACMP  "\xF2"
#define _ACMP0 "\xF3"
#define _AST   "\xF4"
#define _AW    "\xF5"
#define _ALD   "\xF6"
#define _AE    "\xF7"
#define _ABL   "\xF8"
#define _ABLX  "\xF9"
#define _AMOVO "\xFA"
#define _APS2  "\xFB"
#define _ASH   "\xFC"
#define _AMADD "\xFD"
#define AT_ALU  0xF0
#define AT_ALUI 0xF1
#define AT_CMP  0xF2
#define AT_CMP0 0xF3
#define AT_ST   0xF4
#define AT_W    0xF5
#define AT_LD   0xF6
#define AT_E    0xF7
#define AT_BL   0xF8
#define AT_BLX  0xF9
#define AT_MOVO 0xFA
#define AT_PS2  0xFB
#define AT_SH   0xFC
#define AT_MADD 0xFD
#define RX0    "\0"
#define RX1    "\x01"
#define RX2    "\x02"
#define RX9    "\x09"
#define RX10   "\x0a"
#define RX11   "\x0b"
#define RXZR   "\x1f"
#define RACC   "\x40"
#define RS1    "\x41"
#define RS2    "\x42"
#define RS3    "\x43"
#define RT2    "\x44"
#define RS1W   "\x45"
#define RACCZ  "\x46"
#define RPREV  "\x4f"
#define RK1    "\x51"
#define RK2    "\x52"
#define RO1    "\x61"
#define ANONE  "\xff"
#define SP_ACC  0x40
#define SP_S1   0x41
#define SP_T2   0x44
#define SP_S1W  0x45
#define SP_ACCZ 0x46
#define SP_PREV 0x4f
#define SP_K1   0x51
#define SP_K2   0x52
#define SP_O1   0x61
#define SP_NONE 0xff
// the lib routines (_ABL)
#define ARM_LIB_PUTCHAR "\0"
#define ARM_LIB_PUTC    "\x01"
#define ARM_LIB_PUTNUM  "\x02"
#define ARM_LIB_PUTS    "\x03"
#define ARM_LIB_MALLOC  "\x04"
#define ARM_LIB_MEMSET  "\x05"
#define ARM_LIB_GETCHAR "\x06"
#define ARM_LIB_MOVE    "\x07"
#define ARM_LIB_STRLEN  "\x08"
static const char *const arm_libn[] = {
  "_opputchar", "_opputc", "_opputnum", "_opputs", "_opmalloc",
  "_opmemset", "_opgetchar", "_opmove", "_opstrlen" };
// the lib's file offset, its first symbol (arm_gen sets them)
static unsigned aj_lib;
static word aj_libbeg;

// lib routine s: its file offset in the image (its unit: needed)
#define ARM_LIB(s) (aj_lib + (unsigned)(hl_at(hl_sym(s)) - aj_libbeg))

// the exit: the output buffer flushed first, if the image has one
#define ARM_EXIT ARM_LIB(hl_in("_opflush") ? "_opexit" : "_ivmlib_exit")
#define _CSLO  _AW "\xE0\x27\x9F\x9A"           // cset x0, lo
#define _CSEQ  _AW "\xE0\x17\x9F\x9A"           // cset x0, eq
#define _CSHI  _AW "\xE0\x97\x9F\x9A"           // cset x0, hi
#define _MOV91 _AW "\x29\x00\x80\xD2"           // movz x9, #1
#define _MOV9N _AW "\x49\x01\x80\xD2"           // movz x9, #10 ('\\n')
#define _SAVE  _AW "\xE0\x0F\x1F\xF8"           // str x0, [sp, #-16]!  (x20: the GC's)
#define _REST  _AW "\xE0\x07\x41\xF8"           // ldr x0, [sp], #16
#define _MOV1  _AW "\xE1\x03\x00\xAA"           // mov x1, x0
#define _MOV2  _AW "\xE2\x03\x00\xAA"           // mov x2, x0
// encodings for _AE (fields from specs)
#define E_ADD1  "\x00\x04\x00\x91"              // add d, n, #1
#define E_SUB1  "\x00\x04\x00\xD1"              // sub d, n, #1
#define E_ADD8  "\x00\x20\x00\x91"              // add d, n, #8
#define E_ADDI  "\x00\x00\x00\x91"              // add d, n, #imm12
#define E_ADD   "\x00\x00\x09\x8B"              // add d, n, m
#define E_AND8  "\x00\x1C\x40\x92"              // and d, n, #0xff
#define E_LDRB  "\x60\x02\x40\x39"              // ldrb wd, [x19, #imm]
#define E_LDP   "\x20\x01\x40\xF9"              // ldr d, [n]
#define E_STP   "\x20\x01\x00\xF9"              // str d, [n]
#define E_LDPB  "\x20\x01\x40\x39"              // ldrb wd, [n]
#define E_STPB  "\x20\x01\x00\x39"              // strb wd, [n]
#define E_LDPB1 "\x20\x15\x40\x38"              // ldrb wd, [n], #1
#define E_STPB1 "\x20\x15\x00\x38"              // strb wd, [n], #1
#define E_LDX   "\x20\x79\x6A\xF8"              // ldr d, [n, m, lsl #3]
#define E_STX   "\x20\x79\x2A\xF8"              // str d, [n, m, lsl #3]
#define E_LDXB  "\x20\x69\x6A\x38"              // ldrb wd, [n, m]
#define E_STXB  "\x20\x69\x2A\x38"              // strb wd, [n, m]
#define E_UDIV  "\x00\x08\xC9\x9A"              // udiv d, n, m
#define E_UDIVT "\x0A\x08\xC9\x9A"              // udiv d, n, m

#define E_MSUB  "\x40\x81\x09\x9B"              // msub d, n, m, x0
#define E_CBZ   "\x49\x00\x00\xB4"              // cbz d, +8
// the same as fixed words (on x0)
#define _INC0  _AW E_ADD1                        // add x0, x0, #1
#define _DEC0  _AW E_SUB1                        // sub x0, x0, #1
#define _ADD80 _AW E_ADD8                        // add x0, x0, #8
#define _AND80 _AW E_AND8                        // and x0, x0, #0xff

static const JitRule arm_rules[] = {
  // op v; S d (d in a register): straight into it, ACC = mem[d]
  // pending, the S eaten (as the 6502's). The driver: slot 2 = d
  RULE('+', G_NEXT_S | G_A_R2I1, R_FUSED, _AALUI RS2 RACC RK1),
  RULE('-', G_NEXT_S | G_A_R2I1, R_FUSED, _AALUI RS2 RACC RK1),
  RULE(BINOP, G_NEXT_S | G_A_REG2, R_FUSED, _AALU RS2 RACC RS1),
  RULE('^', G_NEXT_S | G_A_REG2, R_FUSED, _AALU RS2 RACC RS1),
  RULE('*', G_NEXT_S | G_A_REG2, R_FUSED, _AALU RS2 RACC RS1),
  RULE('{', G_NEXT_S | G_A_REG2, R_FUSED, _AALU RS2 RACC RS1),
  RULE('}', G_NEXT_S | G_A_REG2, R_FUSED, _AALU RS2 RACC RS1),

  // by a const: / % * by 2^k, & with 2^m - 1, * by 2^s + 1: shifts,
  // an and, an add (not udiv mul). ACC the const: * slot (3 * x)
  RULE('/', G_A_POW2, R_AX, _ASH "r" RX0 RACC),
  RULE('%', G_A_POW2N1, R_AX, _ASH "m" RX0 RACC),
  RULE('*', G_A_POW2, R_AX, _ASH "l" RX0 RACC),
  RULE('*', G_A_M2S1, R_AX, _ASH "x" RX0 RACC),
  RULE('*', G_A_APOW2, R_AX, _ASH "L" RX0 RS1),
  RULE('*', G_A_AM2S1, R_AX, _ASH "X" RX0 RS1),
  RULE('&', G_A_MASK, R_AX, _ASH "a" RX0 RACC),

  // * v; + c, c a const (the + not a label): madd, the + eaten. The
  // driver: slot 2 = c. After the shifts: 3 * x + 1 stays add ..., lsl
  // #1; add #1. Not + a variable: matmul's i * 60 + k as a madd feeding
  // a load's address measured 2x slower (mul, add: fine). -DARM_MADDV:
  // + a variable too (to measure on another core)
  RULE('*', G_A_NADD, R_AXSKIP, _AMADD RX0 RACC RS1 RS2),

  // ( [ b i; S d (d in a register): loaded straight into it, ACC = d
  // pending, the S eaten. The driver: slot 3 = d
  RULE('(', G_NEXT_S | G_A_REG3, R_DROP | R_FUSED3, _AE E_LDX RS3 RS1 RS2),
  RULE('[', G_NEXT_S | G_A_REG3, R_DROP | R_FUSED3, _AE E_LDXB RS3 RS1 RS2),

  // + -: a small const an immediate. + - & | ^ * << >>: ACC op slot
  RULE('+', G_A_IMM1, R_AX, _AALUI RX0 RACC RK1),
  RULE('-', G_A_IMM1, R_AX, _AALUI RX0 RACC RK1),
  RULE(BINOP, 0, R_AX, _AALU RX0 RACC RS1),
  RULE('^', 0, R_AX, _AALU RX0 RACC RS1),
  RULE('*', 0, R_AX, _AALU RX0 RACC RS1),
  RULE('{', 0, R_AX, _AALU RX0 RACC RS1),
  RULE('}', 0, R_AX, _AALU RX0 RACC RS1),
  // ~: orn x0, xzr, ACC
  RULE('~', 0, R_AX, _AALU RX0 RXZR RACC),
  // compares: ACC = 0 / 1 (unsigned)
  RULE('<', 0, R_AX, _ACMP RACC RS1 _CSLO),
  RULE('=', 0, R_AX, _ACMP RACC RS1 _CSEQ),
  RULE('>', 0, R_AX, _ACMP RACC RS1 _CSHI),
  RULE('?', 0, R_AX, _ACMP0 RACC _CSEQ),
  // S: from where ACC is (x0, its register). Z Y: 0 / 1
  RULE('S', 0, R_WRITE | R_KEEPS, _AST RACCZ "\1"),
  RULE('Z', 0, R_WRITE, _AST RXZR "\1"),
  RULE('Y', 0, R_WRITE, _MOV91 _AST RX9 "\1"),
  // C a b: mem[a] = mem[b], ACC = it
  RULE('C', 0, R_WRITE | R_KEEPS, _APS2 _AST RACCZ "\1"),

  // ++ --: in its register (ACC: pending as the slot), else in x0
  // (= the slot). i j: a byte (wraps at 255)
  RULE('I', G_A_REG1, R_WRITE | R_DROP | R_SLOT, _AE E_ADD1 RS1 RS1 ANONE),
  RULE('J', G_A_REG1, R_WRITE | R_DROP | R_SLOT, _AE E_SUB1 RS1 RS1 ANONE),
  RULE('H', G_A_REG1, R_WRITE | R_DROP | R_SLOT, _AE E_ADD8 RS1 RS1 ANONE),
  RULE('i', G_A_REG1, R_WRITE | R_DROP | R_SLOT,
    _AE E_ADD1 RS1 RS1 ANONE _AE E_AND8 RS1 RS1 ANONE),
  RULE('j', G_A_REG1, R_WRITE | R_DROP | R_SLOT,
    _AE E_SUB1 RS1 RS1 ANONE _AE E_AND8 RS1 RS1 ANONE),
  RULE('I', 0, R_WRITE | R_DROP | R_AXSLOT, _ALD RX0 "\1" _INC0 _AST RX0 "\1"),
  RULE('J', 0, R_WRITE | R_DROP | R_AXSLOT, _ALD RX0 "\1" _DEC0 _AST RX0 "\1"),
  RULE('H', 0, R_WRITE | R_DROP | R_AXSLOT, _ALD RX0 "\1" _ADD80 _AST RX0 "\1"),
  RULE('i', 0, R_WRITE | R_DROP | R_AXSLOT,
    _ALD RX0 "\1" _INC0 _AND80 _AST RX0 "\1"),
  RULE('j', 0, R_WRITE | R_DROP | R_AXSLOT,
    _ALD RX0 "\1" _DEC0 _AND80 _AST RX0 "\1"),
  // U a b: ACC = mem[a] += mem[b]
  RULE('U', G_A_R1I2, R_WRITE | R_DROP | R_SLOT, _AE E_ADDI RS1 RS1 RK2),
  RULE('U', G_A_REG1, R_WRITE | R_DROP | R_SLOT, _AE E_ADD RS1 RS1 RT2),
  RULE('U', G_A_IMM2, R_WRITE | R_DROP | R_AXSLOT,
    _ALD RX0 "\1" _AE E_ADDI RX0 RX0 RK2 _AST RX0 "\1"),
  RULE('U', 0, R_WRITE | R_DROP | R_AXSLOT,
    _ALD RX0 "\1" _AE E_ADD RX0 RX0 RT2 _AST RX0 "\1"),

  // / %: by 0 keeps ACC (as the VM), so ACC in x0. msub does that for %
  RULE('/', G_A_K1, R_NEED | R_AX, _AE E_UDIV RX0 RX0 RS1),
  RULE('/', 0, R_NEED | R_AX, _AE E_CBZ RS1 ANONE ANONE _AE E_UDIV RX0 RX0 RPREV),
  RULE('%', 0, R_NEED | R_AX,
    _AE E_UDIVT RX10 RX0 RS1 _AE E_MSUB RX0 RX10 RPREV),

  // byte slots: s keeps ACC, l reads the low byte
  RULE('s', 0, R_WRITE, _AE E_AND8 RX9 RACC ANONE _AST RX9 "\1"),
  RULE('l', G_A_REG1, R_DROP | R_AX, _AE E_AND8 RX0 RS1 ANONE),
  RULE('l', 0, R_DROP | R_AX, _AE E_LDRB RX0 ANONE RO1),

  // pointers: the slot's value (its register, else x9) the base.
  // ' , step it: in its register the ldrb / strb does, else stored back
  RULE('@', 0, R_DROP | R_AX, _AE E_LDP RX0 RS1 ANONE),
  RULE('r', 0, R_DROP | R_AX, _AE E_LDPB RX0 RS1 ANONE),
  RULE('!', 0, 0, _AE E_STP RACCZ RS1 ANONE),
  RULE('w', 0, 0, _AE E_STPB RACCZ RS1 ANONE),
  RULE('\'', 0, R_WRITE | R_DROP | R_AX, _AE E_LDPB1 RX0 RS1W ANONE),
  RULE(',', 0, R_WRITE, _AE E_STPB1 RACCZ RS1W ANONE),
  // arrays: base, index. ( ) words (8 bytes), [ ] bytes
  RULE('(', 0, R_DROP | R_AX, _AE E_LDX RX0 RS1 RS2),
  RULE('[', 0, R_DROP | R_AX, _AE E_LDXB RX0 RS1 RS2),
  RULE(')', 0, 0, _AE E_STX RACCZ RS1 RS2),
  RULE(']', 0, 0, _AE E_STXB RACCZ RS1 RS2),
  // A b i j: swap words b[i] b[j], ACC = old b[i]
  RULE('A', 0, R_DROP | R_AX,
    _ALD RX9 "\1" _ALD RX10 "\2" _ALD RX11 "\3"
    _AW "\x20\x79\x6A\xF8"                        // ldr x0, [x9, x10, lsl #3]
    _AW "\x2C\x79\x6B\xF8"                        // ldr x12, [x9, x11, lsl #3]
    _AW "\x2C\x79\x2A\xF8"                        // str x12, [x9, x10, lsl #3]
    _AW "\x20\x79\x2B\xF8"),                      // str x0, [x9, x11, lsl #3]

  // print (ACC kept: the lib keeps x0). W: x0 saved if it is ACC
  RULE('N', 0, 0, _MOV9N _ABL ARM_LIB_PUTC),
  RULE('O', 0, 0, _AMOVO _ABL ARM_LIB_PUTC),
  RULE('E', 0, R_NEED, _ABL ARM_LIB_PUTCHAR),
  RULE('.', 0, R_NEED, _ABL ARM_LIB_PUTNUM),
  RULE('P', 0, R_NEED, _ABL ARM_LIB_PUTS),
  RULE('W', G_ACC_AX | G_ACC_LIVE, 0,
    _SAVE _ALD RX0 "\1" _ABL ARM_LIB_PUTNUM _REST),
  RULE('W', 0, 0, _ALD RX0 "\1" _ABL ARM_LIB_PUTNUM),

  // the lib: M malloc, m memset (ACC kept), K getchar, V memmove, $
  // strlen, x y C's (ACC the last arg)
  RULE('M', 0, R_WRITE | R_NEED | R_AXSLOT, _ABL ARM_LIB_MALLOC _AST RX0 "\1"),
  RULE('m', 0, R_NEED, _ALD RX10 "\1" _ALD RX11 "\2" _ABL ARM_LIB_MEMSET),
  RULE('K', 0, R_DROP | R_AX, _ABL ARM_LIB_GETCHAR),
  RULE('V', 0, R_DROP | R_AX,
    _ALD RX0 "\1" _ALD RX1 "\2" _ALD RX2 "\3" _ABL ARM_LIB_MOVE),
  RULE('$', 0, R_DROP | R_AX, _ALD RX0 "\1" _ABL ARM_LIB_STRLEN),
  RULE('x', 0, R_NEED | R_AX, _MOV1 _ALD RX0 "\2" _ABLX),
  RULE('y', 0, R_NEED | R_AX, _MOV2 _ALD RX0 "\2" _ALD RX1 "\3" _ABLX),
  { 0, 0, 0, 0, 0 }
};

// the ALU op's encoding (x0 = x0 op x9, the fields replaced)
static unsigned arm_alu(uchar op) {
  return op == '+' ? AR_ADD : op == '-' ? AR_SUB : op == '&' ? AR_AND :
         op == '|' ? AR_ORR : op == '^' ? AR_EOR : op == '*' ? AR_MUL :
         op == '{' ? AR_LSL : op == '}' ? AR_LSR : AR_MVN;
}

// a spec: its register (loads what it needs), or for RK1 RK2 RO1 the
// immediate. *prev: the register the last ACC / slot spec resolved to
// (RPREV; a literal register doesn't change it)
static unsigned arm_spec(uchar c, const uchar *p, unsigned *prev) {
  uchar k;
  if (c < 32) return c;
  if (c == SP_ACC) return *prev = arm_acc();
  if (c == SP_ACCZ)
    return *prev = acc_at == ACC_PEND &&
      (acc_hk ? !acc_k : arm_k(acc_s) && !aj_img[acc_s]) ? 31 : arm_acc();
  if (c == SP_PREV) return *prev;
  if (c == SP_K1 || c == SP_K2) return (unsigned)arm_kv(p[c - SP_K1]);
  if (c == SP_O1) { arm_score[p[0]] += arm_curw; return (unsigned)p[0] * 8; }
  k = c == SP_T2 ? 1 : c == SP_S1W ? 0 : (uchar)(c - SP_S1);
  return *prev = arm_src(c == SP_T2 || c == SP_S1W ? 9 : (uchar)(9 + k), p[k],
                         arm_k(p[k]), arm_kv(p[k]));
}

// emit arm template t (len bytes) on the slot operands p; op: _AALU's
static void arm_tpl(const uchar *t, uchar len, const uchar *p, uchar op) {
  const uchar *e = t + len;
  unsigned d, n, m, w, prev = 0;
  uchar b, c;

  while (t < e) {
    b = *t++;
    switch (b) {
    case AT_ALU:                                     // d n m: in order
      d = arm_spec(*t++, p, &prev); n = arm_spec(*t++, p, &prev);
      m = arm_spec(*t++, p, &prev);
      arm_em(RM(RN((arm_alu(op) & ~31u) | d, n), m));
      break;
    case AT_ALUI:
      d = arm_spec(*t++, p, &prev); n = arm_spec(*t++, p, &prev);
      m = arm_spec(*t++, p, &prev);
      arm_em((op == '-' ? AR_SUBI : AR_ADDI) | m << 10 | n << 5 | d);
      break;
    case AT_CMP:
      n = arm_spec(*t++, p, &prev); m = arm_spec(*t++, p, &prev);
      arm_em(RN(RM(AR_CMP, m), n));
      break;
    case AT_CMP0: arm_em(RN(AR_CMP0, arm_spec(*t++, p, &prev))); break;
    case AT_ST:
      n = arm_spec(*t++, p, &prev);
      arm_st((uchar)n, p[*t++ - 1]);
      break;
    case AT_LD: d = *t++; arm_load((uchar)d, p[*t++ - 1]); break;
    case AT_W:
    case AT_E:
      w = (unsigned)t[0] | (unsigned)t[1] << 8 | (unsigned)t[2] << 16 |
          (unsigned)t[3] << 24;
      t += 4;
      if (b == AT_W) { arm_em(w); break; }

      // the fields, in order: Rd, Rn, Rm / imm12. RS1W: stored back
      c = *t++;
      if (c != SP_NONE) w = (w & ~31u) | arm_spec(c, p, &prev);
      c = *t++;
      if (c != SP_NONE) w = RN(w, arm_spec(c, p, &prev));
      m = c == SP_S1W && prev == 9;
      c = *t++;
      if (c == SP_K1 || c == SP_K2 || c == SP_O1)
        w = (w & ~(0xFFFu << 10)) | arm_spec(c, p, &prev) << 10;
      else if (c != SP_NONE) w = RM(w, arm_spec(c, p, &prev));
      arm_em(w);
      if (m) arm_st(9, p[0]);
      break;
    case AT_BL: arm_br(AR_BL, ARM_LIB(arm_libn[*t++])); break;
    case AT_BLX: arm_br(AR_BL, ARM_LIB(arm_lib(op, p[0]))); break;
    case AT_MOVO: arm_em(AR_MOV | (unsigned)p[0] << 5 | 9); break;
    case AT_PS2: acc_ps(p[1]); break;
    case AT_MADD: {
      unsigned a;
      d = arm_spec(*t++, p, &prev); n = arm_spec(*t++, p, &prev);
      m = arm_spec(*t++, p, &prev); a = arm_spec(*t++, p, &prev);
      arm_em(0x9B000000u | m << 16 | a << 10 | n << 5 | d);
      break;
    }
    case AT_SH: {
      unsigned long v;
      c = *t++;
      if (c < 'a') { v = arm_accv(); c = (uchar)(c + 32); } else v = arm_kv(p[0]);
      d = arm_spec(*t++, p, &prev); n = arm_spec(*t++, p, &prev);
      m = c == 'a' ? arm_log2(v + 1) : c == 'x' ? arm_log2(v - 1) : arm_log2(v);
      if (c == 'r') arm_em(0xD340FC00u | m << 16 | n << 5 | d);
      else if (c == 'l') arm_em(0xD3400000u | ((64 - m) & 63) << 16 | (63 - m) << 10 | n << 5 | d);
      else if (c == 'm' || c == 'a') arm_em(0x92400000u | (m - 1) << 10 | n << 5 | d);
      else arm_em(0x8B000000u | n << 16 | m << 10 | n << 5 | d);
      break;
    }
    }
  }
}

// the ops arm_rules has (the rest: arm_gen's switch)
#define ARM_RULED "+-&|^*{}~<=>?SZYCIJHijU/%slr@!w',()[]ANOE.PWMmKV$xy"

// a jump to bc: its label wants ACC in x0, unless its first op doesn't
// read it
static void arm_to(word bc) { if (!acc_free_label(bc)) acc_need(); }

// One pass: _start, then the code at arm_at. lib: the lib cut's file
// offset (libbeg its first symbol), data: x19's address (mem[])
//
// ACC: ivm-jit.c's tracking (acc_ps acc_pk acc_need ...). A load only
// marks it pending (a slot or a const); an op that needs it in x0 loads
// it (acc_need), one that takes an operand uses its register (arm_acc).
// A label: what every path into it has, x0 (loaded before its address,
// so jumps skip that; they load it before they jump)
// R's save area: one per function, reserved at its entry (with x29
// x30), not a sub sp / add sp around each call.
//
// A save keeps the slots RKEEP says, packed: the frame's (fsz) then
// the proxy's staged args (nn - 1). Saves nest (f(a, f(b, c))): each
// one's slots go after the pending ones'.
#define RKEEP(v) ((v) != FR_RET && (v) != FR_PREV && ((v) != FR_VAL || aj_semi))

// the slots R's save keeps
static uchar arm_rkept(uchar fsz, uchar nn) {
  uchar v, n = (uchar)(nn > 1 ? nn - 1 : 0);
  for (v = 0; v < fsz; v++) if (RKEEP(v)) n++;
  return n;
}

// the function at e: its save area in bytes (16 aligned)
//
// The most slots its pending saves hold at once, the code walked up
// to the next function (a call takes the last save, as arm_gen)
static unsigned arm_rarea(word e) {
  word j, n;
  uchar st[16], d = 0;
  unsigned cur = 0, top = 0;
  for (j = e; j < aj_len && (j == e || !aj_fn[j]); j += n) {
    n = ivm_oplen(aj_code + j);
    if (!n) n = 1;
    if (aj_code[j] != 'R') continue;
    if (!(aj_code[j + 1] & 0x80)) {
      if (d >= 16) break;
      st[d] = arm_rkept(aj_code[j + 3], aj_code[j + 2]);
      if ((cur += st[d++]) > top) top = cur;
    } else if (d) cur -= st[--d];
  }
  return (top * 8 + 15) & ~15u;
}

// entry / return: x29 x30 and the save area. One stp / ldp, the area
// past them (aj_rbase 16); too big for its offset: a sub / add more
static void arm_push(void) {
  unsigned a = aj_rsa + 16;
  if (a <= AR_MAXP7) {
    aj_rbase = 16;
    arm_em((AR_PUSH & ~AR_IMM7) | ((0u - a / 8) & 0x7F) << 15);
    return;
  }
  aj_rbase = 0;
  if (aj_rsa > 4095) aj_bad = 1;
  arm_em(AR_PUSH);
  arm_em(AR_SUBSP | aj_rsa << 10);
}
static void arm_pop(void) {
  unsigned a = aj_rsa + 16;
  if (a <= AR_MAXP7) { arm_em((AR_POP & ~AR_IMM7) | (a / 8) << 15); return; }
  arm_em(AR_ADDSP | aj_rsa << 10);
  arm_em(AR_POP);
}

// slot s for R's save: its register, else x (loaded: ld 0)
static uchar arm_rreg(uchar s, uchar x, uchar ld) {
  if (arm_reg[s] && !arm_k(s)) { arm_score[s] += arm_curw; return arm_reg[s]; }
  if (!ld) arm_ld(x, s);
  return x;
}

// R's save (ld 0) / restore (ld 1): slots rl[0..n-1], at area slot at
//
// Two at a time: stp / ldp (in range), else str / ldr. A slot in
// memory goes through x9 x10, a register as itself
static void arm_rsave(const uchar *rl, uchar n, unsigned at, uchar ld) {
  uchar j, a, b;
  unsigned o;
  for (j = 0; j < n; j += 2) {
    o = aj_rbase / 8 + at + j;
    a = arm_rreg(rl[j], 9, ld);

    // a pair
    if (j + 1 < n && (o + 1) * 8 <= AR_MAXP7) {
      b = arm_rreg(rl[j + 1], 10, ld);
      arm_em((ld ? AR_LDPSP : AR_STPSP) | o << 15 | (unsigned)b << 10 | a);
      if (ld && a == 9) arm_st(9, rl[j]);
      if (ld && b == 10) arm_st(10, rl[j + 1]);
      continue;
    }

    // one
    arm_em(((ld ? AR_LDRSP : AR_STRSP) & ~31u) | o << 10 | a);
    if (ld && a == 9) arm_st(9, rl[j]);
    j--;
  }
}

#ifdef IVM_LISP
// lisp ops (ivm.c IVM_LISP). A cons: car at +0, cdr at +AW, its address
// ...11 (unaligned loads: fine on aarch64 Linux)
#define AW        8                       // arm's word: cdr's offset
#define AR_LDRX0  0xF9400000u             // ldr x0, [x0, #imm*8]  (| imm << 10)
#define AR_STRX09 0xF9000120u             // str x0, [x9, #imm*8]  (| imm << 10)
#define AR_AND3   0x92400409u             // and x9, xn, #3        (| n << 5)
#define AR_CMP93  0xF1000D3Fu             // cmp x9, #3
#define AR_ANDN1  0x927FF800u             // and x0, x0, #~1
#define AR_LSRI   0xD340FC00u             // lsr x0, x0, #k        (| k << 16)
#define AR_LSLI   0xD3400000u             // lsl x0, x0, #k: ubfm (64-k)&63, 63-k

static uchar aj_safe;                   // BLOB_SAFE: lisp tagged, t is 1
static uchar aj_typed;                  // BLOB_TYPED: car / cdr of a cons
// a slot known no nil here (0xff none): a ? zj's cbnz tested it, its
// target reached only by that jump. Its car / cdr: no cbz (arm_nn)
static uchar aj_nn = 0xff, aj_nn_s;
static word aj_nn_at = 0xffff;          // that target (bc), aj_nn_s then
static uchar arm_nn;                    // this car / cdr's x0 isn't nil
static word aj_prev;                    // the op before this one (bc)

// the car / cdr steps on x0. No cons test, but nil's: address 0 isn't
// mapped here (the 6502 reads 0s there), so cbz to the end: nil.
// cdr: 0 car 1 cdr each
//
// SAFE (aj_safe): a word with its low bit 0 is no pointer (nil, a
// number): tbz to a mov x0 #0 after the steps (a b over it). t (1)
// isn't mapped either: cmp #1, b.eq there too. 4 words a step, not 2
//
// BLOB_TYPED (aj_typed, hs.bnf): only a cons or nil gets here: the
// plain steps, SAFE or not. arm_nn (a slot tested no nil): the first
// step's cbz goes
static void arm_lisp_steps(const uchar *cdr, uchar n) {
  unsigned end = arm_at + n * 8u, zero;
  uchar i;

  if (aj_safe && !aj_typed) {
    zero = arm_at + n * 16u + 4u;
    for (i = 0; i < n; i++) {
      arm_em(0x36000000u | (((zero - arm_at) >> 2) & 0x3FFF) << 5); // tbz x0, #0
      arm_em(AR_CMPI | 1u << 10);
      arm_em(AR_BC | C_EQ | (((zero - arm_at) >> 2) & 0x7FFFF) << 5);
      arm_em(AR_LDRX0 | (cdr[i] ? AW / 8u : 0u) << 10);
    }
    arm_em(AR_B | 2u);                    // over the mov
    arm_em(AR_MOV);                       // mov x0, #0: nil
    return;
  }

  if (arm_nn) end -= 4;
  for (i = 0; i < n; i++) {
    if (i || !arm_nn) arm_em(AR_CBZ | ((((end - arm_at) >> 2) & 0x7FFFF) << 5));
    arm_em(AR_LDRX0 | (cdr[i] ? AW / 8u : 0u) << 10);
  }
  arm_nn = 0;
}

// how many jumps land on bc (is_jump_to's, counted): aj_nn needs one
static uchar arm_jumps_to(word bc) {
  word i, n, t;
  uchar c = 0;

  for (i = 0; i < aj_len; i += n) {
    if (!(n = ivm_oplen(aj_code + i))) n = 1;
    t = IS_LOOP(aj_code[i]) && is_loop_head(i) ? (word)(i + 4)
        : aj_code[i] == 'n' ? 0xffff : ivm_jump(aj_code + i, i);
    if (t == bc && c < 2) c++;
  }
  return c;
}

// x 32 / x 33: x0 = (nth x1 x0) / (nthcdr x1 x0), a loop. x1 lost
//   nth  1: then the car
static void arm_nth(uchar nth) {
  arm_em(AR_CBZ | 5u << 5 | 1);                      // cbz x1, done
  arm_em(AR_CBZ | 4u << 5);                          // cbz x0, done
  arm_em(AR_LDRX0 | (AW / 8u) << 10);                // ldr x0, [x0, cdr]
  arm_em(AR_SUBI | 1u << 10 | 1u << 5 | 1);          // sub x1, x1, #1
  arm_em(AR_B | (-4u & 0x3FFFFFFu));                 // b the cbz x1
  if (nth) arm_lisp_steps((const uchar *)"\0", 1);
}
#endif

// APPLY (e f): the callee's vector at run time. A table after _start
// (only if used): each vector's entry (from the table), then its frame's
// FR_ACC offset in mem[], int32 each
static unsigned aj_apply_tab;           // 0: no e f

static uchar aj_cons;                   // it conses (c): the lib's GC
static uchar aj_lisp;                   // lisp ops in it: @ is nil-safe (car)
#define AR_ADR10   0x1000000Au            // adr x10, rel  (| lo << 29, hi << 5)
#define AR_AND93F  0x92401529u            // and x9, x9, #0x3f
#define AR_LDRSW   0xB8A97800u            // ldrsw xd, [xn, x9, lsl #2]  (| n << 5 | d)
#define AR_ADDR    0x8B000000u            // add xd, xn, xm  (| m << 16 | n << 5 | d)
#define AR_STRX12  0xF9000180u            // str xs, [x12, #k*8]  (| k << 10 | s)
#define AR_BLR11   0xD63F0160u            // blr x11
#define AR_BR11    0xD61F0160u            // br x11

// APPLY's call (e f, y 42 43): x9 the vector -> x11 its entry, x12 its
// frame (FR_ACC); ACC there, the earlier nn - 1 args from pv's frame
static void arm_apply(uchar nn, uchar pfp) {
  unsigned rel;
  uchar v, r;

  arm_em(AR_AND93F);
  rel = aj_apply_tab - arm_at;
  arm_em(AR_ADR10 | (rel & 3) << 29 | ((rel >> 2) & 0x7FFFF) << 5);
  arm_em(AR_LDRSW | 10u << 5 | 11);
  arm_em(AR_ADDR | 11u << 16 | 10u << 5 | 11);
  arm_em(AR_ADDI | (unsigned)(4 * aj_ncall) << 10 | 10u << 5 | 10);
  arm_em(AR_LDRSW | 10u << 5 | 12);
  arm_em(AR_ADDR | 12u << 16 | 19u << 5 | 12);
  arm_em(AR_STRX12);
  for (v = 0; v + 1 < nn; v++) {
    r = (uchar)(pfp + FR_ACC + 1 + v);
    arm_em(AR_STRX12 | (unsigned)(v + 1) << 10 |
           (!arm_k(r) && arm_reg[r] ? (arm_score[r] += arm_curw, arm_reg[r]) : (arm_ld(10, r), 10)));
  }
}

static void arm_gen(unsigned lib, word libbeg, unsigned long data, unsigned pass) {
  word i, n, v, w;
  unsigned k;
  uchar saves = 0, dead = 0, r;
  #define LIB(s) ARM_LIB(s)

  aj_lib = lib; aj_libbeg = libbeg;

  // does it cons (c)? Then x20 is the GC's (_opgcinit at the start)
  // lisp ops in it (c d D : g #)? Then @ is car too (the -O peephole):
  // nil 0 isn't mapped, so cbz first
  aj_cons = aj_lisp = aj_cop = 0;
  #ifdef IVM_LISP
  for (i = 0; i < aj_len; i += n) {
    if (!(n = ivm_oplen(aj_code + i))) n = 1;
    if (aj_code[i] == 'c') aj_cons = aj_cop = 1;
    if (aj_code[i] && strchr("cdDg#", aj_code[i])) aj_lisp = 1;    // (strchr finds the 0)
    // : car / cdr (C..R, nth#, nthcdr#), not C's slot-get# / slot-set#
    if (aj_code[i] == ':' && (aj_code[i + 1] & 0x80 ||
        (uchar)((aj_code[i + 1] >> 4) - 4) < 2)) aj_lisp = 1;
  }
  // closures: a cons and a GC object each (the lib's _opclomake): the
  // GC too
  if (aj_clo) aj_cons = 1;
  #endif

  // _start: x19 = mem[], the GC (x0 the RW segment's bytes: its
  // roots; before the registers: it uses x5), the registers' start
  // values. It never returns, so no save
  k = (unsigned)(((data) >> 12) - ((ARM_VADDR + arm_at) >> 12));
  arm_em(AR_ADRP | (k & 3) << 29 | ((k >> 2) & 0x7FFFF) << 5);
  arm_em(AR_ADD19 | ((data) & 0xfff) << 10);
  if (aj_cons) {
    arm_movi(0, aj_rwsz);
    arm_br(AR_BL, LIB("_opgcinit"));
    // the cons's x27 x28: no free cells yet (x27 0); GS_INL:
    // _gccollect zeroes them
    if (arm_consi && !arm_consb && aj_cop) {
      arm_em(AR_MOVR | 31u << 16 | 27);   // mov x27, xzr
      arm_em(AR_MOVR | 31u << 16 | 28);
      arm_em(0xD2800029u);                // mov x9, #1
      arm_em(0xF9007289u);                // str x9, [x20, #GS_INL]
    }
  }
  for (v = 0; v < aj_memsz; v++)
    if (arm_reg[v] && aj_img[v])
      arm_em(AR_LDR | (unsigned)v << 10 | arm_reg[v]);
  arm_br(AR_BL, aj_flab[aj_main]);
  if (aj_cons && arm_gcsum) arm_br(AR_BL, LIB("_opgcsummary"));
  arm_br(AR_B, ARM_EXIT);

  // e f's table (never run): entries (from it), FR_ACC offsets
  aj_apply_tab = 0;
  for (i = 0; i < aj_len; i += n) {
    if (!(n = ivm_oplen(aj_code + i))) n = 1;
    if (aj_code[i] == 'e' || aj_code[i] == 'f' ||
        (aj_code[i] == 'y' && (aj_code[i + 1] == XY_APPLY || aj_code[i + 1] == XY_RCALL))) {
      aj_apply_tab = arm_at;
      break;
    }
  }
  if (aj_apply_tab) {
    for (v = 0; v < aj_ncall; v++)                 // (no code: the proxy)
      arm_em(aj_vec[v] < aj_len ? (unsigned)(aj_flab[aj_vec[v]] - aj_apply_tab) : 0);
    for (v = 0; v < aj_ncall; v++)
      arm_em((unsigned)(aj_blob[aj_bh->fp + v] + FR_ACC) * 8u);

    // the callee isn't known: every frame's params in mem[]
    for (v = 0; v < aj_ncall; v++)
      for (k = 0; k <= 8; k++)
        if (aj_blob[aj_bh->fp + v] + FR_ACC + k < 256)
          arm_noreg[aj_blob[aj_bh->fp + v] + FR_ACC + k] = 1;
  }



  // slot s: a number const is an immediate, else from mem[]
  #define K(s)    arm_k(s)
  #define LD(d, s) arm_load(d, s)
  // slot s as an operand: its register, else loaded into xd
  #define SRC(d, s) arm_src(d, s, K(s), aj_img[s])
  #define REG(s) (!K(s) && arm_reg[s])

  // return: ACC in x0, x30 back if saved, then up to the next
  // function is dead
  #define RETURN() do { \
    if (saves) arm_pop(); \
    arm_em(AR_RET); dead = 1; } while (0)

  // the shared tracking's view: this code, its labels, no consts (an
  // arm const may be an address: a slot, arm_k decides)
  lc_arm = 1;
  lc_code = aj_code; lc_len = aj_len; lc_main_bc = aj_main;
  lc_vec_bc = aj_vec; lc_ncall = (uchar)aj_ncall;
  lc_constidx = 255; lc_lbl = aj_lbl;
  lc_fbase = aj_blob + aj_bh->fp;         // r_live: e f's frames
  lc_arm_rules = arm_rules;
  acc_ax();

  aj_nn = 0xff; aj_nn_at = 0xffff;
  for (i = 0, saves = dead = 0; i < aj_len; aj_prev = i, i += n) {
    uchar op = aj_code[i], sb, sl = 0;   // sb sl: a \ op (signed), its slot
    n = ivm_oplen(aj_code + i);
    if (!n) n = 1;
    lc_op = op; lc_bc = i;

    // aj_nn: from the cbnz's target (no way in but it: dead before),
    // while only that slot's car / cdr and other slots' stores come
    if (is_label(i))
      aj_nn = i == aj_nn_at && dead && arm_jumps_to(i) == 1 ? aj_nn_s : 0xff;
    else if (aj_nn != 0xff && op != '@' && op != 'D' &&
             (op != 'S' || aj_code[i + 1] == aj_nn))
      aj_nn = 0xff;

    // a label: ACC in x0 (falling in: loaded here, before its address),
    // or lost if its first op doesn't read it. After dead code only
    // jumps come in: they loaded it
    if (is_label(i) && !aj_fn[i]) {
      if (acc_free_label(i)) acc_lost();
      else if (dead) acc_ax();
      else acc_label();
    }

    // a loop head, -Or: at a 16 byte boundary (nops, run once on the way
    // in; the jumps back skip them). The loop's speed then doesn't
    // depend on where it lands (fetch blocks). Plain arm: its loops wait
    // on memory (ldr / str), aligning them showed nothing
    if ((aj_tgt[i] & 2) && !dead && arm_nregs)
      while (arm_at & (ARM_LOOPALIGN - 1)) arm_em(AR_NOP);

    aj_lab[i] = aj_flab[i] = arm_at;

    // function entry: a leaf saves nothing. fp: its frame base. ACC:
    // the arg in x0 (the caller stored it to FR_ACC too; not main's).
    // Calls go to the push (aj_flab), jumps here (a loop at bc 0) after it
    if (aj_fn[i]) {
      aj_ent = i; aj_nrs = 0;
      saves = (uchar)(aj_fn[i] & 2); dead = 0;
      aj_rsa = saves ? arm_rarea(i) : 0;
      if (saves) arm_push();
      aj_lab[i] = arm_at;
      for (v = 0; v < aj_ncall; v++)
        if (aj_vec[v] == i) aj_fp = aj_blob[aj_bh->fp + v];
      lc_cur_frame = aj_fp;                 // r_live: its 1..8 ;
      if (i == aj_main) acc_ax(); else acc_ax_slot((uchar)(aj_fp + FR_ACC));
    }
    if (aj_tgt[i]) dead = 0;
    if (dead) continue;
    arm_curw = aj_fw[aj_ent] * aj_pw[aj_dep[i]];

    // zero jump: forward if ACC == 0 (ACC kept). ACC a pending const:
    // known now, 0 a b (the code after it dead), else nothing
    if (op >= 0x80 && op < 0xC0 && acc_at == ACC_PEND &&
        (acc_hk || arm_k(acc_s))) {
      v = ivm_jump(aj_code + i, i);
      if (arm_accv()) { acc_keep(); continue; }
      arm_to(v);
      arm_br(AR_B, aj_lab[v]);
      dead = 1;
      continue;
    }
    if (op >= 0x80 && op < 0xC0) {
      v = ivm_jump(aj_code + i, i);
      arm_to(v);
      r = arm_acc();
      arm_bc((AR_CBZ & ~31u) | r, aj_lab[v]);
      continue;
    }

    // inline string: _opprintstr resumes at the next word (ACC kept)
    if (op == '"') {
      arm_br(AR_BL, LIB("_opprintstr"));
      for (v = 1; v < n - 1; v++) arm_b(aj_code[i + v]);
      arm_b(0);
      while (arm_at & 3) arm_b(0);
      acc_keep();
      continue;
    }

    // call: ACC to the callee's FR_ACC (its last param). After: the
    // result in x0, any slot may have changed
    if (op >= 0xC0) {
      v = IVM_CALL_VEC(aj_code + i);
      acc_need();
      if (v < aj_ncall) {
        arm_st(0, (uchar)(aj_blob[aj_bh->fp + v] + FR_ACC));
        arm_br(AR_BL, aj_flab[aj_vec[v]]);
      }
      acc_ax();
      continue;
    }

    // slot operand
    w = (n > 1) ? aj_code[i + 1] : 0;

    // a write through a pointer, & of a variable in the code: any
    // (address taken) slot may change, x0 is no slot's copy then
    if (lc_alias && strchr("!,w)]mAVxy:", op) && acc_at == ACC_AX) acc_s = 0xff;

    // x 0 name: #TIMED, nothing here (ACC kept)
    if (op == 'x' && !w) continue;

    #ifdef IVM_LISP
    // @ vv in lisp code: car of a slot, nil: nil
    if (op == '@' && aj_lisp) {
      uchar a = aj_code[i + 3], b = aj_code[i + 7];

      // @w S a D w S b, w no nil (aj_nn), all three in registers: the
      // car and the cdr in one ldp xa, xb, [xw] (a case's (x:ys)).
      // ACC: b's, pending
      if (aj_nn == w && (!aj_safe || aj_typed) && i + 8 <= aj_len &&
          aj_code[i + 2] == 'S' && aj_code[i + 4] == 'D' &&
          aj_code[i + 5] == w && aj_code[i + 6] == 'S' &&
          !is_label((word)(i + 2)) && !is_label((word)(i + 4)) &&
          !is_label((word)(i + 6)) && a != w && b != w && a != b &&
          arm_reg[w] && arm_reg[a] && arm_reg[b]) {
        arm_score[w] += 2 * arm_curw;
        arm_score[a] += arm_curw; arm_score[b] += arm_curw;
        arm_em(0xA9400000u | (unsigned)arm_reg[b] << 10 |
               (unsigned)arm_reg[w] << 5 | arm_reg[a]);  // ldp xa, xb, [xw]
        acc_drop(); acc_ps(b);
        n += 6;
        continue;
      }
      acc_drop();
      LD(0, (uchar)w);
      arm_nn = aj_nn == w && (!aj_safe || aj_typed);
      arm_lisp_steps((const uchar *)"\0", 1);
      acc_ax();
      continue;
    }

    // closures: x 41 d / x 44 d: _opclomake (x0 the vector). y 42 n f:
    // _opcloin (a vector: nothing), the call, _opcloout. y 43 n d: the
    // same, _oprcin (a fresh one) and d's first vector. A tail one too:
    // the call, then out, then return
    if ((op == 'x' && (w == XY_CLOSURE || w == XY_CLOCOPY)) ||
        (op == 'y' && (w == XY_APPLY || w == XY_RCALL))) {
      word d;
      unsigned h, rel, nv;
      acc_need();
      if (op == 'x') {
        h = arm_hdr((word)aj_img[aj_code[i + 2]]);
        arm_movi(1, h);
        arm_movi(2, w == XY_CLOCOPY);
        arm_owners();
        arm_br(AR_BL, LIB("_opclomake"));
        acc_ax();
        continue;
      }
      nv = (unsigned)aj_img[aj_code[i + 2]];
      if (!aj_apply_tab || !aj_clorec) { aj_bad = 1; continue; }
      arm_em(AR_SUBSP | aj_clorec << 10);
      arm_em(AR_MOVX10SP);
      arm_owners();
      if (w == XY_APPLY) {
        LD(9, aj_code[i + 3]);
        rel = aj_apply_tab + 4 * aj_ncall - arm_at;
        arm_em((AR_ADR10 & ~31u) | 11 | (rel & 3) << 29 | ((rel >> 2) & 0x7FFFF) << 5);
        arm_br(AR_BL, LIB("_opcloin"));
      } else {
        d = (word)aj_img[aj_code[i + 3]];
        arm_movi(9, arm_hdr(d));
        arm_br(AR_BL, LIB("_oprcin"));
        arm_movi(9, d & 0xff);
      }
      arm_apply((uchar)(nv & 0x7f), aj_blob[aj_bh->fp + (nv >> 8)]);
      arm_em(AR_BLR11);
      arm_em(AR_MOVX10SP);
      arm_owners();
      arm_br(AR_BL, LIB("_opcloout"));
      arm_em(AR_ADDSP | aj_clorec << 10);
      acc_ax();
      if (nv & Y_TAIL) RETURN();
      continue;
    }

    // x 32 a / x 33 a: (nth a ACC) (nthcdr a ACC), a loop. x 34 ..:
    // the lib's (x0 the list, x1 = a; length: no a)
    if (op == 'x' && w >= XY_LISP) {
      acc_need();
      if (w != XY_LENGTH) LD(1, aj_code[i + 2]);
      if (w <= XY_NTHCDR) arm_nth(w == XY_NTH);
      else if (w <= XY_LAST) arm_br(AR_BL, LIB(arm_lib(op, (uchar)w)));
      else aj_bad = 1;
      acc_ax();
      continue;
    }
    #endif

    // \< vv \> vv: signed compares (the 64 bit word), as < > (unsigned):
    // a zero jump or G after: cmp, b.lt / b.gt; else cset lt / gt. \a:
    // abs, cmp #0, cneg lt. \-: neg. \} \/ \%: asrv, sdiv (by 0: ACC
    // kept, as / %), msub. No more than the unsigned ones cost
    // A BLOB_SIGNED image: . prints signed (_opputsnum: a - first, ACC
    // kept): one bl, as the unsigned one
    // * 2 then m: a word array's memset, n * 2 bytes (c.bnf: the 6502's
    // 2 byte words). arm's words are 8 bytes: n * 8 (else a quarter of
    // it set: for (i = 0; i < n; i++) w[i] = 0; test-rax-18)
    if (op == '*' && i + 2 < aj_len && aj_code[i + 2] == 'm' &&
        arm_k(aj_code[i + 1]) && arm_kv(aj_code[i + 1]) == 2) {
      acc_need();
      arm_em(0xD37DF000u);                              // lsl x0, x0, #3
      acc_ax();
      continue;
    }

    // * 2 then m: a word array's memset, n * 2 bytes (c.bnf: the 6502's
    // 2 byte words). arm's words are 8 bytes: n * 8 (else a quarter of
    // it set: for (i = 0; i < n; i++) w[i] = 0; test-rax-18)
    if (op == '*' && i + 2 < aj_len && aj_code[i + 2] == 'm' &&
        arm_k(aj_code[i + 1]) && arm_kv(aj_code[i + 1]) == 2) {
      acc_need();
      arm_em(0xD37DF000u);                              // lsl x0, x0, #3
      acc_ax();
      continue;
    }

    // << 1 then + an array's address (&a[i] on an int array: i * 2,
    // the 6502's words): arm's are 8 bytes, i * 8 (lsl #3). A pointer
    // in a var (&p[i]): not seen here (TODO)
    if (op == '{' && i + 3 < aj_len && aj_code[i + 2] == '+' &&
        arm_k(aj_code[i + 1]) && arm_kv(aj_code[i + 1]) == 1 &&
        aj_code[i + 3] >= aj_cidx && aj_rel[aj_code[i + 3]]) {
      acc_need();
      arm_em(0xD37DF000u);                              // lsl x0, x0, #3
      acc_ax();
      continue;
    }

    if (op == '.' && aj_signed) {
      acc_need();
      arm_br(AR_BL, LIB("_opputsnum"));
      acc_ax();
      continue;
    }

    // A BLOB_SIGNED image: its plain < > } / % as these (signed). The
    // tagged \x \d \m \]: signed only then, else lsr / udiv
    sb = 0;
    if (op == '\\') { sb = (uchar)w; sl = aj_code[i + 2]; }
    else if (aj_signed && op && strchr("<>}/%", op)) { sb = op; sl = (uchar)w; }
    if (sb) {
      // \} \/ \% \* (signed), \x \d \m \] (tagged): x0 = x0 op m
      if (strchr("}/%*xdm]", sb)) {
        uchar s = sl;
        unsigned m;
        acc_need();                                     // ACC in x0
        m = SRC(9, s);
        switch (sb) {
        case '}': arm_em(RM(AR_ASR & ~(31u << 16), m)); break;         // asrv x0, x0, m
        case ']': arm_em(RM((aj_signed ? AR_ASR : AR_LSR) & ~(31u << 16), m));
                  arm_em(0x927FF800u); break;                         // and x0, x0, #~1
        case 'x': arm_em(aj_signed ? 0x9341FC00u : 0xD341FC00u);      // asr / lsr x0, x0, #1
                  /* fall through */
        case '*': arm_em(RM(AR_MUL, m)); break;                       // mul x0, x0, m
        case '/': arm_em(0xB4000040u | m);                            // cbz m, +8
                  arm_em(0x9AC00C00u | m << 16); break;               // sdiv x0, x0, m
        case 'd': arm_em(0xB4000060u | m);                            // cbz m, +12
                  arm_em((aj_signed ? 0x9AC00C00u : 0x9AC00800u) | m << 16);   // s/udiv x0, x0, m
                  arm_em(0x8B000000u); break;                         // add x0, x0, x0
        default:  arm_em(((sb == 'm' && !aj_signed) ? 0x9AC0080Au : 0x9AC00C0Au) | m << 16);
                                                                      // % m: s/udiv x10, x0, m
                  arm_em(0x9B008140u | m << 16);                      // msub x0, x10, m, x0
        }
        acc_ax();
        continue;
      }
      if (sb == '.') {                                   // x 25's: X1 = ACC
        acc_need();
        arm_em(AR_MOVR | 0u << 16 | 1);                               // mov x1, x0
        arm_br(AR_BL, LIB("_opcsvprint"));
        acc_lost();
        continue;
      }
      if (sb == '-') {
        r = arm_acc();
        arm_em(0xCB0003E0u | r << 16);                        // neg x0, r
        acc_ax();
        continue;
      }
      if (sb == 'a') {
        r = arm_acc();
        arm_em(RN(AR_CMP0, r));
        arm_em(0xDA800400u | r << 16 | 10u << 12 | r << 5);   // csneg x0, r, r, ge
        acc_ax();
        continue;
      }
      if (sb == '<' || sb == '>') {
        uchar skip, brc, c = sb == '<' ? C_LT : C_GT, s = sl;
        word t = fuse_branch((word)(i + n), &skip, &brc);
        r = arm_acc();
        if (K(s) && aj_img[s] < 4096) arm_em(AR_CMPI | (unsigned)aj_img[s] << 10 | r << 5);
        else arm_em(RN(RM(AR_CMP, SRC(9, s)), r));
        if (t != 0xffff) {
          // BCS: it jumps if the compare is false (lt / ge, gt / le)
          arm_bc(AR_BC | (brc == BCC ? c : c ^ 1u), aj_lab[t]);
          n += skip;
          acc_lost();
          continue;
        }
        arm_em(0x9A9F07E0u | (unsigned)(c ^ 1u) << 12);         // cset x0, c
        acc_ax();
        continue;
      }
      aj_bad = 1;
      continue;
    }

    // x 1 a: the clock, ACC = the time in unit a, inline: the generic
    // timer's count, x10 .. x12 scratch. 64 bits: no 16 bit wrap here
    // (a difference is right either way)
    //   CLOCK_MS  count / (its frequency / 1000)
    //   CLOCK_US  count * 10^6 / frequency, as q * 10^6 + r * 10^6 / f
    //             (q r: count / f): no 64 bit overflow, no rounded f
    // x 2 a: a collection (the lib's _opgc), ACC = the live cells. A
    // program that doesn't cons has no GC: 0
    if (op == 'x' && w == XY_GC) {
      acc_drop();
      if (aj_cons) arm_br(AR_BL, LIB("_opgc"));
      else arm_movi(0, 0);
      acc_ax();
      continue;
    }

    if (op == 'x' && w == XY_CLOCK) {
      acc_drop();
      arm_em(0xD53BE040u);                  // mrs  x0, cntvct_el0
      arm_em(0xD53BE00Au);                  // mrs  x10, cntfrq_el0

      // us: q, r = count / f; q * 10^6 + r * 10^6 / f
      if (aj_code[i + 2] == CLOCK_US) {
        arm_em(0x9ACA080Bu);                // udiv x11, x0, x10
        arm_em(0x9B0A8160u);                // msub x0, x11, x10, x0
        arm_movi(12, 1000000);              // mov  x12, #1000000
        arm_em(0x9B0C7C00u);                // mul  x0, x0, x12
        arm_em(0x9ACA0800u);                // udiv x0, x0, x10
        arm_em(0x9B0C0160u);                // madd x0, x11, x12, x0
        acc_ax();
        continue;
      }

      // ms: count / (f / 1000)
      arm_movi(11, 1000);                   // mov  x11, #1000
      arm_em(0x9ACB094Au);                  // udiv x10, x10, x11
      arm_em(0x9ACA0800u);                  // udiv x0, x0, x10
      acc_ax();
      continue;
    }

    // x 3 a: ACC += mem[a] words (XY_PTR): 8 bytes a word here
    if (op == 'x' && w == XY_PTR) {
      uchar s = aj_code[i + 2];
      unsigned m;
      acc_need();
      m = SRC(9, s);
      arm_em(0x8B000C00u | m << 16);                    // add x0, x0, m, lsl #3
      acc_ax();
      continue;
    }

    // the rules (arm_rules) for the ops they have
    if ((op == 'x' || op == 'y') && (w < 16 || w >= 16 + IVM_NLIB)) { aj_bad = 1; continue; }
    // < = > then a zero jump or G (? between: each inverts), ACC dead on
    // both ways (fuse_branch, as the 6502's): cmp, b.cond. No 0 / 1
    if (op == '<' || op == '=' || op == '>') {
      uchar skip, brc, c = op == '<' ? C_LO : op == '=' ? C_EQ : C_HI;
      word t = fuse_branch((word)(i + n), &skip, &brc);
      if (t != 0xffff) {
        r = arm_acc();
        // = 0: cbz / cbnz (no cmp). hs.bnf's x `rem` p == 0
        if (op == '=' && K(w) && !aj_img[w]) {
          arm_bc((brc == BCC ? AR_CBZ : AR_CBNZ) | r, aj_lab[t]);
          n += skip;
          acc_lost();
          continue;
        }
        if (K(w) && aj_img[w] < 4096) arm_em(AR_CMPI | (unsigned)aj_img[w] << 10 | r << 5);
        else arm_em(RN(RM(AR_CMP, SRC(9, w)), r));
        // BCS: it jumps if the compare is false
        arm_bc(AR_BC | (brc == BCC ? c : c ^ 1u), aj_lab[t]);
        n += skip;
        acc_lost();
        continue;
      }
    }

    // ? then a zero jump (not a label), ACC read on neither way after:
    // it jumps when ACC wasn't 0: cbnz (no cmp, cset, cbz). hs.bnf's
    // case ([] first: S t ??G)
    if (op == '?') {
      word nb = (word)(i + n), x;
      if (nb < aj_len && (uchar)(aj_code[nb] - 0x80) < 64 && !is_label(nb) &&
          acc_unread((word)(nb + ivm_oplen(aj_code + nb))) &&
          (x = ivm_jump(aj_code + nb, nb)) < aj_len && acc_unread(x)) {
        r = arm_acc();
        arm_bc(AR_CBNZ | r, aj_lab[x]);
        // S vv just before: vv no nil at x (aj_nn, if only this jumps)
        if (i >= 2 && aj_code[i - 2] == 'S' && aj_prev == i - 2) {
          aj_nn_at = x; aj_nn_s = aj_code[i - 1];
        }
        n += ivm_oplen(aj_code + nb);
        acc_lost();
        continue;
      }
    }

    // & 2^k then a zero jump (not a label), ACC read on neither way
    // after: tbz, the bit tested (no and, no cbz)
    if (op == '&' && arm_kform((uchar)w, 'p')) {
      word nb = (word)(i + n), x;
      if (nb < aj_len && (uchar)(aj_code[nb] - 0x80) < 64 && !is_label(nb) &&
          acc_unread((word)(nb + ivm_oplen(aj_code + nb))) &&
          (x = ivm_jump(aj_code + nb, nb)) < aj_len && acc_unread(x)) {
        k = arm_log2(arm_kv((uchar)w));
        r = arm_acc();
        arm_em(0x36000000u | (k >> 5) << 31 | (k & 31) << 19 |
               (((aj_lab[x] - arm_at) >> 2) & 0x3FFF) << 5 | r);
        n += ivm_oplen(aj_code + nb);
        acc_lost();
        continue;
      }
    }

    // + - & | ^ * { }: slot 2 = the next op's operand ("op v; S d": the
    // fused rules); the S eaten: lc_rskip
    if (op >= 32 && strchr("+-&|^*{}", op)) {
      uchar sa[2];
      sa[0] = (uchar)w; sa[1] = i + 3 < aj_len ? aj_code[i + 3] : 0;
      lc_rskip = 0;
      if (jit_rule(op, sa)) { n += lc_rskip; continue; }
    }
    // ( [: slot 3 = the next op's operand ("( b i; S d": fused)
    if (op == '(' || op == '[') {
      uchar sa[3];
      sa[0] = (uchar)w; sa[1] = aj_code[i + 2];
      sa[2] = i + 4 < aj_len ? aj_code[i + 4] : 0;
      lc_rskip = 0;
      if (jit_rule(op, sa)) { n += lc_rskip; continue; }
    }
    if (op >= 32 && strchr(ARM_RULED, op) && jit_rule(op, aj_code + i + 1))
      continue;

    switch (op) {

    // return, quit: with ACC. Q: 0, ;: the frame's VAL
    case 'Q': arm_mov(0); acc_ax(); RETURN(); break;
    case ';': LD(0, aj_fp + FR_VAL); acc_ax(); RETURN(); break;
    case 'X': acc_need(); RETURN(); break;

    // q: exit with ACC from any depth (_start's own: B exit too)
    case 'q':
      acc_need();
      if (aj_cons && arm_gcsum) arm_br(AR_BL, LIB("_opgcsummary"));
      arm_br(AR_B, ARM_EXIT);
      acc_ax(); dead = 1;
      break;

    // loads: pending (no code until an op wants it). The other ops:
    // arm_rules (ARM_RULED)
    case 'L': acc_ps((uchar)w); break;

    // ` a: ACC = &mem[a] (never in a register: it has an address)
    case '`': arm_noreg[w] = 1; arm_em(AR_ADR | (unsigned)w * 8 << 10); acc_ax(); break;
    case '8': acc_ps((uchar)(aj_fp + FR_ACC)); break;
    case '1': case '2': case '3': case '4': case '5': case '6': case '7':
      acc_ps((uchar)(aj_fp + FR_ACC + (op - '0')));
      break;
    case '0': acc_pk(0); break;
    case '9': acc_pk(0xffff); break;

    // jumps
    case 'B':
      v = ivm_jump(aj_code + i, i);
      arm_to(v);
      acc_keep();
      arm_br(AR_B, aj_lab[v]); dead = 1;
      break;
    case '_':
      v = ivm_jump(aj_code + i, i);
      arm_to(v);
      acc_keep();
      arm_br(AR_B, aj_lab[v]); dead = 1;
      break;
    // e nn pv v: APPLY (ivm.c op_e), the function whose vector is in
    // mem[v]: x11 its entry, x12 its frame (FR_ACC) from the table. ACC
    // there, the earlier nn - 1 args from pv's frame, blr x11. f: the
    // same, a tail call: br x11 (it returns to our caller)
    case 'e': case 'f': {
      uchar nn = (uchar)w, pfp = aj_blob[aj_bh->fp + aj_code[i + 2]];
      if (!aj_apply_tab) { aj_bad = 1; break; }
      acc_need();
      LD(9, aj_code[i + 3]);
      arm_apply(nn, pfp);
      if (op == 'e') { arm_em(AR_BLR11); acc_ax(); break; }
      if (saves) arm_pop();
      arm_em(AR_BR11);
      dead = 1;
      break;
    }

    #ifdef IVM_LISP
    // c vv: ACC = cons(mem[vv], ACC): x1 car, x0 cdr; x20 the GC's
    // state. Inline or _opconsi (ARM_CONSW, above), -Co: the lib's
    // _opcons, -Cb: _opconsbump (a bump, no GC)
    case 'c':
      acc_need();
      LD(1, (uchar)w);
      if (arm_consi && !arm_consb && arm_curw < arm_consw) {
        arm_br(AR_BL, LIB("_opconsi"));   // cold: the same, a call
        acc_ax();
        break;
      }
      if (arm_consi && !arm_consb) {
        // hot: x27 the free cells of a mark word (a 1 bit free), x28
        // its cell 0. None: _opconsw makes this one, refills them
        arm_em(AR_CBNZ | 27u | 3u << 5);  // cbnz x27, 1f
        arm_br(AR_BL, LIB("_opconsw"));
        arm_em(AR_B | 8u);                // b 2f
        arm_em(0xDAC00369u);              // 1: rbit x9, x27
        arm_em(0xDAC01129u);              // clz x9, x9
        arm_em(0x8B091389u);              // add x9, x28, x9, lsl #4
        arm_em(0xD100076Au);              // sub x10, x27, #1
        arm_em(0x8A0A037Bu);              // and x27, x27, x10
        arm_em(0xA9000121u);              // stp x1, x0, [x9]
        arm_em(AR_MOVR | 9u << 16);       // mov x0, x9
        acc_ax();                         // 2:
        break;
      }
      arm_br(AR_BL, arm_consb ? LIB("_opconsbump") : LIB("_opcons"));
      acc_ax();
      break;

    // d: ACC = cdr(ACC)   D vv: ACC = cdr(mem[vv]). nil: nil
    case 'd': case 'D':
      if (op == 'd') acc_need();
      else {
        acc_drop(); LD(0, (uchar)w);
        arm_nn = aj_nn == w && (!aj_safe || aj_typed);
      }
      arm_lisp_steps((const uchar *)"\1", 1);
      acc_ax();
      break;

    // g oo: jump if ACC isn't a cons
    case 'g':
      v = ivm_jump(aj_code + i, i);
      arm_to(v);
      arm_em(RN(AR_AND3, arm_acc()));
      arm_em(AR_CMP93);
      arm_bc(AR_BC | C_NE, aj_lab[v]);
      break;

    // #: ACC & ~1
    case '#':
      acc_need();
      arm_em(AR_ANDN1);
      acc_ax();
      break;

    // : nn (: 7# vv), as ivm.c ivm_colon
    case ':': {
      uchar b = (uchar)w, m = b & 0xf, cdr[16], q = 0;

      // slot-set# vv: ACC kept where it is (a register too), mem[vv]'s
      // register as the base (as ')')
      if (b >> 4 == 7) {
        if (acc_at == ACC_PEND &&
            (acc_hk ? !acc_k : arm_k(acc_s) && !aj_img[acc_s])) {
          r = 31;                                      // a 0: xzr
          acc_keep();
        } else r = arm_acc();
        k = SRC(9, aj_code[i + 2]);
        arm_em(RN(AR_STRX09 & ~31u, k) | r | (unsigned)m << 10);
        break;
      }
      acc_need();
      if (b & 0x80) {                                  // C....R
        for (b = (uchar)(b << 1); b & 0x7f; b = (uchar)(b << 1))
          cdr[q++] = (uchar)(b >> 7);
        arm_lisp_steps(cdr, q);
      }
      else switch (b >> 4) {
      // SAFE: :15 is symbol-name (+5, the name), here +17 (8 byte
      // cells: ivm-image.c lays the symbols out, _opintern too). A
      // tagged number adds even: +5 is no number's
      case 1: if (aj_safe && m == 5) m = 17;
              arm_em(m ? AR_ADDI | (unsigned)m << 10 : AR_SUBI | 1u << 10); break;
      // shr#: BLOB_SIGNED (aj_signed): asr (a signed image's >> n)
      case 2: if (m) arm_em((aj_signed ? 0x9340FC00u : AR_LSRI) | (unsigned)m << 16); break;
      case 3: if (m) arm_em(AR_LSLI | (unsigned)((64 - m) & 63) << 16 |
                            (unsigned)(63 - m) << 10); break;
      case 4: case 5:                                  // nth# nthcdr#
        for (q = 0; q < m; q++) cdr[q] = 1;
        cdr[m] = 0;
        arm_lisp_steps(cdr, (uchar)(b >> 4 == 4 ? m + 1 : m));
        break;
      case 6: arm_em(AR_LDRX0 | (unsigned)m << 10); break;    // slot-get#
      }
      acc_ax();
      break;
    }
    #endif

    case 'G':
      v = ivm_jump(aj_code + i, i);
      arm_to(v);
      arm_em(RN(AR_CMP0, arm_acc()));
      arm_bc(AR_BC | C_GT, aj_lab[v]);
      break;

    // t a lim / u a lim / v a k: ACC = mem[a] (pending), the body or past it
    case 't': case 'u': case 'v':
      v = ivm_jump(aj_code + i, i);
      acc_ps((uchar)w);
      arm_to(v);
      r = arm_acc();
      k = aj_code[i + 2];
      if (op == 'v') arm_em(AR_CMPI | k << 10 | r << 5);
      else if (K(k) && aj_img[k] < 4096) arm_em(AR_CMPI | (unsigned)aj_img[k] << 10 | r << 5);
      else arm_em(RN(RM(AR_CMP, SRC(9, (uchar)k)), r));
      arm_bc(AR_BC | (op == 't' ? C_HI : op == 'u' ? C_HS : C_NE), aj_lab[v]);
      break;

    // n: ++ its loop's var (ACC = it), back to the body while in range
    case 'n': {
      word t = ivm_jump(aj_code + i, i);
      uchar a = aj_code[t + 1], lim = aj_code[t + 2];
      acc_write(a);
      if (REG(a)) {
        arm_score[a] += arm_curw;
        arm_em(AR_ADDI | 1u << 10 | (unsigned)arm_reg[a] << 5 | arm_reg[a]);
        acc_drop(); acc_ps(a);
      } else { LD(0, a); arm_em(AR_ADDI | 1u << 10); arm_st(0, a); acc_ax_slot(a); }
      arm_to((word)(t + 4));
      r = arm_acc();
      if (K(lim) && aj_img[lim] < 4096) arm_em(AR_CMPI | (unsigned)aj_img[lim] << 10 | r << 5);
      else arm_em(RN(RM(AR_CMP, SRC(9, lim)), r));
      arm_bc(AR_BC | (aj_code[t] == 'u' ? C_LO : C_LS), aj_lab[t + 4]);
      break;
    }

    // T nn f: tail call, a jump. R f nn fsz: R's save, R f|0x80: its
    // call (real recursion, a nested call), R f|0xC0: the same, f's
    // args in its frame already (the save was another function's)
    //
    // The args: the earlier ones from the proxy frame, ACC last,
    // into f's frame (as a call's own entry). Return addresses are
    // on sp, not in frames: T pops ours and jumps, f returns for us.
    //
    // R's save puts f's frame and the proxy's staged args (nn-1) into
    // the function's save area (arm_rarea: RKEEP's slots, packed);
    // its call takes them back after the bl, so the caller's params
    // and temps are back (ACC: the result). Saves nest: aj_rs, the
    // call takes the last one, its slots after the pending ones'
    case 'T': case 'R': {
      uchar f = op == 'R' ? aj_code[i + 1] & 0x3f : aj_code[i + 2];
      uchar nn = (uchar)w, fsz = 0, nfp, pfp, sfp, at = 0, nk = 0, rl[256];
      word from;
      if (f >= aj_ncall) { aj_bad = 1; break; }
      nfp = aj_blob[aj_bh->fp + f];
      pfp = aj_blob[aj_bh->fp + aj_bh->pvec];
      // R's slots: the frame's (fsz) then the proxy's staged args, a
      // register as itself
      #define RSLOT(v) ((v) < fsz ? (uchar)(sfp + (v)) : (uchar)(pfp + FR_ACC + 1 + (v) - fsz))
      sfp = nfp;
      if (op == 'R') {
        if (!(aj_code[i + 1] & 0x80)) {
          if (aj_nrs >= 16) { aj_bad = 1; break; }
          nn = aj_code[i + 2]; fsz = aj_code[i + 3];
          at = aj_nrs ? (uchar)(aj_rs[aj_nrs - 1][3] + arm_rkept(aj_rs[aj_nrs - 1][0], aj_rs[aj_nrs - 1][1])) : 0;
          aj_rs[aj_nrs][0] = fsz; aj_rs[aj_nrs][1] = nn; aj_rs[aj_nrs][2] = nfp;
          aj_rs[aj_nrs++][3] = at;
        } else {
          if (!aj_nrs) { aj_bad = 1; break; }
          fsz = aj_rs[--aj_nrs][0]; nn = aj_rs[aj_nrs][1]; sfp = aj_rs[aj_nrs][2];
          at = aj_rs[aj_nrs][3];
        }
        // self (f's frame ours): only the slots read after the call
        // (r_live, as the 6502's emit_rsave): the save and its call
        // make the same list, from just past the call
        from = aj_code[i + 1] & 0x80 ? (word)(i + 2)
                                     : r_call_end(aj_code + i + 1);
        for (v = 0; v < fsz + (nn > 1 ? nn - 1 : 0); v++)
          if (v >= fsz || (RKEEP(v) && (sfp != aj_fp ||
                                        r_live(from, RSLOT(v), pfp))))
            rl[nk++] = RSLOT(v);
      }
      #undef RSLOT
      if (op == 'R' && !(aj_code[i + 1] & 0x80)) {
        arm_rsave(rl, nk, at, 0);
        acc_keep();
        break;
      }
      acc_need();
      // the earlier args: from the proxy frame, a register straight
      // (R f|0xC0: in f's frame already)
      for (v = 0; !(op == 'R' && (aj_code[i + 1] & 0x40)) && v + 1 < nn; v++) {
        r = (uchar)(pfp + FR_ACC + 1 + v);
        arm_st(REG(r) ? (arm_score[r] += arm_curw, arm_reg[r]) : (arm_ld(9, r), 9),
               (uchar)(nfp + FR_ACC + 1 + v));
      }
      arm_st(0, (uchar)(nfp + FR_ACC));

      // T to itself, its function starting with a test (t u v) on the
      // last param (here in x0): a rotated loop. The test here, its
      // branch straight to where the test would go: one taken branch a
      // turn, no pop (the same call goes on)
      if (op == 'T' && aj_vec[f] == aj_ent && strchr("tuv", aj_code[aj_ent]) &&
          aj_code[aj_ent + 1] == nfp + FR_ACC) {
        word e = aj_ent, x = ivm_jump(aj_code + e, e);
        uchar lim = aj_code[e + 2], t = aj_code[e];
        if (t == 'v') arm_em(AR_CMPI | (unsigned)lim << 10);
        else if (K(lim) && aj_img[lim] < 4096)
          arm_em(AR_CMPI | (unsigned)aj_img[lim] << 10);
        else arm_em(RM(AR_CMP, SRC(9, lim)));
        arm_bc(AR_BC | (t == 't' ? C_HI : t == 'u' ? C_HS : C_NE), aj_lab[x]);
        arm_br(AR_B, aj_lab[e + 4]);
        dead = 1;
        break;
      }
      if (op == 'T') {
        if (saves) arm_pop();
        arm_br(AR_B, aj_flab[aj_vec[f]]);
        dead = 1;
        break;
      }
      arm_br(AR_BL, aj_flab[aj_vec[f]]);
      arm_rsave(rl, nk, at, 1);
      acc_ax();
      break;
    }

    // a ll ii: ACC = lo[i] | hi[i] << 8, a striped word (an array of
    // structs' field, a c[] in the .sym: its lo bytes at mem[ll], its hi
    // bytes at mem[ll + 1]): two [ ]s, the hi sign extended (16 bits,
    // as stored). b: the same, ] ]
    case 'a': case 'b': {
      uchar lo, hi, ix;
      if (op == 'a') acc_drop(); else r = arm_acc();
      lo = SRC(9, (uchar)w); hi = SRC(10, (uchar)(w + 1));
      ix = SRC(11, aj_code[i + 2]);
      if (op == 'a') {
        arm_em(0x38606800u | (unsigned)ix << 16 | lo << 5);          // ldrb w0, [lo, ix]
        arm_em(0x38A0680Cu | (unsigned)ix << 16 | hi << 5);          // ldrsb x12, [hi, ix]
        arm_em(0xAA0C2000u);                                          // orr x0, x0, x12, lsl #8
        acc_ax();
        break;
      }
      arm_em(0x38206800u | (unsigned)ix << 16 | lo << 5 | r);        // strb r, [lo, ix]
      arm_em(0xD348FC0Cu | (unsigned)r << 5);                         // lsr x12, r, #8
      arm_em(0x3820680Cu | (unsigned)ix << 16 | hi << 5);            // strb w12, [hi, ix]
      break;
    }

    case ' ': case 0x7f: acc_keep(); break;
    default:
      if (op < 32) { acc_ps(op); break; }
      if (!pass) printf("%%JIT arm: op '%c' ($%02X) @%u not done\n",
                        op >= 32 && op < 127 ? op : '?', op, (unsigned)i);
      aj_bad = 1;
      break;
    }
  }
  #undef K
  #undef LD
  #undef SRC
  #undef REG
  if (!dead) { acc_need(); RETURN(); }
  lc_arm = 0; lc_lbl = NULL;
  #undef RETURN
  #undef LIB
}

#endif // HOSTSIM

#endif
