;; parse.x -DSAFE
; test-lisp-gc-bytes.l - a big byte array (no values in it) while cons
; churns
;
; The GC scans the static arrays whole at each collection (ivm-lib.asm
; gcroots: gcr3 .. gctop, by slot), a :char array too, though its
; bytes are no values. Here flags has 4000 bytes (2000 slots scanned a
; collection, for nothing: test-lisp-gc-array.l's size, words there),
; a small word array v keeps 10 lists while 60 rounds cons ~120,000
; cells. The next step (TODO.md: the GC's
; roots, what holds no values skipped: :char arrays first, skipped)
; makes flags cost nothing: this test shows it, against
; test-lisp-gc-array.l (its array words: scanned either way).
;
; SAFE: a number ends in 0 (no number looks like a pointer).
;
; Expected output:
;   10       the lists kept in v, each still (k k+1 k+2)
;   1000     the last round's list
;   60       the rounds
;   1334     flags' 1s (every 3rd byte of 4000), still there
;
; 4000 bytes: the host's 32 KB soft heap has room for no more and the
; churn (6000: out of conses there)

(defarray :char flags 4000)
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
  (let ((ok 0) (s nil) (rounds 0) (ones 0))

    ;; flags: every 3rd byte 1; v: a list each
    (dotimes (i 4000)
      (if (= (mod i 3) 0)
          (setf (aref flags i) 1)
          (setf (aref flags i) 0)))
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

    ;; flags still there
    (dotimes (i 4000)
      (if (= (aref flags i) 1) (incf ones)))

    (print ok)
    (print (len s))
    (print rounds)
    (print ones)))
