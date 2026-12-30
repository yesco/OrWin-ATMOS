; test-lisp-gc-barrier-spread.l - the logged barrier's worst case
;
; An old list of 1,000 cells lives all the run. Each round makes one
; fresh list of 4 cells and stores it into every old cell's car: 1,000
; stores into distinct old cells. Then 200 cells of garbage (the
; minors come).
;
; A logged barrier (TODO.md, the barrier's worst cases): each store
; logs its cell, 1,000 of them between two minors: the log fills, a
; major (or a trace) then.
;
; The eager one (ivm-gc.c gc_wb, the 6502's _opwb): the first store
; marks the fresh list, the others find it marked: a test each.
;
; 60 rounds: 60,000 stores into old cells, 12,240 conses. The numbers
; stay small (SAFE's 15 bits). Expected output at each line.

;; a list of n zeros
(defun zeros (n)
  (let ((l nil))
    (dotimes (i n) (push 0 l))
    l))

;; a fresh list of k numbers: r + k - 1 .. r
(defun fresh (k r)
  (let ((l nil))
    (dotimes (i k) (push (+ r i) l))
    l))

(defun len (l)
  (let ((n 0))
    (while l (incf n) (setq l (cdr l)))
    n))

;; how many cars are x itself (eq)
(defun shares (l x)
  (let ((n 0))
    (while l
      (if (eq (car l) x) (incf n))
      (setq l (cdr l)))
    n))

(defun main ()
  (let ((old (zeros 1000)) (l nil) (y nil) (g 0))
    (dotimes (r 60)
      (setq y (fresh 4 r))
      (setq l old)
      (while l
        (rplaca l y)
        (setq l (cdr l)))
      (incf g (len (fresh 200 r))))
    (print (len old))                        ; 1000
    (print (shares old y))                   ; 1000
    (print (car (car old)))                  ; 62: round 59's, 59 + 3
    (print g)))                              ; 12000
