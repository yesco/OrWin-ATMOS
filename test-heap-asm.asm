;;; test-heap-asm.asm - ivm-lib.asm's heap: malloc, pagealloc, cons
;;;
;;; A small heap, $6000-$6800, so it fills up. Each case prints the
;;; returned pointer in hex (0: failed) and a newline.
;;;
;;; The addresses are fixed: the heap is, so each malloc / pagealloc /
;;; cons result is known, and their bytes are read back from there
;;; (e.g. the first cons cell: page $63, cell 0 at $0F: $630F).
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
;;; - cons: 60 cells a page ($XX0F up to $XXFB, ivm-gc.c's pages), car /
;;;   cdr stored, a new page lazily on the 61st, through (zp04),Y
;;; - cons with no page left: a collection. A list rooted in the zero
;;;   page stays; the cells nothing points to are taken again
;;; - cons with all cells live: exit 255 (sim65; the Atmos: a dummy cell
;;;   $0103, never 0)

        .import _opmalloc, _oppagealloc, _opcons
        .import _ivmlib_heap, _ivmlib_heapend
        .import _opputfx, _opputfz
        .export _main

        JT      = $FE
        ;; the test's own list (PUSH): its head kept here. Not a root
        ;; (the GC scans only its own zero page, ivm-lib.asm gcroots):
        ;; the list is live as the cdr in flight of each PUSH's cons
        ;; (consd), the head being that cdr. Not the GC's
        HEAD    = $F0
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

;;; AX = cons(car, HEAD), the new HEAD: (push car HEAD), the test's list
.macro  PUSH car
        lda     #<(car)
        sta     JT
        lda     #>(car)
        sta     JT+1
        lda     HEAD
        ldx     HEAD+1
        jsr     _opcons
        sta     HEAD
        stx     HEAD+1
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

;;; cons: 630f, its car 1111, cdr 2222; the next: 6313
        CONS    $1111, $2222
        SHOW
        lda     $630F
        ldx     $6310
        SHOW
        lda     $6311
        ldx     $6312
        SHOW
        CONS    3, 4
        SHOW

;;; 58 more: the last 63fb; the 61st: a new page, 640f
        ldy     #58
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

;;; no page left: a list in the 59 cells left in page $64 (its head
;;; the cons's cdr in flight: a root), then cons: a collection. Page $63's
;;; cells (nothing points to them) are free again: 630f, its cdr the
;;; list's head kept, 64fb
        lda     #0
        sta     HEAD
        sta     HEAD+1
        ldy     #59
@rest:  tya
        pha
        PUSH    5
        pla
        tay
        dey
        bne     @rest
        PUSH    9
        SHOW
        lda     $6311
        ldx     $6312
        SHOW

;;; all live: the 60 cells free (page $63's 59 left, 640f: cons 7 8
;;; was no list's) on the list, then cons: exit 255, nothing more
;;; printed
        ldy     #60
@live:  tya
        pha
        PUSH    5
        pla
        tay
        dey
        bne     @live
        PUSH    $9999
        SHOW                            ;; not reached

        lda     #0
        tax
        rts

;;; the last cell of the 61 (not zero page: that's sim65's and the lib's)
p:      .word   0
