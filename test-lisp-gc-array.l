;; parse.x -DSAFE
; test-lisp-gc-array.l - a big word array as a GC root, while cons churns
;
; SAFE: the values tagged, a number ends in 0 (no number looks like a
; pointer: the scan rejects every one at its first test). Its numbers
; fit SAFE's 15 bits (the largest 13,993).
;
; A static array is a root: it can hold lisp values, so the GC scans it
; whole at every collection (ivm-lib.asm gcroots: gcr3 .. gctop, every
; byte offset). Here v has 2000 words (4000 bytes):
;
; - numbers in most of them, odd and even (an odd one looks like a
;   pointer: the scan must reject it)
; - every 100th a list (k k+1 k+2), kept by the array alone
;
; Each round conses garbage (a list of 1000, reversed): 60 rounds,
; ~120,000 conses, the collections as often as test-lisp-gc-churn.l's.
; The lists in v must survive them all. On the 6502 it measures the
; roots' scan (4000 bytes a collection) against the mark (few live
; cells).
;
; Expected output:
;   20       the lists kept in v, each still (k k+1 k+2)
;   1000     the last round's list
;   60       the rounds
;   273      four numbers still there: v[1] v[2] v[1999] v[73]
;            (i * 7 mod 509: 7 + 14 + 250 + 2)

(defarray v 2000)

;; a list of n numbers
(defun mklist (n)
  (let ((l nil))
    (dotimes (i n) (push i l))
    l))

(defun rev (l)
  (let ((r nil))
    (while l (push (car l) r) (setq l (cdr l)))
    r))

(defun len (l)
  (let ((n 0))
    (while l (incf n) (setq l (cdr l)))
    n))

(defun main ()
  (let ((ok 0) (s nil) (rounds 0) (sum 0))

    ;; v: numbers, every 100th a list
    (dotimes (i 2000)
      (if (= (mod i 100) 0)
          (setf (aref v i) (cons i (cons (+ i 1) (cons (+ i 2) nil))))
          (setf (aref v i) (mod (* i 7) 509))))

    ;; the churn
    (dotimes (r 60)
      (setq s (rev (mklist 1000)))
      (incf rounds))

    ;; the lists still there
    (dotimes (j 20)
      (let ((l (aref v (* j 100))))
        (if (= (+ (car l) (+ (car (cdr l)) (car (cdr (cdr l)))))
               (+ (* j 300) 3))
            (incf ok))))

    ;; four numbers still there: 7 + 14 + 250 + 2
    (setq sum (+ (aref v 1) (+ (aref v 2) (+ (aref v 1999) (aref v 73)))))

    (print ok)
    (print (len s))
    (print rounds)
    (print sum)))
