;;; ivm-vm.asm — 6502 IVM (ca65)
;;;
;;; ZP symbols are DEFINED IN C (ivm.c / glue) and only IMPORTed here so a
;;; process switch is memcpy of that ZP block — several processes share the
;;; same engine, different saved ZP images.
;;;
;;;   .importzp  _ivm_ipc, _ivm_fp, _ivm_acc, _ivm_op, _ivm_memlo, _ivm_memhi, _ivm_par
;;;   (C names get _ prefix under cc65; 16-bit: ipc/acc/memlo/memhi/par; 8-bit: fp/op)
;;;
;;; Dispatch:
;;;   op = *ipc++
;;;   if (op & $80) goto HIBIT
;;;   jmp (disphi[op] << 8 | displo[op])     ; index = op, NO ASL
;;;                                          ; slots 0..31 are normal table entries
;;; HIBIT:
;;;   ASL A          ; N = old bit6
;;;   BPL zrel       ; 80-BF: if !acc  ipc += op & $3F
;;;   BMI subvec     ; C0-FF: vector call  (op & $3F)  inverse of X/;/Q

;TRACE=1
TRACE=0
        
;; ALTCODE: 9.3 % faster!

;ALTCODE=0
ALTCODE=1

.export         _run_ivm_asm

.importzp       _ivm_ipc, _ivm_fp, _ivm_acc, _ivm_op
.importzp       _ivm_memlo, _ivm_memhi, _ivm_par
.import         pushax, _memmove, _strlen
.import         _strcmp, _strncmp, _memcmp, _strchr, _memchr, _strcpy, _strncpy
.import         _ivm_write, _csv_print, popax
.ifdef CSV_READ
.import         _csv_read, _csv_open
.endif
.importzp       _ivm_fptab, _ivm_callv, _ivm_pvec
.import         _recurse_op, _recurse_pop

.import         _opvmmul, _opvmdiv, _opvmmod, _opputnum, _opbsl
.import         _opclock                ;; x 1: ACC = ms (ivm-lib.asm)
.import         _opclocku               ;; x 1 1: ACC = us
XY_CLOCK  = 1                           ;; ivm.c XY_CLOCK
XY_PTR    = 3                           ;; ivm.c XY_PTR
.import         _putchar, _getchar
;.import         _malloc, _free
.import         _ivm_zalloc, _ivm_free

;;; IVM_LISP: the lisp ops c d g D : # (as ivm.c, on by default;
;;; --asm-define IVM_NO_LISP together with ivm.c's -DIVM_NO_LISP)
.ifndef IVM_NO_LISP
IVM_LISP = 1
.endif
IVMVAR  = 2                             ; sizeof(ivmvar)
.ifdef IVM_LISP
;;; x / y ids 32..47: the lisp lib (ivm.c XY_LISP)
XY_LISP   = 32
XY_NTHCDR = 33
XY_LENGTH = 34
XY_INTERN = 38                          ;; intern prin1 readline: in C
XY_LAST   = 40                          ;; readline
XY_CLOSURE = 41                         ;; closures: x 41 44, y 42 43 (ivm.c
XY_CLOCOPY = 44                         ;; clo_op, in C as R's recurse_op)
.import         _opcons, _clo_op, _ivm_lisplib, pusha
.importzp       JT                      ;; _opcons's car (ivm-lib.asm)
.endif


FR_RET  = 0
FR_VAL  = 1
FR_PREV = 2
FR_ACC  = 3
FP_MAIN = $FF
IVM_CALLX = $FF                 ; a call of the vector in the next byte

.data
	
.zeropage
jmpvec: .res 2

tmp_lo: .res 1
tmp_hi: .res 1

savey:  .res 1

swp2:   .res 2                  ; op_A: &base[j]   a b: hi plane
swpb:   .res 1                  ; op_A: base slot
swpi:   .res 1                  ; op_A: i slot

;;; op_T scratch: its 3 operand bytes, and the copy-loop state.
;;;
;;;   tail_nfp  fptab[fi]
;;;   tail_pfp  fptab[pv]            (only when nn > 1)
;;;   tail_src  pfp + FR_ACC+1 + i   (proxy copy cursor)
;;;   tail_dst  nfp + FR_ACC+1 + i   (real-frame copy cursor)
;;;   tail_cnt  nn - 1               (words left to copy)
tail_nn:  .res 1
tail_fi:  .res 1
tail_nfp: .res 1
tail_pfp: .res 1
tail_src: .res 1
tail_dst: .res 1
tail_cnt: .res 1

;;; the lisp lib's zero page (ivm-lisp.asm): tmp, and op_T's (free
;;; outside it)
LK = tmp_lo
LA = tail_nn
LB = tail_nfp


;;; CODESIZE: (- _IVM_ASM_END _IVM_ASM_START)
;;; =========================================
;;;    (- #x7ee #x24b) = 1443 with DATALIGN and FASTDISPATCH

.code
.export _IVM_ASM_START
_IVM_ASM_START:	

;;  TODO: move the most common/expensive OP that tkaes a parameter here!


.if ALTCODE
;;; This optimization tries to avoid doing excessive
;;; ipc++ that is 8c (or 12c when wrap).
;;; 
;;; Instead, it uses an offset in Y and simply INY.
;;; Every op that takes a parameter will use Y by using PARAX,
;;; and every other op that modifies Y will need to say USEY.
;;; It saves Y. pnext and ynext restores Y.
;;; 
;;; To counter the wrap around, every time we have a parameter
;;; we check if Y>=128 (Minus), if so, we do ipc+= Y; Y=0.
;;; The *ASSUMPTION* is that we going to hit a parameter function
;;; within 128 ops of linear execution... (yes can create counter-
;;; example, but in practice?).
;;; 
;;; TODO: ? detect such during compilation.
;;; 
;;; So we save 8c-2c=6c every step,
;;; and for parameter 8c-2c + 2c= 8c (LDY #0 not needed), however
;;; we loose 2*3c=6c for saving and restoring Y.
;;; 
;;; So the win is modest for args, but higher (maybe for other ops?)
;;; 
;;; All "flow-control" ops first need to FIXIPC, to include Y.
;;; 
        
;;; TODO: crashes with illegal OP!
        
.macro USEY
        sty     savey
.endmacro
        
;;; TODO: one case PARY without leading USEY, lol
.macro PARY
        lda     (_ivm_ipc),y
        tay
.endmacro
        

FIXINLINE=1

.ifdef FIXINLINE
	
;;; leaves Y=0
.macro FIXIPC
;;; 12 b - 15c
        tya
        clc
        adc     _ivm_ipc
        sta     _ivm_ipc
        bcc     :+
        inc     _ivm_ipc+1
:       
        ;; new ipc
        ldy     #0
.endmacro       

.else

;;; leaves Y=0
.macro FIXIPC
        jsr addy
.endmacro       

        ;; time to wrap around - ONLY every 128 ops
addy:   
        tya
        clc
        adc     _ivm_ipc
        sta     _ivm_ipc
        bcc     :+
        inc     _ivm_ipc+1
:       
        ;; new ipc
        ldy     #0
        rts

.endif ; FIXINLINE
	
	

_run_ivm_asm:   
        ;; new ipc
        ldy     #0
        beq     xnext           ; always

;;; Y overflow rule (as ivm-fixed.asm): ops don't check Y.
;;; - the compiler puts a DEL (127, op_del: FIXIPC) every 124 bytes of
;;;   straight code (ivm-gen.c gen_fixipc)
;;; - jumps, calls, returns and " re-base (FIXIPC) themselves
;;; - anext and # can leave a big Y: they check (pfixnext)

;;; IPC += A + Y and FIXIPC if needed
anext:
;;; 10c (17c 19c)
	clc
	adc     savey
	tay
	bcc     pfixnext
	;; a bit clumsy
	inc     _ivm_ipc+1
	tya

;;; Y >= 128 (N from Y): fold into ipc
pfixnext:
        bpl     xnext
        FIXIPC                  ; ipc += Y, Y := 0
        jmp     xnext

;;; savey = the next op (no operand: after a jsr)
ynext:
        ldy     savey
        jmp     xnext
	

;;; xx11 b  11c (18c)
;;; Y stays same! (safe)
	clc
	adc     _ivm_ipc
	sta     _ivm_ipc
	bcc     xnext
	inc     _ivm_ipc+1
	bne     xnext

;;; ----- consume 1-byte operand -----
;;; if used parameter always need to savey
;;; No Y check here any more: the DELs do it (see anext)
pnext:
        ldy     savey
        iny

;;; ----- main loop -----
xnext:
;;; FAST = (+ 5 2 2 2 11) = 22c (can remove 2c)
        lda     (_ivm_ipc),y

	        .if TRACE
	        sta     _ivm_op
	        sty     savey

		lda     #'>'
	        jsr     _putchar

		lda     _ivm_op
	        jsr     _putchar

	        ldy     savey
	        lda     _ivm_op
	        .endif ; TRACE

        iny

        ; X contains op-code when op is called
        tax

        ;; lobit - 0..127
        bmi     HIBIT

;;; 7 B  11c
	asl
	sta     pc+1
pc:	jmp     (dispvec)


.else
        
.macro USEY
.endmacro

.macro PARY
;;; TODO: is already Y or correct, even here...
        ldy     #0

        lda     (_ivm_ipc),y
        tay
.endmacro

.macro FIXIPC
.endmacro

anext:
;;; 11 b  11c (18c)
	clc
	adc     _ivm_ipc
	sta     _ivm_ipc
	bcc     xnext
	inc     _ivm_ipc+1
	bne     xnext
	
;; ----- consume 1-byte operand -----
pnext:
;;; 8c (12c)
;;; TODO: combine +2 of xnext if xnext as a jump in point
        inc     _ivm_ipc
        bne     :+
        inc     _ivm_ipc+1
:       
        ;; fall-through
_run_ivm_asm:

;;; ----- main loop -----
ynext:                          ; dummy
xnext:
;;; a) selfmodify can do -5c
;;; b) use Y for lo ipc
;;; c) if page aligned load - no need INC+BNE: 8c but can do 2c!!!
;;;    using NEXT_PAGE opoerator at 0x??ff slots
;;; d) consider keeping ACC in AX (extra cost one STA, if not use X for disp)
;;;    but savingss could be big
        
;;; FAST = (+ 7 8 4 11 3) = 33 c
        ;; 7c
        ldy     #0
        lda     (_ivm_ipc),y

	        .if TRACE
		sty     savey
	        sta     _ivm_op

		lda     #'>'
		jsr     _putchar

		lda     _ivm_op
	        jsr     _putchar
	

	        lda     _ivm_op
		ldy     savey
	        .endif ; TRACE

        ;; 8c (12c)
        inc     _ivm_ipc
        bne     :+
        inc     _ivm_ipc+1
:

        ;; lobit - OPCODE DISPATCH (0..127)
        ;; 4c
;;; TODO: not needed do ASL / BCS instead, save 2 cycles
;;;   BUT: then OP is in A<<2 and not in X
	tax

        bmi     HIBIT


;;; 7 B  11c
	asl
	sta     pc+1
pc:	jmp     (dispvec)

.endif ; ALTCODE
        
;;; ----- HIBIT: ASL → N = former bit6 -----
;;; On entry: A=op, X=op (from dispatch tax). ASL only for N/C test — keep X!
HIBIT:
        ;; 5
        asl     a               ; N=1 if original 0xC0..0xFF
        bmi     subvec          ; vector subroutine

;;; 0x80..0xBF: relative forward if ACC == 0
rjp:    
;;; 21c - 28c ?
        ;; X still = original op
        FIXIPC                  ; doesn't modify X, Y=0
        ;; if !acc then rjmp
        ;; +8c
        lda     _ivm_acc
        ora     _ivm_acc+1
        bne     xnext
        ;; +12c
        txa
        and     #$3F            ; delta

        clc
        adc     _ivm_ipc
        sta     _ivm_ipc

        ;; lo byte overflow?
        ;; +3-10c

        bcc     xnext
        inc     _ivm_ipc+1

        bcs     xnext

subvec:
;;; print trace nl
        ;; X = original op (NOT the ASL'd A — that was the vector-index bug)
        FIXIPC
        cpx     #IVM_CALLX
        beq     subvecx

;        .if TRACE
;        lda     #10     
;        jsr     _putchar
;        .endif ; TRACE
        
        ;; v = op & $3F
        ;; nfp = fptab[v]
        ;; mem[nfp+FR_PREV] = fp
        ;; mem[nfp+FR_RET]  = ipc
        ;; mem[nfp+FR_ACC]  = acc   (last param)
        ;; fp  = nfp
        ;; ipc = callv[v]
        ;; (inverse of op_X / op_semi)

        txa                     ; original op (kept across ASL)

	;; get new frame pointer
        and     #$3F
        tay                     ; Y = v
        lda     (_ivm_fptab),y
        sta     tmp_lo          ; nfp

	;; -- Linear copying
	;; (/ (- 2752774 2732460) 2752774.0) = 0.74% faster
	
	;; FR_RET:0 = ipc (return address)
	tay
        lda     _ivm_ipc
        sta     (_ivm_memlo),y

        lda     _ivm_ipc+1
        sta     (_ivm_memhi),y

	;; skip FR_VAL:1 (actually only there for pascal?)
	iny
	
        ;; FR_PREV:2 = old fp
	iny
        lda     _ivm_fp
        sta     (_ivm_memlo),y

        lda     #0
        sta     (_ivm_memhi),y

        ;; FR_ACC:3 = acc (last parameter)
	iny
        lda     _ivm_acc
        sta     (_ivm_memlo),y

        lda     _ivm_acc+1
        sta     (_ivm_memhi),y

        ;; fp = nfp
        lda     tmp_lo
        sta     _ivm_fp

        ;; ipc = callv[v]  (word table, index v*2)
        txa
        and     #$3F
        asl     a
        tay
        lda     (_ivm_callv),y
        sta     _ivm_ipc
        iny
        lda     (_ivm_callv),y
        sta     _ivm_ipc+1


        ;; new ipc
        ldy     #0

        jmp     xnext

;;; IVM_CALLX nn — a call of vector nn (2 bytes, nn < 240: ivm-blob.c).
;;; As subvec, v the byte after the op. Its own copy: the call table's
;;; index v * 2 can pass 255 (callv + 256 then), subvec's v < 63 can't.
;;;
;;; ipc is at nn (FIXIPC), leaves it past nn: the return address.
subvecx:
        ;; v = nn, ipc past it
        ldy     #0
        lda     (_ivm_ipc),y
        sta     tmp_hi
        inc     _ivm_ipc
        bne     :+
        inc     _ivm_ipc+1
:
        ;; nfp = fptab[v]
        tay
        lda     (_ivm_fptab),y
        sta     tmp_lo

        ;; FR_RET:0 = ipc, FR_PREV:2 = old fp, FR_ACC:3 = acc
        tay
        lda     _ivm_ipc
        sta     (_ivm_memlo),y
        lda     _ivm_ipc+1
        sta     (_ivm_memhi),y
        iny
        iny
        lda     _ivm_fp
        sta     (_ivm_memlo),y
        lda     #0
        sta     (_ivm_memhi),y
        iny
        lda     _ivm_acc
        sta     (_ivm_memlo),y
        lda     _ivm_acc+1
        sta     (_ivm_memhi),y

        ;; fp = nfp
        lda     tmp_lo
        sta     _ivm_fp

        ;; ipc = callv[v]: swp2 = callv (+ 256 when v >= 128), Y = v * 2
        lda     tmp_hi
        asl     a
        tay
        lda     _ivm_callv
        sta     swp2
        lda     _ivm_callv+1
        adc     #0
        sta     swp2+1
        lda     (swp2),y
        sta     _ivm_ipc
        iny
        lda     (swp2),y
        sta     _ivm_ipc+1

        ;; new ipc
        ldy     #0

        jmp     xnext

;;; ============================================================
;;; Handlers (0..31 loads installed in init_disp as op_31)
;;; hi first → X, lo → A
;;; ============================================================

;;; load mem[Y] → acc (and AX)
.macro  LOAD_SLOT_Y 
        ;; 18c 9 B
        lda     (_ivm_memhi),y
        tax
        lda     (_ivm_memlo),y

        sta     _ivm_acc
        stx     _ivm_acc+1
.endmacro

;;; AX= *ipc is slot → AX A=lo X=hi
;;; AX = mem[the slot operand at Y]
.macro  LOAD_SLOT_AX
        lda     (_ivm_ipc),y
        tay
        lda     (_ivm_memhi),y
        tax
        lda     (_ivm_memlo),y
.endmacro

.macro  PARAX
        USEY
        ;; 21c  10 B
        PARY

        lda     (_ivm_memhi),y
        tax
        lda     (_ivm_memlo),y
.endmacro

;;; opcodes 0..31: slot = op itself
op_31:  USEY
        txa                     ; op in X from dispatch (slot 0..31)
        tay
        LOAD_SLOT_Y

        jmp     ynext

;;; TODO: rename to 0x7f ??? or is that future nextpage?
jmp_done:       
op_q:   jmp     done


;;; return acc=0
op_Q:   lda     #0
        sta     _ivm_acc
        sta     _ivm_acc+1
	
	jmp     op_X

;;; return FUNNAME ('; val; fall into op_X)
op_semi:
        USEY
        ;; Loads FR_VAL index
        lda     _ivm_fp
        clc
        adc     #FR_VAL
        tay
        LOAD_SLOT_Y

        ldy     savey           ; for Y pc
        
	;; fall-through (0.1% faster than having op_Q fallthrough)
	;; (/ (- 2732460 2729364) 2732460.0)
	

;;; return acc — FR_RET is always valid (_start ends with q after Vmain)
op_X:   FIXIPC

	;; -- linear load
	;; (/ (- 2752774 2713089) 2752774.0) 1.4% ;; ALTCODE= 0 TOTAL

        ;; restore IPC from FR_RET:0 — 0xFFFF here means this is a
        ;; real-recursion frame (op_R): pop recurse_stack and really
        ;; return, instead of using it as a bytecode address. See
        ;; RECURSE_RET in ivm.c.
        ldy     _ivm_fp
        lda     (_ivm_memlo),y
        sta     _ivm_ipc
        sta     tmp_lo
        lda     (_ivm_memhi),y
        sta     _ivm_ipc+1

        cmp     #$ff
        bne     x_normal
        lda     tmp_lo
        cmp     #$ff
        bne     x_normal

        jsr     _recurse_pop
        ldy     #0
        jmp     xnext

x_normal:
        ;; restore FP from FR_PREV
        iny
        iny
        lda     (_ivm_memlo),y
        sta     _ivm_fp

	;; new IPC
        ldy     #0

        jmp     xnext



;;; arg 8 == last argument (ACC when called)
op_8:   USEY
        lda     _ivm_fp
        clc
        adc     #FR_ACC
        tay

        LOAD_SLOT_Y

        jmp     ynext

;;; args 1..7, except last is 8!
op_1to7:
        USEY
        txa                     ; op '1'..'7' in X from dispatch
        sec
        sbc     #'0'
        clc
        adc     #FR_ACC
        adc     _ivm_fp
        tay

        LOAD_SLOT_Y

        jmp     ynext


op_sub: PARAX
        ;; alt: do xor on neg value before add!
        ;; then can just fall into op_add!!!
        sta     tmp_lo
        stx     tmp_hi
        sec
        lda     _ivm_acc
        sbc     tmp_lo
        sta     _ivm_acc
        lda     _ivm_acc+1
        sbc     tmp_hi
        sta     _ivm_acc+1

        jmp     pnext

op_add: PARAX
        clc
        adc     _ivm_acc
        sta     _ivm_acc
        txa
        adc     _ivm_acc+1
        sta     _ivm_acc+1

        jmp     pnext


op_L:   PARAX
        ;; TODO: axpnext to store?
        sta     _ivm_acc
        stx     _ivm_acc+1

        jmp     pnext

op_S:   USEY
        PARY

        lda     _ivm_acc
        sta     (_ivm_memlo),y
        lda     _ivm_acc+1
        sta     (_ivm_memhi),y

        jmp     pnext

op_Z:   USEY
        PARY

        lda     #0
        sta     (_ivm_memlo),y
        sta     (_ivm_memhi),y

        jmp     pnext

;;; T nn fi — tailcall.
;;; Copies the proxy's earlier params into fi's real ones.
;;; Jumps to fi's entry, reusing the current frame.
;;;
;;;   nn  parameter count of fi
;;;   fi  target function's vector
;;;
;;; ACC holds the last arg. The proxy vector isn't an operand: it's
;;; one constant for the whole program (_ivm_pvec, from h.pvec).
;;;
;;; Never falls through: control goes to fi's entry.
;;;
;;; Self-tail only for now: fi is always the live frame already, so
;;; its own params can't be written there directly — a later arg may
;;; still need an earlier one's old value, which is why \k stages them
;;; on the proxy instead (see recurse_vec in ivm-gen.c). Source of
;;; truth for the semantics: op_T in ivm.c.
op_T:
        ;; ipc -> nn fi, Y = 0
        FIXIPC

        ;; tail_nn = nn
        lda     (_ivm_ipc),y
        sta     tail_nn

        ;; tail_fi = fi; tail_nfp = fptab[fi]
        iny
        lda     (_ivm_ipc),y
        sta     tail_fi
        tay
        lda     (_ivm_fptab),y
        sta     tail_nfp

        ;; nn < 2: only the ACC arg, nothing to copy
        lda     tail_nn
        cmp     #2
        bcc     t_nocopy

        ;; tail_pfp = fptab[pvec]
        ldy     _ivm_pvec
        lda     (_ivm_fptab),y
        sta     tail_pfp
t_copy:

        ;; tail_dst = nfp + FR_ACC+1, tail_src = pfp + FR_ACC+1
        lda     tail_nfp
        clc
        adc     #FR_ACC+1
        sta     tail_dst
        lda     tail_pfp
        clc
        adc     #FR_ACC+1
        sta     tail_src

        ;; tail_cnt = nn - 1 (words left to copy)
        lda     tail_nn
        sec
        sbc     #1
        sta     tail_cnt

        ;; mem[dst++] = mem[src++], tail_cnt times
t_cploop:
        ldy     tail_src
        lda     (_ivm_memlo),y
        sta     tmp_lo
        lda     (_ivm_memhi),y
        sta     tmp_hi
        ldy     tail_dst
        lda     tmp_lo
        sta     (_ivm_memlo),y
        lda     tmp_hi
        sta     (_ivm_memhi),y

        inc     tail_src
        inc     tail_dst
        dec     tail_cnt
        bne     t_cploop

t_nocopy:
        ;; fp == nfp (self-tail): no return link to propagate
        lda     _ivm_fp
        cmp     tail_nfp
        beq     t_sameframe

        ;; mem[nfp+FR_RET] = mem[fp+FR_RET]
        ldy     _ivm_fp
        lda     (_ivm_memlo),y
        sta     tmp_lo
        lda     (_ivm_memhi),y
        sta     tmp_hi
        ldy     tail_nfp
        lda     tmp_lo
        sta     (_ivm_memlo),y
        lda     tmp_hi
        sta     (_ivm_memhi),y

        ;; mem[nfp+FR_PREV] = mem[fp+FR_PREV]
        lda     _ivm_fp
        clc
        adc     #FR_PREV
        tay
        lda     (_ivm_memlo),y
        sta     tmp_lo
        lda     (_ivm_memhi),y
        sta     tmp_hi
        lda     tail_nfp
        clc
        adc     #FR_PREV
        tay
        lda     tmp_lo
        sta     (_ivm_memlo),y
        lda     tmp_hi
        sta     (_ivm_memhi),y

t_sameframe:
        ;; mem[nfp+FR_ACC] = ACC (the last arg)
        lda     tail_nfp
        clc
        adc     #FR_ACC
        tay
        lda     _ivm_acc
        sta     (_ivm_memlo),y
        lda     _ivm_acc+1
        sta     (_ivm_memhi),y

        ;; fp = nfp
        lda     tail_nfp
        sta     _ivm_fp

        ;; ipc = callv[fi]
        lda     tail_fi
        asl     a
        tay
        lda     (_ivm_callv),y
        sta     _ivm_ipc
        iny
        lda     (_ivm_callv),y
        sta     _ivm_ipc+1

        ldy     #0
        jmp     xnext

;;; e nn pv vslot — APPLY, f nn pv vslot — tail APPLY (op_e/op_f in
;;; ivm.c): call the vector in mem[vslot]. Shares op_T's copy loop and
;;; tail: f is T with pv's frame as the proxy; e first links nfp
;;; (FR_RET = ipc+3, FR_PREV = fp) and sets fp = nfp, so T's tail
;;; sees a same-frame call and only stores ACC and enters.
op_e:
        lda     #0
        .byte   $2C             ; BIT abs: skips the lda #1
op_f:
        lda     #1
        sta     tail_cnt        ; 1: f (set for real only at t_copy)
        ;; ipc -> nn pv vslot, Y = 0
        FIXIPC

        ;; tail_nn = nn
        lda     (_ivm_ipc),y
        sta     tail_nn

        ;; tail_pfp = fptab[pv]
        iny
        lda     (_ivm_ipc),y
        tay
        lda     (_ivm_fptab),y
        sta     tail_pfp

        ;; tail_fi = mem[vslot] & $3F; tail_nfp = fptab[fi]
        ldy     #2
        lda     (_ivm_ipc),y
        tay
        lda     (_ivm_memlo),y
        and     #$3F
        sta     tail_fi
        tay
        lda     (_ivm_fptab),y
        sta     tail_nfp

        lda     tail_cnt
        bne     a_tail

        ;; mem[nfp+FR_RET] = ipc + 3
        ldy     tail_nfp
        lda     _ivm_ipc
        clc
        adc     #3
        sta     (_ivm_memlo),y
        lda     _ivm_ipc+1
        adc     #0
        sta     (_ivm_memhi),y

        ;; mem[nfp+FR_PREV] = fp
        iny
        iny
        lda     _ivm_fp
        sta     (_ivm_memlo),y
        lda     #0
        sta     (_ivm_memhi),y

        ;; fp = nfp
        lda     tail_nfp
        sta     _ivm_fp

a_tail:
        ;; nn < 2: only the ACC arg, nothing to copy
        lda     tail_nn
        cmp     #2
        bcs     :+
        jmp     t_nocopy
:       jmp     t_copy

;;; R vec nn fsz — the save; R vec|0x80 — the call (see op_R in
;;; ivm.c for the full semantics: the save pushes vec's frame and the
;;; proxy's staged args, the call stages args like T, marks FR_RET and
;;; enters vec; the matching pop happens at op_X).
;;;
;;; All of that runs in C (recurse_op, JSR'd below) over the same
;;; slice_lo/slice_hi this file reads — recursion is already far
;;; slower than a straight call, so there's nothing to gain
;;; hand-rolling it here the way T's copy loop is.
;;;
;;; This stub just folds Y into ipc: recurse_op reads the operands
;;; there and leaves ipc at what runs next.
op_R:
        ;; ipc -> vec ..., Y = 0
        FIXIPC
        jsr     _recurse_op

        ldy     #0
        jmp     xnext

;;; Y vv — mem[vv] = 1 (yes: a flag)
op_Y:   USEY
        PARY

        lda     #0
        sta     (_ivm_memhi),y
        lda     #1
        sta     (_ivm_memlo),y

        jmp     pnext

;;; C dest src — mem[dest]=mem[src]; ACC=value
op_C:   lda     (_ivm_ipc),y
        sta     tmp_hi              ; dest
        iny
	USEY
        lda     (_ivm_ipc),y
        tay                         ; src

        lda     (_ivm_memlo),y
        sta     tmp_lo
        lda     (_ivm_memhi),y
        tax                         ; hi

        ldy     tmp_hi              ; dest
        lda     tmp_lo
        sta     (_ivm_memlo),y
        sta     _ivm_acc
        txa
        sta     (_ivm_memhi),y
        sta     _ivm_acc+1

.if .not(ALTCODE)
        inc     _ivm_ipc
        bne     :+
        inc     _ivm_ipc+1
:
.endif
        jmp     pnext


;;; ============================================================
;;; Byte / pointer / indexed memory ops (added for C parity)
;;; ============================================================

;;; Mvv - malloc - (TODO: zero clean" == calloc)
op_M:   USEY

	;; get and save var index
	lda (_ivm_ipc),y
	sta tmp_lo

	;; load size
	lda _ivm_acc
	ldx _ivm_acc+1
	
	jsr _ivm_zalloc
	
	sta _ivm_acc
	stx _ivm_acc+1
	
	ldy tmp_lo
	sta (_ivm_memlo),y
	txa
	sta (_ivm_memhi),y
	
	jmp pnext

;;; Fvv - free
op_F:   USEY

	;; get and save var index
	lda (_ivm_ipc),y
	tay

	;; load pointer
	lda (_ivm_memhi),y
	tax
	lda (_ivm_memlo),y
	
	jsr _ivm_free
	
	lda #0
	sta (_ivm_memlo),y
	sta (_ivm_memhi),y
	
	jmp pnext

	
;;; mppvv - memset(pp, vv, ACC)
op_m:	
	USEY
	;; copy pointer to tmp1
	PARY

	lda (_ivm_memlo),y
	sta tmp_lo
	lda (_ivm_memhi),y
	sta tmp_hi

	;; get low byte value
.if ALTCODE
	ldy savey
	iny
	sty savey
.else
	ldy #1
.endif	
	lda (_ivm_ipc),y
	tay
	lda (_ivm_memlo),y

	;; get size
	ldy _ivm_acc		; lo
	ldx _ivm_acc+1		; hi = full pages

	;; tmp_hi += 
	pha

	txa			; NEW: start on the LAST page
	clc
	adc tmp_hi
	sta tmp_hi

	pla

	;; extremly *minimalistic* memset! 14 B !
	cpy #0
	beq op_m_page
op_m_loop:
	dey
	sta (tmp_lo),y
	bne op_m_loop
op_m_page:
	dec tmp_hi		; was: inc tmp_hi, above this label
	dex
	bpl op_m_loop

.if ALTCODE=0
        ; consume 1 operand bytes
        inc     _ivm_ipc
        bne     :+
        inc     _ivm_ipc+1
.endif

	jmp pnext


;;; lxx  ACC = low byte of slot xx  (hi := 0)
op_l:   USEY
        PARY
        lda     (_ivm_memlo),y
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1

        jmp     pnext


;;; sxx  slot xx := ACC & 0xff  (hi := 0)
op_s:   USEY
        PARY
        lda     _ivm_acc
        sta     (_ivm_memlo),y
        lda     #0
        sta     (_ivm_memhi),y

        jmp     pnext

;;; jxx  acc = mem[xx] = (uchar)(mem[xx] - 1)   (char --, hi := 0)
op_j:   USEY
        PARY
        lda     #$FF
        bne     bincdec         ; always

;;; ixx  acc = mem[xx] = (uchar)(mem[xx] + 1)   (char ++, hi := 0)
op_i:   USEY
        PARY
        lda     #1
bincdec:
        clc
        adc     (_ivm_memlo),y
        sta     (_ivm_memlo),y
        sta     _ivm_acc
        lda     #0
        sta     (_ivm_memhi),y
        sta     _ivm_acc+1

        jmp     pnext

;;; rxx  ACC = *(uchar*)PAR
op_r:   PARAX                       ; A=addr_lo, X=addr_hi
        sta     tmp_lo
        stx     tmp_hi
        ldy     #0
        lda     (tmp_lo),y
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1

        jmp     pnext

;;; wxx  *(uchar*)PAR = ACC & 0xff
op_w:   PARAX
        sta     tmp_lo
        stx     tmp_hi
        ldy     #0
        lda     _ivm_acc
        sta     (tmp_lo),y

        jmp     pnext

;;; tick - 'xx  ACC = *(uchar*)ptr;  ptr++   (ptr lives in slot xx)
op_ri:  USEY
        PARY                        ; Y = slot
        tya
        tax                         ; X = slot
        lda     (_ivm_memlo),y
        sta     tmp_lo
        lda     (_ivm_memhi),y
        sta     tmp_hi              ; tmp = current ptr
        ldy     #0
        lda     (tmp_lo),y
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1
        ;; ptr++
        inc     tmp_lo
        bne     :+
        inc     tmp_hi
:
        ;; write ptr back
        txa
        tay
        lda     tmp_lo
        sta     (_ivm_memlo),y
        lda     tmp_hi
        sta     (_ivm_memhi),y

        jmp     pnext

;;; comma - ,xx  *(uchar*)ptr = ACC;  ptr++
op_wi:  USEY
        PARY
        tya
        tax                         ; X = slot
        lda     (_ivm_memlo),y
        sta     tmp_lo
        lda     (_ivm_memhi),y
        sta     tmp_hi
        ldy     #0
        lda     _ivm_acc
        sta     (tmp_lo),y
        ;; ptr++
        inc     tmp_lo
        bne     :+
        inc     tmp_hi
:
        txa
        tay
        lda     tmp_lo
        sta     (_ivm_memlo),y
        lda     tmp_hi
        sta     (_ivm_memhi),y

        jmp     pnext

;;; @xx  ACC = *(ivmvar*)PAR     (word load via pointer in slot)
op_at:  PARAX
        sta     tmp_lo
        stx     tmp_hi
        ldy     #0
        lda     (tmp_lo),y
        sta     _ivm_acc
        iny
        lda     (tmp_lo),y
        sta     _ivm_acc+1

        jmp     pnext

;;; !xx  *(ivmvar*)PAR = ACC
op_bang: PARAX
        sta     tmp_lo
        stx     tmp_hi
        ldy     #0
        lda     _ivm_acc
        sta     (tmp_lo),y
        iny
        lda     _ivm_acc+1
        sta     (tmp_lo),y

        jmp     pnext

;;; ( aa ii   ACC = base[index]   (word elements, index*=2)
op_idxl:
.if ALTCODE=0
        ldy     #0
.endif
        lda     (_ivm_ipc),y        ; aa
        tax
        iny
	USEY
        lda     (_ivm_ipc),y        ; ii
        tay
        ; index *= 2
        lda     (_ivm_memlo),y
        asl     a
        sta     tmp_lo
        lda     (_ivm_memhi),y
        rol     a
        sta     tmp_hi
        ; base + (index*2)
        txa
        tay
        clc
        lda     (_ivm_memlo),y
        adc     tmp_lo
        sta     tmp_lo
        lda     (_ivm_memhi),y
        adc     tmp_hi
        sta     tmp_hi
        ; load word
        ldy     #0
        lda     (tmp_lo),y
        sta     _ivm_acc
        iny
        lda     (tmp_lo),y
        sta     _ivm_acc+1

.if ALTCODE=0
        ; consume 2 operands
        inc     _ivm_ipc
        bne     :+
        inc     _ivm_ipc+1
:
.endif

        jmp     pnext               ; pnext does the second ++


;;; )aa ii   base[index] = ACC
op_idxs:
.if ALTCODE=0
        ldy     #0
.endif
        lda     (_ivm_ipc),y        ; aa
        tax
        iny
        USEY
        lda     (_ivm_ipc),y        ; ii
        tay
        ; index *= 2
        lda     (_ivm_memlo),y
        asl     a
        sta     tmp_lo
        lda     (_ivm_memhi),y
        rol     a
        sta     tmp_hi
        ; base + (index*2)
        txa
        tay
        clc
        lda     (_ivm_memlo),y
        adc     tmp_lo
        sta     tmp_lo
        lda     (_ivm_memhi),y
        adc     tmp_hi
        sta     tmp_hi
        ; store ACC
        ldy     #0
        lda     _ivm_acc
        sta     (tmp_lo),y
        iny
        lda     _ivm_acc+1
        sta     (tmp_lo),y

.if ALTCODE=0
        ; consume 2 operands
        inc     _ivm_ipc
        bne     :+
        inc     _ivm_ipc+1
:
.endif

        jmp     pnext


;;; R aa ii  ACC = ((uchar*)mem[aa])[mem[ii]]
;;; W aa ii        ((uchar*)mem[aa])[mem[ii]] = lo(ACC)
.macro BELEM            ; -> (tmp_lo),Y = &base[idx]
        lda     (_ivm_ipc),y        ; aa
        tax

	;; load index ii
        iny
	USEY
        lda     (_ivm_ipc),y        ; ii
        tay

        lda     (_ivm_memlo),y
        sta     tmp_lo              ; idx lo
        lda     (_ivm_memhi),y
        sta     tmp_hi              ; idx hi

	;; read base aa
        txa
        tay
        lda     (_ivm_memhi),y
	;; add to ii
        clc
        adc     tmp_hi
        sta     tmp_hi              ; base hi + idx hi
        lda     (_ivm_memlo),y
        tay                         ; Y = base lo
.endmacro

;;; 
.macro P2NEXT
   .if ALTCODE=0
        inc     _ivm_ipc
        bne     :+
        inc     _ivm_ipc+1
:
  .endif

        jmp     pnext

.endmacro


op_bidxl:
	USEY
        BELEM
        lda     (tmp_lo),y
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1

        P2NEXT

op_bidxs:
	USEY
        BELEM
        lda     _ivm_acc
        sta     (tmp_lo),y

        P2NEXT
	
	

;;; ACC = -1  or 0xFF or TRUE (forth/basic)
op_9:   lda     #$FF
        sta     _ivm_acc
        sta     _ivm_acc+1

        jmp     xnext

op_not: lda     _ivm_acc
        ora     _ivm_acc+1
        beq     op_acc1
        ;; fall-through to 0
;;; ACC = 0
op_0:   lda     #0
        sta     _ivm_acc
        sta     _ivm_acc+1

        jmp     xnext

;;; ACC = 1 (no operand)
op_acc1:
        lda     #1
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1

        jmp     xnext

;;; set 0/1 then pnext (consume PAR)
op_acc0p:
        lda     #0
        sta     _ivm_acc
        sta     _ivm_acc+1

        jmp     pnext

op_acc1p:
        lda     #1
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1

        jmp     pnext

;;; < = >  unsigned compare → 0/1
;;; TODO: just use them directly?
;;; no need to store in tmp, as CMP ADC SBC can be done directly
;;; using ADC (zp),Y so.... No need using PARAX....

;;; acc == mem[xx]
op_eq:  USEY
        PARY

        lda     (_ivm_memlo),y
        cmp     _ivm_acc
        bne     op_acc0p
        lda     (_ivm_memhi),y
        cmp     _ivm_acc+1
        bne     op_acc0p
        beq     op_acc1p

;;; acc < mem[xx]
op_lt:  USEY
        PARY

        lda     _ivm_acc
        cmp     (_ivm_memlo),y
        lda     _ivm_acc+1
        sbc     (_ivm_memhi),y
        bcc     op_acc1p
        bcs     op_acc0p

;;; acc > mem[xx]
op_gt:  USEY
        PARY

        lda     (_ivm_memlo),y
        cmp     _ivm_acc
        lda     (_ivm_memhi),y
        sbc     _ivm_acc+1
        bcc     op_acc1p
        bcs     op_acc0p



;;; Ixx  acc = ++mem[xx]
op_I:   USEY
        PARY
	;; (there is no inc (),y)

        ;; lo += 1
        clc
        lda     (_ivm_memlo),y
        adc     #1
I_st:
        sta     (_ivm_memlo),y
        sta     _ivm_acc

        ;;  hi += Carry
        lda     (_ivm_memhi),y
        adc     #0
        sta     (_ivm_memhi),y
        sta     _ivm_acc+1

        jmp     pnext

;;; Hxx  acc = mem[xx] += 2   (int* ++)
op_H:   USEY
        PARY

        clc
        lda     (_ivm_memlo),y
        adc     #2
        jmp     I_st

;;; Jxx  acc = --mem[xx]
op_J:   USEY
        PARY

        sec
        lda     (_ivm_memlo),y
        sbc     #1
        sta     (_ivm_memlo),y
        sta     _ivm_acc
        lda     (_ivm_memhi),y
        sbc     #0
        sta     (_ivm_memhi),y
        sta     _ivm_acc+1
        jmp     pnext

;;; A bb ii jj  swap ((word*)mem[bb])[mem[ii]] and [mem[jj]]; acc = old [ii]
;;; (t = a[i]; a[i] = a[j]; a[j] = t;)
op_A:
.if ALTCODE=0
        ldy     #0
.endif
        lda     (_ivm_ipc),y    ; bb
        sta     swpb
        iny
        lda     (_ivm_ipc),y    ; ii
        sta     swpi
        iny
        sty     savey           ; at jj: pnext skips it
        lda     (_ivm_ipc),y    ; jj
        ldx     swpb
        jsr     elem_adr        ; tmp = &base[j]
        lda     tmp_lo
        sta     swp2
        lda     tmp_hi
        sta     swp2+1
        lda     swpi
        ldx     swpb
        jsr     elem_adr        ; tmp = &base[i]

        ldy     #1              ; hi
        lda     (tmp_lo),y
        tax
        lda     (swp2),y
        sta     (tmp_lo),y
        txa
        sta     (swp2),y
        sta     _ivm_acc+1
        dey                     ; lo
        lda     (tmp_lo),y
        tax
        lda     (swp2),y
        sta     (tmp_lo),y
        txa
        sta     (swp2),y
        sta     _ivm_acc

.if ALTCODE=0
        ; consume 2 of the 3 operand bytes (pnext: the 3rd)
        inc     _ivm_ipc
        bne     :+
        inc     _ivm_ipc+1
:       inc     _ivm_ipc
        bne     :+
        inc     _ivm_ipc+1
:
.endif
        jmp     pnext

;;; a ll ii  ACC = ((uchar*)mem[ll])[mem[ii]] | ((uchar*)mem[ll+1])[mem[ii]] << 8
;;; b ll ii  the same, written: a striped word array (an array of structs'
;;;          field: its lo bytes at mem[ll], its hi bytes at mem[ll + 1])
;;; SELEM: (tmp_lo),Y = &lo[ii] (Y saved in swpi), (swp2),Y = &hi[ii]: as
;;;   BELEM, ptr = (idx lo, base hi + idx hi), Y = base lo. Inline: a b are
;;;   as fast as ( )
.macro SELEM
.if ALTCODE=0
        ldy     #0
.endif
        lda     (_ivm_ipc),y        ; ll
        tax
        iny
        USEY                        ; at ii: pnext skips it
        lda     (_ivm_ipc),y        ; ii
        tay
        lda     (_ivm_memlo),y      ; idx lo: both pointers' lo
        sta     tmp_lo
        sta     swp2
        lda     (_ivm_memhi),y      ; idx hi
        sta     swpb
        txa                         ; ll: the lo plane
        tay
        lda     (_ivm_memhi),y
        clc
        adc     swpb
        sta     tmp_hi
        lda     (_ivm_memlo),y
        sta     swpi
        iny                         ; ll + 1: the hi plane
        lda     (_ivm_memhi),y
        clc
        adc     swpb
        sta     swp2+1
        lda     (_ivm_memlo),y
        tay
.endmacro

op_a:   SELEM
        lda     (swp2),y
        sta     _ivm_acc+1
        ldy     swpi
        lda     (tmp_lo),y
        sta     _ivm_acc
        P2NEXT

op_b:   SELEM
        lda     _ivm_acc+1
        sta     (swp2),y
        ldy     swpi
        lda     _ivm_acc
        sta     (tmp_lo),y
        P2NEXT

;;; tmp = mem[X] + 2 * mem[A]   (A = index slot, X = base slot; Y used)
elem_adr:
        tay
        lda     (_ivm_memlo),y
        asl     a
        sta     tmp_lo
        lda     (_ivm_memhi),y
        rol     a
        sta     tmp_hi
        txa
        tay
        clc
        lda     (_ivm_memlo),y
        adc     tmp_lo
        sta     tmp_lo
        lda     (_ivm_memhi),y
        adc     tmp_hi
        sta     tmp_hi
        rts

;;; Uab  mem[a] += mem[b]; acc = mem[a]
op_U:   USEY
	;; read first parameter
        lda     (_ivm_ipc),y

        sta     tmp_hi              ; a
        iny
	sty     savey

        lda     (_ivm_ipc),y
        tay                         ; b
        
        lda     (_ivm_memlo),y
        sta     tmp_lo              ; B.lo

        lda     (_ivm_memhi),y
        tax                         ; B.hi

        ldy     tmp_hi		; a
        clc
        lda     (_ivm_memlo),y	; A
        adc     tmp_lo		; +B.lo
        sta     (_ivm_memlo),y	; A.lo   := A.lo + B.lo
        sta     _ivm_acc	; ACC.lo := A.lo

        txa			; B.hi
        adc     (_ivm_memhi),y
        sta     (_ivm_memhi),y	; A.hi   := B.hi + A.hi
        sta     _ivm_acc+1	; ACC.hi := A.hi

.if .not(ALTCODE)
        ; consume 1 operand bytes
        inc     _ivm_ipc
        bne     :+
        inc     _ivm_ipc+1
:
.endif
        jmp     pnext 		; this does the second



;;; conditional Goto: if (acc > 0) ipc += delta; ALWAYS pnext to skip delta
;;; (matches C: if (acc>0) ipc+=*ipc; goto pnext;)
;;; FIXIPC → ipc at delta, Y=0. sty savey so pnext's ldy savey/iny works.
;;; 
;;; TODO: replace usage by rjmp, or make it an FUSED LOOP:
;;; TODO: Giiuuee (ii=index var, uu=upper limit pascal, ee== rjmp end)

.if ALTCODE

op_G:
        ;; test if acc > 0 (signed: not neg and not zero)
        lda     _ivm_acc+1      ; hi
        bmi     gskip
        ;; pos: is it > 0 ?
        ora     _ivm_acc
        beq     gskip
	
        ;; _ delta: always
gyes:
        ;; ok: acc > 0: ipc += delta (ipc still points at delta)
	FIXIPC
	PARY

gskip:	
	;; skip parameter (or 0th jump byte)
	iny
        jmp     xnext           ; both paths: consume delta

.else ; !ALT_CODE
	
op_G:
        FIXIPC                  ; ipc at delta, Y=0
        sty     savey           ; savey=0
        
;        .if TRACE
;        lda     #10     
;        jsr     _putchar
;        ldy     savey
;        .endif ; TRACE
        
        ;; test if acc > 0 (signed: not neg and not zero)
        lda     _ivm_acc+1      ; hi
        bmi     gskip
        ;; pos: is it > 0 ?
        ora     _ivm_acc
        beq     gskip

        ;; ok: acc > 0: ipc += delta (ipc still points at delta)
gyes:
        lda     (_ivm_ipc),y
        clc
        adc     _ivm_ipc
        sta     _ivm_ipc
        bcc     gskip
        inc     _ivm_ipc+1
gskip:
        jmp     pnext           ; both paths: consume delta


.endif ; !ALT_CODE
	
	
;;; _ delta: forward, always
op__:
        FIXIPC
        jmp     gyes

op_B:
        FIXIPC                  ; Y=0
        sty     savey
        
        lda     _ivm_ipc
        sec
        sbc     (_ivm_ipc),y
        sta     _ivm_ipc
        bcs     :+
        dec     _ivm_ipc+1
:
        jmp     pnext

	

;;; ------------------------------------------------------------
;;; t v u oo   — counting-up for test (at top), u: same but v < u
;;;   acc = mem[v]
;;;   if (acc <= mem[u])  ipc += 3;          // enter body
;;;   else                ipc += 2 + oo;     // exit (G-style)
;;; ------------------------------------------------------------

;;; ------------------------------------------------------------
;;; n back  — next of counting-up for
;;;   tpc = ipc - back + 1     ; → address of the 't'
;;;   acc = ++mem[tpc[1]]       ; v
;;;   if (acc > mem[tpc[2]]) fall out
;;;   else ipc = tpc + 4        ; body
;;; ------------------------------------------------------------

;;; (- 9345 6577) = 2768 enabled OPFOR=2
;;; (- 9201 6577) = 2624 OPFOR=0
;;; (- 2768 2624) = 144 bytes (x 2 for j m)



.if ALTCODE=1
;;;  about 100 bytes exatly!

op_u:				;; same, but < (t_skip_load)
op_t:
	FIXIPC
	
        ;; Entry: Y points to arg 1 ('v'). No FIXIPC needed!
        lda     (_ivm_ipc),y
        tay
        LOAD_SLOT_Y             ; _ivm_acc = mem[v]
        jmp     t_skip_load

op_t_step:
;;; 2272806 - test.ivm start
;;; 2262309 - op_t_step opt
;;; 2262643 - FIXIPC at op_t enter
;;; 2248522 - FIXIPC  (/ 2272806 2248522.0) = 1.1% faseter
;;; 2248266 - correct exit
;;; 2248783 - hmmm, not clear. lol
	
;;; 24 B  45c
        ;; Entry from op_n: _ivm_ipc points to 'v', so Y = 0!
        ldy     #0
        lda     (_ivm_ipc),y
        tay

        ;; mem[v]++ and keep result in _ivm_acc (no X register, no branch!)
        lda     (_ivm_memlo),y
        clc
        adc     #1
        sta     _ivm_acc
        sta     (_ivm_memlo),y

        lda     (_ivm_memhi),y
        adc     #0
        sta     _ivm_acc+1
        sta     (_ivm_memhi),y

t_skip_load:
	;; get u parameter memory location
	ldy     #1
	sty     savey
        lda     (_ivm_ipc),y
        tay

	;; acc <= mem[u]
        lda     (_ivm_memlo),y
        cmp     _ivm_acc
        lda     (_ivm_memhi),y
        sbc     _ivm_acc+1
        bcc     t_exit

	;; 'u' (<): equal is out too. Only then read the op at ipc-1
        lda     (_ivm_memlo),y
        cmp     _ivm_acc
        bne     t_enter
        lda     (_ivm_memhi),y
        cmp     _ivm_acc+1
        bne     t_enter
        lda     _ivm_ipc
        sec
        sbc     #1
        sta     tmp_lo
        lda     _ivm_ipc+1
        sbc     #0
        sta     tmp_hi
        ldy     #0
        lda     (tmp_lo),y
        cmp     #'u'
        beq     t_exit

t_enter:
	;; go to next op (skip jump offset)
	;;  TODO: comically we can add or remove 1 here!
	;;  #3 #2 works - probably jups to low load bytes
	ldy     #3		; body = &v + 3
        jmp     xnext

.if 1				
t_exit:
        ldy     #2
        lda     (_ivm_ipc),y    ; oo
        clc
        adc     #3              ; end = &v + 3 + oo  ('n back' already inside oo)
        tay
        bcc     :+
        inc     _ivm_ipc+1      ; oo >= 253: carry into ipc
:
	jmp     xnext
.else	
t_exit:
	ldy     #2
        lda     (_ivm_ipc),y    ; A = exit_offset ($02)
	tay
	;; skip "nXX" instruction (TODO: bake into offset!)
	iny
	iny
	;;  TODO: comilcally we can remove next line here
	;;     - probably jups to low load bytes
	iny
	
	jmp     xnext
.endif

;;; LOOP_NEXT back
op_n:
;;; 16c - FAST JUMP if started at Y=0 !
        tya
	clc
	adc #2
	;; Evaluaate if we can remove this
	;; but that would subtrace 1 more?
        sec
	;; delta = (Y - offset arg)
        sbc     (_ivm_ipc),y 
	;; if equal go next step where Y will be RESET to 0
        beq     op_t_step

op_n_do_the_math:
;;; +10 +
	;; Y = delta, don't need update ipc low
        bcs     :+
        dec     _ivm_ipc+1
:
	tay
	FIXIPC

        jmp     op_t_step

;;; ------------------------------------------------------------
;;; v a #k oo  — if (mem[a] == k) on (body), else skip oo (as t u),
;;;   k an inline byte (hi must be 0); acc = mem[a]
;;; (ALTCODE=1 only: savey, anext)
;;; ------------------------------------------------------------
op_v:
        FIXIPC                  ; ipc -> a, Y = 0
        sty     savey           ; anext counts from here
        lda     (_ivm_ipc),y
        tay
        LOAD_SLOT_Y             ; _ivm_acc = mem[a], A = lo, X = hi
        ldy     #1
        cmp     (_ivm_ipc),y
        bne     v_skip
        txa
        bne     v_skip
        lda     #3              ; equal: the body
        jmp     anext
v_skip: ldy     #2
        lda     (_ivm_ipc),y    ; oo
        clc
        adc     #3
        bcc     :+
        inc     _ivm_ipc+1
:       jmp     anext


;;; ------------------------------------------------------------
;;; V dd ss zz: memmove(dd, ss, zz), ACC = dd.  $ vv: strlen(vv).
;;; x id a / y id a b: id(a, [b,] ACC), cc65's (lib_v, id 16 on, as
;;; ivm.c's ivm_libv). As cc65 calls: the arguments pushed, the last in AX
;;; (ALTCODE=1 only: savey, anext)
;;; ------------------------------------------------------------
;;; AX = mem[the slot operand Y]
slotax: lda     (_ivm_ipc),y
        tay
        lda     (_ivm_memhi),y
        tax
        lda     (_ivm_memlo),y
        rts

op_V:   FIXIPC                          ; ipc -> dd ss zz, Y = 0
        sty     savey
        jsr     slotax                  ; dd: ACC, the 1st argument
        sta     _ivm_acc
        stx     _ivm_acc+1
        jsr     pushax
        ldy     #1
        jsr     slotax
        jsr     pushax
        ldy     #2
        jsr     slotax
        jsr     _memmove
        lda     #3
        jmp     anext

op_dollar:
        FIXIPC
        sty     savey
        jsr     slotax
        jsr     _strlen
        sta     _ivm_acc
        stx     _ivm_acc+1
        lda     #1
        jmp     anext

op_y:   FIXIPC                          ; ipc -> id a b
.ifdef IVM_LISP
        lda     (_ivm_ipc),y            ;; y 42 43: closures (clo_op)
        cmp     #XY_LISP
        bcc     :+
        jmp     x_clo
:
.endif
        sty     savey
        iny
        jsr     slotax                  ; a
        jsr     pushax
        ldy     #2                      ; b
        lda     #3                      ; its bytes
        bne     xycall                  ; (always)
op_x:   FIXIPC                          ; ipc -> id a
        sty     savey
        ;; x 0 name: #TIMED, nothing here (ACC kept)
        lda     (_ivm_ipc),y
        bne     :+
        lda     #2
        jmp     anext
        ;; x 1 a: ACC = the clock, a 0: ms, else us
:       cmp     #XY_CLOCK
        bne     :++
        iny
        lda     (_ivm_ipc),y
        beq     :+
        jsr     _opclocku
        jmp     x_clk
:       jsr     _opclock
x_clk:  sta     _ivm_acc
        stx     _ivm_acc+1
        lda     #2
        jmp     anext

        ;; x 3 a: ACC += mem[a] words (XY_PTR: 2 bytes), added twice
:       cmp     #XY_PTR
        bne     :+
        iny
        lda     (_ivm_ipc),y
        tay
        clc
        lda     _ivm_acc
        adc     (_ivm_memlo),y
        sta     _ivm_acc
        lda     _ivm_acc+1
        adc     (_ivm_memhi),y
        sta     _ivm_acc+1
        clc
        lda     _ivm_acc
        adc     (_ivm_memlo),y
        sta     _ivm_acc
        lda     _ivm_acc+1
        adc     (_ivm_memhi),y
        sta     _ivm_acc+1
        lda     #2
        jmp     anext

        ;; x 2, x 4 .. x 15 a: ACC = 0 (x 2, (gc x): no GC here yet, its
        ;; live cells 0; the rest: none). Not lib_v's: its ids from 16
:       cmp     #16
        bcs     :+
        lda     #0
        sta     _ivm_acc
        sta     _ivm_acc+1
        lda     #2
        jmp     anext
:
.ifdef IVM_LISP
        cmp     #XY_LISP
        bcs     x_lisp
.endif
        iny                             ; a
        lda     #2
xycall: sta     tmp_hi                  ; (operand bytes)
        jsr     slotax                  ; the last slot argument
        jsr     pushax
        ldy     #0
        lda     (_ivm_ipc),y            ; id: its routine
        sec
        sbc     #16
        asl
        tay
        lda     lib_v,y
        sta     libjmp+1
        lda     lib_v+1,y
        sta     libjmp+2
        lda     _ivm_acc                ; ACC: the last argument
        ldx     _ivm_acc+1
        jsr     libjmp
        sta     _ivm_acc
        stx     _ivm_acc+1
        lda     tmp_hi
        jmp     anext
libjmp: jmp     $FFFF                   ; patched: the routine

lib_v:  .word   _strcmp, _strncmp, _memcmp, _strchr, _memchr
        .word   _strcpy, _strncpy, _ivm_write
.ifdef CSV_READ
        .word   x_csvread, _csv_print, x_csvopen  ;; 24 25 26
.else
        .word   x_none, _csv_print, x_none        ;; 24 26: CSV_READ
.endif

;;; x 24 a / x 26 a: csv_read(mem[a]) / csv_open: one argument, the
;;; pushed one (ACC dropped)
.ifdef CSV_READ
x_csvread:
        jsr     popax
        jmp     _csv_read
x_csvopen:
        jsr     popax
        jmp     _csv_open
.endif

;;; x 24 / x 26 without CSV_READ: $FFFF (ivm.c ivm_lib). Pops the pushed
;;; argument, as a cc65 callee does
x_none: jsr     popax
        lda     #$FF
        tax
        rts

.ifdef IVM_LISP
;;; x 32 a / x 33 a: nth / nthcdr, n = mem[a], into the : loop
;;; (C: 1 nthcdr). pnext: past a
x_lisp: cmp     #XY_CLOSURE
        beq     x_clo
        cmp     #XY_CLOCOPY
        beq     x_clo
        cmp     #XY_NTHCDR+1
        bcs     x_lib
        lsr     a
        iny
        sty     savey
        jsr     slotax
        inx
        stx     swpi
        tax
        jmp     colon_nth

;;; x 34 a .. x 37 a: length member assoc equal (ivm-lisp.asm), LK = mem[a],
;;; AX = ACC. pnext: past a
x_lib:  cmp     #XY_INTERN
        bcs     x_safe
        sbc     #XY_LENGTH-1            ;; C 0: - 1 more
        asl     a
        tax
        lda     x_libv,x
        sta     x_jmp+1
        lda     x_libv+1,x
        sta     x_jmp+2
        iny
        sty     savey
        jsr     slotax
        sta     LK
        stx     LK+1
        lda     _ivm_acc
        ldx     _ivm_acc+1
        jsr     x_jmp
        sta     _ivm_acc
        stx     _ivm_acc+1
        jmp     pnext
x_jmp:  jmp     $FFFF                   ;; patched: the routine
x_libv: .word   _oplength, _opmember, _opassoc, _opequal

;;; x 38 a .. x 40 a: intern prin1 readline (l.bnf SAFE), in C: ivm.c
;;; ivm_lisplib(id, mem[a], ACC), by ivm-lib.asm's. pnext: past a
x_safe: cmp     #XY_LAST+1
        bcc     :+
        jmp     op_bad
:       jsr     pusha                   ;; id (Y lost)
        ldy     savey
        iny
        sty     savey
        jsr     slotax
        jsr     pushax                  ;; mem[a]
        lda     _ivm_acc
        ldx     _ivm_acc+1
        jsr     _ivm_lisplib
        sta     _ivm_acc
        stx     _ivm_acc+1
        jmp     pnext

;;; x 41 d / x 44 d / y 42 n f / y 43 n d: closures, in C (clo_op: ipc
;;; at the id, it leaves ipc at what runs next)
x_clo:  jsr     _clo_op
        ldy     #0
        jmp     xnext

.include "ivm-lisp.asm"
.endif

.endif ; ALTCODE



.if ALTCODE=0
;;; 34 Bytes saved compared to OPFOR=1


;;; TODO: only works if NOT ALTCODE

;;; ALL CHANGES:
;;;   saves 24 bytes, lol
;;;  (- 1 (/ 4866569 4926832.0)) = 1.2% faster !
;;;  (- 1 (/ 4806464 4926832.0)) = 2.44% (upfront load ax)
op_u:				;; same, but < (t_skip_load)
op_t:
;;; This entry point is only used the first time.
;;; During the loop it enters from op_n in op_t_step

;;; 74 B 

	;; load acc = mem[v]
	USEY
	PARY			
        LOAD_SLOT_Y

	jmp     t_skip_load

;;; Entry point from op_n! saves bytes
op_t_step:
;;; --- 25 b 46c

	PARAX			; 10 B  21c

	;; +1
	clc
	adc     #1
	bcc     :+
	inx
:	

	sta     _ivm_acc
	stx     _ivm_acc+1

	sta     (_ivm_memlo),y
	txa
	sta     (_ivm_memhi),y

;;; We want to compare acc <= mem[u]
op_t_cmp:

t_skip_load:	
        ldy     #1
        lda     (_ivm_ipc),y
        tay

	;; acc <= mem[u] ?
	;; NAH: NOT( mem[u] < acc )
        lda     (_ivm_memlo),y
        cmp     _ivm_acc
        lda     (_ivm_memhi),y
        sbc     _ivm_acc+1
        bcc     t_exit

	;; 'u' (<): equal is out too. Only then read the op at ipc-1
        lda     (_ivm_memlo),y
        cmp     _ivm_acc
        bne     t_enter
        lda     (_ivm_memhi),y
        cmp     _ivm_acc+1
        bne     t_enter
        lda     _ivm_ipc
        sec
        sbc     #1
        sta     tmp_lo
        lda     _ivm_ipc+1
        sbc     #0
        sta     tmp_hi
        ldy     #0
        lda     (tmp_lo),y
        cmp     #'u'
        beq     t_exit

t_enter:
	lda     #3
	jmp     anext

t_exit:
        ldy     #2
        lda     (_ivm_ipc),y        ; oo

;;; TODO: can forward jumps be made to take this into account!
;;; 7 B  7c (11c) - but only save during exit loop
        clc
	adc     #3
	bcc     :+
	inc     _ivm_ipc+1
:	
	jmp     anext


;;; (for) next - dispatches to a looping-step-compare op
;;; like i<=N !j k<N
op_n:
.if ALTCODE=1
;or... 12c ... 
;;; On entry: X holds the opcode ($C0..$FF), Y holds current loop offset
op_n_short:
;;; 10c  5 B
	tya
	cmp (_ivm_ipc),y
	;; We're where we can just 
	beq op_t_step  		; always (and at dest set Y=0)
.endif

op_n_compute:	
	;; we're not the inner loop - pay the cost
;;; 23 B  27c f+ this: (FIXIPC + USEY: 12 b  15c +  2 b  3c)
	;; basically op_B except the jmp next
	;; is shortcut to inside op_t
        FIXIPC                  ; Y=0 ; 
	USEY

	ldy     #0
        lda     _ivm_ipc
        sec
        sbc     (_ivm_ipc),y
        bcs     :+
        dec     _ivm_ipc+1
:	
;;; TODO: look at adjusting \m .. B so 
;;;   no need add 2
;;; 7 B  7c (11c) TODO: used for EVERY LOOP!
	clc
	adc     #2 		; our own length!
	bcc     :+
	inc     _ivm_ipc+1
:	

        sta     _ivm_ipc

;;; TODO: specialized dispatch depending on receiver op!
	jmp     op_t_step


.endif ; ALTOCODE=0
	

;;; TODO:
	
;;; (down-loop, zero-test form: no op yet, 'u' is the < loop)
;;; m delta  — next (does --)
;;; (same structure, lengths 3 / 1)
;;; ------------------------------------------------------------
;op_u:
        ; analogous to op_t but only one limit test (acc != 0)
        ; enter: ipc += 2
        ; exit:  ipc += 1 + oo

       ; analogous to op_n but -- and length 3
	
	


;;; NOP - SPACE
op_sp:
.if ALTCODE=0
op_del:                 ;; DEL: NOP here
.endif
	jmp     xnext

.if ALTCODE
;;; DEL (127): re-base ipc (the compiler puts one every 124 bytes)
op_del:
	FIXIPC
	jmp     xnext
.endif


;;; \x: the extended ops (ivm.c's table) in ivm-lib.asm (_opbsl): _ivm_op = x,
;;; _ivm_par = mem[the next byte] (unused when x has no slot). _opbsl: A =
;;; the bytes after the \ (1 / 2). ALTCODE=1 (Y: the offset), else bad op
.if ALTCODE=1
op_bslash:
        USEY                    ; savey: at x
        lda     (_ivm_ipc),y
        sta     _ivm_op
        iny
        lda     (_ivm_ipc),y    ; its slot
        tay
        lda     (_ivm_memlo),y
        sta     _ivm_par
        lda     (_ivm_memhi),y
        sta     _ivm_par+1
        jsr     _opbsl
        clc
        adc     savey
        tay
        jmp     xnext
.endif

;;; mul/div/mod: ivm-lib.asm's (_opvm*), PAR in _ivm_par
op_mul: PARAX
        sta     _ivm_par
        stx     _ivm_par+1
        jsr     _opvmmul

        jmp     pnext

op_div: PARAX
        sta     _ivm_par
        stx     _ivm_par+1
        jsr     _opvmdiv

        jmp     pnext

op_mod: PARAX
        sta     _ivm_par
        stx     _ivm_par+1
        jsr     _opvmmod

        jmp     pnext


;;;  ops implemented here

op_and: PARAX
        and     _ivm_acc
        sta     _ivm_acc
        txa
        and     _ivm_acc+1
        sta     _ivm_acc+1

        jmp     pnext

op_or:  PARAX
        ora     _ivm_acc
        sta     _ivm_acc
        txa
        ora     _ivm_acc+1
        sta     _ivm_acc+1

        jmp     pnext

op_xor: PARAX
        eor     _ivm_acc
        sta     _ivm_acc
        txa
        eor     _ivm_acc+1
        sta     _ivm_acc+1

        jmp     pnext


;;; print ACC as unsigned decimal
op_dot: USEY
	jsr     _opputnum

        jmp     ynext

;;; getchar(ACC) - opcode 'K'
op_K:	USEY
	jsr    	_getchar
	sta     _ivm_acc
	stx     _ivm_acc+1		;; EOF: $FFFF (not $00FF, a char)
	
	jmp     ynext
	
;;; newline
op_N:   USEY
	lda     #10
        jsr     _putchar
	;; TODO: jsr _nl

        jmp     ynext

;;; putchar(ACC) — opcode 'E'
op_E:   USEY
        lda     _ivm_acc
        jsr     _putchar

        jmp     ynext

;;; 'O:' - inline putchar
op_O:   USEY
	lda     (_ivm_ipc),y
        jsr     _putchar

        jmp     pnext


;;; TOOD: P print string from ACC
op_P:
	USEY
:	
	ldy     #0		; each loop!
        lda     (_ivm_acc),y
        beq     :+
        jsr     _putchar	; putchar trashes registers

	;; ipc++
        inc     _ivm_acc
        bne     :-
        inc     _ivm_acc+1
        bne     :-
:	
	jmp 	ynext
	

;;; " print string at ipc until 0
op_str:
	FIXIPC
strlp:
	ldy     #0		; each loop!
        lda     (_ivm_ipc),y
        beq     :+
        jsr     _putchar	; putchar trashes registers

	;; ipc++
        inc     _ivm_ipc
        bne     strlp
        inc     _ivm_ipc+1
        bne     strlp
:	
	;; Y=0 standing at \0
.if ALTCODE
	iny

	jmp     xnext
.else
	jmp     pnext
.endif	

.ifdef IVM_LISP
;;; # lisp number: ACC &= ~1 (#TIMED is x 0 name, see op_x)
op_hash:
        lda     _ivm_acc
        and     #$FE
        sta     _ivm_acc
        jmp     xnext

.if ALTCODE
;;; c vv: ACC = cons(mem[vv], ACC)
;;; The lib's cons and its GC (ivm-lib.asm _opcons, IVM_LIBGC): JT the
;;; car, AX the cdr. Nothing on the C stack.
op_c:   PARAX
        sta     JT                      ;; the car
        stx     JT+1
        lda     _ivm_acc                ;; the cdr
        ldx     _ivm_acc+1
        jsr     _opcons
        sta     _ivm_acc
        stx     _ivm_acc+1
        jmp     pnext

;;; D vv: ACC = cdr(mem[vv])   d: ACC = cdr(ACC). No cons check
;;; D: ACC = mem[vv], savey past vv, into d (ACC the pointer)
op_D:   lda     (_ivm_ipc),y            ; vv
        iny
        sty     savey
        tay
        lda     (_ivm_memlo),y
        sta     _ivm_acc
        lda     (_ivm_memhi),y
        sta     _ivm_acc+1
        jmp     cdracc

op_d:   USEY
cdracc: ldy     #IVMVAR
        lda     (_ivm_acc),y
        tax
        iny
        lda     (_ivm_acc),y
        sta     _ivm_acc+1
        stx     _ivm_acc
        jmp     ynext

;;; g oo: jump forward oo if ACC isn't a cons (...11)
op_g:   lda     _ivm_acc
        and     #3
        cmp     #3
        beq     :+
        jmp     gyes
:       iny                             ; a cons: past oo
        jmp     xnext

;;; : nn (: 7# vv) - the lisp ops, inline. As ivm.c ivm_colon.
;;;
;;;   nn  bit 7: C..R, its steps from bit 6 (0 car, 1 cdr), then a 1
;;;       else the op in the top nibble, n in the low one:
;;;       0# nothing, 1# add, 2# shr, 3# shl, 4# nth, 5# nthcdr,
;;;       6# slot-get, 7# slot-set
;;;   vv  slot-set's pointer, mem[vv]
;;;
;;; nil's car / cdr: $00-$03 are 0s, no cons test.
op_colon:
        USEY
        lda     (_ivm_ipc),y            ; nn
        bpl     colon_ops

        ;; swpi = the steps (bit 7 next), walk ACC in place
        asl     a
        sta     swpi

        ;; a step: C = car 0 / cdr 1, none left but the 1: done
cxr_step:
        asl     swpi
        beq     cxr_done
        ldy     #0
        bcc     :+
        ldy     #IVMVAR
:       lda     (_ivm_acc),y
        tax
        iny
        lda     (_ivm_acc),y
        sta     _ivm_acc+1              ; hi first: lo still read via ACC
        stx     _ivm_acc
        jmp     cxr_step

cxr_done:
        jmp     pnext

        ;; 0#: nothing. add# first (1+ 1-): + n, 0: - 1
colon_ops:
        cmp     #$10
        bcc     colon_next
        cmp     #$20
        bcs     colon_more
        and     #$0F
        beq     colon_dec
        clc
        adc     _ivm_acc
        sta     _ivm_acc
        bcc     colon_next
        inc     _ivm_acc+1
colon_next:
        jmp     pnext
colon_dec:
        lda     _ivm_acc
        bne     :+
        dec     _ivm_acc+1
:       dec     _ivm_acc
        jmp     pnext

        ;; the rest: nn's top nibble picks the op, X = n (the low one)
colon_more:
        and     #$0F
        tax
        lda     (_ivm_ipc),y
        lsr     a
        lsr     a
        lsr     a
        lsr     a
        cmp     #4
        bcs     colon_list

        ;; shr# shl#: n times (C: 1 shl)
        lsr     a
        txa
        beq     colon_next
        bcs     colon_shl
colon_shr:
        lsr     _ivm_acc+1
        ror     _ivm_acc
        dex
        bne     colon_shr
        jmp     pnext
colon_shl:
        asl     _ivm_acc
        rol     _ivm_acc+1
        dex
        bne     colon_shl
        jmp     pnext

colon_list:
        cmp     #6
        bcs     colon_slot

        ;; nth# nthcdr#: n cdrs (C kept: 1 nthcdr), then nth's car.
        ;; Past the end: nil, its cdr is the 0s at $02-$03
        lsr     a
        lda     #1
        sta     swpi

        ;; x 32 / x 33 come in here too: X = n's low byte, swpi = its
        ;; high byte + 1
colon_nth:
        txa
        beq     colon_outer
colon_cdr:
        ldy     #IVMVAR+1
        lda     (_ivm_acc),y
        sta     tmp_hi
        dey
        lda     (_ivm_acc),y
        sta     _ivm_acc
        lda     tmp_hi
        sta     _ivm_acc+1
        dex
        bne     colon_cdr
colon_outer:
        dec     swpi
        bne     colon_cdr
colon_car:
        bcs     colon_next
        ldy     #0
        lda     (_ivm_acc),y
        tax
        iny
        lda     (_ivm_acc),y
        sta     _ivm_acc+1
        stx     _ivm_acc
        jmp     pnext

        ;; slot-get#: ACC = the word n of ACC
colon_slot:
        lsr     a
        bcs     colon_set
        txa
        asl     a
        tay
        lda     (_ivm_acc),y
        tax
        iny
        lda     (_ivm_acc),y
        sta     _ivm_acc+1
        stx     _ivm_acc
        jmp     pnext

        ;; slot-set# vv: the word n of mem[vv] = ACC (kept), pnext past vv
colon_set:
        txa
        asl     a
        sta     swpi
        inc     savey
        iny
        LOAD_SLOT_AX
        sta     tmp_lo
        stx     tmp_hi
        ldy     swpi
        lda     _ivm_acc
        sta     (tmp_lo),y
        iny
        lda     _ivm_acc+1
        sta     (tmp_lo),y
        jmp     pnext
.endif
.endif

;;; ~ bitwise not
op_bnot:
        lda     _ivm_acc
        eor     #$FF
        sta     _ivm_acc
        lda     _ivm_acc+1
        eor     #$FF
        sta     _ivm_acc+1

        jmp     xnext


;;; {  acc <<= PAR   (ASL/ROL on ZP ok)
op_shl: PARAX
	;; TODO: PARAX is overkill, no need X
        tax                     ; count = par_lo
        beq     shl_dn
shllp:  asl     _ivm_acc
        rol     _ivm_acc+1
        dex
        bne     shllp

shl_dn: jmp     pnext

;;; }  acc >>= PAR
op_shr: PARAX
	;; TODO: PARAX is overkill, no need X
        tax
        beq     shr_dn
shrlp:  lsr     _ivm_acc+1
        ror     _ivm_acc
        dex
        bne     shrlp

shr_dn: jmp     pnext

;;; TODO: these are disabled, use others op_shr op_shl
	
.if 0
;;; {xx  mem[xx] <<= acc
;;; no ASL (zp),Y — load lo→tmp_lo, hi→A, count in X
op_shlm:
	USEY
	PARY
        sta     tmp_hi              ; store slot for reesult

        lda     (_ivm_memlo),y
        sta     tmp_lo              ; value lo
        lda     (_ivm_memhi),y      ; value hi in A

        ldx     _ivm_acc            ; count
        beq     shlm_st
shlm_lp:
        asl     tmp_lo
        rol     a
        dex
        bne     shlm_lp
shlm_st:
	;; TODO: should it really modify variable or leave in ACC?
        ldy     tmp_hi
        sta     (_ivm_memhi),y
        lda     tmp_lo
        sta     (_ivm_memlo),y

        jmp     pnext


;;; }xx  mem[xx] >>= acc
op_shrm:
	USEY
	PARY
        sta     tmp_hi

        lda     (_ivm_memlo),y
        sta     tmp_lo
        lda     (_ivm_memhi),y
        ldx     _ivm_acc
        beq     shrm_st
shrm_lp:
        lsr     a
        ror     tmp_lo
        dex
        bne     shrm_lp
shrm_st:
	;; TODO: should it really modify variable or leave in ACC?
        ldy     tmp_hi
        sta     (_ivm_memhi),y
        lda     tmp_lo
        sta     (_ivm_memlo),y

        jmp     pnext
.endif


;;; ` vv: &x. Here mem[] is two byte planes (slice_lo, slice_hi: the fast
;;; way, but a slot has no word address): a runtime error, stops
op_tick:
        lda     #0
        sta     tmp_lo
@msg:   ldy     tmp_lo
        lda     tick_msg,y
        beq     done
        jsr     _putchar
        inc     tmp_lo
        bne     @msg
tick_msg:
        .byte   10, "%Error: ivm-asm: no & of a variable (` op): mem[] is byte planes", 10, 0

;;; unknown: print % + op + NL, halt
;;; op is in X from dispatch (do not use _ivm_op)
;;; undefined opcodes — named aliases of op_bad
.if ALTCODE=0
op_dollar:                              ;; (not done: ALTCODE=1 only)
.endif
.ifndef IVM_LISP
op_colon:
op_D:
op_hash:
op_c:
op_d:
op_g:
.elseif ALTCODE=0
op_colon:
op_D:
op_c:
op_d:
op_g:
.endif

                                        ;; op_R, op_T: real impl above, by op_Z

.if ALTCODE=0
op_V:                                   ;; (not done: ALTCODE=1 only)
.endif
op_W:

.if ALTCODE=0
op_bslash:                              ;; (ALTCODE=1 only)
.endif

;;; TODO: single opcode save local
op_h:

op_k:

op_o:
op_p:

.if ALTCODE=0
op_v:                   ;; (not done: ALTCODE=1 only)
.endif

.if ALTCODE=0
op_x:                                   ;; (not done: ALTCODE=1 only)
op_y:
.endif
op_z:

op_bad:
	stx     tmp_lo      	; save op code
	
	FIXIPC
;;; TODO: print address, and byte code value
        lda     #10
        jsr     _putchar

        lda     #'%'
        jsr     _putchar

        lda     tmp_lo          ; op code
        jsr     _putchar

        lda     #10
        jsr     _putchar

	;; fall-through

;;; C style return ACC in AX
done:   lda     _ivm_acc
        ldx     _ivm_acc+1

        rts

.export _IVM_ASM_END
_IVM_ASM_END:	
	
	
	
	
	
;;  (/ 199954374 198149017.0) 0.91% faster w pagealign table
.segment "ALIGNDATA"
;.data
	
.align 256, $42
	
;;; static dispatch tables (256 bytes) — no runtime init_disp

.linecont +
	
.define JumpTable \
  op_31, op_31, op_31, op_31, op_31, op_31, op_31, op_31, \
  op_31, op_31, op_31, op_31, op_31, op_31, op_31, op_31, \
  op_31, op_31, op_31, op_31, op_31, op_31, op_31, op_31, \
  op_31, op_31, op_31, op_31, op_31, op_31, op_31, op_31, \
  op_sp, op_bang, op_str, op_hash, op_dollar, op_mod, op_and, op_ri, \
  op_idxl, op_idxs, op_mul, op_add, op_wi, op_sub, op_dot, op_div, \
  op_0, op_1to7, op_1to7, op_1to7, op_1to7, op_1to7, op_1to7, op_1to7, \
  op_8, op_9, op_colon, op_semi, op_lt, op_eq, op_gt, op_not, \
  op_at, op_A, op_B, op_C, op_D, op_E, op_F, op_G, \
  op_H, op_I, op_J, op_K, op_L, op_M, op_N, op_O, \
  op_P, op_Q, op_R, op_S, op_T, op_U, op_V, op_W, \
  op_X, op_Y, op_Z, op_bidxl, op_bslash, op_bidxs, op_xor, op__, \
  op_tick, op_a, op_b, op_c, op_d, op_e, op_f, op_g, \
  op_h, op_i, op_j, op_k, op_l, op_m, op_n, op_o, \
  op_p, op_q, op_r, op_s, op_t, op_u, op_v, op_w, \
  op_x, op_y, op_z, op_shl, op_or, op_shr, op_bnot, op_del

  .export _dispvec
  _dispvec:	

  dispvec:
    .word JumpTable
