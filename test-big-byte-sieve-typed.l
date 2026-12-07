;; test-big-byte-sieve-typed.l - test-big-byte-sieve.l, its variables :word
;;
;; Our compiler doesn't care (a variable is a word anyway): this is for
;; sbcl ecl, whose cl-prelude.lisp declares a :word fixnum, so they
;; compile it without generic arithmetic, as a typed CL program.

(defconstant SIZE 8190)
(defconstant SIZEPL (+ 1 SIZE))

(defarray :char flags SIZEPL)

(defun sieve () (let ((:word i 0) (:word prime 0) (:word k 0) (:word count 0) (:word iter 0))
  (dotimes (iter 10000)
    (setf count 0)
    (dotimes (i SIZEPL) (setf (aref flags i) 1))
    (dotimes (i SIZEPL)
      (cond ((aref flags i)
             (setf prime (+ i i 3))
             (setf k (+ i prime))
             (while (<= k SIZE)
               (setf (aref flags k) 0)
               (setf k (+ k prime)))
             (setf count (+ 1 count))))))
  (princ "primes: ")
  (print count)
  0))

(defun main ()
  (sieve))
