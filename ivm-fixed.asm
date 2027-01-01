;;; ivm-fixed.asm — 6502 IVM with fixed absolute mem planes (ALTCODE=1 only)
;;;
;;; ASSUMPTION: the lo/hi memory planes live at fixed absolute addresses.
;;; We therefore use absolute,X addressing for all slot accesses.
;;; This leaves Y completely free to stay as the IPC offset counter,
;;; eliminating almost all USEY / savey / ynext juggling.
;;;
;;; These resolve at link time to the fixed slice arrays in ivm.c:
MEM_LO_BASE = _slice_lo
MEM_HI_BASE = _slice_hi

;;; Everything else is as in the original ALTCODE=1 path.

;TRACE=1
TRACE=0

.export         _run_ivm_asm
.export         _IVM_ASM_START
.export         _IVM_ASM_END

.import         _slice_lo, _slice_hi
.importzp       _ivm_ipc, _ivm_fp, _ivm_acc, _ivm_op
.importzp       _ivm_par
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
.import         _ivm_zalloc, _ivm_free

;;; IVM_LISP: the lisp ops c d g D : # (as ivm.c, on by default;
;;; --asm-define IVM_NO_LISP together with ivm.c's -DIVM_NO_LISP)
.ifndef IVM_NO_LISP
IVM_LISP = 1
.endif
IVMVAR  = 2                             ; sizeof(ivmvar)
XY_CSVOPEN = 26                         ;; x 26 csv_open: the last x_c
.ifdef IVM_LISP
;;; x / y ids 32..47: the lisp lib (ivm.c XY_LISP)
XY_LISP   = 32
XY_NTHCDR = 33
XY_LENGTH = 34
XY_INTERN = 38                          ;; intern prin1 readline: in C
XY_LAST   = 40                          ;; readline
XY_CLOSURE = 41                         ;; closures: x 41 44, y 42 43 (ivm.c
XY_CLOCOPY = 44                         ;; clo_op, in C as R's recurse_op)
.import         _ivm_cons, _clo_op, _ivm_lisplib, pusha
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
swpb:   .res 1
swpi:   .res 1          ; op_A: the ii slot, held while jj's elem_adr runs
savey:  .res 1          ; still used by a few multi-byte / flow ops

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

.code
.export _IVM_ASM_START
_IVM_ASM_START:

;;; ============================================================
;;; ALTCODE=1 IPC offset in Y  (kept from original)
;;; ============================================================

.macro FIXIPC
        tya
        clc
        adc     _ivm_ipc
        sta     _ivm_ipc
        bcc     :+
        inc     _ivm_ipc+1
:       ldy     #0
.endmacro

_run_ivm_asm:
        ldy     #0
        beq     xnext

;;; advance by A (used by some skips)
anext:
        clc
        adc     savey
        tay
        bcc     jnext   ; N from tay
        inc     _ivm_ipc+1
        tya
        jmp     jnext

;;; Y overflow rule: ops never check Y. Re-based (FIXIPC) are: taken
;;; jumps landing at Y >= 128 (jnext), calls, returns, strings, and DEL
;;; (127), that the compiler puts every FIX_RUN (124) bytes of straight
;;; code (ivm-gen.c gen_fixipc): a run starts at Y <= 127, so Y <= 255.

;;; Next op, Y at it
.macro NEXT
        jmp     xnext
.endmacro

;;; Fetch the op at Y and jump to its handler (twice: xnext, pnext)
.macro DISPATCH
        .local  smc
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
        .endif

        iny
        tax                     ; X = opcode (and for 0..31 the slot!)
        bmi     HIBIT
        asl
        sta     smc+1
smc:    jmp     (dispvec)
.endmacro

;;; savey = offset of the NEXT opcode (after a jsr)
ynext:
        ldy     savey
        jmp     xnext

;;; taken jump landed: Y = target offset, N = Y's bit 7
jnext:
        bmi     gofix
xnext:
        DISPATCH

;;; savey = offset of LAST consumed byte (operand); continue after it
pnext:
        ldy     savey
        iny
        DISPATCH

;;; Y >= 128: fold into ipc
gofix:
        FIXIPC
        jmp     xnext

;;; ----- HIBIT -----
HIBIT:
        asl     a
        bmi     subvec

;;; 0x80..0xBF relative if ACC==0  (Y-relative: no FIXIPC)
rjp:
        lda     _ivm_acc
        ora     _ivm_acc+1
        bne     rjp_no
        txa
        and     #$3F
        sty     savey
        clc
        adc     savey               ; target = Y (after opcode) + off
        tay
        bcc     jnext       ; N from tay
        inc     _ivm_ipc+1
        tya
        jmp     jnext
rjp_no: NEXT

subvec:
        FIXIPC
        cpx     #IVM_CALLX
        beq     subvecx
        txa
        and     #$3F
        tay
        lda     (_ivm_fptab),y
        sta     tmp_lo          ; nfp

        tay
        lda     _ivm_ipc
        sta     MEM_LO_BASE,y
        lda     _ivm_ipc+1
        sta     MEM_HI_BASE,y

        iny                     ; skip FR_VAL
        iny                     ; FR_PREV
        lda     _ivm_fp
        sta     MEM_LO_BASE,y
        lda     #0
        sta     MEM_HI_BASE,y

        iny                     ; FR_ACC
        lda     _ivm_acc
        sta     MEM_LO_BASE,y
        lda     _ivm_acc+1
        sta     MEM_HI_BASE,y

        lda     tmp_lo
        sta     _ivm_fp

        txa
        and     #$3F
        asl
        tay
        lda     (_ivm_callv),y
        sta     _ivm_ipc
        iny
        lda     (_ivm_callv),y
        sta     _ivm_ipc+1

        ldy     #0
        NEXT

;;; IVM_CALLX nn — a call of vector nn (2 bytes, nn < 240: ivm-blob.c).
;;; As subvec, v the byte after the op. Its own copy: the call table's
;;; index v * 2 can pass 255 (callv + 256 then, through jmpvec).
;;;
;;; ipc is at nn (FIXIPC), leaves it past nn: the return address.
subvecx:
        ;; v = nn, ipc past it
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
        sta     MEM_LO_BASE,y
        lda     _ivm_ipc+1
        sta     MEM_HI_BASE,y
        iny
        iny
        lda     _ivm_fp
        sta     MEM_LO_BASE,y
        lda     #0
        sta     MEM_HI_BASE,y
        iny
        lda     _ivm_acc
        sta     MEM_LO_BASE,y
        lda     _ivm_acc+1
        sta     MEM_HI_BASE,y

        ;; fp = nfp
        lda     tmp_lo
        sta     _ivm_fp

        ;; ipc = callv[v]: jmpvec = callv (+ 256 when v >= 128), Y = v * 2
        lda     tmp_hi
        asl     a
        tay
        lda     _ivm_callv
        sta     jmpvec
        lda     _ivm_callv+1
        adc     #0
        sta     jmpvec+1
        lda     (jmpvec),y
        sta     _ivm_ipc
        iny
        lda     (jmpvec),y
        sta     _ivm_ipc+1

        ldy     #0
        NEXT

;;; ============================================================
;;; Rewritten handlers — memory via absolute,X  (Y untouched)
;;; ============================================================

;;; 0..31: load slot=opcode → ACC.  X already holds the slot!
op_31:
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sta     _ivm_acc+1
        NEXT

op_q:   jmp     done

op_Q:
        lda     #0
        sta     _ivm_acc
        sta     _ivm_acc+1
        jmp     op_X

op_semi:
        lda     _ivm_fp
        clc
        adc     #FR_VAL
        tax
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sta     _ivm_acc+1
        ; fall into op_X

op_X:   FIXIPC
        ldx     _ivm_fp
        lda     MEM_LO_BASE,x
        sta     _ivm_ipc
        sta     tmp_lo          ; stash lo for the RECURSE_RET check
        lda     MEM_HI_BASE,x
        sta     _ivm_ipc+1

        ;; FR_RET == 0xFFFF: a real-recursion frame (op_R) — pop
        ;; recurse_stack and really return, instead of using it as a
        ;; bytecode address. See RECURSE_RET in ivm.c.
        cmp     #$ff
        bne     x_normal
        lda     tmp_lo
        cmp     #$ff
        bne     x_normal

        jsr     _recurse_pop
        ldy     #0
        NEXT

x_normal:
        inx
        inx                     ; FR_PREV
        lda     MEM_LO_BASE,x
        sta     _ivm_fp
        ldy     #0
        NEXT

;;; arg 8
op_8:
        lda     _ivm_fp
        clc
        adc     #FR_ACC
        tax
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sta     _ivm_acc+1
        NEXT

;;; args 1..7
op_1to7:
        txa
        sec
        sbc     #'0'
        clc
        adc     #FR_ACC
        adc     _ivm_fp
        tax
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sta     _ivm_acc+1
        NEXT

;;; -xx   ACC -= mem[xx]
op_sub:
        lda     (_ivm_ipc),y    ; slot
        tax
        iny
        sec
        lda     _ivm_acc
        sbc     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     _ivm_acc+1
        sbc     MEM_HI_BASE,x
        sta     _ivm_acc+1
        NEXT

;;; +xx
op_add:
        lda     (_ivm_ipc),y
        tax
        iny
        clc
        lda     _ivm_acc
        adc     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     _ivm_acc+1
        adc     MEM_HI_BASE,x
        sta     _ivm_acc+1
        NEXT

;;; Lxx   ACC = mem[xx]
op_L:
        lda     (_ivm_ipc),y
        tax
        iny
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sta     _ivm_acc+1
        NEXT

;;; Sxx   mem[xx] = ACC
op_S:
        lda     (_ivm_ipc),y
        tax
        iny
        lda     _ivm_acc
        sta     MEM_LO_BASE,x
        lda     _ivm_acc+1
        sta     MEM_HI_BASE,x
        NEXT

;;; Zxx   mem[xx] = 0
op_Z:
        lda     (_ivm_ipc),y
        tax
        iny
        lda     #0
        sta     MEM_LO_BASE,x
        sta     MEM_HI_BASE,x
        NEXT

;;; Yxx   mem[xx] = 1
op_Y:
        lda     (_ivm_ipc),y
        tax
        iny
        lda     #1
        sta     MEM_LO_BASE,x
        lda     #0
        sta     MEM_HI_BASE,x
        NEXT

;;; C dest src
op_C:
        lda     (_ivm_ipc),y
        sta     tmp_lo          ; dest
        iny
        lda     (_ivm_ipc),y
        tax                     ; src
        iny
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sta     _ivm_acc+1
        ldx     tmp_lo
        lda     _ivm_acc
        sta     MEM_LO_BASE,x
        lda     _ivm_acc+1
        sta     MEM_HI_BASE,x
        NEXT

;;; = < > compares (unsigned)
op_eq:
        lda     (_ivm_ipc),y
        tax
        iny
        lda     MEM_LO_BASE,x
        cmp     _ivm_acc
        bne     op_acc0p
        lda     MEM_HI_BASE,x
        cmp     _ivm_acc+1
        bne     op_acc0p
        beq     op_acc1p

op_lt:
        lda     (_ivm_ipc),y
        tax
        iny
        lda     _ivm_acc
        cmp     MEM_LO_BASE,x
        lda     _ivm_acc+1
        sbc     MEM_HI_BASE,x
        bcc     op_acc1p
        bcs     op_acc0p

op_gt:
        lda     (_ivm_ipc),y
        tax
        iny
        lda     MEM_LO_BASE,x
        cmp     _ivm_acc
        lda     MEM_HI_BASE,x
        sbc     _ivm_acc+1
        bcc     op_acc1p
        bcs     op_acc0p

op_9:
        lda     #$FF
        sta     _ivm_acc
        sta     _ivm_acc+1
        NEXT

op_not:
        lda     _ivm_acc
        ora     _ivm_acc+1
        beq     op_acc1
op_0:
        lda     #0
        sta     _ivm_acc
        sta     _ivm_acc+1
        NEXT

op_acc1:
        lda     #1
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1
        NEXT

op_acc0p:
        lda     #0
        sta     _ivm_acc
        sta     _ivm_acc+1
        NEXT

op_acc1p:
        lda     #1
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1
        NEXT

;;; Ixx  ACC = ++mem[xx]
op_I:
        lda     (_ivm_ipc),y
        tax
        iny
        clc
        lda     MEM_LO_BASE,x
        adc     #1
        sta     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        adc     #0
        sta     MEM_HI_BASE,x
        sta     _ivm_acc+1
        NEXT

;;; ============================================================
;;; Remaining operators (fixed absolute,X style)
;;; ============================================================

;;; NOP: the table points straight at xnext
op_sp   = xnext

;;; * / %  — PAR in _ivm_par, then C helper

;;; @xx  ACC = *(word*)mem[xx]
op_at:
        sty     savey               ; Y at operand; pnext skips it
        lda     (_ivm_ipc),y
        tax
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        ldy     #0
        lda     (tmp_lo),y
        sta     _ivm_acc
        iny
        lda     (tmp_lo),y
        sta     _ivm_acc+1
        jmp     pnext

;;; !xx  *(word*)mem[xx] = ACC
op_bang:
        sty     savey
        lda     (_ivm_ipc),y
        tax
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        ldy     #0
        lda     _ivm_acc
        sta     (tmp_lo),y
        iny
        lda     _ivm_acc+1
        sta     (tmp_lo),y
        jmp     pnext

;;; ( aa ii   ACC = base[index]  (word elements, index *= 2)
op_idxl:
        lda     (_ivm_ipc),y        ; aa
        sta     swpb
        iny
        sty     savey               ; Y at ii; pnext skips it
        lda     (_ivm_ipc),y        ; ii
        tax
        lda     MEM_LO_BASE,x
        asl
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        rol
        sta     tmp_hi
        ldx     swpb
        clc
        lda     MEM_LO_BASE,x
        adc     tmp_lo
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        adc     tmp_hi
        sta     tmp_hi
        ldy     #0
        lda     (tmp_lo),y
        sta     _ivm_acc
        iny
        lda     (tmp_lo),y
        sta     _ivm_acc+1
        jmp     pnext

;;; ) aa ii   base[index] = ACC
op_idxs:
        lda     (_ivm_ipc),y
        sta     swpb
        iny
        sty     savey
        lda     (_ivm_ipc),y
        tax
        lda     MEM_LO_BASE,x
        asl
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        rol
        sta     tmp_hi
        ldx     swpb
        clc
        lda     MEM_LO_BASE,x
        adc     tmp_lo
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        adc     tmp_hi
        sta     tmp_hi
        ldy     #0
        lda     _ivm_acc
        sta     (tmp_lo),y
        iny
        lda     _ivm_acc+1
        sta     (tmp_lo),y
        jmp     pnext

;;; [ aa ii   ACC = ((uchar*)mem[aa])[mem[ii]]
;;; self-modified lda abs,x: Y untouched
op_bidxl:
        lda     (_ivm_ipc),y        ; aa
        tax
        iny
        lda     MEM_LO_BASE,x
        sta     bidxl_smc+1
        lda     MEM_HI_BASE,x
        sta     bidxl_smc+2
        lda     (_ivm_ipc),y        ; ii
        tax
        iny
        clc
        lda     MEM_HI_BASE,x
        adc     bidxl_smc+2
        sta     bidxl_smc+2
        lda     MEM_LO_BASE,x
        tax
bidxl_smc:
        lda     $FFFF,x
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1
        NEXT

;;; ] aa ii   ((uchar*)mem[aa])[mem[ii]] = lo(ACC)
op_bidxs:
        lda     (_ivm_ipc),y        ; aa
        tax
        iny
        lda     MEM_LO_BASE,x
        sta     bidxs_smc+1
        lda     MEM_HI_BASE,x
        sta     bidxs_smc+2
        lda     (_ivm_ipc),y        ; ii
        tax
        iny
        clc
        lda     MEM_HI_BASE,x
        adc     bidxs_smc+2
        sta     bidxs_smc+2
        lda     MEM_LO_BASE,x
        tax
        lda     _ivm_acc
bidxs_smc:
        sta     $FFFF,x
        NEXT

;;; 'xx  ACC = *(uchar*)ptr; ptr++   (ptr in slot xx)
op_ri:
        sty     savey
        lda     (_ivm_ipc),y
        tax
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        ldy     #0
        lda     (tmp_lo),y
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1
        ; ptr++
        inc     tmp_lo
        bne     :+
        inc     tmp_hi
:       lda     tmp_lo
        sta     MEM_LO_BASE,x
        lda     tmp_hi
        sta     MEM_HI_BASE,x
        jmp     pnext

;;; ,xx  *(uchar*)ptr = ACC; ptr++
op_wi:
        sty     savey
        lda     (_ivm_ipc),y
        tax
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        ldy     #0
        lda     _ivm_acc
        sta     (tmp_lo),y
        inc     tmp_lo
        bne     :+
        inc     tmp_hi
:       lda     tmp_lo
        sta     MEM_LO_BASE,x
        lda     tmp_hi
        sta     MEM_HI_BASE,x
        jmp     pnext

;;; \x: the extended ops (ivm.c's table) in ivm-lib.asm (_opbsl): _ivm_op = x,
;;; _ivm_par = mem[the next byte] (unused when x has no slot). _opbsl: A =
;;; the bytes after the \ (1 / 2)
op_bslash:
        sty     savey               ; Y at x
        lda     (_ivm_ipc),y
        sta     _ivm_op
        iny
        lda     (_ivm_ipc),y        ; its slot
        tax
        lda     MEM_LO_BASE,x
        sta     _ivm_par
        lda     MEM_HI_BASE,x
        sta     _ivm_par+1
        jsr     _opbsl
        clc
        adc     savey
        tay
        jmp     jnext               ; (Y >= 128: folded)

op_mul:
        lda     (_ivm_ipc),y
        tax
        sty     savey               ; Y at operand; pnext skips it
        lda     MEM_LO_BASE,x
        sta     _ivm_par
        lda     MEM_HI_BASE,x
        sta     _ivm_par+1
        jsr     _opvmmul
        jmp     pnext

op_div:
        lda     (_ivm_ipc),y
        tax
        sty     savey               ; Y at operand; pnext skips it
        lda     MEM_LO_BASE,x
        sta     _ivm_par
        lda     MEM_HI_BASE,x
        sta     _ivm_par+1
        jsr     _opvmdiv
        jmp     pnext

op_mod:
        lda     (_ivm_ipc),y
        tax
        sty     savey               ; Y at operand; pnext skips it
        lda     MEM_LO_BASE,x
        sta     _ivm_par
        lda     MEM_HI_BASE,x
        sta     _ivm_par+1
        jsr     _opvmmod
        jmp     pnext

;;; bitwise
op_and:
        lda     (_ivm_ipc),y
        tax
        iny
        lda     MEM_LO_BASE,x
        and     _ivm_acc
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        and     _ivm_acc+1
        sta     _ivm_acc+1
        NEXT

op_or:
        lda     (_ivm_ipc),y
        tax
        iny
        lda     MEM_LO_BASE,x
        ora     _ivm_acc
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        ora     _ivm_acc+1
        sta     _ivm_acc+1
        NEXT

op_xor:
        lda     (_ivm_ipc),y
        tax
        iny
        lda     MEM_LO_BASE,x
        eor     _ivm_acc
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        eor     _ivm_acc+1
        sta     _ivm_acc+1
        NEXT

op_bnot:
        lda     _ivm_acc
        eor     #$FF
        sta     _ivm_acc
        lda     _ivm_acc+1
        eor     #$FF
        sta     _ivm_acc+1
        NEXT

;;; { } shifts
op_shl:
        lda     (_ivm_ipc),y
        tax
        sty     savey               ; Y at operand; pnext skips it
        lda     MEM_LO_BASE,x
        tax
        beq     :++
:       asl     _ivm_acc
        rol     _ivm_acc+1
        dex
        bne     :-
:
        jmp     pnext

op_shr:
        lda     (_ivm_ipc),y
        tax
        sty     savey               ; Y at operand; pnext skips it
        lda     MEM_LO_BASE,x
        tax
        beq     :++
:       lsr     _ivm_acc+1
        ror     _ivm_acc
        dex
        bne     :-
:
        jmp     pnext

;;; print / I/O
op_dot:
        sty     savey
        jsr     _opputnum
        jmp     ynext

op_K:                           ; getchar
        sty     savey
        jsr     _getchar
        sta     _ivm_acc
        stx     _ivm_acc+1
        jmp     ynext

op_N:                           ; newline
        sty     savey
        lda     #10
        jsr     _putchar
        jmp     ynext

op_E:                           ; putchar(ACC)
        sty     savey
        lda     _ivm_acc
        jsr     _putchar
        jmp     ynext

op_O:                           ; inline putchar
        sty     savey
        lda     (_ivm_ipc),y
        jsr     _putchar
        jmp     pnext

;;; byte ops
op_l:                           ; ACC = lo(mem[xx])
        lda     (_ivm_ipc),y
        tax
        iny
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1
        NEXT

op_s:                           ; mem[xx] = lo(ACC)
        lda     (_ivm_ipc),y
        tax
        iny
        lda     _ivm_acc
        sta     MEM_LO_BASE,x
        lda     #0
        sta     MEM_HI_BASE,x
        NEXT

op_i:                           ; char ++  ACC = mem[xx] = (uchar)(mem[xx]+1)
        lda     (_ivm_ipc),y
        tax
        iny
        inc     MEM_LO_BASE,x
        jmp     bincdec

op_j:                           ; char --
        lda     (_ivm_ipc),y
        tax
        iny
        dec     MEM_LO_BASE,x
bincdec:
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1
        sta     MEM_HI_BASE,x
        NEXT

;;; rxx / wxx  byte pointer via slot
op_r:
        lda     (_ivm_ipc),y
        tax
        sty     savey               ; Y at operand; pnext skips it
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        ldy     #0
        lda     (tmp_lo),y
        sta     _ivm_acc
        lda     #0
        sta     _ivm_acc+1
        jmp     pnext

op_w:
        lda     (_ivm_ipc),y
        tax
        sty     savey               ; Y at operand; pnext skips it
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        ldy     #0
        lda     _ivm_acc
        sta     (tmp_lo),y
        jmp     pnext

;;; M / F  malloc / free
op_M:
        lda     (_ivm_ipc),y
        sta     swpb                ; slot
        sty     savey               ; Y at operand; pnext skips it
        lda     _ivm_acc
        ldx     _ivm_acc+1
        jsr     _ivm_zalloc
        sta     _ivm_acc
        stx     _ivm_acc+1
        ldx     swpb
        sta     MEM_LO_BASE,x
        lda     _ivm_acc+1
        sta     MEM_HI_BASE,x
        jmp     pnext

op_F:
        lda     (_ivm_ipc),y
        sta     swpb
        sty     savey               ; Y at operand; pnext skips it
        ldx     swpb
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        lda     tmp_lo
        ldx     tmp_hi
        jsr     _ivm_free
        ldx     swpb
        lda     #0
        sta     MEM_LO_BASE,x
        sta     MEM_HI_BASE,x
        jmp     pnext

.ifdef IVM_LISP
;;; # lisp number: ACC &= ~1 (#TIMED is x 0 name, see op_x)
op_hash:
        lda     _ivm_acc
        and     #$FE
        sta     _ivm_acc
        NEXT

;;; c vv: ACC = cons(mem[vv], ACC)
op_c:   sty     savey               ; Y at operand; pnext skips it
        lda     (_ivm_ipc),y
        tax
        lda     MEM_LO_BASE,x
        pha
        lda     MEM_HI_BASE,x
        tax
        pla
        jsr     pushax              ; car
        lda     _ivm_acc            ; cdr
        ldx     _ivm_acc+1
        jsr     _ivm_cons
        sta     _ivm_acc
        stx     _ivm_acc+1
        jmp     pnext

;;; D vv: ACC = cdr(mem[vv])   d: ACC = cdr(ACC). No cons check
;;; D: ACC = mem[vv], Y past vv, into d (ACC the pointer)
op_D:   lda     (_ivm_ipc),y
        tax
        iny
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sta     _ivm_acc+1

op_d:   sty     savey               ; Y at the next op
        ldy     #IVMVAR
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
        jmp     op__
:       iny                         ; a cons: past oo
        NEXT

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
        sty     savey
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
        lda     (_ivm_ipc),y
        tay
        lda     MEM_LO_BASE,y
        sta     tmp_lo
        lda     MEM_HI_BASE,y
        sta     tmp_hi
        ldy     swpi
        lda     _ivm_acc
        sta     (tmp_lo),y
        iny
        lda     _ivm_acc+1
        sta     (tmp_lo),y
        jmp     pnext
.endif

;;; x id a: id(mem[a], ACC), cc65's C (as ivm-vm.asm's lib_v, ivm.c's
;;; ivm_libv). As cc65 calls: mem[a] pushed, ACC in AX. pnext: past a
;;;
;;; The 2 argument ones: strcmp strchr strcpy write csv_print. And
;;; csv_read csv_open (CSV_READ): one, the pushed one (popax)
x_c:    cmp     #XY_CSVOPEN+1
        bcs     x_cbad
        sbc     #16-1                   ;; C 0: - 1 more
        asl     a
        tax
        lda     x_cv,x
        sta     x_cjmp+1
        lda     x_cv+1,x
        sta     x_cjmp+2
        iny
        sty     savey
        lda     (_ivm_ipc),y
        tay
        lda     MEM_LO_BASE,y
        ldx     MEM_HI_BASE,y
        jsr     pushax
        lda     _ivm_acc
        ldx     _ivm_acc+1
        jsr     x_cjmp
        sta     _ivm_acc
        stx     _ivm_acc+1
        jmp     pnext
x_cjmp: jmp     $FFFF                   ;; patched: the routine
x_cv:   .word   _strcmp, x_cbad, x_cbad, _strchr, x_cbad
.ifdef CSV_READ
        .word   _strcpy, x_cbad, _ivm_write, x_csvread, _csv_print
        .word   x_csvopen
x_csvread:
        jsr     popax
        jmp     _csv_read
x_csvopen:
        jsr     popax
        jmp     _csv_open
.else
        .word   _strcpy, x_cbad, _ivm_write, x_cbad, _csv_print
        .word   x_cbad
.endif
x_cbad: jmp     op_bad

;;; x 2 .. x 15 a: ACC = 0 (x 2, (gc x): no GC here yet, its live cells
;;; 0; the rest: none). Not x_c's: its ids from 16. pnext: past a
x_none:
        iny
        sty     savey
        lda     #0
        sta     _ivm_acc
        sta     _ivm_acc+1
        jmp     pnext

;;; x 3 a: ACC += mem[a] words (XY_PTR: 2 bytes), added twice. pnext:
;;; past a
x_ptr:  iny
        sty     savey
        lda     (_ivm_ipc),y
        tay
        clc
        lda     _ivm_acc
        adc     MEM_LO_BASE,y
        sta     _ivm_acc
        lda     _ivm_acc+1
        adc     MEM_HI_BASE,y
        sta     _ivm_acc+1
        clc
        lda     _ivm_acc
        adc     MEM_LO_BASE,y
        sta     _ivm_acc
        lda     _ivm_acc+1
        adc     MEM_HI_BASE,y
        sta     _ivm_acc+1
        jmp     pnext

;;; x 1 a: ACC = the clock, a 0: ms, else us. pnext: past a
x_clock:
        iny
        sty     savey
        lda     (_ivm_ipc),y
        beq     @ms
        jsr     _opclocku
        jmp     @acc
@ms:    jsr     _opclock
@acc:   sta     _ivm_acc
        stx     _ivm_acc+1
        jmp     pnext

;;; x 0 name: #TIMED, nothing here (ACC kept)
;;; x 1 a: the clock, ACC = ms / us (x_clock)
;;; x 2 .. x 15 a: ACC = 0 (x_none; x 2: (gc x), no GC here yet)
;;; x 16 a .. x 31 a: the C lib (x_c)
;;; x 32 a / x 33 a: nth / nthcdr, n = mem[a], into the : loop
;;; (C: 1 nthcdr). pnext: past a
op_x:
        lda     (_ivm_ipc),y
        beq     x_timed
        cmp     #XY_CLOCK
        beq     x_clock
        cmp     #XY_PTR
        beq     x_ptr
        cmp     #16                     ;; x 2 .. x 15: x_none
        bcc     x_none
        cmp     #XY_LISP
        bcs     :+
        jmp     x_c                     ;; (far: x_none x_clock between)
:
.ifdef IVM_LISP
        cmp     #XY_CLOSURE
        beq     :+
        cmp     #XY_CLOCOPY
        bne     :++
:       jmp     x_clo
:       cmp     #XY_NTHCDR+1
        bcs     x_lib
        lsr     a
        iny
        sty     savey
        lda     (_ivm_ipc),y
        tay
        lda     MEM_LO_BASE,y
        ldx     MEM_HI_BASE,y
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
        lda     (_ivm_ipc),y
        tay
        lda     MEM_LO_BASE,y
        sta     LK
        lda     MEM_HI_BASE,y
        sta     LK+1
        lda     _ivm_acc
        ldx     _ivm_acc+1
        jsr     x_jmp
        sta     _ivm_acc
        stx     _ivm_acc+1
        jmp     pnext
x_jmp:  jmp     $FFFF                   ;; patched: the routine
x_libv: .word   _oplength, _opmember, _opassoc, _opequal
.endif

x_bad:  jmp     op_bad

x_timed:
        iny                         ; past 0 and the name's slot
        iny
        NEXT

.ifdef IVM_LISP
;;; x 38 a .. x 40 a: intern prin1 readline (l.bnf SAFE), in C: ivm.c
;;; ivm_lisplib(id, mem[a], ACC), by ivm-lib.asm's. pnext: past a
x_safe: cmp     #XY_LAST+1
        bcs     x_bad
        sty     savey
        jsr     pusha                   ;; id (Y lost)
        ldy     savey
        iny
        sty     savey
        lda     (_ivm_ipc),y
        tay
        lda     MEM_LO_BASE,y
        ldx     MEM_HI_BASE,y
        jsr     pushax                  ;; mem[a]
        lda     _ivm_acc
        ldx     _ivm_acc+1
        jsr     _ivm_lisplib
        sta     _ivm_acc
        stx     _ivm_acc+1
        jmp     pnext

.include "ivm-lisp.asm"
.endif

;;; "  print string at ipc until 0
op_str:
        FIXIPC
strlp:
        ldy     #0
        lda     (_ivm_ipc),y
        beq     strdone
        jsr     _putchar
        inc     _ivm_ipc
        bne     strlp
        inc     _ivm_ipc+1
        bne     strlp
strdone:
        iny
        NEXT

;;; P  print string from ACC until 0
op_P:
        sty     savey
        lda     _ivm_acc
        sta     tmp_lo
        lda     _ivm_acc+1
        sta     tmp_hi
P_plp:
        ldy     #0
        lda     (tmp_lo),y
        beq     pdone
        jsr     _putchar
        inc     tmp_lo
        bne     P_plp
        inc     tmp_hi
        bne     P_plp
pdone:
        jmp     ynext

;;; Hxx  ACC = mem[xx] += 2
op_H:
        lda     (_ivm_ipc),y
        tax
        iny
        clc
        lda     MEM_LO_BASE,x
        adc     #2
        sta     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        adc     #0
        sta     MEM_HI_BASE,x
        sta     _ivm_acc+1
        NEXT

;;; Jxx  ACC = --mem[xx]
op_J:
        lda     (_ivm_ipc),y
        tax
        iny
        sec
        lda     MEM_LO_BASE,x
        sbc     #1
        sta     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sbc     #0
        sta     MEM_HI_BASE,x
        sta     _ivm_acc+1
        NEXT

;;; Uab  mem[a] += mem[b]; ACC = mem[a]
op_U:
        lda     (_ivm_ipc),y        ; a
        sta     swpb
        iny
        lda     (_ivm_ipc),y        ; b
        tax
        iny
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        ldx     swpb
        clc
        lda     MEM_LO_BASE,x
        adc     tmp_lo
        sta     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        adc     tmp_hi
        sta     MEM_HI_BASE,x
        sta     _ivm_acc+1
        NEXT

;;; `  (address-of) — not supported with byte planes
op_tick:
        lda     #0
        sta     tmp_lo
@msg:   ldy     tmp_lo
        lda     tick_msg,y
        bne     :+
	jmp     done
        jsr     _putchar
        inc     tmp_lo
        bne     @msg
tick_msg:
        .byte   10, "%Error: ivm-fixed: no & of a variable (`): mem[] is byte planes", 10, 0

;;; unknown opcode — report it
op_bad:
        stx     tmp_lo              ; save opcode
        FIXIPC
        lda     #10
        jsr     _putchar
        lda     #'%'
        jsr     _putchar
        lda     tmp_lo
        jsr     _putchar
        lda     #10
        jsr     _putchar
        jmp     done

;;; ------------------------------------------------------------
;;; Jumps / flow control
;;; ------------------------------------------------------------

;;; G delta  — if ACC > 0 then ipc += delta; always skip delta
;;; Y-relative: target = Y (at delta) + delta + 1
op_G:
        lda     _ivm_acc+1
        bmi     gskip
        ora     _ivm_acc
        beq     gskip
op__:                               ; _ delta: always
        tya
        sec                         ; +1
        adc     (_ivm_ipc),y
        tay
        bcs     :+
        jmp     jnext       ; N from tay
:       inc     _ivm_ipc+1
        tya
        jmp     jnext
gskip:
        iny
        NEXT

;;; B delta  — ipc -= delta; skip delta
;;; Y-relative: target = Y (at delta) - delta + 1, FIXIPC only on borrow
op_B:
        tya
        sec
        sbc     (_ivm_ipc),y
        bcc     b_far
        tay
        iny                         ; N for jnext
        jmp     jnext
b_far:
        dec     _ivm_ipc+1          ; ipc+256 = ipc+A, A = Y - delta + 256
        tay
        FIXIPC
        inc     _ivm_ipc            ; +1 (FIXIPC left Y = 0)
        bne     :+
        inc     _ivm_ipc+1
:       jmp     xnext

;;; t v u oo  for-test (v <= u)   u v u oo  (v < u)
;;; ACC = mem[v]; true: body after oo, false: skip oo+1 more
;;; n back  — ++v of the t/u at Y+1-back, then its test
;;; Y-relative: Y = offset of v on entry, FIXIPC only on n's borrow
;;; (n first: its exits fall / branch into tu_enter / tu_exit)
op_n:
        tya
        clc
        adc     #1
        sec
        sbc     (_ivm_ipc),y
        tay
        bcs     n_step
        dec     _ivm_ipc+1
        FIXIPC                      ; Y may be >= 253: re-base on opcode
n_step:
        iny                         ; v (Y >= 1: dey below is safe)
        lda     (_ivm_ipc),y        ; v
        tax
        inc     MEM_LO_BASE,x
        bne     :+
        inc     MEM_HI_BASE,x
:       lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sta     _ivm_acc+1
        iny
        lda     (_ivm_ipc),y        ; u
        tax
        lda     _ivm_acc            ; v == u: t enters, u exits
        cmp     MEM_LO_BASE,x
        bne     n_ne
        lda     _ivm_acc+1
        cmp     MEM_HI_BASE,x
        bne     n_ne
        dey                         ; peek the t / u (only when equal)
        dey
        lda     (_ivm_ipc),y
        iny
        iny
        cmp     #'u'
        bne     n_enter
        beq     tu_exit
n_ne:   lda     MEM_LO_BASE,x       ; v != u: u - v, borrow = exit
        cmp     _ivm_acc
        lda     MEM_HI_BASE,x
        sbc     _ivm_acc+1
        bcc     tu_exit
n_enter:
        iny                         ; oo
        iny                         ; body: jumped back here
        jmp     jnext

tu_enter:
        iny                         ; oo
        iny                         ; body
        NEXT

op_t:
        lda     (_ivm_ipc),y        ; v
        tax
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sta     _ivm_acc+1
        iny
        lda     (_ivm_ipc),y        ; u
        tax
        lda     MEM_LO_BASE,x       ; u - v: borrow = v > u
        cmp     _ivm_acc
        lda     MEM_HI_BASE,x
        sbc     _ivm_acc+1
        bcs     tu_enter
tu_exit:
        iny                         ; Y at oo
        tya
        sec                         ; +1
        adc     (_ivm_ipc),y
        tay
        bcs     :+
        jmp     jnext       ; N from tay
:       inc     _ivm_ipc+1
        tya
        jmp     jnext

op_u:
        lda     (_ivm_ipc),y        ; v
        tax
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sta     _ivm_acc+1
        iny
        lda     (_ivm_ipc),y        ; u
        tax
        lda     _ivm_acc            ; v - u: borrow = v < u
        cmp     MEM_LO_BASE,x
        lda     _ivm_acc+1
        sbc     MEM_HI_BASE,x
        bcc     tu_enter
        bcs     tu_exit

;;; v a #k oo  — if mem[a] == k then body else skip oo
op_v:
        FIXIPC
        sty     savey
        lda     (_ivm_ipc),y
        tax
        lda     MEM_LO_BASE,x
        sta     _ivm_acc
        lda     MEM_HI_BASE,x
        sta     _ivm_acc+1
        bne     v_skip          ; k is a byte
        ldy     #1
        lda     _ivm_acc
        cmp     (_ivm_ipc),y
        bne     v_skip
        lda     #3
        jmp     anext
v_skip:
        ldy     #2
        lda     (_ivm_ipc),y
        clc
        adc     #3
        bcc     :+
        inc     _ivm_ipc+1
:       jmp     anext


;;; a ll ii  striped word load: lo byte at mem[ll]+i, hi byte at mem[ll+1]+i
;;; b ll ii  striped word store (same layout)
op_a:
        jsr     striped_ptrs
        lda     (tmp_lo),y          ; Y = 0
        sta     _ivm_acc
        lda     (jmpvec),y
        sta     _ivm_acc+1
        jmp     pnext

op_b:
        jsr     striped_ptrs
        lda     _ivm_acc
        sta     (tmp_lo),y
        lda     _ivm_acc+1
        sta     (jmpvec),y
        jmp     pnext

;;; tmp = mem[ll] + mem[ii]  (lo plane), jmpvec = mem[ll+1] + mem[ii] (hi)
;;; savey = offset of ii; returns Y = 0
striped_ptrs:
        lda     (_ivm_ipc),y        ; ll
        sta     swpb
        iny
        sty     savey               ; Y at ii; pnext skips it
        lda     (_ivm_ipc),y        ; ii
        tax
        ldy     swpb
        clc
        lda     MEM_LO_BASE,y
        adc     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,y
        adc     MEM_HI_BASE,x
        sta     tmp_hi
        iny                         ; ll+1
        clc
        lda     MEM_LO_BASE,y
        adc     MEM_LO_BASE,x
        sta     jmpvec
        lda     MEM_HI_BASE,y
        adc     MEM_HI_BASE,x
        sta     jmpvec+1
        ldy     #0
        rts

;;; Abb ii jj  swap ((word*)mem[bb])[mem[ii]] and [mem[jj]]; ACC = old[ii]
;;; mem[bb] is a real pointer (its slot's own value, not another
;;; plane): the array itself is real 6502 RAM, 2 bytes/elem, so this
;;; swaps through (tmp_lo),y / (jmpvec),y, not MEM_LO/HI_BASE,x.
op_A:
        lda     (_ivm_ipc),y    ; bb
        sta     swpb
        iny
        lda     (_ivm_ipc),y    ; ii
        sta     swpi
        iny
        sty     savey           ; at jj: pnext skips it
        lda     (_ivm_ipc),y    ; jj
        ldx     swpb
        jsr     elem_adr        ; jmpvec = &base[jj]
        lda     tmp_lo
        sta     jmpvec
        lda     tmp_hi
        sta     jmpvec+1
        lda     swpi
        ldx     swpb
        jsr     elem_adr        ; tmp = &base[ii]

        ldy     #1              ; hi byte
        lda     (tmp_lo),y
        tax
        lda     (jmpvec),y
        sta     (tmp_lo),y
        txa
        sta     (jmpvec),y
        sta     _ivm_acc+1
        dey                     ; lo byte
        lda     (tmp_lo),y
        tax
        lda     (jmpvec),y
        sta     (tmp_lo),y
        txa
        sta     (jmpvec),y
        sta     _ivm_acc
        jmp     pnext

;;; tmp = MEM[X] (real base ptr, X = base slot) + 2*MEM[A] (real
;;; index, A = index slot) - both read as absolute,X/Y: no need for
;;; the (_ivm_memlo),y juggling elem_adr does in ivm-vm.asm.
elem_adr:
        tay
        lda     MEM_LO_BASE,y
        asl     a
        sta     tmp_lo
        lda     MEM_HI_BASE,y
        rol     a
        sta     tmp_hi
        clc
        lda     MEM_LO_BASE,x
        adc     tmp_lo
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        adc     tmp_hi
        sta     tmp_hi
        rts

;;; $ vv  ACC = strlen(mem[vv])
op_dollar:
        lda     (_ivm_ipc),y
        tax
        sty     savey               ; Y at operand; pnext skips it
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        lda     tmp_lo
        ldx     tmp_hi
        jsr     _strlen
        sta     _ivm_acc
        stx     _ivm_acc+1
        jmp     pnext

;;; m pp vv  memset
op_m:
        ;; exact port of ivm-vm.asm op_m (ALTCODE path)
	;; tmp = ptr;
        lda     (_ivm_ipc),y            ; PARY equivalent
        tax
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi

	;; A = vv.lo;
        iny
        sty     savey

        lda     (_ivm_ipc),y
        tax
        lda     MEM_LO_BASE,x           ; fill byte in A

        pha
        ldx     _ivm_acc+1              ; hi
        txa
        clc
        adc     tmp_hi
        sta     tmp_hi
        pla

        ldy     _ivm_acc                ; lo
        beq     op_m_page
op_m_loop:
        dey
        sta     (tmp_lo),y
        bne     op_m_loop
op_m_page:
        dec     tmp_hi
        dex
        bpl     op_m_loop

        jmp     pnext
;;; ------------------------------------------------------------
;;; Not yet ported (code exists in ivm-vm.asm; needs param rewrite)
;;; ------------------------------------------------------------
op_V:           ; memmove
.ifndef IVM_LISP
op_y:           ; call with 2 args
op_hash:
op_colon:
op_D:
op_c:
op_d:
op_g:
.endif
                ; op_R, op_T: real impl below, before op_del
op_W:
op_h:
op_k:
op_o:
op_p:
op_z:
        jmp     op_bad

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
;;; truth for the semantics: op_T in ivm.c; ivm-vm.asm has this same
;;; routine over (mem),Y instead of absolute,X.
;;;
;;; fptab/callv stay zp-indirect either way, so this still needs Y for
;;; them: FIXIPC first, to free Y from the ipc offset it otherwise
;;; holds throughout this file.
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
        ldx     tail_src
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        ldx     tail_dst
        lda     tmp_lo
        sta     MEM_LO_BASE,x
        lda     tmp_hi
        sta     MEM_HI_BASE,x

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
        ldx     _ivm_fp
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        ldx     tail_nfp
        lda     tmp_lo
        sta     MEM_LO_BASE,x
        lda     tmp_hi
        sta     MEM_HI_BASE,x

        ;; mem[nfp+FR_PREV] = mem[fp+FR_PREV]
        lda     _ivm_fp
        clc
        adc     #FR_PREV
        tax
        lda     MEM_LO_BASE,x
        sta     tmp_lo
        lda     MEM_HI_BASE,x
        sta     tmp_hi
        lda     tail_nfp
        clc
        adc     #FR_PREV
        tax
        lda     tmp_lo
        sta     MEM_LO_BASE,x
        lda     tmp_hi
        sta     MEM_HI_BASE,x

t_sameframe:
        ;; mem[nfp+FR_ACC] = ACC (the last arg)
        lda     tail_nfp
        clc
        adc     #FR_ACC
        tax
        lda     _ivm_acc
        sta     MEM_LO_BASE,x
        lda     _ivm_acc+1
        sta     MEM_HI_BASE,x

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
        NEXT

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
        tax
        lda     MEM_LO_BASE,x
        and     #$3F
        sta     tail_fi
        tay
        lda     (_ivm_fptab),y
        sta     tail_nfp

        lda     tail_cnt
        bne     a_tail

        ;; mem[nfp+FR_RET] = ipc + 3
        ldx     tail_nfp
        lda     _ivm_ipc
        clc
        adc     #3
        sta     MEM_LO_BASE,x
        lda     _ivm_ipc+1
        adc     #0
        sta     MEM_HI_BASE,x

        ;; mem[nfp+FR_PREV] = fp
        inx
        inx
        lda     _ivm_fp
        sta     MEM_LO_BASE,x
        lda     #0
        sta     MEM_HI_BASE,x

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
        NEXT

.ifdef IVM_LISP
;;; y 42 n f / y 43 n d (and x 41 d / x 44 d: x_clo): closures, in C
;;; (clo_op: ipc at the id, it leaves ipc at what runs next). Other y:
;;; not ported
op_y:
        lda     (_ivm_ipc),y
        cmp     #XY_LISP
        bcs     x_clo
        jmp     op_bad
x_clo:
        FIXIPC
        jsr     _clo_op
        ldy     #0
        NEXT
.endif

;;; DEL (127): FIX, re-base ipc (compiler puts one every FIX_RUN bytes)
op_del:
        FIXIPC
        NEXT

done:
        lda     _ivm_acc
        ldx     _ivm_acc+1
        rts


.export _IVM_ASM_END
_IVM_ASM_END:

.segment "ALIGNDATA"
.align 256, $42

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
