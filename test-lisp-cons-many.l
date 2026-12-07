; test-lisp-cons-many.l - many conses: ivm-lib's _opcons over pages
;
; _opcons takes a page (pagealloc) and hands out its 63 cells, $XXFB
; down to $XX03; the 64th takes a new page. Here 300 + 300 cells:
; 10 pages, every page boundary crossed with live data on both sides.
;
; - build: 300 conses, the numbers 299 .. 0
; - len, sum: every cell read back (sum 0..299 = 44850)
; - rev: 300 more conses, the same numbers back up
; - a cons with a constant car (the JIT's const path)
;
; Expected output at each line.

(defun build (n)
  (let ((l nil))
    (dotimes (i n) (push i l))
    l))

(defun len (l acc)
  (if (null l) acc (len (cdr l) (1+ acc))))

(defun sum (l)
  (let ((s 0))
    (dolist (x l) (incf s x))
    s))

(defun rev (l r)
  (while l (push (pop l) r))
  r)

(defun main ()
  (let ((l (build 300)))
    (print (len l 0))                    ; 300
    (print (sum l))                      ; 44850
    (print (car l))                      ; 299
    (print (cadr l))                     ; 298
    (let ((r (rev l nil)))
      (print (len r 0))                  ; 300
      (print (sum r))                    ; 44850
      (print (car r))                    ; 0
      (print (cadr r))))                 ; 1
  (print (car (cons 7 nil)))             ; 7
  (print (cdr (cons 7 nil))))            ; 0
