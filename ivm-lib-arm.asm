// ivm-lib-arm.asm - ARM64 (AArch64) Linux ELF runtime library for JIT
//
// (<) 2026 Jonas S Karlsson / OrWin-ATMOS
//
// Equivalent of ivm-lib.asm but for -tarm (Linux aarch64 ELF).
//
// Assemble + link (on aarch64 or with a cross toolchain):
//
//   aarch64-linux-gnu-as -o ivm-lib-arm.o ivm-lib-arm.asm
//   aarch64-linux-gnu-ld -o ivm-lib-arm.bin ivm-lib-arm.o
//
// Or with clang:
//   clang -target aarch64-linux-gnu -nostdlib -static -o ivm-lib-arm.bin ivm-lib-arm.asm
//
// Calling convention for helpers (for now):
//   opputchar : character in x17 (w17), all other regs preserved
//
// An -o image will later copy a slice of _ivmlib_init .. _ivmlib_end
// (from the startup it needs up to a cut). Labels and cuts mirror the
// 6502 library so the same plumbing in ivm-jit.c can select ranges.
//
// For this first plumbing step the "program" is just:
//   call opputchar('H'); call opputchar('W'); exit(0)


// TYPICAL CALLING CONVENTION and REGISER USER
// ===========================================	
// 1. 64-bit ARM (AArch64 / arm64-v8a) — Most likely on Termux
//
// • Arguments & Return: Passed in X0–X7. For putchar(int c), you put
//   the character in W0 (the lower 32 bits of X0), and the return value
//   comes back in W0.
//
// • Caller-Saved (Trashed): X0–X18 (plus X30/LR). putchar is
//   completely free to overwrite these. If you have important data in
//   X0 through X18, you must push them to the stack before bl putchar.
//
//  • Callee-Saved (Preserved): X19–X28, X29 (Frame Pointer), and SP
//    (Stack Pointer). putchar guarantees these will have the exact same
//    values when it returns.
//
//  • Stack Alignment: SP must be 16-byte aligned at the moment you
//    execute bl putchar, or the program will crash with a bus
//   error/alignment fault.
	
// Quick Summary Table
// ===================
//
// Role                     64-bit ARM (AArch64)
// ----------------------   ------------------------
// Function Arguments	    X0 – X7 (W0 for putchar)
// Return Value             X0      (W0 for putchar)
// Trashed (Caller-Saved)   X0 – X18, X30 (LR)
// Safe (Callee-Saved)      X19 – X28, X29 (FP)
//
// Stack Alignment	    16 bytes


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
// Startup: for now just print "HW" via opputchar, then exit to the OS.
// Later the JIT will patch _ivmlib_entry to the real generated code.
// =====================================================================
_ivmlib_start:
	// temporary "main": print H then W
	mov	w17, #'H'
	bl	_opputchar
	mov	w17, #'W'
	bl	_opputchar

	// eventual real entry point (will be a bl / br to JIT code)
_ivmlib_entry:
	// exit(0)
	mov	x0, #0
	mov	x8, #93			// SYS_exit
	svc	#0

_ivmlib_exit:
	mov	x0, #0
	mov	x8, #93
	svc	#0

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
// _opputchar: character in w17 / x17.
//             All other registers preserved.
//             Uses Linux write(1, &byte, 1).
// =====================================================================
_opputchar:
	// save caller-saved regs we touch (x0-x2, x8)
	stp	x0, x1, [sp, #-32]!
	stp	x2, x8, [sp, #16]

	// store the byte so we have an address for write
	strb	w17, [sp, #15]

	mov	x0, #1			// fd = stdout
	add	x1, sp, #15		// buf
	mov	x2, #1			// count
	mov	x8, #64			// SYS_write
	svc	#0

	ldp	x2, x8, [sp, #16]
	ldp	x0, x1, [sp], #32

	ret



// ---- cut 2 ----
_ivmlib_cut2:



// dummy puts / printstr for label presence
_opputs:
	ret
_opprintstr:
	ret



// ---- cut 3 ----
_ivmlib_cut3:



_opputnum:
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
