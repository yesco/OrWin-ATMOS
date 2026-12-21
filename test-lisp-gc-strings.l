;; parse.x -DSAFE
; test-lisp-gc-strings.l - strings in the data (no values in them)
; while cons churns
;
; The GC scans the image's data every byte offset at each collection
; (ivm-lib.asm gcroots: gcr2, gcr2n; ivm-gc.c GC_BYTES): the atoms'
; values are there (a car at xxx01). Strings hold no values, but they
; were scanned too. With -O they go after the rest of the data, past
; the header's datab, and the GC scans only up to it.
;
; Here 16 strings of 100 bytes (1600 bytes of text), a small word array
; v keeps 10 lists while 60 rounds cons ~120,000 cells (as
; test-lisp-gc-bytes.l, its :char array in the bss).
;
; SAFE: a number ends in 0 (no number looks like a pointer).
;
; Expected output:
;   10       the lists kept in v, each still (k k+1 k+2)
;   1000     the last round's list
;   60       the rounds
;   s15's text, still there

(defvar s0 "00abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s1 "01abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s2 "02abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s3 "03abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s4 "04abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s5 "05abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s6 "06abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s7 "07abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s8 "08abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s9 "09abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s10 "10abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s11 "11abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s12 "12abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s13 "13abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s14 "14abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defvar s15 "15abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz0123456789abcdefghijklmnopqrstuvwxyz")
(defarray v 10)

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
  (let ((ok 0) (s nil) (rounds 0))

    ;; v: a list each
    (dotimes (i 10)
      (setf (aref v i) (cons i (cons (+ i 1) (cons (+ i 2) nil)))))

    ;; the churn
    (dotimes (r 60)
      (setq s (rev (mklist 1000)))
      (incf rounds))

    ;; the lists still there
    (dotimes (j 10)
      (let ((l (aref v j)))
        (if (= (+ (car l) (+ (car (cdr l)) (car (cdr (cdr l)))))
               (+ (* j 3) 3))
            (incf ok))))

    (print ok)
    (print (len s))
    (print rounds)
    (puts s15)))
