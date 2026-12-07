;; test-big-byte-sieve.l - test-byte-sieve-array.l, 10000 rounds (native only)
;;
;; A test-big-*: long enough to time: ptest runs it on the native
;; backends only. The same sieve as test-big-byte-sieve.c, to compare
;; sbcl ecl with clang and our arm JIT on one program.

(defconstant SIZE 8190)
(defconstant SIZEPL (+ 1 SIZE))

(defarray :char flags SIZEPL)

(defun sieve () (let ((i 0) (prime 0) (k 0) (count 0) (iter 0))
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
