;;; ivm-gc-table-not-used.asm - parked: the GC roots' table and gcscan2
;;;
;;; NOT ASSEMBLED, NOT LINKED. Code pieces kept for later (2026-12-19).
;;;
;;; Plan B step 2 (GC-DESIGN.md "B"): a roots' table in ivm-lib.asm, so a
;;; VM runner could register many VMs' roots. Tested (GC_STRESS=1 over
;;; the lisp tests, test-gcpairs-asm: right), but not taken:
;;; - +100 B in every image that conses, for nothing a JIT image needs
;;;   (its roots are always the same two: mem[], the data)
;;; - a registry duplicates what the process structures say already.
;;;   Instead (Jonas): a gc routine for the process structure, given its
;;;   pointer, calling a few primitives on it:
;;;     gc_mem(addr, n, step)   step 2: slots (words), 1: raw bytes
;;;     gc_addr(root)           one word
;;;     gc_splithilo(lo, hi, n) split slots: lo[i] with hi[i] (both asm
;;;                             VMs keep slice_lo[] slice_hi[])
;;;   gcscan2 below is that last one.
;;;
;;; GC_STRESS found one bug here, worth remembering: mklib's units start
;;; at each named label and an image packs only the units its code
;;; uses. A table with a label per field (_ivmlib_gcr1 gcr1n ..) came
;;; apart in a packed image: one label for the whole table.


;;; ---- gcscan2: split slots (keep: step 3, the asm VMs, needs it) ----

;;; gcscan2: split slots, lo[i] with hi[i] (the asm VMs' slice_lo slice_hi),
;;; marked: a word nowhere in memory, so gcscan never sees it.
;;;
;;;   ptr1       lo[]
;;;   tmp3 tmp4  hi[]
;;;   A          the pairs, 1 .. 256 (0: 256)
;;; 25 B; ~25 c a pair + gcmark
gcscan2:
        sta     gcn2
        ldy     #0
@l:     lda     (tmp3),y                ;; hi
        tax
        lda     (ptr1),y                ;; lo
        sty     gcy2
        jsr     gcmark
        ldy     gcy2
        iny
        cpy     gcn2
        bne     @l
        rts

gcn2:    .byte  0                       ;; gcscan2: the pairs
gcy2:    .byte  0                       ;;   the one


;;; ---- the roots' table (in gcroots, after the stack's scans) ----

        ;; the roots' table: _ivmlib_gcrtab (0: the lib's own, _ivmlib_gcr:
        ;; an image's mem[] and data), _ivmlib_gcrn entries of 6 bytes:
        ;;   +0  from      a range of words (every byte offset), or lo[]
        ;;   +2  n         its bytes, or its pairs (1 .. 256); 0: none
        ;;   +4  hi        0: words (gcscan); else hi[]: lo[i] with hi[i]
        ;;                 (gcscan2: the asm VMs' split slots). Told
        ;;                 apart by hi's high byte: hi[] not in zp
        lda     _ivmlib_gcrtab+1
        bne     :+
        lda     #<_ivmlib_gcr
        sta     ptr2
        lda     #>_ivmlib_gcr
        sta     ptr2+1
        lda     #2
        bne     @tab                    ;; always
:       sta     ptr2+1
        lda     _ivmlib_gcrtab
        sta     ptr2
        lda     _ivmlib_gcrn
@tab:   sta     gcrk

        ;; an entry: from -> ptr1, hi -> tmp3 tmp4 (gcscan2's), n -> AX
@ent:   dec     gcrk
        bmi     @mall
        ldy     #0
        lda     (ptr2),y
        sta     ptr1
        iny
        lda     (ptr2),y
        sta     ptr1+1
        ldy     #4
        lda     (ptr2),y
        sta     tmp3
        iny
        lda     (ptr2),y
        sta     tmp4
        ldy     #2
        lda     (ptr2),y
        iny
        tax                             ;; (n lo)
        ora     (ptr2),y
        beq     @next                   ;; n 0: none
        lda     (ptr2),y
        pha
        txa
        tay                             ;; (n lo in Y)
        pla
        tax                             ;; X n hi
        tya                             ;; A n lo
        ldy     tmp4
        bne     @pairs
        jsr     gcscan
        jmp     @next
@pairs: jsr     gcscan2

        ;; the next entry: + 6
@next:  clc
        lda     ptr2
        adc     #6
        sta     ptr2
        bcc     @ent
        inc     ptr2+1
        bcs     @ent                    ;; always

@mall:  ;; (gcroots goes on: malloc's blocks)


;;; ---- its vars ----

;;; the roots' table (gcroots): the lib's own two entries (the image
;;; writer: ivm-image.c, ivm.c, by word: 0 1, 3 4); a VM runner its own,
;;; by _ivmlib_gcrtab. One label (see above)
_ivmlib_gcr:
        .word   0, 0, 0                 ;; mem[] (-z: in the zero page): from,
                                        ;;   bytes, hi 0 (words)
        .word   0, 0, 0                 ;; the data (the atoms): the same
_ivmlib_gcrtab: .word 0                 ;; another table (0: the above two)
_ivmlib_gcrn:  .byte 0                  ;;   its entries
gcrk:    .byte  0                       ;; gcroots: entries left


;;; ---- the writers, C (were) ----
;;;
;;; ivm-image.c (host_image):
;;;   { word g = hl_sym("_ivmlib_gcr"); uchar *q;
;;;     word v[4] = { mem_base, membytes, imgdata, datalen };
;;;     uchar k, at[4] = { 0, 2, 6, 8 };
;;;     for (k = 0; k < 4; k++) {
;;;       q = HL(g + at[k]);
;;;       q[0] = (uchar)v[k]; q[1] = (uchar)(v[k] >> 8);
;;;     }
;;;   }
;;;
;;; ivm.c (jit_gcroots):
;;;   extern word ivmlib_gcr[6];        // 2 x (from, n, hi 0)
;;;   ivmlib_gcr[0] = mem;  ivmlib_gcr[1] = memn;
;;;   ivmlib_gcr[3] = data; ivmlib_gcr[4] = datan;
;;;
;;; Its test: test-gcpairs-asm.asm (below as it was, in TMP): a list's
;;; head only in lo[3] hi[3], _opgc's live cells: 10 with the entry,
;;; 0 without, 10 again.
;;; | ;;; test-gcpairs-asm.asm - the GC's roots' table: split slots (gcscan2)
;;; | ;;;
;;; | ;;; A list of 10 cells, its head only in a split pair (lo[3], hi[3]:
;;; | ;;; as the asm VMs' slice_lo slice_hi), nowhere else. _opgc: the live
;;; | ;;; cells. With the table pointing at the pair: 10 (the list kept).
;;; | ;;; Without (no entries): 0. Then with it again (the cells were freed
;;; | ;;; meanwhile? no: _opgc only marks; the list is still intact): 10.
;;; | 
;;; |         .import _opcons, _opgc, _opputnum, _opputchar
;;; |         .import _ivmlib_heap, _ivmlib_heapend, _ivmlib_gcrtab, _ivmlib_gcrn
;;; |         .export _main
;;; | 
;;; |         JT      = $FE
;;; |         BOTTOM  = $6000
;;; |         TOP     = $6800
;;; | 
;;; |         .code
;;; | _main:
;;; |         lda     #0
;;; |         sta     $04
;;; |         lda     #<BOTTOM
;;; |         sta     _ivmlib_heap
;;; |         lda     #>BOTTOM
;;; |         sta     _ivmlib_heap+1
;;; |         lda     #<TOP
;;; |         sta     _ivmlib_heapend
;;; |         lda     #>TOP
;;; |         sta     _ivmlib_heapend+1
;;; | 
;;; |         ;; the list: 10 cells, (k . list), its head in AX
;;; |         lda     #0
;;; |         tax
;;; |         ldy     #10
;;; | @l:     sty     JT
;;; |         pha
;;; |         lda     #0
;;; |         sta     JT+1
;;; |         pla
;;; |         sty     cnt
;;; |         jsr     _opcons
;;; |         ldy     cnt
;;; |         dey
;;; |         bne     @l
;;; | 
;;; |         ;; its head only in lo[3] hi[3]
;;; |         sta     lo+3
;;; |         stx     hi+3
;;; |         lda     #0
;;; |         sta     JT
;;; |         sta     JT+1
;;; | 
;;; |         ;; the table: one entry, the pairs
;;; |         lda     #<tab
;;; |         sta     _ivmlib_gcrtab
;;; |         lda     #>tab
;;; |         sta     _ivmlib_gcrtab+1
;;; |         lda     #1
;;; |         sta     _ivmlib_gcrn
;;; |         jsr     gc
;;; | 
;;; |         ;; no entries
;;; |         lda     #0
;;; |         sta     _ivmlib_gcrn
;;; |         jsr     gc
;;; | 
;;; |         ;; the entry again
;;; |         lda     #1
;;; |         sta     _ivmlib_gcrn
;;; |         jsr     gc
;;; |         rts
;;; | 
;;; | ;;; a collection, its live cells printed, a newline (AX, A X Y clobbered)
;;; | gc:     lda     #0
;;; |         tax
;;; |         jsr     _opgc
;;; |         jsr     _opputnum
;;; |         lda     #10
;;; |         jmp     _opputchar
;;; | 
;;; |         .data
;;; | tab:    .word   lo, 8, hi               ;; lo[], 8 pairs, hi[]
;;; | lo:     .res    8
;;; | hi:     .res    8
;;; | cnt:    .byte   0
