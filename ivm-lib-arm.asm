// ivm-lib-arm.asm - ARM64 (AArch64) Linux ELF runtime library for JIT
//
// (<) 2026 Jonas S Karlsson / OrWin-ATMOS
//
// Equivalent of ivm-lib.asm but for -tarm (Linux aarch64 ELF).
//
// (<) No copyright claimed. Dedicated to the public domain (CC0 1.0).


// Use script:
//	
//   ./jit-arm hello
//	
// Assemble + link (on aarch64 or with a cross toolchain):
//
//   aarch64-linux-gnu-as -o ivm-lib-arm.o ivm-lib-arm.asm
//   aarch64-linux-gnu-ld -o ivm-lib-arm.bin ivm-lib-arm.o
//
// Or with clang:
//   clang -target aarch64-linux-gnu -nostdlib -static -o ivm-lib-arm.bin ivm-lib-arm.asm
//
// Calling convention (aligned with OS / AAPCS64, mapped from 6502 JIT):
//
//   X0  = ACC   (was AX on 6502: A=lo X=hi). Primary value register.
//   X19 = MEM   recommended base pointer for the IVM memory image
//               (callee-saved, survives svc and helper calls).
//
// Helpers:
//   _opputchar   : char in W0 (low byte of ACC). X0 preserved.
//   _opputc      : char in W9 (O N: a literal char). X0 preserved.
//   _opputs      : C string address in X0. Prints it. X0 preserved.
//   _opprintstr  : inline string after the BL. Prints until NUL, then
//                  resumes at the next 4-byte-aligned word after the
//                  string. X0 preserved. (6502 used the JSR return
//                  address the same way.)
//   _opputnum    : unsigned 64-bit decimal of X0. X0 preserved.
//   _opputsnum   : signed: a - first when < 0 (a BLOB_SIGNED image's .)
//
// An -o image takes the startup (_ivmlib_init .. _ivmlib_cut0), then
// only the units its code calls (and what they need), packed and their
// branches relocated (mklib arm, ivm-image.c). A unit starts at a named
// label (local ones too), it grows over the next one when it falls
// into it. So: no branches into another routine's 1: 2: labels, name
// the target (_ret0 _ret _retcmp). The cuts: an old .bin's fallback.
//
// For this plumbing step the "program" prints HW via putchar, then
// exercises opprintstr with an inline string, then exits.

	.arch armv8-a
	.global _start
	.global _ivmlib_init, _ivmlib_zpclr, _ivmlib_zpinit
	.global _ivmlib_start, _ivmlib_end, _ivmlib_exit, _ivmlib_entry
	.global _ivmlib_heap, _ivmlib_heapend
	.global _ivmlib_zpsrc, _ivmlib_zpdst, _ivmlib_zplen, _ivmlib_spzp
	.global _ivmlib_zpclen, _ivmlib_zpcn, _ivmlib_zpcdst, _ivmlib_zplo
	.global _ivmlib_load, _ivmlib_seg, _ivmlib_dst, _ivmlib_run
	.global _ivmlib_cut0, _ivmlib_cut1, _ivmlib_cut2, _ivmlib_cut3
	.global _ivmlib_cut4, _ivmlib_cut5, _ivmlib_cut6, _ivmlib_cut7
	.global _ivmlib_bssp, _ivmlib_bssr
	.global _ivmlib_args, _ivmlib_libv
	.global _opputchar, _opputc, _opgetchar, _opputs, _opprintstr
	.global _opputsnum
	.global _opmul, _opdiv, _opmod, _opputnum
	.global _opmalloc, _opfree, _opmemset, _opmemset_adr
	.global _opmove, _opstrlen, _opstrcmp, _opstrncmp, _opmemcmp
	.global _oplength, _opmember, _opassoc, _opequal
	.global _opintern, _opprin1, _opreadline
	.global _opclomake, _opcloin, _oprcin, _opcloout
	.global _opstrchr, _opmemchr, _opstrcpy, _opstrncpy, _opwrite
	.global _opcsvread, _opcsvprint, _opcsvopen

	.text
	.align 2

// =====================================================================
// Startup: nothing to do on arm. The JIT's own _start calls main and
// branches here with X0 = exit code, so an image's cut 0 is just exit.
//
// The 6502 startup chain (bss / zp clear, zp copy) has no arm job:
// - its labels stay, zero size, so the shared symbols resolve
// - they sit before exit, below cut 0 (a cut is "top >= cutN")
//
// Lib alone: entry is exit, X0 is 0 from the kernel, so exit 0.
// =====================================================================
_ivmlib_init:
_ivmlib_bssp:
_ivmlib_bssr:
_ivmlib_zpclr:
_ivmlib_zpclen:
_ivmlib_zpcn:
_ivmlib_zpcdst:
_ivmlib_zpinit:
_ivmlib_zplen:
_ivmlib_start:
_ivmlib_entry:
_start:
_ivmlib_exit:
	mov	x8, #93			// SYS_exit
	svc	#0

// ---- cut 0: an -o image ends here if it calls nothing ----
_ivmlib_cut0:

// ---- cut 1: ... no printing ----
_ivmlib_cut1:

// =====================================================================
// Character I/O
//
// _opputchar: character in W0 (low byte of ACC / X0).
// _opputc:    character in W9 (a literal: O N), ACC untouched.
//
// Both: X0 preserved (and we restore the other temps we use).
// Linux write(1, &byte, 1).
// =====================================================================

// TODO: This routine should call our _puts_loop (when buffered)

_opputc:
	stp	x0, x1, [sp, #-32]!
	stp	x2, x8, [sp, #16]

	strb	w9, [sp, #15]		// the literal char
	b	1f

_opputchar:
	stp	x0, x1, [sp, #-32]!
	stp	x2, x8, [sp, #16]

	strb	w0, [sp, #15]		// char from ACC

1:	mov	x0, #1			// fd = stdout
	add	x1, sp, #15		// buf
	mov	x2, #1			// count
	mov	x8, #64			// SYS_write
	svc	#0

	ldp	x2, x8, [sp, #16]
	ldp	x0, x1, [sp], #32	// X0 = ACC restored
	ret

// ---- cut 2 ----
_ivmlib_cut2:

// =====================================================================
// String output
//
// _opputs:      X0 = address of NUL-terminated string. X0 preserved.
// _opprintstr:  string bytes follow the BL that called us. Print until
//               NUL, then continue at the next 4-byte-aligned address
//               after the string. X0 (ACC) preserved.
//
// Both use a shared print loop; temps are x1/x2/x3/x8 only.
// =====================================================================

// Shared: print the C string at X1, one write. Returns with X1 past
// its NUL, X0 X2 X8 kept (X3 not used).
//
// TODO: still a syscall per string (and per putchar). A 4KB bss buffer,
//       flushed on exit, getchar, newline and full, would save more.
_puts_loop:
	stp	x0, x2, [sp, #-16]!
	str	x8, [sp, #-16]!
	mov	x2, x1
1:	ldrb	w0, [x2], #1		// to past its NUL
	cbnz	w0, 1b
	sub	x2, x2, x1
	sub	x2, x2, #1		// len
	mov	x0, #1			// fd = stdout
	mov	x8, #64			// SYS_write
	svc	#0
	add	x1, x1, x2
	add	x1, x1, #1		// past the NUL
	ldr	x8, [sp], #16
	ldp	x0, x2, [sp], #16
	ret

_opputs:
	stp	x30, xzr, [sp, #-16]!	// save LR
	mov	x1, x0
	bl	_puts_loop
	ldp	x30, xzr, [sp], #16
	ret				// X0 still the original pointer

// Inline string after the call site.
// LR (x30) points at the first string byte on entry.
_opprintstr:
	stp	x0, x30, [sp, #-16]!	// save ACC + return-into-string
	mov	x1, x30			// string starts at call return addr
	bl	_puts_loop
	// x1 now past NUL — align up to 4-byte word
	add	x1, x1, #3
	and	x1, x1, #~3
	ldp	x0, xzr, [sp], #16	// restore ACC; drop old LR
	br	x1			// continue after the string

// ---- cut 3 ----
_ivmlib_cut3:


// =====================================================================
// _opputnum: print X0 (ACC) as an unsigned 64-bit decimal number.
//            X0 preserved. No leading zeros (except for zero itself).
//
// Digits are generated least-significant first onto the stack, then
// reversed and written in one go. Temps: x1-x4, x8.
// =====================================================================
// _opputsnum: X0 signed (a BLOB_SIGNED image's .): < 0, a - and its
// negative, then _opputnum. X0 preserved
_opputsnum:
	tbz	x0, #63, _opputnum
	stp	x0, x30, [sp, #-16]!
	mov	x0, #'-'
	bl	_opputchar
	ldr	x0, [sp]
	neg	x0, x0
	bl	_opputnum
	ldp	x0, x30, [sp], #16
	ret

_opputnum:
	stp	x0, x1, [sp, #-32]!
	stp	x2, x3, [sp, #16]
	stp	x4, x8, [sp, #-16]!
	stp	x30, xzr, [sp, #-16]!

	mov	x1, x0			// working copy
	sub	sp, sp, #32		// digit buffer
	mov	x3, sp			// write cursor (fills upward)

	cbnz	x1, 1f
	mov	w4, #'0'
	strb	w4, [x3], #1
	b	3f

1:	mov	x4, #10
2:	udiv	x8, x1, x4		// quot = n / 10
	msub	x1, x8, x4, x1		// rem  = n - quot*10
	add	w1, w1, #'0'
	strb	w1, [x3], #1
	mov	x1, x8
	cbnz	x1, 2b

	// reverse [sp, x3)
	mov	x1, sp
	sub	x2, x3, #1
4:	cmp	x1, x2
	b.hs	3f
	ldrb	w4, [x1]
	ldrb	w8, [x2]
	strb	w8, [x1], #1
	strb	w4, [x2], #-1
	b	4b

3:	mov	x0, #1			// fd = stdout
	mov	x1, sp
	sub	x2, x3, x1		// len
	mov	x8, #64			// SYS_write
	svc	#0

	add	sp, sp, #32
	ldp	x30, xzr, [sp], #16
	ldp	x4, x8, [sp], #16
	ldp	x2, x3, [sp, #16]
	ldp	x0, x1, [sp], #32	// X0 = ACC restored
	ret


// ---- cut 4 ----
_ivmlib_cut4:

// heap (placeholders the C side may reference)
	.align 3
_ivmlib_heap:
	.quad	0
_ivmlib_heapend:
	.quad	0

// =====================================================================
// Memset: X10 = dst, W11 = byte, X0 = count (ACC, kept)
//
// 32 bytes a store (stp q0, q0: the byte in all 16 lanes of v0), then
// the rest (< 32) a byte at a time. No mops (SETP): not on these cores.
// =====================================================================
_opmemset:
_opmemset_adr:
	dup	v0.16b, w11
	subs	x12, x0, #32
	b.lo	3f

	// 32 B blocks
	.p2align 4
1:	stp	q0, q0, [x10], #32
	subs	x12, x12, #32
	b.hs	1b

	// the rest, bytes
3:	adds	x12, x12, #32
	b.eq	9f
2:	strb	w11, [x10], #1
	subs	x12, x12, #1
	b.ne	2b
9:	ret

// _opmalloc: X0 = size in bytes, X0 = zeroed block (0 if none)
//
// A bump in a chunk of ARM_HEAP_CHUNK bytes, aligned to its size
// (brk'd: fresh pages are zero, nothing is freed). X18 the next byte
// (execve starts it 0: no chunk; nothing else uses it): its chunk's end
// is where X18 rounds up to. A new chunk (whole ones for a big block):
// two syscalls.
//
// The size is x4: sizeof(word) from the compiler is still 2,
// and a word here is 8 (the parked pointer arithmetic).
	.equ	ARM_HEAP_CHUNK, 0x100000	// 1 MB: 20 bits (address space only)
_opmalloc:
	cbz	x0, 9f
	lsl	x9, x0, #2
	add	x9, x9, #7
	and	x9, x9, #~7
	tst	x18, #ARM_HEAP_CHUNK - 1	// none yet, or used up to its end
	b.eq	2f
	add	x10, x18, x9			// its end still in x18's chunk?
	sub	x11, x10, #1
	eor	x11, x11, x18
	tst	x11, #~(ARM_HEAP_CHUNK - 1)
	b.ne	2f
	mov	x0, x18
	mov	x18, x10
	ret
2:	mov	x8, #214			// SYS_brk: the break
	mov	x0, #0
	svc	#0
	orr	x10, x0, #ARM_HEAP_CHUNK - 1	// a chunk's start above it
	add	x10, x10, #1
	orr	x0, x9, #ARM_HEAP_CHUNK - 1	// whole chunks for x9 bytes
	add	x0, x0, x10
	add	x0, x0, #1
	mov	x11, x0
	svc	#0
	cmp	x0, x11				// short: out of memory
	mov	x0, #0
	b.lo	9f
	add	x18, x10, x9
	mov	x0, x10
9:	ret
_opfree:
	ret

// ---- cut 5: ... no getchar ----
_ivmlib_cut5:

// _opgetchar: X0 = a byte from stdin, -1 at EOF (or an error)
_opgetchar:
	sub	sp, sp, #16
	mov	x0, #0			// stdin
	mov	x1, sp
	mov	x2, #1
	mov	x8, #63			// SYS_read
	svc	#0
	cmp	x0, #1
	ldrb	w0, [sp]
	csinv	x0, x0, xzr, eq		// not 1 byte: -1
	add	sp, sp, #16
	ret

// _opreadline: X1 the buffer, X0 its size -> X0 the line's length
// (l.bnf SAFE). 0 terminated, no newline, at most X0 - 1 chars (0 or
// over 256: 255). Edits:
// - BS DEL: a char back
// - ^U: the line
// - ^C: an empty line
// - ^D (or the end) at the start: -1, the end
// The buffer, the most, the length: on the stack (getchar's svc)
_opreadline:
	stp	x29, x30, [sp, #-48]!
	sub	x2, x0, #1
	cmp	x2, #255
	b.ls	1f
	mov	x2, #255
1:	stp	x1, x2, [sp, #16]
	str	xzr, [sp, #32]
2:	bl	_opgetchar
	ldp	x1, x2, [sp, #16]
	ldr	x3, [sp, #32]
	cmn	x0, #1
	b.eq	7f
	cmp	x0, #4			// ^D
	b.eq	7f
	cmp	x0, #13
	b.eq	8f
	cmp	x0, #10
	b.eq	8f
	cmp	x0, #8
	b.eq	4f
	cmp	x0, #127
	b.eq	4f
	cmp	x0, #21			// ^U
	b.eq	5f
	cmp	x0, #3			// ^C
	b.eq	6f

	// a char, if there's room
	cmp	x3, x2
	b.hs	2b
	strb	w0, [x1, x3]
	add	x3, x3, #1
3:	str	x3, [sp, #32]
	b	2b

	// a char back, the line
4:	cbz	x3, 2b
	sub	x3, x3, #1
	b	3b
5:	mov	x3, #0
	b	3b

	// ^C: empty. The end: at the start -1
6:	mov	x3, #0
	b	8f
7:	cbnz	x3, 8f
	mov	x0, #-1
	ldp	x29, x30, [sp], #48
	ret

	// its 0, its length
8:	strb	wzr, [x1, x3]
	mov	x0, x3
	ldp	x29, x30, [sp], #48
	ret

// ---- cut 6: ... no string / memory routines ----
_ivmlib_cut6:

	.align 3
_ivmlib_args:				// 6502 only: here in X0 X1 X2

// The C ones, called as C: the args in X0 X1 X2, the result in X0.
// Pointers are real addresses, compares give -1 0 1. They use X0-X4.

// _opmove: memmove(X0 dst, X1 src, X2 n), X0 = dst. Overlap: the
// copy goes backwards when dst is above src
//
// 32 bytes a step (ldp / stp q0, q1), then the rest (< 32) bytes.
// A block is all loaded before it is stored: the store only reaches
// source bytes already read, either way.
_opmove:
	mov	x3, x0
	cmp	x0, x1
	b.hi	5f

	// forward: 32 B blocks
	subs	x2, x2, #32
	b.lo	2f
	.p2align 4
1:	ldp	q0, q1, [x1], #32
	stp	q0, q1, [x3], #32
	subs	x2, x2, #32
	b.hs	1b

	// the rest, bytes
2:	adds	x2, x2, #32
	b.eq	9f
3:	ldrb	w4, [x1], #1
	strb	w4, [x3], #1
	subs	x2, x2, #1
	b.ne	3b
9:	ret

	// backward (dst above src): from the end, 32 B blocks
5:	add	x1, x1, x2
	add	x3, x0, x2
	subs	x2, x2, #32
	b.lo	7f
	.p2align 4
6:	ldp	q0, q1, [x1, #-32]!
	stp	q0, q1, [x3, #-32]!
	subs	x2, x2, #32
	b.hs	6b

	// the rest, bytes
7:	adds	x2, x2, #32
	b.eq	9b
8:	ldrb	w4, [x1, #-1]!
	strb	w4, [x3, #-1]!
	subs	x2, x2, #1
	b.ne	8b
	ret

// _opstrlen: X0 = strlen(X0)
_opstrlen:
	mov	x1, x0
	.p2align 4
1:	ldrb	w2, [x1], #1
	cbnz	w2, 1b
	sub	x0, x1, x0
	sub	x0, x0, #1
	ret

// strcmp falls into strncmp, n: all
_opstrcmp:
	mov	x2, #-1
_opstrncmp:
1:	cbz	x2, _ret0
	ldrb	w3, [x0], #1
	ldrb	w4, [x1], #1
	sub	x2, x2, #1
	cmp	w3, w4
	b.ne	_retcmp
	cbnz	w3, 1b
	b	_ret0

_opmemcmp:
1:	cbz	x2, _ret0
	ldrb	w3, [x0], #1
	ldrb	w4, [x1], #1
	sub	x2, x2, #1
	cmp	w3, w4
	b.ne	_retcmp
	b	1b

// The shared returns: each its own unit (mklib), so a routine that
// ends in one doesn't take its neighbour into the image.
//
//   _ret0     X0 = 0
//   _ret      X0 as is
//   _retcmp   X0 = the compare's -1 / 1: the first byte that differs,
//             unsigned (the flags of its cmp)
_ret0:
	mov	x0, #0
_ret:
	ret

_retcmp:
	mov	x0, #1
	cneg	x0, x0, lo
	ret

// _opstrchr: X0 = where the byte X1 is in X0, or 0 (the NUL is found)
_opstrchr:
	and	w1, w1, #0xff
1:	ldrb	w3, [x0]
	cmp	w3, w1
	b.eq	_ret
	cbz	w3, _ret0
	add	x0, x0, #1
	b	1b

_opmemchr:
	and	w1, w1, #0xff
1:	cbz	x2, _ret0
	ldrb	w3, [x0]
	cmp	w3, w1
	b.eq	_ret
	add	x0, x0, #1
	sub	x2, x2, #1
	b	1b

// _opstrcpy: X0 = dst, the NUL copied too
_opstrcpy:
	mov	x3, x0
1:	ldrb	w4, [x1], #1
	strb	w4, [x3], #1
	cbnz	w4, 1b
	ret

// _opstrncpy: n bytes: after the NUL, more NULs (src stays on it)
_opstrncpy:
	mov	x3, x0
1:	cbz	x2, 2f
	ldrb	w4, [x1]
	strb	w4, [x3], #1
	sub	x2, x2, #1
	cbz	w4, 1b
	add	x1, x1, #1
	b	1b
2:	ret

// _opwrite: write(stdout, buf, n) (x 23: the fd faked): X0 = buf,
// X1 = n (ACC). X0 = the count written, as write
_opwrite:
	mov	x2, x1			// count
	mov	x1, x0			// buf
	mov	x0, #1			// fd = stdout
	mov	x8, #64			// SYS_write
	svc	#0
	ret

// =====================================================================
// _opcsvread: x 24 (ivm.c CSV_READ csv_read): the next field of a csv
// file. X0 = its name (the first call only: sql.bnf's x 24 'file'
// before the loop), "" or "-": stdin, NAME.gz: through gzip -dc.
// X0 = the field, a 64 bit word (not the C's 16 bit one):
//   n << 1   a number (digits, a - before them; spaces around ok)
//   odd      a string: its address, 0 terminated, valid for the line
//            ('...' "...": quotes off, a doubled quote one)
//   -3       EOL: the line's end (before its first field, too)
//   -1       EOF: no more lines (ivm.c's CSV_EOL CSV_EOF, full width)
//
// A field ends at , ; TAB or the line's end (LF CR). An empty line: an
// EOL more. The buffer: CSV_BUF bytes; a line at most CSV_LINE. Refill
// at a line's start when less than CSV_LINE is left: its rest moves to
// the start, read() fills the buffer.
//
// The state (and the buffer) is a brk'd block, its address in
// tpidr_el0: 0 at exec, nothing else uses it. The text is R+X: no
// variables there. Only X0-X4 X8-X12 (the JIT's rule for the lib).
// =====================================================================
	.equ	CSV_LINE, 0x10000		// a line's most: 64 KB
	.equ	CSV_BUF, 2 * CSV_LINE		// the buffer (refills at its half)
	.equ	CS_FD, 0			// the file
	.equ	CS_P, 8				// the next char
	.equ	CS_END, 16			// the data's end (a 0 there)
	.equ	CS_EOL, 24			// a line ended: refill, EOL
	.equ	CS_START, 25			// at a line's start
	.equ	CS_DONE, 26			// read() gave 0: no refill
	.equ	CS_BUFAT, 32			// the buffer (31: an odd string's
						// start may take it)
	.equ	CSV_MAP, (CS_BUFAT + CSV_BUF + 16 + 4095) & ~4095

// a field's end: c (a register) a delimiter
	.macro	CSVDELIM c, yes
	cbz	\c, \yes
	cmp	\c, #','
	b.eq	\yes
	cmp	\c, #';'
	b.eq	\yes
	cmp	\c, #'\t'
	b.eq	\yes
	cmp	\c, #'\n'
	b.eq	\yes
	cmp	\c, #'\r'
	b.eq	\yes
	.endm

// _opcsvopen: x 26 (ivm.c csv_open): open X0 (as _opcsvread's first
// call), the open one closed first (its fd: not stdin; its block kept):
// a query run again, or the next one, starts at line 1
_opcsvopen:
	mrs	x9, tpidr_el0
	cbz	x9, .Lcsv_open
	mov	x12, x0				// the name
	ldr	x0, [x9, #CS_FD]
	cbz	x0, .Lcsv_reopen
	mov	x8, #57				// SYS_close
	svc	#0
	b	.Lcsv_reopen

_opcsvread:
	mrs	x9, tpidr_el0
	cbz	x9, .Lcsv_open
	ldrb	w11, [x9, #CS_EOL]
	cbnz	w11, .Lcsv_line

	// skip spaces: x10 on c (w11)
	ldr	x10, [x9, #CS_P]
	sub	x10, x10, #1
1:	ldrb	w11, [x10, #1]!
	cmp	w11, #' '
	b.eq	1b

	// an empty line: a newline at its start
	ldrb	w12, [x9, #CS_START]
	strb	wzr, [x9, #CS_START]
	cbz	w12, 2f
	cmp	w11, #'\n'
	b.eq	.Lcsv_empty
	cmp	w11, #'\r'
	b.eq	.Lcsv_empty

	// -- a number: digits (then spaces), then a delimiter
2:	mov	x2, x10				// the field (a string after all)
	mov	w4, #0				// a - before it
	cmp	w11, #'-'
	b.ne	1f
	ldrb	w12, [x10, #1]
	sub	w12, w12, #'0'
	cmp	w12, #9
	b.hi	.Lcsv_str			// - and no digit: a string
	mov	w4, #1
	ldrb	w11, [x10, #1]!
1:	sub	w12, w11, #'0'
	cmp	w12, #9
	b.hi	.Lcsv_str
	mov	x0, #0
	mov	x3, #10
3:	madd	x0, x0, x3, x12
	ldrb	w11, [x10, #1]!
	sub	w12, w11, #'0'
	cmp	w12, #9
	b.ls	3b
4:	cmp	w11, #' '
	b.ne	5f
	ldrb	w11, [x10, #1]!
	b	4b
5:	CSVDELIM w11, 6f
	mov	x10, x2				// other chars: a string
	ldrb	w11, [x10]
	b	.Lcsv_str
6:	lsl	x0, x0, #1
	cbz	w4, .Lcsv_end
	neg	x0, x0

	// x10 on its delimiter w11: past it (not the data's end), its line's
	// end: EOL next
.Lcsv_end:
	cbz	w11, 7f
	add	x10, x10, #1
	cmp	w11, #'\n'
	b.eq	7f
	cmp	w11, #'\r'
	b.eq	7f
	str	x10, [x9, #CS_P]
	ret
7:	str	x10, [x9, #CS_P]
	mov	w12, #1
	strb	w12, [x9, #CS_EOL]
	ret

	// -- a string, in place: odd, so one down when even (x3 its start,
	// x4 the next byte written); w12 its quote
.Lcsv_str:
	mov	x3, x10
	tst	x3, #1
	b.ne	1f
	sub	x3, x3, #1
1:	mov	x4, x3
	mov	w12, #0
	cmp	w11, #'"'
	b.eq	2f
	cmp	w11, #'\''
	b.ne	3f
2:	mov	w12, w11
	ldrb	w11, [x10, #1]!
3:	cbnz	w12, 4f
	CSVDELIM w11, 9f
	b	8f
4:	cbz	w11, 9f				// quoted: its quote ends it
	cmp	w11, w12
	b.ne	8f
	ldrb	w11, [x10, #1]!
	cmp	w11, w12			// "": one "
	b.eq	8f
5:	cmp	w11, #' '			// after it: spaces
	b.ne	9f
	ldrb	w11, [x10, #1]!
	b	5b
8:	strb	w11, [x4], #1
	ldrb	w11, [x10, #1]!
	b	3b
9:	strb	wzr, [x4]			// (w11: the delimiter, kept)
	mov	x0, x3
	b	.Lcsv_end

	// an empty line: past its newline, an EOL (the next call: one more)
.Lcsv_empty:
	add	x10, x10, #1
	mov	x0, #-3
	b	7b

	// -- a line's start: refill when less than CSV_LINE is left. EOL,
	// EOF at the data's end
.Lcsv_line:
	strb	wzr, [x9, #CS_EOL]
	mov	w12, #1
	strb	w12, [x9, #CS_START]
	ldr	x10, [x9, #CS_P]
	ldr	x2, [x9, #CS_END]
	sub	x3, x2, x10			// left
	mov	x4, #CSV_LINE
	cmp	x3, x4
	b.hs	3f
	ldrb	w4, [x9, #CS_DONE]
	cbnz	w4, 3f

	// the rest to the buffer's start
	add	x4, x9, #CS_BUFAT
	str	x4, [x9, #CS_P]
	mov	x12, x4
1:	cbz	x3, 2f
	ldrb	w11, [x10], #1
	strb	w11, [x12], #1
	sub	x3, x3, #1
	b	1b

	// read() after it till the buffer is full (or 0: the end)
2:	add	x3, x4, #CSV_BUF
	sub	x2, x3, x12
	cbz	x2, 4f
	ldr	x0, [x9, #CS_FD]
	mov	x1, x12
	mov	x8, #63				// SYS_read
	svc	#0
	cmp	x0, #0
	b.le	5f
	add	x12, x12, x0
	b	2b
5:	mov	w11, #1
	strb	w11, [x9, #CS_DONE]
4:	strb	wzr, [x12]
	str	x12, [x9, #CS_END]

3:	ldr	x10, [x9, #CS_P]
	ldr	x2, [x9, #CS_END]
	mov	x0, #-3			// EOL
	cmp	x10, x2
	b.lo	6f
	mov	w12, #1				// EOF: stays (each call)
	strb	w12, [x9, #CS_EOL]
	mov	x0, #-1
6:	ret

	// -- the first call: the block (brk: zeros), the file open
.Lcsv_open:
	mov	x12, x0				// the name
	mov	x8, #214			// SYS_brk
	mov	x0, #0
	svc	#0
	add	x9, x0, #15
	and	x9, x9, #~15
	mov	x0, #(CSV_MAP & 0xffff)
	movk	x0, #(CSV_MAP >> 16), lsl #16
	add	x0, x0, x9
	mov	x10, x0
	svc	#0
	cmp	x0, x10
	b.lo	.Lcsv_fail0			// no memory: EOF
	msr	tpidr_el0, x9

	// x12 the name, x9 the block (a new one: 0s)
.Lcsv_reopen:
	str	xzr, [x9, #CS_FD]		// stdin, till opened
	strb	wzr, [x9, #CS_START]
	strb	wzr, [x9, #CS_DONE]
	mov	w11, #1
	strb	w11, [x9, #CS_EOL]		// its first call: a line's start
	add	x10, x9, #CS_BUFAT		// no data yet
	str	x10, [x9, #CS_P]
	str	x10, [x9, #CS_END]

	// "" "-": stdin (CS_FD 0 already)
	cbz	x12, .Lcsv_line
	ldrb	w11, [x12]
	cbz	w11, .Lcsv_line
	cmp	w11, #'-'
	b.ne	1f
	ldrb	w11, [x12, #1]
	cbz	w11, .Lcsv_line

	// its length: x2
1:	mov	x2, #0
2:	ldrb	w11, [x12, x2]
	add	x2, x2, #1
	cbnz	w11, 2b
	sub	x2, x2, #1
	cmp	x2, #3
	b.ls	.Lcsv_file
	add	x3, x12, x2
	ldurb	w11, [x3, #-3]
	cmp	w11, #'.'
	b.ne	.Lcsv_file
	ldurb	w11, [x3, #-2]
	cmp	w11, #'g'
	b.ne	.Lcsv_file
	ldurb	w11, [x3, #-1]
	cmp	w11, #'z'
	b.eq	.Lcsv_gz

.Lcsv_file:
	mov	x0, #-100			// AT_FDCWD
	mov	x1, x12
	mov	x2, #0				// O_RDONLY
	mov	x3, #0
	mov	x8, #56				// SYS_openat
	svc	#0
	tbnz	x0, #63, .Lcsv_fail
	str	x0, [x9, #CS_FD]
	b	.Lcsv_line

	// NAME.gz: a pipe from gzip -dc NAME (a child; its path: the first
	// one execve takes). The fds: in the buffer (not used yet)
.Lcsv_gz:
	add	x0, x9, #CS_BUFAT
	mov	x1, #0
	mov	x8, #59				// SYS_pipe2
	svc	#0
	tbnz	x0, #63, .Lcsv_fail
	mov	x0, #17				// SIGCHLD: as fork
	mov	x1, #0
	mov	x2, #0
	mov	x3, #0
	mov	x4, #0
	mov	x8, #220			// SYS_clone
	svc	#0
	tbnz	x0, #63, .Lcsv_fail
	cbz	x0, 1f

	// the parent: reads the pipe
	ldr	w0, [x9, #CS_BUFAT + 4]
	mov	x8, #57				// SYS_close: its write end
	svc	#0
	ldr	w0, [x9, #CS_BUFAT]
	str	x0, [x9, #CS_FD]
	b	.Lcsv_line

	// the child: stdout the pipe, then gzip
1:	ldr	w0, [x9, #CS_BUFAT + 4]
	mov	x1, #1
	mov	x2, #0
	mov	x8, #24				// SYS_dup3
	svc	#0
	ldr	w0, [x9, #CS_BUFAT]
	mov	x8, #57
	svc	#0
	ldr	w0, [x9, #CS_BUFAT + 4]
	mov	x8, #57
	svc	#0
	adr	x10, .Lcsv_gzip			// argv: gzip -dc NAME 0
	adr	x11, .Lcsv_dc
	stp	x10, x11, [x9, #CS_BUFAT + 16]
	stp	x12, xzr, [x9, #CS_BUFAT + 32]
	adr	x12, .Lcsv_paths
2:	ldrb	w11, [x12]
	cbz	w11, 4f				// none: exit 127
	mov	x0, x12
	add	x1, x9, #CS_BUFAT + 16
	mov	x2, #0
	mov	x8, #221			// SYS_execve
	svc	#0
3:	ldrb	w11, [x12], #1			// the next path
	cbnz	w11, 3b
	b	2b
4:	mov	x0, #127
	mov	x8, #93				// SYS_exit
	svc	#0

	// can't open: a message (stderr), then EOF
.Lcsv_fail:
	mov	x0, #2
	adr	x1, .Lcsv_msg
	mov	x2, #21
	mov	x8, #64				// SYS_write
	svc	#0
	mov	x2, #0				// its name
1:	ldrb	w11, [x12, x2]
	add	x2, x2, #1
	cbnz	w11, 1b
	sub	x2, x2, #1
	mov	x1, x12
	mov	x0, #2
	svc	#0
	mov	x0, #2
	adr	x1, .Lcsv_nl
	mov	x2, #1
	svc	#0
	mov	w11, #1
	strb	w11, [x9, #CS_DONE]
	b	.Lcsv_line
.Lcsv_fail0:
	mov	x0, #-1
	ret

.Lcsv_msg:
	.ascii	"csv_read: can't open "
.Lcsv_nl:
	.ascii	"\n"
.Lcsv_gzip:
	.asciz	"gzip"
.Lcsv_dc:
	.asciz	"-dc"
.Lcsv_paths:
	.asciz	"/data/data/com.termux/files/usr/bin/gzip"
	.asciz	"/usr/bin/gzip"
	.asciz	"/bin/gzip"
	.byte	0
	.align	2

// _opcsvprint: print a csv value (X1 = ACC, X0 the unused slot's value)
//
//   even: a number, its value >> 1, signed (a -, then _opputnum)
//   odd:  a string's address (_opputs)
//
// Each is a tail call: they return to our caller.
_opcsvprint:
	mov	x0, x1
	tbnz	w0, #0, _opputs
	asr	x0, x0, #1
	tbz	x0, #63, _opputnum
	stp	x0, x30, [sp, #-16]!		// negative: a - first
	mov	x0, #'-'
	bl	_opputchar			// (its x1: not kept, see TODO.md)
	ldp	x0, x30, [sp], #16
	neg	x0, x0
	b	_opputnum

// ---- cut 7 ----
_ivmlib_cut7:

// mul/div/mod dummies (will be real later)
_opmul:
	ret
_opdiv:
	ret
_opmod:
	ret

// =====================================================================
// The lisp lib, x 34 .. x 37 (ivm.c XY_LISP, as ivm-lisp.asm): X0 = ACC
// (the list / b), X1 = the argument. X0 = the result. X2 X3 lost.
// Each routine its own unit (mklib): an image packs only those it calls.
// nil is 0, t 1, a cons ends in %11: car [x], cdr [x, #8]. No load
// from nil (0 isn't mapped): every cell tested first
// =====================================================================

// _oplength: X0 = the list -> X0 = its conses (a non-cons: the end)
_oplength:
	mov	x1, x0
	mov	x0, #0
1:	and	x2, x1, #3
	cmp	x2, #3
	b.ne	2f
	ldr	x1, [x1, #8]
	add	x0, x0, #1
	b	1b
2:	ret

// _opmember: X0 = the list, X1 = the item -> X0 = the tail at it, nil
_opmember:
1:	and	x2, x0, #3
	cmp	x2, #3
	b.ne	9f
	ldr	x2, [x0]
	cmp	x2, x1
	b.eq	8f
	ldr	x0, [x0, #8]
	b	1b
9:	mov	x0, #0
8:	ret

// _opassoc: X0 = the alist, X1 = the key -> X0 = the pair, nil. An
// element not a cons: skipped
_opassoc:
1:	and	x2, x0, #3
	cmp	x2, #3
	b.ne	9f
	ldr	x3, [x0]
	and	x2, x3, #3
	cmp	x2, #3
	b.ne	2f
	ldr	x2, [x3]
	cmp	x2, x1
	b.eq	8f
2:	ldr	x0, [x0, #8]
	b	1b
8:	mov	x0, x3
	ret
9:	mov	x0, #0
	ret

// _opequal: X0 = b, X1 = a -> X0 = t (1) if the same tree, else nil.
// The cars by recursion (16 bytes of stack a level), the cdrs a loop
_opequal:
	stp	x29, x30, [sp, #-16]!
1:	cmp	x0, x1
	b.eq	8f
	and	x2, x0, x1
	and	x2, x2, #3
	cmp	x2, #3
	b.ne	9f
	stp	x0, x1, [sp, #-16]!
	ldr	x0, [x0]
	ldr	x1, [x1]
	bl	_opequal
	mov	x2, x0
	ldp	x0, x1, [sp], #16
	cbz	x2, 9f
	ldr	x0, [x0, #8]
	ldr	x1, [x1, #8]
	b	1b
8:	mov	x0, #1
	ldp	x29, x30, [sp], #16
	ret
9:	mov	x0, #0
	ldp	x29, x30, [sp], #16
	ret


// _opintern: X0 the name (a string), X1 the anchor -> X0 the symbol
// (x0-x4 x8-x12 only: -Or's slots are in the others)
// named so, a new one if none (right after the anchor), nil: no memory.
//
// A symbol here: car +0, cdr +8 (8 bytes each, as a cons), len +16 (0
// .. 127), its name +17, 0 terminated; its address xxx01. The image
// (ivm-image.c) lays the static ones out so, linked: the anchor's cdr
// the first (its len 128)
_opintern:
	stp	x29, x30, [sp, #-32]!
	stp	x0, x1, [sp, #16]
	// n: the name's length
	mov	x2, x0
1:	ldrb	w3, [x2], #1
	cbnz	w3, 1b
	sub	x2, x2, x0
	sub	x2, x2, #1

	// each symbol after the anchor: the same len, the same name?
	ldr	x4, [x1, #8]
2:	cbz	x4, 5f
	ldrb	w3, [x4, #16]
	cmp	x3, x2
	b.ne	4f
	add	x10, x4, #17
	mov	x11, x0
3:	ldrb	w8, [x10], #1
	ldrb	w9, [x11], #1
	cmp	w8, w9
	b.ne	4f
	cbnz	w8, 3b
	mov	x0, x4
	b	9f
4:	ldr	x4, [x4, #8]
	b	2b

	// new: n + 32 bytes (_opmalloc's x4: its words), at 1 mod 8
5:	cmp	x2, #127
	b.hi	8f
	mov	x12, x2
	add	x0, x2, #35
	lsr	x0, x0, #2
	bl	_opmalloc
	cbz	x0, 9f
	add	x0, x0, #1
	strb	w12, [x0, #16]
	ldp	x11, x1, [sp, #16]
	add	x10, x0, #17
6:	ldrb	w8, [x11], #1
	strb	w8, [x10], #1
	cbnz	w8, 6b
	ldr	x3, [x1, #8]
	str	x3, [x0, #8]
	str	x0, [x1, #8]
9:	ldp	x29, x30, [sp], #32
	ret
8:	mov	x0, #0
	b	9b

// _opprin1: X0 a tagged value (l.bnf SAFE), printed. X0 kept
// - a number (bit 0 clear): X0 >> 1, signed (l.bnf is #signed: -3)
// - t (1): t
// - a symbol (xx01): its name at +17 (_opintern)
// - a list: (a b c), (a . b): a cell kept on the stack, a car by
//   recursion
_opprin1:
	stp	x29, x30, [sp, #-32]!
	str	x0, [sp, #16]
	bl	_opprin1v
	ldr	x0, [sp, #16]
	ldp	x29, x30, [sp], #32
	ret

// one value, X0 (lost)
_opprin1v:
	stp	x29, x30, [sp, #-32]!
	tbnz	x0, #0, 1f
	asr	x0, x0, #1
	bl	_opputsnum
	b	9f
1:	cmp	x0, #1
	b.ne	2f
	mov	w0, #'t'
	bl	_opputchar
	b	9f
2:	and	x1, x0, #3
	cmp	x1, #1
	b.ne	3f
	add	x0, x0, #17
	bl	_opputs
	b	9f

	// a list: ( then each car, a space between
3:	str	x0, [sp, #16]
	mov	w0, #'('
4:	bl	_opputchar
	ldr	x0, [sp, #16]
	ldr	x0, [x0]
	bl	_opprin1v
	ldr	x0, [sp, #16]
	ldr	x0, [x0, #8]
	and	x1, x0, #3
	cmp	x1, #3
	b.ne	5f
	str	x0, [sp, #16]
	mov	w0, #' '
	b	4b

	// nil: ), else " . x)"
5:	cbz	x0, 6f
	str	x0, [sp, #16]
	mov	w0, #' '
	bl	_opputchar
	mov	w0, #'.'
	bl	_opputchar
	mov	w0, #' '
	bl	_opputchar
	ldr	x0, [sp, #16]
	bl	_opprin1v
6:	mov	w0, #')'
	bl	_opputchar
9:	ldp	x29, x30, [sp], #32
	ret


// =====================================================================
// Closures (ivm.c XY_CLOSURE): a closure is two words (heap, above 255:
// a vector is less): its vector, its block. A block: hdr (the region:
// base | size << 8, slots of mem[] X19), then its copy of the region.
// X13: the owners, a word per base: the block the region holds now (0:
// none, a fresh one). A call's record: on sp (the JIT's): the owner
// before, hdr, the callee's frame (0: a fresh call), the region's copy
// (size), the callee's frame's (to the region's end). X0 kept.
// =====================================================================

// CLOCPY src, dst, n: n words, 4 at a time (ldp stp q: as _opmove),
// then 1. X1 Q0 Q1 lost, src dst n moved
	.macro	CLOCPY src, dst, n
1001:	cmp	\n, #4
	b.lo	1002f
	ldp	q0, q1, [\src], #32
	stp	q0, q1, [\dst], #32
	sub	\n, \n, #4
	b	1001b
1002:	cbz	\n, 1003f
	ldr	x1, [\src], #8
	str	x1, [\dst], #8
	sub	\n, \n, #1
	b	1002b
1003:
	.endm

// _opclomake: X0 = the vector, X1 = hdr, X2 = 1: its own block (a copy
// of the region now), X4 the owners -> X0 = the closure (0: none)
_opclomake:
	stp	x29, x30, [sp, #-48]!
	stp	x0, x1, [sp, #16]
	and	x9, x1, #0xff
	add	x12, x4, x9, lsl #3
	str	x12, [sp, #40]
	ldr	x0, [x12]
	cbnz	x2, 1f
	cbnz	x0, 3f
1:	str	x2, [sp, #32]
	ubfx	x0, x1, #8, #8			// size + 1 words (malloc: x4)
	add	x0, x0, #1
	lsl	x0, x0, #1
	bl	_opmalloc
	cbz	x0, 9f
	ldp	x9, x1, [sp, #16]
	str	x1, [x0]
	ldr	x2, [sp, #32]
	cbnz	x2, 2f
	ldr	x12, [sp, #40]			// the region's owner now
	str	x0, [x12]
	b	3f
2:	and	x9, x1, #0xff			// a copy: the region now
	add	x10, x19, x9, lsl #3
	ubfx	x11, x1, #8, #8
	add	x12, x0, #8
4:	CLOCPY	x10, x12, x11
3:	str	x0, [sp, #32]			// the block
	mov	x0, #4				// the closure: 2 words
	bl	_opmalloc
	cbz	x0, 9f
	ldr	x9, [sp, #16]
	ldr	x10, [sp, #32]
	stp	x9, x10, [x0]
9:	ldp	x29, x30, [sp], #48
	ret

// _opcloin: X9 = a closure, X10 = the record, X11 = the apply table's
// FR_ACC offsets (x8 each, by vector), X4 the owners -> X9 = its
// vector: the region saved (to its owner, or the record), its block in.
// A vector (0..255): nothing (the record's hdr 0)
_opcloin:
	cmp	x9, #255
	b.hi	8f
	str	xzr, [x10, #8]
	ret
8:
	stp	x13, x14, [sp, #-48]!		// the JIT's registers (-Or)
	stp	x15, x16, [sp, #16]
	str	x17, [sp, #32]
	mov	x13, x4
	ldr	x14, [x9, #8]			// the block
	ldr	x9, [x9]			// the vector
	ldr	x15, [x14]			// hdr
	str	x15, [x10, #8]
	and	x16, x15, #0xff			// base
	ubfx	x17, x15, #8, #8		// size
	add	x12, x19, x16, lsl #3		// the region
	add	x13, x13, x16, lsl #3		// its owner
	ldr	x15, [x13]
	str	x15, [x10]
	add	x8, x10, #32			// none: the record's copy
	cbz	x15, 1f
	add	x8, x15, #8
1:	mov	x2, x12
	mov	x3, x17
2:	CLOCPY	x2, x8, x3
3:	add	x2, x14, #8			// the block in
	mov	x8, x12
	mov	x3, x17
4:	CLOCPY	x2, x8, x3
5:	str	x14, [x13]
	ldrsw	x15, [x11, x9, lsl #2]		// the callee's frame: kept
	lsr	x15, x15, #3
	sub	x15, x15, #3			// FR_ACC
	str	x15, [x10, #16]
	add	x2, x19, x15, lsl #3
	add	x8, x10, #32
	add	x8, x8, x17, lsl #3
	add	x3, x16, x17
	sub	x3, x3, x15
6:	CLOCPY	x2, x8, x3
7:	ldp	x15, x16, [sp, #16]
	ldr	x17, [sp, #32]
	ldp	x13, x14, [sp], #48
	ret

// _oprcin: X9 = hdr, X10 = the record, X4 the owners: a fresh one of
// the region (saved as _opcloin does)
_oprcin:
	stp	x13, x14, [sp, #-48]!		// the JIT's registers (-Or)
	stp	x15, x16, [sp, #16]
	str	x17, [sp, #32]
	mov	x13, x4
	str	x9, [x10, #8]
	str	xzr, [x10, #16]
	and	x16, x9, #0xff
	ubfx	x17, x9, #8, #8
	add	x12, x19, x16, lsl #3
	add	x13, x13, x16, lsl #3
	ldr	x15, [x13]
	str	x15, [x10]
	str	xzr, [x13]
	add	x8, x10, #32
	cbz	x15, 1f
	add	x8, x15, #8
1:	CLOCPY	x12, x8, x17
2:	ldp	x15, x16, [sp, #16]
	ldr	x17, [sp, #32]
	ldp	x13, x14, [sp], #48
	ret

// _opcloout: X10 = the record, X4 the owners: the region to its owner
// (the callee's frame in it as before), the one before back
_opcloout:
	stp	x13, x14, [sp, #-48]!		// the JIT's registers (-Or)
	stp	x15, x16, [sp, #16]
	str	x17, [sp, #32]
	mov	x13, x4
	ldr	x15, [x10, #8]
	cbz	x15, 6f				// a vector's: nothing
	and	x16, x15, #0xff
	ubfx	x17, x15, #8, #8
	add	x12, x19, x16, lsl #3
	add	x13, x13, x16, lsl #3
	ldr	x14, [x13]
	cbz	x14, 3f
	add	x8, x14, #8			// the region to its owner
	mov	x2, x12
	mov	x3, x17
1:	CLOCPY	x2, x8, x3
2:	ldr	x15, [x10, #16]			// the callee's frame, as before
	cbz	x15, 3f
	sub	x3, x15, x16
	add	x8, x14, #8
	add	x8, x8, x3, lsl #3
	add	x2, x10, #32
	add	x2, x2, x17, lsl #3
	add	x3, x16, x17
	sub	x3, x3, x15
4:	CLOCPY	x2, x8, x3
3:	ldr	x15, [x10]			// the owner before
	str	x15, [x13]
	add	x2, x10, #32
	cbz	x15, 5f
	add	x2, x15, #8
5:	CLOCPY	x2, x12, x17
6:	ldp	x15, x16, [sp, #16]
	ldr	x17, [sp, #32]
	ldp	x13, x14, [sp], #48
	ret

// =====================================================================
// Data the 6502 library exports (stubs so symbols resolve)
// =====================================================================
	.align 3
_ivmlib_seg:
	.space	32			// 4 x (src,len)
_ivmlib_dst:
	.quad	0
_ivmlib_spzp:
	.byte	0
	.align 3
_ivmlib_zplo:
	.byte	0
_ivmlib_zpsrc:
	.quad	0
_ivmlib_zpdst:
	.quad	0
_ivmlib_libv:
	.quad	_opstrcmp, _opstrncmp, _opmemcmp, _opstrchr, _opmemchr
	.quad	_opstrcpy, _opstrncpy, _opwrite

_ivmlib_load:
	ret
_ivmlib_run:
	ret

// =====================================================================
_ivmlib_end:
	// end of the library image

// =====================================================================
// EXAMPLE - not part of any cut (it's past _ivmlib_end).
//
// Note: .asm isn't preprocessed, so #ifdef doesn't hide it. Was in
// cut 0 before: every image carried it.
//
// The old hard-coded Hello / 4711 / exit 42 demo.
// =====================================================================
_example_start:
	mov	w0, #'H'
	bl	_opputchar
	mov	w0, #'W'
	bl	_opputchar
	mov	w0, #'\n'
	bl	_opputchar

	bl	_opprintstr
	.asciz	"Hello World!\n"
	.align	2

	mov	x0, #4711
	bl	_opputnum
	mov	w0, #'\n'
	bl	_opputchar

	mov	x0, #42
	mov	x8, #93
	svc	#0
