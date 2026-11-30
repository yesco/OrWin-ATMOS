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
//   _opputs      : C string address in X0. Prints it. X0 preserved.
//   _opprintstr  : inline string after the BL. Prints until NUL, then
//                  resumes at the next 4-byte-aligned word after the
//                  string. X0 preserved. (6502 used the JSR return
//                  address the same way.)
//   _opputnum    : unsigned 64-bit decimal of X0. X0 preserved.
//
// An -o image will later copy a slice of _ivmlib_init .. _ivmlib_end
// (from the startup it needs up to a cut). Labels and cuts mirror the
// 6502 library so the same plumbing in ivm-jit.c can select ranges.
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
	.global _opputchar, _opgetchar, _opputs, _opprintstr
	.global _opmul, _opdiv, _opmod, _opputnum
	.global _opmalloc, _opfree, _opmemset, _opmemset_adr
	.global _opmove, _opstrlen, _opstrcmp, _opstrncmp, _opmemcmp
	.global _opstrchr, _opmemchr, _opstrcpy, _opstrncpy

	.text
	.align 2

// =====================================================================
// ELF entry (Linux aarch64). Falls into the same init chain the 6502
// library uses so cuts stay meaningful.
// =====================================================================
_start:
_ivmlib_init:
	// bss zero: dummy for now (patched lengths were 6502 image fields)
	mov	w0, #0
_ivmlib_bssp:
	mov	w1, #0
_ivmlib_bssr:
	// fall through

_ivmlib_zpclr:
	// -z zero: dummy
	mov	w0, #0
_ivmlib_zpclen:
	mov	w1, #0
_ivmlib_zpcn:
_ivmlib_zpcdst:
	// fall through

_ivmlib_zpinit:
	// -z copy: dummy
	mov	w0, #0
_ivmlib_zplen:
	// fall through

// =====================================================================
// Startup: call generated code at _ivmlib_entry, then exit with X0.
// The JIT (ivm-jit.c -tarm) supplies _ivmlib_entry; the lib's own
// definition below is a weak fallback (exit 0) when linking the lib alone.
// =====================================================================
_ivmlib_start:
	bl	_ivmlib_entry
	// X0 = ACC / exit code from the program
	mov	x8, #93			// SYS_exit
	svc	#0

// Weak fallback if the JIT object is not linked (lib-only build).
// JIT-generated object provides the strong _ivmlib_entry (overrides this).
	.weak	_ivmlib_entry
_ivmlib_entry:
	mov	x0, #0
	b	_ivmlib_exit

_ivmlib_exit:
	mov	x8, #93
	svc	#0

// =====================================================================
// EXAMPLE - not part of the production startup. Build with
//   clang ... -DEXAMPLE ivm-lib-arm.asm
// to run the old hard-coded Hello / 4711 / exit 42 demo instead.
// =====================================================================
#ifdef EXAMPLE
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
#endif

// ---- cut 0: an -o image ends here if it calls nothing ----
_ivmlib_cut0:

// =====================================================================
// Memset (dummy for now)
// =====================================================================
_opmemset:
	ret
	.align 3
_opmemset_adr:
	.quad	0

// ---- cut 1: ... no printing ----
_ivmlib_cut1:

// =====================================================================
// Character I/O
//
// _opputchar: character in W0 (low byte of ACC / X0).
//             X0 preserved (and we restore the other temps we use).
//             Linux write(1, &byte, 1).
// =====================================================================

// TODO: This routine should call our _puts_loop (when buffered)

_opputchar:
	stp	x0, x1, [sp, #-32]!
	stp	x2, x8, [sp, #16]

	strb	w0, [sp, #15]		// char from ACC

	mov	x0, #1			// fd = stdout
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

// Shared: print C string at x1, clobbers x1/x2/x3/x8. Does not touch x0.
// Returns with x1 advanced past the NUL.

// TODO: this is incredible slow as it will make an OS calls which
//       may take 1000s of cycles!
//       Implement a 4KB BSS buffer.
//       Flush on program exit and on getchar and on newline
//       and buffer full.
// 	 This function should append to current buffer and prints if needed.

_puts_loop:
	ldrb	w3, [x1]
	cbz	w3, 1f

	stp	x0, x1, [sp, #-32]!	// keep ACC + cursor across svc
	stp	x2, x8, [sp, #16]
	strb	w3, [sp, #15]

	mov	x0, #1
	add	x1, sp, #15
	mov	x2, #1
	mov	x8, #64
	svc	#0

	ldp	x2, x8, [sp, #16]
	ldp	x0, x1, [sp], #32
	add	x1, x1, #1
	b	_puts_loop
1:
	add	x1, x1, #1		// skip NUL
	ret

// Address in X0. Preserve X0.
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

_opmalloc:
	mov	x0, #0
	ret
_opfree:
	ret

// ---- cut 5: ... no getchar ----
_ivmlib_cut5:

_opgetchar:
	mov	x0, #-1			// EOF
	ret

// ---- cut 6: ... no string / memory routines ----
_ivmlib_cut6:

	.align 3
_ivmlib_args:
	.space	24			// a0 a1 a2 (8-byte slots for now)

_opmove:
	ret
_opstrlen:
	mov	x0, #0
	ret
_opstrcmp:
	mov	x0, #0
	ret
_opstrncmp:
	mov	x0, #0
	ret
_opmemcmp:
	mov	x0, #0
	ret
_opstrchr:
	mov	x0, #0
	ret
_opmemchr:
	mov	x0, #0
	ret
_opstrcpy:
	ret
_opstrncpy:
	ret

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
	.quad	_opstrcpy, _opstrncpy

_ivmlib_load:
	ret
_ivmlib_run:
	ret

// =====================================================================
_ivmlib_end:
	// end of the library image
