;;; test-heap-asm.asm - ivm-lib.asm's heap: malloc, pagealloc, cons
;;;
;;; A small heap, $6000-$6800, so it fills up. Each case prints the
;;; returned pointer in hex (0: failed) and a newline.
;;;
;;;   cl65 -t sim6502 -o test-heap-asm.sim test-heap-asm.asm ivm-lib.asm
;;;   sim65 test-heap-asm.sim | diff test-heap-asm.out -
;;;
;;; Tested:
;;;
;;; - malloc bumps down from the top, even: sizes rounded up
;;; - malloc of 0 or 32K+ bytes: 0
;;; - malloc clears its block, not the byte after
;;; - pagealloc bumps up from the bottom: $XX00, cleared (cons's pages:
;;;   pagenew, not cleared)
;;; - pagealloc of 0 or 128+ pages: 0
;;; - the two ends can meet exactly, not cross
;;; - cons: 63 cells a page ($XXFB down to $XX03), car / cdr stored,
;;;   a new page lazily on the 64th, through (zp04),Y
;;; - cons with no memory: a dummy cell $0103, never 0; the next one
;;;   tries for a page again

        .import _opmalloc, _oppagealloc, _opcons
        .import _ivmlib_heap, _ivmlib_heapend
        .import _opputfx, _opputfz
        .export _main

        JT      = $FE
        BOTTOM  = $6000
        TOP     = $6800

        .code

;;; print AX in hex, a newline
.macro  SHOW
        ldy     #0
        jsr     _opputfx
        jsr     _opputfz
        .byte   10, 0
.endmacro

;;; AX = malloc(n)
.macro  MALLOC n
        lda     #<(n)
        ldx     #>(n)
        jsr     _opmalloc
.endmacro

;;; AX = pagealloc(n): its page as an address ($XX00), 0 if none
.macro  PAGES n
        lda     #(n)
        jsr     _oppagealloc
        tax
        lda     #0
.endmacro

;;; AX = cons(car, cdr)
.macro  CONS car, cdr
        lda     #<(car)
        sta     JT
        lda     #>(car)
        sta     JT+1
        lda     #<(cdr)
        ldx     #>(cdr)
        jsr     _opcons
.endmacro

;;; AX = the byte at adr
.macro  PEEK adr
        lda     adr
        ldx     #0
.endmacro

_main:
        ;; $04 = 0, as _ivmlib_start's NIL / t: cons writes through
        ;; (zp04),Y. (cl65's own config here: $04-$05 is cc65's regsave,
        ;; unused by us)
        lda     #0
        sta     $04

        ;; the heap
        lda     #<BOTTOM
        sta     _ivmlib_heap
        lda     #>BOTTOM
        sta     _ivmlib_heap+1
        lda     #<TOP
        sta     _ivmlib_heapend
        lda     #>TOP
        sta     _ivmlib_heapend+1

        ;; dirty: $FF at the top's last page and the byte after it
        lda     #$FF
        ldy     #0
@dirty: sta     TOP-$100,y
        iny
        bne     @dirty
        sta     TOP

;;; malloc(0), malloc($8000): 0 0
        MALLOC  0
        SHOW
        MALLOC  $8000
        SHOW

;;; malloc(10): 67f6, cleared: 0 0, the byte after: ff
        MALLOC  10
        SHOW
        PEEK    TOP-10
        SHOW
        PEEK    TOP-1
        SHOW
        PEEK    TOP
        SHOW

;;; malloc(299): 66ca (300: even)
        MALLOC  299
        SHOW

;;; pagealloc(0), (128): 0 0
        PAGES   0
        SHOW
        PAGES   128
        SHOW

;;; pagealloc(1), (2): 6000 6100; the first one cleared: 0 0
        lda     #$FF
        ldy     #0
@dirty2:
        sta     BOTTOM,y
        iny
        bne     @dirty2
        PAGES   1
        SHOW
        PAGES   2
        SHOW
        PEEK    BOTTOM
        SHOW
        PEEK    BOTTOM+$FF
        SHOW

;;; cons: 63fb, its car 1111, cdr 2222; the next: 63f7
        CONS    $1111, $2222
        SHOW
        lda     $63FB
        ldx     $63FC
        SHOW
        lda     $63FD
        ldx     $63FE
        SHOW
        CONS    3, 4
        SHOW

;;; 61 more: the last 6303; the 64th: a new page, 64fb
        ldy     #61
@fill:  tya
        pha
        CONS    5, 6
        sta     p
        stx     p+1
        pla
        tay
        dey
        bne     @fill
        lda     p
        ldx     p+1
        SHOW
        CONS    7, 8
        SHOW

;;; the bottom $6500, the top $66ca: pagealloc(2): 0, (1): 6500
        PAGES   2
        SHOW
        PAGES   1
        SHOW

;;; the ends meet: malloc(203): 0, (202): 6600, (1): 0
        MALLOC  203
        SHOW
        MALLOC  202
        SHOW
        MALLOC  1
        SHOW

;;; no memory: the 62 cells left in page $64, then cons: the dummy 103,
;;; its car 9999; again: 103 (it tries for a page again, not page 1 on)
        ldy     #62
@rest:  tya
        pha
        CONS    5, 6
        pla
        tay
        dey
        bne     @rest
        CONS    $9999, $AAAA
        SHOW
        lda     $0103
        ldx     $0104
        SHOW
        CONS    7, 8
        SHOW

        lda     #0
        tax
        rts

;;; the last cell of the 61 (not zero page: that's sim65's and the lib's)
p:      .word   0
