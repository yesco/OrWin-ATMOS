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
	.global _opputsnum, _opflush, _opexit
	.global _opmul, _opdiv, _opmod, _opputnum
	.global _opmalloc, _opfree, _opmemset, _opmemset_adr
	.global _opmove, _opstrlen, _opstrcmp, _opstrncmp, _opmemcmp
	.global _oplength, _opmember, _opassoc, _opequal
	.global _opgcinit, _opcons, _opgc, _opgcsummary, _opconsbump
	.global _opconsw, _opconsi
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
//
// Exit doesn't flush: an image that buffers its output exits through
// _opexit (the JIT picks it), the rest don't carry the buffer.
// =====================================================================

// The output buffer: OUT_N bytes at ARM_OUTBUF, its count, mode and a
// termios after them. The RW segment's bss reaches it (ivm-image.c's
// arm_elf: up to ARM_OUTBUF + ARM_OUTSZ, untouched pages cost
// nothing), so ARM_OUTBUF ARM_OUTSZ must match ivm-jit.c's.
//
// Flushed:
// - when full
// - at exit (_opexit)
// - before getchar and before _opwrite
// - on a newline, when line buffered
//
// The mode (as stdio's: setlinebuf), set at the first flush:
// - OUT_ASK    not known yet (bss: 0)
// - OUT_LINES  stdout is a terminal (ioctl TCGETS ok): each line out
// - else       a pipe, a file (the ioctl's -errno | 1: odd, < 0):
//              only when full, maximal speed
// A later "line buffer this fd" stores OUT_LINES there itself.
//
// OUT_N: MKLIB_DEFINES="OUT_N=N" ./mklib arm
// (N + 16 + TERMIOS <= ARM_OUTSZ)
	.equ	ARM_OUTBUF, 0x18000000
	.equ	ARM_OUTSZ, 0x1000
.ifndef OUT_N
	.equ	OUT_N, 256
.endif
	.equ	OUT_CNT, (OUT_N + 7) & ~7
	.equ	OUT_MODE, OUT_CNT + 8
	.equ	OUT_TIO, OUT_MODE + 8
	.equ	OUT_ASK, 0
	.equ	OUT_LINES, 1
	.equ	SYS_IOCTL, 29
	.equ	TCGETS, 0x5401
	.equ	TERMIOS, 36			// the kernel's struct termios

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
// Both: all registers kept (the flags not).
// Into the output buffer (_opflush: full, a terminal's newline).
// =====================================================================

_opputc:
	stp	x0, x30, [sp, #-16]!
	mov	w0, w9			// the literal char
	bl	_opputchar
	ldp	x0, x30, [sp], #16
	ret

_opputchar:
	stp	x9, x10, [sp, #-16]!

	// the byte at the count, one more
	mov	x9, #ARM_OUTBUF
	ldr	x10, [x9, #OUT_CNT]
	strb	w0, [x9, x10]
	add	x10, x10, #1
	str	x10, [x9, #OUT_CNT]

	// full: out
	cmp	x10, #OUT_N
	b.hs	2f

	// a newline, the mode OUT_ASK or OUT_LINES (unsigned <= 1): out
	cmp	w0, #'\n'
	b.ne	1f
	ldr	x10, [x9, #OUT_MODE]
	cmp	x10, #OUT_LINES
	b.ls	2f
1:	ldp	x9, x10, [sp], #16
	ret
2:	ldp	x9, x10, [sp], #16
	b	_opflush

// _opflush: the buffer to stdout, one write, then empty. All kept.
_opflush:
	stp	x0, x1, [sp, #-32]!
	stp	x2, x8, [sp, #16]
	mov	x1, #ARM_OUTBUF

	// the mode, the first time: stdout a terminal? ioctl(1, TCGETS,
	// the termios past the buffer), | 1: OUT_LINES, else full
	ldr	x2, [x1, #OUT_MODE]
	cbnz	x2, 1f
	mov	x0, #1			// fd = stdout
	add	x2, x1, #OUT_TIO
	mov	x1, #TCGETS
	mov	x8, #SYS_IOCTL
	svc	#0
	orr	x0, x0, #OUT_LINES
	mov	x1, #ARM_OUTBUF
	str	x0, [x1, #OUT_MODE]

	// the count; none: no write
1:	ldr	x2, [x1, #OUT_CNT]
	cbz	x2, 2f

	// write(1, buf, count), empty
	str	xzr, [x1, #OUT_CNT]
	mov	x0, #1			// fd = stdout
	mov	x8, #64			// SYS_write
	svc	#0

2:	ldp	x2, x8, [sp, #16]
	ldp	x0, x1, [sp], #32
	ret

// _opexit: exit X0, the buffer out first. The JIT's exit when the
// image has _opflush (arm_exit)
_opexit:
	bl	_opflush
	b	_ivmlib_exit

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

// Shared: print the C string at X1, into the buffer. Returns with X1
// past its NUL, the others kept
_puts_loop:
	stp	x0, x30, [sp, #-16]!
1:	ldrb	w0, [x1], #1
	cbz	w0, 2f
	bl	_opputchar
	b	1b
2:	ldp	x0, x30, [sp], #16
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
// put from the last one back. Temps: x1-x4, x8.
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

	// the digits, from the last one down to sp
3:	ldrb	w0, [x3, #-1]!
	bl	_opputchar
	cmp	sp, x3
	b.lo	3b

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

// _opgetchar: X0 = a byte from stdin, -1 at EOF (or an error).
// The output first (a prompt)
_opgetchar:
	str	x30, [sp, #-16]!
	bl	_opflush
	ldr	x30, [sp], #16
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
// X1 = n (ACC). X0 = the count written, as write. The buffer first
_opwrite:
	str	x30, [sp, #-16]!
	bl	_opflush
	ldr	x30, [sp], #16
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

	// can't open: a message (stderr, after our output), then EOF
.Lcsv_fail:
	str	x30, [sp, #-16]!
	bl	_opflush
	ldr	x30, [sp], #16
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
// .. 63, SYM_MAXLEN: as the 6502's, bits 7, 6 clear; 64+: nil), its
// name +17, 0 terminated; its address xxx01. The image
// (ivm-image.c) lays the static ones out so, linked: the anchor's cdr
// the first (its len 128)
	.equ	SYM_MAXLEN, 63		// a name's length, 0..63
_opintern:
	stp	x29, x30, [sp, #-32]!
	stp	x0, x1, [sp, #16]
	// the GC's anchor (x20 0: no GC), its chain: roots
	//   C: (ivm.c x 38) gc_anchor = anchor;
	// (GS_ANCHOR is defined below: an offset register, clang takes no
	// forward symbol as a load's offset)
	cbz	x20, 1f
	mov	x9, #GS_ANCHOR
	str	x1, [x20, x9]
1:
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
5:	cmp	x2, #SYM_MAXLEN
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
//
// ivm.c clo_make: the block clo_block (gc_obj, GC_K_CLO: _gcobj), the
// closure ivm_cons(vec, b) (_opcons; b in flight: its cdr, a root)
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
	ubfx	x0, x1, #8, #8			// size + 1 words: hdr, the region
	add	x0, x0, #1
	mov	x1, #GC_K_CLO
	bl	_gcobj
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
	// the closure: (vector . block), a cons (x1 car, x0 cdr)
	//   C: return ivm_cons(vec, b);
3:	ldr	x1, [sp, #16]
	bl	_opcons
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
// Cons pages and their GC: ivm-gc.c's, in arm64 asm.
//
// ivm-gc.c (the host VM's) is the reference, ivm-lib.asm the 6502's:
// the same routines, its names in the comments (gc_take, mark_word,
// gc_rescan, gc_unmark, gc_roots), its C lines above each part. Only
// the constants differ (the profile). GC-DESIGN.md: the design.
//
// A page: 4096 bytes, 4096 aligned. 252 cells of 16 bytes (car, cdr:
// 8 each) at +$33 + 16k, k = 0..251: a cell's address ends in %11, car
// [p], cdr [p, #8] (the JIT's inline car / cdr, unchanged)
//   +0         the next page (0: none)
//   +8         spare
//   +16..+47   mark bits, 4 words: cell k in word k / 64, bit k % 64
//   +48..+50   spare
// A free cell: its mark bit 0. No free list, no sweep: cons walks the
// bits (GC-DESIGN.md "No sweep").
//
// The pages: one mmap'd region (GC_REGION, reserved, not committed),
// its first page the GC's state (x20 points at it), the cons pages
// after it, bumping up; the objects from its top (below their start
// bitmap) down. "A cons page" is its range alone: [the first page, the
// top), "an object" the objects' range and its start bit, as the
// host's (pages and objects never mix). malloc's brk chunks are
// elsewhere.
//
// x20: the state, for the whole program. The JIT's _start calls
// _opgcinit when the program conses or makes closures; nothing else
// touches x20.
//
// Conservative, not moving: any word that hits a cell of a cons page,
// or an object's start, keeps it. Conses and objects (closure blocks,
// GC_K_CLO), as the 6502's; a closure is a cons (vector . block).
// malloc's blocks (symbols, csv's) are never freed.
//
// The roots (ivm-gc.c gc_roots, the 6502's gcroots), every byte offset:
// - the registers: pushed by _gccollect, then a part of the stack
// - the stack: sp .. its top at _start (R's saves, closure records)
// - the RW segment: mem[], the data (the atoms), bss, the owners
// - intern's anchor chain: each symbol's value (not malloc's chunks)
//
// The budget (ivm-gc.c GC_BUDGET, the host's; the 6502 has none): arm's
// memory has no natural end. GC_START pages; used up, a collection,
// then it grows GC_GROW times when the program made fewer than GC_K
// conses for each word the mark looked at.
//
// A collection prints "[GCus27o3/120c+1/3@42]": its us (the 6502's ms:
// an arm one is well under 1 ms), the objects live /
// all, the cons cells live against the last
// collection's (+1 more, -3 fewer) / live, the pages (252 cells each),
// as ivm-gc.c's and the 6502's (ptest cuts it out).
//
// GC_STRESS=N (MKLIB_DEFINES="GC_STRESS=N" ./mklib arm): a collection
// every Nth cons. A root the GC misses shows as wrong output, fast.
// =====================================================================

	.equ	GC_PAGE, 4096			// bytes a page
	.equ	GC_NCELL, 252			// cells a page
	.equ	GC_CELL0, 0x33			// cell 0: past the header, ends in %11
	.equ	GC_CELLSH, 4			// a cell's 16 bytes: k << 4
	.equ	GC_NEXT, 0			// the page header: the next page
	.equ	GC_BITS, 16			//   its mark words
	.equ	GC_NWORD, 4			//   how many
	.equ	GC_LASTW, GC_BITS + 8 * (GC_NWORD - 1)
	.equ	GC_PHANTOM, 0xF000000000000000	// the last word's cells 252 - 255
						//   (none): always marked, cons's
						//   cursor needs no end test
	.equ	GC_REAL, 0x0FFFFFFFFFFFFFFF	// the last word's real cells
	.equ	GC_REGION, 0x10000000		// 256 MB of address space: the
						//   state, 65535 pages
	.equ	GC_MAXPAGE, GC_REGION / GC_PAGE - 1
	// mmap's hint: below 4 GB (32-bit values some day, GC-DESIGN.md),
	// far above brk. brk starts at ARM_DATA's end plus a random 0 - 1 GB
	// (arm64's brk randomization): at 1 GB (0x40000000) the region
	// was in brk's way 1 run in 4, malloc failed (a closure 0, a jump
	// to nowhere). At 3 GB: brk has ~2 GB to grow
	.equ	GC_HINT, 0xC0000000
	.equ	GC_START, 1			// the budget: pages to start with
	.equ	GC_K, 4				//   conses a word of the mark's work
	.equ	GC_GROW, 2			//   it grows so many times
	.equ	GC_OFLOOR, 16384		// the objects bumped between two
	.equ	GC_OROOM, 1			//   collections: 2^GC_OROOM x the
						//   live ones' bytes, at least the
						//   floor
	.equ	GC_DEPTH, 1000			// the mark's recursion (16 B a
						//   level), deeper: gc_rescan

	// the state, at x20 (the region's first page)
	.equ	GS_CUR, 0			// the page cons takes from (0: past
						//   the last)
	.equ	GS_K, 8				//   its cursor: the next cell k
	.equ	GS_FIRST, 16			// the first page (0: none)
	.equ	GS_LAST, 24			// the last page
	.equ	GS_TOP, 32			// the next new page's address
	.equ	GS_END, 40			// the region's end
	.equ	GS_NPAGE, 48			// pages made
	.equ	GS_BUDGET, 56			// pages it may make (0: any)
	.equ	GS_NALLOC, 64			// conses since the last collection
	.equ	GS_NWORK, 72			// words the last mark looked at
	.equ	GS_LIVE, 80			// cells the last mark marked
	.equ	GS_SP, 88			// the stack's top (_start's sp)
	.equ	GS_RW, 96			// the RW segment's bytes (from x19)
	.equ	GS_ANCHOR, 104			// intern's anchor (0: none)
	.equ	GS_STRESS, 112			// GC_STRESS: conses since the last
	.equ	GS_PLIVE, 120			// the last collection's live cells
	.equ	GS_OHEAD, 128			// the newest object (0: none)
	.equ	GS_OFREE, 136			// the free ones' list
	.equ	GS_OBOT, 144			// the objects' bottom (they bump down)
	.equ	GS_OEND, 152			// their top: the start bitmap's address
	.equ	GS_OLIVE, 160			// objects the last sweep kept
	.equ	GS_ONUM, 168			//   all of them
	.equ	GS_NCOLL, 176			// the run's: collections (-G)
	.equ	GS_TGC, 184			//   their ticks (cntvct)
	.equ	GS_TMAX, 192			//   the longest one's
	.equ	GS_NCONS, 200			//   conses, till the last one
	.equ	GS_T0, 208			//   the clock at _opgcinit
	.equ	GS_BUMP, 216			// -Cb: the next cell (0: none yet)
	.equ	GS_INL, 224			// the JIT's x27 x28 are the cons's
	.equ	GS_NREFILL, 232			// _opconsw's calls (-G)
	.equ	GS_OBUMP, 240			// the objects' bytes bumped since the
						//   last collection
	.equ	GS_OLIM, 248			//   their limit (_gcsweep sets it)

	// Objects: ivm-gc.c's (gc_obj). A base 16 aligned, p = base + 13
	// (ends in %01, as the reference's p = base + 5), the body at p:
	//   p-13  link: the next older object (0: none), all are chained
	//   p-5   len: body words (2 bytes: a block can be 256)
	//   p-3   hi byte of p XOR GC_MAGIC (the check byte)
	//   p-1   type: bit 7 mark, bits 6..4 = 110, bits 3..0 the kind
	// In the region, bumping down from its top (the bitmap's start),
	// the pages up from its bottom: never mixed, "an object" is the
	// range and its bit in the start bitmap (a bit per 16 bytes).
	.equ	GC_OHDR, 13			// base .. p
	.equ	GC_O_LINK, 13			// p - 13: link (8 bytes)
	.equ	GC_O_LEN, 5			// p - 5:  len (2)
	.equ	GC_O_XOR, 3			// p - 3:  the check byte
	.equ	GC_O_TYPE, 1			// p - 1:  the type
	.equ	GC_OALIGN, 16			// a base's alignment, the bitmap's unit
	.equ	GC_OMARK, 0x80
	.equ	GC_OT_BITS, 0x60		// an object (not an atom's len)
	.equ	GC_OKIND, 0x0F
	.equ	GC_K_FREE, 0			// free: body[0] the next free one
	.equ	GC_K_VEC, 1			// words, scanned
	.equ	GC_K_RAW, 2			// bytes, not scanned
	.equ	GC_K_CLO, 3			// a closure's block, scanned
	.equ	GC_MAGIC, 0x47 ^ 0x43		// 'G' ^ 'C'
	.equ	GC_OBITS, GC_REGION / GC_OALIGN / 8	// the bitmap's bytes (2 MB)

	// Linux
	.equ	SYS_MMAP, 222
	.equ	SYS_BRK, 214
	.equ	SYS_EXIT, 93
	.equ	MMAP_RW, 3			// PROT_READ | PROT_WRITE
	.equ	BUMP_REGION, 0x100000000	// -Cb: 4 GB of address space
	.equ	MMAP_ANON, 0x4022		// MAP_PRIVATE | MAP_ANONYMOUS |
						//   MAP_NORESERVE


// _opgcinit: an empty heap, x20 its state. The JIT's _start calls it
// first (a program that conses), before it loads the registers: so x5
// (mmap's offset) is free here.
//   X0  the RW segment's bytes (mem[], data, bss, owners: from x19)
//
// No region (mmap failed): exit 255, as out of memory.
//
// ivm-gc.c gc_init. Its sp: the stack's top for the roots (main and
// all below it).
_opgcinit:
	mov	x9, sp
	mov	x10, x0

	// the region: zeroed, reserved (NORESERVE: a page costs when used)
	//   C: gc_first = gc_last = gc_cur = 0; gc_ck = 0; (all 0: mmap's)
	mov	x0, #GC_HINT
	mov	x1, #GC_REGION
	mov	x2, #MMAP_RW
	mov	x3, #MMAP_ANON
	mov	x4, #-1
	mov	x5, #0
	mov	x8, #SYS_MMAP
	svc	#0
	cmn	x0, #4095			// -errno: -4095 .. -1
	b.hs	_gcoom
	mov	x20, x0

	// the roots' ranges: the stack's top, the RW segment
	str	x9, [x20, #GS_SP]
	str	x10, [x20, #GS_RW]

	// the run's clock from here (the -G summary)
	mrs	x9, cntvct_el0
	str	x9, [x20, #GS_T0]

	// the pages from the second one, the budget
	//   C: gc_budget = GC_START;
	add	x9, x20, #GC_PAGE
	str	x9, [x20, #GS_TOP]
	mov	x9, #GC_REGION
	add	x9, x20, x9
	str	x9, [x20, #GS_END]
	mov	x9, #GC_START
	str	x9, [x20, #GS_BUDGET]

	// the objects: from the start bitmap (the region's last 2 MB) down
	//   C: gc_obj_lo = GC_TOP (the host's: up; here down, to the pages)
	ldr	x9, [x20, #GS_END]
	mov	x10, #GC_OBITS
	sub	x9, x9, x10
	str	x9, [x20, #GS_OEND]
	str	x9, [x20, #GS_OBOT]

	// the objects' bump limit: the floor (nothing live yet)
	mov	x9, #GC_OFLOOR
	str	x9, [x20, #GS_OLIM]
	ret


// _opcons: a new cell (car . cdr) -> X0 = its address, ends in %11.
//   X1  car
//   X0  cdr
//
// Returns:
//   X0  the cell: car at +0, cdr at +8
//   no memory: exit 255
//
// ivm-gc.c gc_cons: a cell from gc_take (_gctake); none: a collection,
// the budget grown, gc_take again; still none: one page over the
// budget; none: out of memory. x0-x4 x8-x12 only (-Or's slots: the
// others).
_opcons:
	// GC_STRESS: a collection every Nth cons, the cursor at the first
	// page again. A root the GC misses: its live cells handed out at
	// once, wrong output (GC-DESIGN.md "GC_STRESS: testing the GC")
.ifdef GC_STRESS
	ldr	x9, [x20, #GS_STRESS]
	add	x9, x9, #1
	cmp	x9, #GC_STRESS
	csel	x9, xzr, x9, hs
	str	x9, [x20, #GS_STRESS]
	b.lo	1f
	stp	x29, x30, [sp, #-32]!
	stp	x1, x0, [sp, #16]		// in flight: roots on the stack
	bl	_gccollect
	ldp	x1, x0, [sp, #16]
	ldp	x29, x30, [sp], #32
1:
.endif

	// a free cell (a leaf: its return in x2)
	//   C: word cell = gc_take();
	mov	x2, x30
	bl	_gctake
	mov	x30, x2
	cbz	x12, _consmore

	// the cell: car, cdr
	//   C: gc_nalloc++; gsetw(cell, a); gsetw(cell + 2, d);
_consput:
	stp	x1, x0, [x12]
	mov	x0, x12
	ldr	x9, [x20, #GS_NALLOC]
	add	x9, x9, #1
	str	x9, [x20, #GS_NALLOC]
	ret

	// none: a collection (car, cdr on the stack: roots)
	//   C: if (!cell) { gc_collect(a, d);
_consmore:
	stp	x29, x30, [sp, #-32]!
	stp	x1, x0, [sp, #16]
	bl	_gccollect

	// the budget grows when the program made too few conses for what
	// the collection cost (not past the region's pages)
	//   C: if (gc_budget && gc_nalloc < GC_K * gc_nwork &&
	//   C:     gc_budget <= GC_MAXPAGE / GC_GROW) gc_budget *= GC_GROW;
	//   C: gc_nalloc = 0;
	ldr	x9, [x20, #GS_BUDGET]
	cbz	x9, 2f
	ldr	x10, [x20, #GS_NALLOC]
	ldr	x11, [x20, #GS_NWORK]
	mov	x12, #GC_K
	mul	x11, x11, x12
	cmp	x10, x11
	b.hs	2f
	mov	x12, #GC_MAXPAGE / GC_GROW
	cmp	x9, x12
	b.hi	2f
	mov	x12, #GC_GROW
	mul	x9, x9, x12
	str	x9, [x20, #GS_BUDGET]

	// the run's conses (the -G summary), then the count from 0
	//   C: gc_ncons += gc_nalloc; gc_nalloc = 0;
2:	ldr	x9, [x20, #GS_NALLOC]
	ldr	x10, [x20, #GS_NCONS]
	add	x10, x10, x9
	str	x10, [x20, #GS_NCONS]
	str	xzr, [x20, #GS_NALLOC]

	//   C: cell = gc_take();
	bl	_gctake
	cbnz	x12, 3f

	// still none, all live: one page over the budget (budget 0: any),
	// the budget then what there is. None: out of memory
	//   C: if (!cell && gc_budget) { gc_budget = 0; cell = gc_take();
	//   C:   gc_budget = gc_npage; }
	ldr	x9, [x20, #GS_BUDGET]
	cbz	x9, _gcoom
	str	xzr, [x20, #GS_BUDGET]
	bl	_gctake
	ldr	x9, [x20, #GS_NPAGE]
	str	x9, [x20, #GS_BUDGET]
	cbz	x12, _gcoom

3:	ldp	x1, x0, [sp, #16]
	ldp	x29, x30, [sp], #32
	b	_consput

// _opconsi: a new cell (car . cdr) -> X0: from x27 x28 (_opconsw's),
// none: _opconsw. The JIT's cons where it isn't hot (jit-arm
// ARM_CONSW: the inline one's same 8 instructions, a call). x0 x9 x10
// x27 only, but _opconsw's.
//   X1  car
//   X0  cdr
//
// ivm-gc.c gc_cons's GC_TAKEB part (gc_fm: a mark byte, here a word)
//   C: if (gc_fm) { k = the lowest; gc_fm &= gc_fm - 1;
//   C:   cell = gc_fb + 4 * k; } else cell = gc_take();
_opconsi:
	cbz	x27, _opconsw
	rbit	x9, x27
	clz	x9, x9
	add	x9, x28, x9, lsl #GC_CELLSH
	sub	x10, x27, #1
	and	x27, x27, x10
	stp	x1, x0, [x9]
	mov	x0, x9
	ret

// _opconsw: a new cell (car . cdr) -> X0, as _opcons, then x27 x28
// the rest of its mark word: the JIT's cons (inline, _opconsi) takes
// them.
//   X1  car
//   X0  cdr
//
// Returns:
//   X0   the cell
//   X27  the word's free cells past it (a 1 bit free; 0: none)
//   X28  the word's cell 0 (k & ~63)
//
// ivm-gc.c gc_take's GC_TAKEB part (a mark byte there, a word here).
// The cursor (GS_K) past the word: _gctake and x27 never meet. Its
// cells counted taken (gc_nalloc) now; a collection takes back the
// ones still in x27 (_gccollect: they're unmarked, free again) and
// zeroes x27 x28 (GS_INL). GC_STRESS: x27 none, every cons _opcons's
// (its stress count)
_opconsw:
	ldr	x9, [x20, #GS_NREFILL]		// the refills (-G)
	add	x9, x9, #1
	str	x9, [x20, #GS_NREFILL]
	stp	x29, x30, [sp, #-16]!
	bl	_opcons
	ldp	x29, x30, [sp], #16
.ifdef GC_STRESS
	mov	x27, #0
	ret
.endif

	// the cell's word: its free bits past the cell (k = GS_K)
	//   C: gc_fm = ~m & (0xFE << (j & 7)); gc_fb = GC_CELL(pg, j & ~7);
	//   C: gc_ck = (j | 7) + 1;
	//   free = ~marks[k / 64] & (-1 << k % 64)
	ldr	x9, [x20, #GS_CUR]
	ldr	x10, [x20, #GS_K]
	lsr	x11, x10, #6
	cmp	x11, #GC_NWORD
	b.hs	1f
	add	x11, x9, x11, lsl #3
	ldr	x11, [x11, #GC_BITS]
	mov	x27, #-1
	lsl	x27, x27, x10
	bic	x27, x27, x11
	and	x11, x10, #~63
	add	x28, x9, x11, lsl #GC_CELLSH
	add	x28, x28, #GC_CELL0

	// the cursor past the word, the count
	orr	x10, x10, #63
	add	x10, x10, #1
	str	x10, [x20, #GS_K]
	fmov	d31, x27
	cnt	v31.8b, v31.8b
	addv	b31, v31.8b
	fmov	w11, s31
	ldr	x9, [x20, #GS_NALLOC]
	add	x9, x9, x11
	str	x9, [x20, #GS_NALLOC]
	ret

	// the page used up: none
1:	mov	x27, #0
	ret

// _opconsbump: a new cell (car . cdr) -> X0, ends in %11: a bump, no
// GC (jit-arm -Cb: what the cons path costs; nothing is freed).
//   X1  car
//   X0  cdr
//
// Its own region, made by the first cons (BUMP_REGION reserved: a
// page costs when used), not the GC's: the GC never sees these cells,
// so a program that makes closures (GC objects) can't use it. x0-x4
// x8-x12 only, as _opcons (x5, an -Or slot, saved around the mmap).
_opconsbump:
	// the cell, the next one 16 bytes on
	//   C: cell = bump; bump += 16; gsetw(cell, a); gsetw(cell + 2, d);
	ldr	x12, [x20, #GS_BUMP]
	cbz	x12, 2f
1:	stp	x1, x0, [x12]
	mov	x0, x12
	add	x12, x12, #16
	str	x12, [x20, #GS_BUMP]
	ret

	// the first one: the region (none: out of memory), its first cell
	// a cons's (16 aligned + 3: ends in %11)
2:	stp	x29, x30, [sp, #-48]!
	stp	x0, x1, [sp, #16]
	str	x5, [sp, #32]
	mov	x0, #0
	mov	x1, #BUMP_REGION
	mov	x2, #MMAP_RW
	mov	x3, #MMAP_ANON
	mov	x4, #-1
	mov	x5, #0
	mov	x8, #SYS_MMAP
	svc	#0
	cmn	x0, #4095			// -errno: -4095 .. -1
	b.hs	_gcoom
	add	x12, x0, #3
	ldr	x5, [sp, #32]
	ldp	x0, x1, [sp, #16]
	ldp	x29, x30, [sp], #48
	b	1b

	// out of memory: exit 255 (GC-DESIGN.md "Out of memory")
_gcoom:
	mov	x0, #255
	b	_opexit


// _gctake: a free cell -> X12 its address; 0: none (the pages used
// up, the budget's or the region's). A leaf: x9-x12 only.
//
// ivm-gc.c gc_take, gc_new_page: the cursor (GS_CUR, GS_K) walks the
// mark bits, a 0 bit a free cell (dead at the last collection, or
// never handed out). Not marked when handed out: the cursor only goes
// forward till the next collection.
//
// A mark word at a time: its 0 bits from the cursor on (bics), the
// first one by rbit / clz. The phantom cells (252 - 255) are always
// marked: the page's end is the word past the last.
_gctake:
	ldr	x9, [x20, #GS_CUR]
	ldr	x10, [x20, #GS_K]
	cbz	x9, 5f

	// its cells from the cursor on: word k / 64, its free bits from k
	//   C: for (k = gc_ck; k < GC_NCELL; k++) { m = GC_MARKS(pg, k);
	//   C:   if (m == 0xFF) { k |= 7; continue; }
1:	lsr	x11, x10, #6
	cmp	x11, #GC_NWORD
	b.hs	4f
	add	x11, x9, x11, lsl #3
	ldr	x11, [x11, #GC_BITS]
	mov	x12, #-1
	lsl	x12, x12, x10			// (lslv: k % 64)
	bics	x12, x12, x11
	b.eq	3f

	// a 0 bit: this one, the cursor past it
	//   C: if (!(m & GC_KBIT(k))) { gc_ck = k + 1; return GC_CELL(pg, k); }
	rbit	x12, x12
	clz	x12, x12
	and	x10, x10, #~63
	orr	x10, x10, x12
	add	x11, x10, #1
	str	x11, [x20, #GS_K]
	add	x12, x9, x10, lsl #GC_CELLSH
	add	x12, x12, #GC_CELL0
	ret

	// none in this word: the next word's first
3:	orr	x10, x10, #63
	add	x10, x10, #1
	b	1b

	// used up: the next page (0: past the last)
	//   C: gc_cur = GB(pg + GC_H_NEXT) << 8; gc_ck = 0;
4:	ldr	x9, [x9, #GC_NEXT]
	mov	x10, #0
	str	x9, [x20, #GS_CUR]
	cbnz	x9, 1b

	// past the last: a new page, if the budget (0: none) and the
	// region have room
	//   C: if (gc_budget && gc_npage >= gc_budget) return 0;
	//   C: if (GC_PG - GC_PAGE < GC_TOP) return 0;
5:	ldr	x11, [x20, #GS_BUDGET]
	ldr	x12, [x20, #GS_NPAGE]
	cbz	x11, 6f
	cmp	x12, x11
	b.hs	9f
6:	ldr	x9, [x20, #GS_TOP]
	ldr	x11, [x20, #GS_OBOT]
	sub	x11, x11, #GC_PAGE
	cmp	x9, x11
	b.hi	9f
	add	x11, x9, #GC_PAGE
	str	x11, [x20, #GS_TOP]
	add	x12, x12, #1
	str	x12, [x20, #GS_NPAGE]

	// its header: zero already (the region is mmap's, a page never
	// given back), the phantom cells marked
	//   C: memset(GC_MEM + pg, 0, GC_PAGE);
	mov	x11, #GC_PHANTOM
	str	x11, [x9, #GC_LASTW]

	// linked in last (the first page: it starts the chain), the cursor
	// at its first cell
	//   C: if (gc_last) GB(gc_last + GC_H_NEXT) = pg >> 8;
	//   C: else gc_first = pg;
	//   C: gc_last = pg; gc_cur = pg; gc_ck = 0;
	ldr	x11, [x20, #GS_LAST]
	cbz	x11, 7f
	str	x9, [x11, #GC_NEXT]
	b	8f
7:	str	x9, [x20, #GS_FIRST]
8:	str	x9, [x20, #GS_LAST]
	str	x9, [x20, #GS_CUR]
	mov	x10, #0
	b	1b

9:	mov	x12, #0
	ret


// _opgc: a collection now -> X0 = the live cons cells after it.
//   X0  its kind: 0 minor (none yet: a major one), else major. Not read
//
// x 2 a ((gc x), ivm.c XY_GC): the JIT bl's here (a program that
// conses; one that doesn't: 0, no call). The cursor at the first page
// after it, as after cons's own.
//   C: (op_x) gc_collect(0, 0); ACC = gc_nlive;
_opgc:
	stp	x29, x30, [sp, #-16]!
	bl	_gccollect
	ldr	x0, [x20, #GS_LIVE]
	ldp	x29, x30, [sp], #16
	ret


// _gccollect: the pages' marks cleared, then the mark from the roots,
// the cursor at the first page. Its line printed. Every register kept
// (but x8-x12).
//
// ivm-gc.c gc_collect, gc_mark. The values in flight (a cons's car,
// cdr) are on the caller's stack: roots there.
//
// While marking: x21 the first page, x22 the pages' bytes (a cons page
// is x - x21 < x22), x23 the depth, x24 the overflow (a car left),
// x25 the cells marked, x26 the clock at the start, x27 the words
// looked at.
_gccollect:
	// the JIT's x27 x28 (GS_INL: _opconsw's free cells): not roots,
	// none after it; the cells they had not taken (gc_nalloc)
	//   C: gc_fm = 0;
	ldr	x9, [x20, #GS_INL]
	cbz	x9, 1f
	fmov	d31, x27
	cnt	v31.8b, v31.8b
	addv	b31, v31.8b
	fmov	w10, s31
	ldr	x9, [x20, #GS_NALLOC]
	sub	x9, x9, x10
	str	x9, [x20, #GS_NALLOC]
	mov	x27, #0
	mov	x28, #0
1:
	// the registers: on the stack, roots there (the JIT's slots: x5-x7
	// x13-x17 x21-x28; x0-x4 the lib's arguments)
	sub	sp, sp, #192
	stp	x0, x1, [sp]
	stp	x2, x3, [sp, #16]
	stp	x4, x5, [sp, #32]
	stp	x6, x7, [sp, #48]
	stp	x13, x14, [sp, #64]
	stp	x15, x16, [sp, #80]
	stp	x17, x21, [sp, #96]
	stp	x22, x23, [sp, #112]
	stp	x24, x25, [sp, #128]
	stp	x26, x27, [sp, #144]
	stp	x28, x29, [sp, #160]
	str	x30, [sp, #176]

	// its time from here
	//   C: (gc_collect, GC_STATS) word t0 = ivm_clock();
	mrs	x26, cntvct_el0

	// the marking's registers
	//   C: gc_nwork = 0; gc_depth = 0; gc_overflow = 0; gc_nmarked = 0;
	// (x28 x7: the objects' range, as x21 x22 the pages'; x6 the
	// objects marked)
	add	x21, x20, #GC_PAGE
	ldr	x22, [x20, #GS_TOP]
	sub	x22, x22, x21
	mov	x23, #0
	mov	x24, #0
	mov	x25, #0
	mov	x27, #0
	ldr	x28, [x20, #GS_OBOT]
	ldr	x7, [x20, #GS_OEND]
	sub	x7, x7, x28
	mov	x6, #0

	// the marks cleared, 4 words a page (the phantom cells marked)
	//   C: gc_unmark(): for (pg = gc_first; pg; pg = next)
	//   C:   memset(GC_MEM + pg + GC_H_BITS, 0, 8);
	ldr	x9, [x20, #GS_FIRST]
	mov	x10, #GC_PHANTOM
1:	cbz	x9, 2f
	stp	xzr, xzr, [x9, #GC_BITS]
	stp	xzr, x10, [x9, #GC_BITS + 16]
	ldr	x9, [x9, #GC_NEXT]
	b	1b

	// the roots: the stack (the registers above), the RW segment
	//   C: mark_word(a); mark_word(d); gc_roots();
2:	mov	x2, sp
	ldr	x3, [x20, #GS_SP]
	sub	x3, x3, x2
	bl	_gcscan
	mov	x2, x19
	ldr	x3, [x20, #GS_RW]
	bl	_gcscan

	// the atoms' values: the chain from intern's anchor (interned
	// symbols are malloc'd). Not malloc's chunks as a whole: as the
	// reference's roots, by name (a closure block is an object now)
	//   C: if (gc_anchor) for (p = gw(gc_anchor + 2); p; p = gw(p + 2))
	//   C:   mark_word(gw(p));
	ldr	x2, [x20, #GS_ANCHOR]
	cbz	x2, 3f
5:	ldr	x2, [x2, #8]
	cbz	x2, 3f
	ldr	x0, [x2]
	bl	_gcmark
	b	5b

	// too deep somewhere: rescan till a round marks nothing new (the
	// count: cells and objects, on the stack)
	//   C: while (gc_overflow) { before = gc_nmarked; gc_overflow = 0;
	//   C:   gc_rescan(); if (gc_nmarked == before) break; }
3:	cbz	x24, 4f
	mov	x24, #0
	add	x9, x25, x6
	str	x9, [sp, #-16]!
	bl	_gcrescan
	ldr	x9, [sp], #16
	add	x10, x25, x6
	cmp	x10, x9
	b.ne	3b

	// the objects swept: the unmarked onto the free list
	//   C: (gc_collect) gc_sweep();
4:	bl	_gcsweep

	// cons from the first page's first cell; the counts
	//   C: gc_cur = gc_first; gc_ck = 0;
	//   C: gc_nwork += 2 * gc_nmarked;
	ldr	x9, [x20, #GS_FIRST]
	str	x9, [x20, #GS_CUR]
	str	xzr, [x20, #GS_K]
	str	x25, [x20, #GS_LIVE]
	add	x27, x27, x25, lsl #1
	str	x27, [x20, #GS_NWORK]

	// its line, "[GCus27o3/120c+1/3@42]": its us (before the printing),
	// the objects live / all, the cons cells live against the last
	// collection's / live, the pages. No newlines: in the output's
	//   C: printf("[GCus%uo%u/%uc%c%u/%u@%u]", us, gc_olive, gc_onum,
	//   C:   sign, diff, gc_nlive, npg); gc_plive = gc_nlive;
	mrs	x0, cntvct_el0
	sub	x0, x0, x26

	// the run's totals (the -G summary): one more, its ticks, the
	// longest
	//   C: gc_ncollect++; gc_tgc += t; if (t > gc_tmax) gc_tmax = t;
	ldr	x9, [x20, #GS_NCOLL]
	add	x9, x9, #1
	str	x9, [x20, #GS_NCOLL]
	ldr	x9, [x20, #GS_TGC]
	add	x9, x9, x0
	str	x9, [x20, #GS_TGC]
	ldr	x9, [x20, #GS_TMAX]
	cmp	x0, x9
	csel	x9, x0, x9, hi
	str	x9, [x20, #GS_TMAX]

	// the line's us
	mov	x9, #16960			// 1000000
	movk	x9, #15, lsl #16
	mul	x0, x0, x9
	mrs	x9, cntfrq_el0
	udiv	x0, x0, x9
	bl	_opprintstr
	.asciz	"[GCus"
	.align	2
	bl	_opputnum
	mov	w0, #'o'
	bl	_opputchar
	ldr	x0, [x20, #GS_OLIVE]
	bl	_opputnum
	mov	w0, #'/'
	bl	_opputchar
	ldr	x0, [x20, #GS_ONUM]
	bl	_opputnum
	mov	w0, #'c'
	bl	_opputchar

	// + or -, the difference; / live, the next line's "before"
	ldr	x9, [x20, #GS_PLIVE]
	str	x25, [x20, #GS_PLIVE]
	subs	x26, x25, x9
	mov	w0, #'+'
	b.hs	1f
	neg	x26, x26
	mov	w0, #'-'
1:	bl	_opputchar
	mov	x0, x26
	bl	_opputnum
	mov	w0, #'/'
	bl	_opputchar
	mov	x0, x25
	bl	_opputnum
	mov	w0, #'@'
	bl	_opputchar
	ldr	x0, [x20, #GS_NPAGE]
	bl	_opputnum
	mov	w0, #']'
	bl	_opputchar

	// the registers back
	ldp	x0, x1, [sp]
	ldp	x2, x3, [sp, #16]
	ldp	x4, x5, [sp, #32]
	ldp	x6, x7, [sp, #48]
	ldp	x13, x14, [sp, #64]
	ldp	x15, x16, [sp, #80]
	ldp	x17, x21, [sp, #96]
	ldp	x22, x23, [sp, #112]
	ldp	x24, x25, [sp, #128]
	ldp	x26, x27, [sp, #144]
	ldp	x28, x29, [sp, #160]
	ldr	x30, [sp, #176]
	add	sp, sp, #192
	ret


// _opgcsummary: the run's GC at its end (jit-arm -G: _start and q call
// it before exit, a program that conses). X0 kept (the exit code).
//
// ivm-gc.c gc_summary's lines, the time the clock's since _opgcinit
// (the run, not its CPU):
//   [GC] total:   29 collections, GC 2.104 ms of 351.682 ms run: 0.59%
//   [GC] pause:   1.012 ms the longest
//   [GC] pages:   4096, budget 4096
//   [GC] conses:  18120450
_opgcsummary:
	stp	x29, x30, [sp, #-48]!
	stp	x0, x21, [sp, #16]
	stp	x22, x23, [sp, #32]

	// the run's ticks (x21), the GC's (x22)
	mrs	x21, cntvct_el0
	ldr	x9, [x20, #GS_T0]
	sub	x21, x21, x9
	ldr	x22, [x20, #GS_TGC]

	// the collections, their time against the run's
	bl	_opprintstr
	.asciz	"\n[GC] total:   "
	.align	2
	ldr	x0, [x20, #GS_NCOLL]
	bl	_opputnum
	bl	_opprintstr
	.asciz	" collections, GC "
	.align	2
	mov	x0, x22
	bl	_gcputms
	bl	_opprintstr
	.asciz	" ms of "
	.align	2
	mov	x0, x21
	bl	_gcputms
	bl	_opprintstr
	.asciz	" ms run: "
	.align	2

	// the share, in 1/100 % (0: no run)
	//   C: p = run ? 10000 * gc / run : 0; printf("%u.%02u%%", p / 100, p % 100)
	mov	x9, #10000
	mul	x0, x22, x9
	cbz	x21, 1f
	udiv	x0, x0, x21
1:	mov	x9, #100
	udiv	x23, x0, x9
	msub	x22, x23, x9, x0
	mov	x0, x23
	bl	_opputnum
	mov	w0, #'.'
	bl	_opputchar
	mov	x0, x22
	mov	x1, #2
	bl	_gcputdig
	bl	_opprintstr
	.asciz	"%\n[GC] pause:   "
	.align	2

	// the longest collection
	ldr	x0, [x20, #GS_TMAX]
	bl	_gcputms
	bl	_opprintstr
	.asciz	" ms the longest\n[GC] pages:   "
	.align	2

	// the pages, the budget
	ldr	x0, [x20, #GS_NPAGE]
	bl	_opputnum
	bl	_opprintstr
	.asciz	", budget "
	.align	2
	ldr	x0, [x20, #GS_BUDGET]
	bl	_opputnum

	// the conses: till the last collection, and since
	bl	_opprintstr
	.asciz	"\n[GC] conses:  "
	.align	2
	ldr	x0, [x20, #GS_NCONS]
	ldr	x9, [x20, #GS_NALLOC]
	add	x0, x0, x9
	bl	_opputnum
	bl	_opprintstr			// -Ci: the refills
	.asciz	"\n[GC] refills: "
	.align	2
	ldr	x0, [x20, #GS_NREFILL]
	bl	_opputnum
	mov	w0, #'\n'
	bl	_opputchar

	ldp	x22, x23, [sp, #32]
	ldp	x0, x21, [sp, #16]
	ldp	x29, x30, [sp], #48
	ret

// _gcputms: ticks as ms, 3 decimals ("2.104")
//   X0  the clock's ticks (cntvct)
//
//   C: us = t * 1000000 / freq; printf("%u.%03u", us / 1000, us % 1000)
_gcputms:
	stp	x29, x30, [sp, #-32]!
	stp	x21, x22, [sp, #16]

	// the us: ticks * 1e6 / the clock's frequency
	mov	x9, #16960
	movk	x9, #15, lsl #16		// 1000000
	mul	x0, x0, x9
	mrs	x9, cntfrq_el0
	udiv	x0, x0, x9

	// ms, then the 3 digits after the point
	mov	x9, #1000
	udiv	x21, x0, x9
	msub	x22, x21, x9, x0
	mov	x0, x21
	bl	_opputnum
	mov	w0, #'.'
	bl	_opputchar
	mov	x0, x22
	mov	x1, #3
	bl	_gcputdig

	ldp	x21, x22, [sp, #16]
	ldp	x29, x30, [sp], #32
	ret

// _gcputdig: a number's last digits, 0 padded ("04")
//   X0  the number (below 10 ^ X1)
//   X1  how many digits: 2 or 3
_gcputdig:
	stp	x29, x30, [sp, #-32]!
	stp	x21, x22, [sp, #16]

	// the divisor: 10 ^ (X1 - 1)
	mov	x21, x0
	mov	x22, #10
	cmp	x1, #3
	b.ne	1f
	mov	x22, #100

	// each digit: the number / the divisor, the divisor / 10
1:	udiv	x0, x21, x22
	msub	x21, x0, x22, x21
	add	w0, w0, #'0'
	bl	_opputchar
	mov	x9, #10
	udiv	x22, x22, x9
	cbnz	x22, 1b

	ldp	x21, x22, [sp, #16]
	ldp	x29, x30, [sp], #32
	ret


// _gcscan: the words at every byte offset of a range, marked
// (conservative: an atom's car is at xxx01, not 8 aligned).
//   X2  the range
//   X3  its bytes (the last 7 alone are no word)
//
// x2 x3 lost. The words looked at counted (x27: the budget's).
// A word's own checks first (a cons, in the pages' range): no call for
// most of them, ~5 instructions a byte.
//   C: for (a = gc_slo[s]; a + 1 < gc_shi[s]; a++) mark_word(gw(a));
//   C: gc_nwork += gc_shi[s] - gc_slo[s];
_gcscan:
	stp	x29, x30, [sp, #-16]!
	add	x27, x27, x3
	subs	x3, x3, #7
	b.ls	9f
	add	x3, x2, x3
1:	ldr	x0, [x2], #1
	tbz	x0, #0, 2f			// a number
	tbnz	x0, #1, 3f
	sub	x9, x0, x28			// ..01: in the objects' range
	cmp	x9, x7
	b.hs	2f
	bl	_gcmark
	b	2f
3:	sub	x9, x0, x21			// ..11: in the pages'
	cmp	x9, x22
	b.hs	2f
	bl	_gcmark
2:	cmp	x2, x3
	b.lo	1b
9:	ldp	x29, x30, [sp], #16
	ret


// _gcmark: a word, marked if it's a cell, its car and cdr too.
//   X0  the word
//
// x0 x8-x12 lost (x2-x7: the callers'). x21 x22 the pages' range, x23
// the depth, x24 the overflow, x25 the count (_gccollect).
//
// ivm-gc.c mark_word: the checks cheap first (the tag, a cons page, a
// cell's start, not marked yet), memory reads last. The car by
// recursion (mark_child: below GC_DEPTH, else x24: _gcrescan), the cdr
// a loop.
_gcmark:
	// a cons: ..11, on a cons page; ..01: an object's (_gcmarko)
	//   C: if ((w & 3) == 3) { if (w < GC_PG || w >= GC_HI) return;
1:	and	x9, x0, #3
	cmp	x9, #3
	b.eq	4f
	cmp	x9, #1
	b.eq	_gcmarko
	ret
4:	sub	x9, x0, x21
	cmp	x9, x22
	b.hs	9f

	// a cell's start: k = (lo - $33) / 16 < 252 (not the header, not
	// inside a cell: its 16 bytes have %11 at +0, +4, +8, +12)
	//   C: k = (lo - GC_CELL0) >> 2; if (k >= GC_NCELL) return;
	and	x10, x0, #GC_PAGE - 1
	sub	x10, x10, #GC_CELL0
	tst	x10, #(1 << GC_CELLSH) - 1
	b.ne	9f
	lsr	x10, x10, #GC_CELLSH		// (lo < $33: huge, out)
	cmp	x10, #GC_NCELL
	b.hs	9f

	// not marked yet: marked
	//   C: bit = GC_KBIT(k); if (GC_MARKS(pg, k) & bit) return;
	//   C: GC_MARKS(pg, k) |= bit; gc_nmarked++;
	// (a dead cell a word hits: marked, its stale car and cdr
	// followed. Garbage kept till the next collection)
	and	x11, x0, #~(GC_PAGE - 1)
	lsr	x12, x10, #6
	add	x11, x11, x12, lsl #3
	ldr	x12, [x11, #GC_BITS]
	mov	x8, #1
	lsl	x8, x8, x10
	tst	x12, x8
	b.ne	9f
	orr	x12, x12, x8
	str	x12, [x11, #GC_BITS]
	add	x25, x25, #1

	// the car: deeper (a number: nothing), too deep: left
	//   C: mark_child(car): if (!(w & 1)) return;
	//   C:   if (gc_depth >= GC_DEPTH) { gc_overflow = 1; return; }
	//   C:   gc_depth++; mark_word(w); gc_depth--;
	ldr	x9, [x0]
	tbz	x9, #0, 3f
	cmp	x23, #GC_DEPTH
	b.hs	2f
	stp	x30, x0, [sp, #-16]!
	add	x23, x23, #1
	mov	x0, x9
	bl	_gcmark
	sub	x23, x23, #1
	ldp	x30, x0, [sp], #16
	b	3f
2:	mov	x24, #1

	// the cdr: a loop
	//   C: w = gw(w + 2); continue;
3:	ldr	x0, [x0, #8]
	b	1b
9:	ret


// _gcrescan: each marked cell's car and cdr marked (again).
//
// ivm-gc.c gc_rescan: after the marking went too deep, a car was left.
// Its cell is marked: from it the car is found again. A mark word's set
// bits by rbit / clz (the phantom cells' left out).
//
// x2 the page, x3 its word, x4 its bits left, x5 the cell (_gcmark
// keeps them; _gccollect saved them)
//   C: for (pg = gc_first; pg; pg = next) for (k = 0; k < GC_NCELL; k++)
//   C:   if (GC_MARKS(pg, k) & GC_KBIT(k)) {
//   C:     mark_child(gw(c)); mark_child(gw(c + 2)); }
_gcrescan:
	stp	x29, x30, [sp, #-16]!
	ldr	x2, [x20, #GS_FIRST]
1:	cbz	x2, 9f
	mov	x3, #0
2:	add	x9, x2, x3, lsl #3
	ldr	x4, [x9, #GC_BITS]
	cmp	x3, #GC_NWORD - 1
	b.ne	3f
	and	x4, x4, #GC_REAL

	// its marked cells: the lowest bit, then off
3:	cbz	x4, 5f
	rbit	x9, x4
	clz	x9, x9
	sub	x10, x4, #1
	and	x4, x4, x10
	add	x9, x9, x3, lsl #6
	add	x5, x2, x9, lsl #GC_CELLSH
	add	x5, x5, #GC_CELL0
	ldr	x0, [x5]
	bl	_gcmark
	ldr	x0, [x5, #8]
	bl	_gcmark
	b	3b

	// the next word, the next page
5:	add	x3, x3, #1
	cmp	x3, #GC_NWORD
	b.lo	2b
	ldr	x2, [x2, #GC_NEXT]
	b	1b

	// each marked object's words (not a raw one's, not a free one's)
	//   C: for (p = gc_ohead; p; p = gw(p - GC_O_LINK)) {
	//   C:   if ((t & GC_OMARK) && kind != GC_K_RAW && kind)
	//   C:     for (i = 0; i < len; i++) mark_child(gw(p + 2 * i)); }
9:	ldr	x2, [x20, #GS_OHEAD]
6:	cbz	x2, 8f
	ldurb	w9, [x2, #-GC_O_TYPE]
	tbz	w9, #7, 7f
	and	w9, w9, #GC_OKIND
	cmp	w9, #GC_K_RAW
	b.eq	7f
	cbz	w9, 7f
	mov	x0, x2
	ldurh	w11, [x2, #-GC_O_LEN]
	bl	_gcowords
7:	ldur	x2, [x2, #-GC_O_LINK]
	b	6b
8:	ldp	x29, x30, [sp], #16
	ret


// _gcmarko: x0 an object? Marked, its words too (mark_word's object
// half). x0 x8-x12 lost; x6 counts the objects marked.
//
// ivm-gc.c mark_word: in the objects' range (x28 x7), at a base + 13,
// its start bit set (not a pointer into a body), not free, not marked
// yet; its words, not a raw one's.
//   C: if (w < gc_obj_lo + GC_OHDR || w >= GC_TOP) return;
//   C: if (!(GC_OSTART(w) & GC_OBIT(w))) return;
_gcmarko:
	sub	x9, x0, x28
	cmp	x9, x7
	b.hs	9f
	and	x9, x0, #GC_OALIGN - 1
	cmp	x9, #GC_OHDR
	b.ne	9f

	// its start bit: (w - x20) / 16, a bit of the bitmap (GS_OEND)
	sub	x9, x0, x20
	lsr	x9, x9, #4
	ldr	x10, [x20, #GS_OEND]
	lsr	x11, x9, #6
	ldr	x11, [x10, x11, lsl #3]
	lsr	x11, x11, x9			// (lsrv: the bit % 64)
	tbz	x11, #0, 9f

	// not free, not marked: marked
	//   C: t = GB(w - GC_O_TYPE);
	//   C: if (!(t & GC_OKIND) || (t & GC_OMARK)) return;
	//   C: GB(w - GC_O_TYPE) = t | GC_OMARK; gc_nmarked++;
	ldurb	w9, [x0, #-GC_O_TYPE]
	tbnz	w9, #7, 9f
	ands	w10, w9, #GC_OKIND
	b.eq	9f
	orr	w9, w9, #GC_OMARK
	sturb	w9, [x0, #-GC_O_TYPE]
	add	x6, x6, #1

	// its words (not a raw one's: bytes)
	cmp	w10, #GC_K_RAW
	b.eq	9f
	ldurh	w11, [x0, #-GC_O_LEN]
	b	_gcowords
9:	ret


// _gcowords: an object's words marked (mark_child each).
//   X0   its body (p)
//   X11  its words
// The depth as the cons's car (GC_DEPTH, x23; deeper: x24, the
// rescan). x0 x8-x12 lost.
_gcowords:
	stp	x29, x30, [sp, #-32]!
1:	cbz	x11, 9f
	ldr	x9, [x0]
	tbz	x9, #0, 3f			// a number: nothing
	cmp	x23, #GC_DEPTH
	b.hs	2f
	stp	x0, x11, [sp, #16]
	add	x23, x23, #1
	mov	x0, x9
	bl	_gcmark
	sub	x23, x23, #1
	ldp	x0, x11, [sp, #16]
	b	3f
2:	mov	x24, #1
3:	add	x0, x0, #8
	sub	x11, x11, #1
	b	1b
9:	ldp	x29, x30, [sp], #32
	ret


// _gcsweep: after the mark, the objects only (the cells need none: their
// bits are cons's map). A marked one stays (its mark cleared); an
// unmarked one, not free already, goes on the free list as kind 0.
// The counts for the line; the objects' bump limit (GS_OLIM: 2^GC_OROOM
// x the live ones' bytes, at least GC_OFLOOR), their count (GS_OBUMP)
// from 0. x8-x12 lost.
//   C: for (p = gc_ohead; p; p = gw(p - GC_O_LINK)) {
//   C:   if (t & GC_OMARK) GB(p - GC_O_TYPE) = t & ~GC_OMARK;
//   C:   else if (t & GC_OKIND) {
//   C:     GB(p - GC_O_TYPE) = GC_OT_BITS; gsetw(p, gc_ofree); gc_ofree = p; } }
_gcsweep:
	ldr	x9, [x20, #GS_OHEAD]
	ldr	x10, [x20, #GS_OFREE]
	mov	x11, #0				// live: count, words << 32
	mov	x12, #0				// all
1:	cbz	x9, 9f
	add	x12, x12, #1
	ldurb	w8, [x9, #-GC_O_TYPE]
	tbz	w8, #7, 2f
	add	x11, x11, #1
	and	w8, w8, #~GC_OMARK & 0xFF
	sturb	w8, [x9, #-GC_O_TYPE]

	// its words, its header's 2 too
	ldurh	w8, [x9, #-GC_O_LEN]
	add	x8, x8, #2
	add	x11, x11, x8, lsl #32
	b	3f
2:	tst	w8, #GC_OKIND
	b.eq	3f
	mov	w8, #GC_OT_BITS
	sturb	w8, [x9, #-GC_O_TYPE]
	str	x10, [x9]
	mov	x10, x9
3:	ldur	x9, [x9, #-GC_O_LINK]
	b	1b
9:	str	x10, [x20, #GS_OFREE]
	mov	w9, w11
	str	x9, [x20, #GS_OLIVE]
	str	x12, [x20, #GS_ONUM]

	// the next limit: the live words' bytes x 2^GC_OROOM, the floor
	lsr	x9, x11, #32
	lsl	x9, x9, #3 + GC_OROOM
	mov	x10, #GC_OFLOOR
	cmp	x9, x10
	csel	x9, x9, x10, hi
	str	x9, [x20, #GS_OLIM]
	str	xzr, [x20, #GS_OBUMP]
	ret


// _gcobj: a new object, zeroed -> X0 = its p (...01); 0: no room.
//   X0  its words (len, 1..65535)
//   X1  its kind (GC_K_VEC GC_K_RAW GC_K_CLO)
//
// ivm-gc.c gc_obj: a free one of the same len first, else a new one
// below the objects (the region's mmap'd memory: zero already); no
// room (down to the pages), or bumped past the limit since the last
// collection (GS_OLIM): a collection, once, again. x0-x4 x8-x12 lost.
//
// The limit: arm's not ivm-gc.c's. There the objects and the pages
// share one small memory: their meeting is the bound. Here the region
// is 256 MB and the cons budget grows: the objects grew with it into
// fresh memory, a page fault each 4 KB (test-big-man-or-boy: 3,857
// faults, 77,870 objects for 585 live). GC-POLICY.md "The platforms"
_gcobj:
	stp	x29, x30, [sp, #-32]!
	stp	x0, x1, [sp, #16]
	mov	x4, #0				// collected: not yet

	// a free one of the same len: off the free list (x3 the one before
	// it, 0: it's the head)
	//   C: for (prev = 0, p = gc_ofree; p; prev = p, p = gw(p)) {
	//   C:   if (GB(p - GC_O_LEN) != len) continue;
1:	ldp	x0, x1, [sp, #16]
	mov	x3, #0
	ldr	x2, [x20, #GS_OFREE]
2:	cbz	x2, 4f
	ldurh	w9, [x2, #-GC_O_LEN]
	cmp	x9, x0
	b.eq	3f
	mov	x3, x2
	ldr	x2, [x2]
	b	2b

	// unlinked, its kind, its body zeroed
	//   C: if (prev) gsetw(prev, gw(p)); else gc_ofree = gw(p);
	//   C: GB(p - GC_O_TYPE) = GC_OT_BITS | kind; memset(p, 0, len words);
3:	ldr	x9, [x2]
	cbz	x3, 5f
	str	x9, [x3]
	b	6f
5:	str	x9, [x20, #GS_OFREE]
6:	orr	w9, w1, #GC_OT_BITS
	sturb	w9, [x2, #-GC_O_TYPE]
	mov	x9, x2
7:	str	xzr, [x9], #8
	subs	x0, x0, #1
	b.ne	7b
	mov	x0, x2
	b	9f

	// a new one: 13 + 8 len bytes, a base 16 aligned, below the
	// objects' bottom, above the pages' top
	//   C: base = (GC_TOP + 3) & ~3;
	//   C: if (base + GC_OHDR + 2u * len <= GC_PG) {
4:	lsl	x9, x0, #3
	add	x9, x9, #GC_OHDR + GC_OALIGN - 1
	and	x9, x9, #~(GC_OALIGN - 1)

	// past the limit since the last collection: collect first (not
	// again right after one: the count is 0 then)
	ldr	x10, [x20, #GS_OBUMP]
	add	x10, x10, x9
	str	x10, [x20, #GS_OBUMP]
	ldr	x11, [x20, #GS_OLIM]
	cmp	x10, x11
	b.hi	8f
	ldr	x10, [x20, #GS_OBOT]
	sub	x10, x10, x9			// its base
	ldr	x11, [x20, #GS_TOP]
	cmp	x10, x11
	b.lo	8f
	str	x10, [x20, #GS_OBOT]

	// its header: link (the chain's newest), len, check byte, type
	//   C: gsetw(base, gc_ohead); GB(base + 2) = len;
	//   C: GB(base + 3) = (p >> 8) ^ GC_MAGIC; GB(base + 4) = GC_OT_BITS | kind;
	add	x2, x10, #GC_OHDR
	ldr	x9, [x20, #GS_OHEAD]
	str	x9, [x10]
	strh	w0, [x2, #-GC_O_LEN]
	lsr	x9, x2, #8
	eor	w9, w9, #GC_MAGIC
	sturb	w9, [x2, #-GC_O_XOR]
	orr	w9, w1, #GC_OT_BITS
	sturb	w9, [x2, #-GC_O_TYPE]
	str	x2, [x20, #GS_OHEAD]

	// its start bit (_gcmarko: a pointer here is an object)
	//   C: GC_OSTART(p) |= GC_OBIT(p);
	sub	x9, x2, x20
	lsr	x9, x9, #4
	ldr	x10, [x20, #GS_OEND]
	lsr	x11, x9, #6
	add	x10, x10, x11, lsl #3
	ldr	x11, [x10]
	mov	x12, #1
	lsl	x12, x12, x9
	orr	x11, x11, x12
	str	x11, [x10]
	mov	x0, x2
9:	ldp	x29, x30, [sp], #32
	ret

	// no room: collect once, look again
	//   C: if (again) break; gc_collect(0, 0);
8:	cbnz	x4, 10f
	mov	x4, #1
	str	x4, [sp, #-16]!
	bl	_gccollect
	ldr	x4, [sp], #16
	b	1b
10:	mov	x0, #0
	b	9b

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
