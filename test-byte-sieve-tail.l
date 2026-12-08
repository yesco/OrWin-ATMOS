;; test-byte-sieve-array.l with tail recursion instead of loops
;;
;; Each loop is a function calling itself in tail position (a T: a
;; jump, no stack). The cost of the lispy way against dotimes / while.
;; Expected: 10 iterations, primes: 1899
;; -

(defconstant SIZE 8190)
(defconstant SIZEPL (+ 1 SIZE))

(defarray :char flags SIZEPL)

;; strike: flags[k], flags[k + prime] .. up to SIZE = 0
(defun strike (k prime)
  (when (<= k SIZE)
    (setf (aref flags k) 0)
    (strike (+ k prime) prime)))

;; scan: count the primes from i, striking their multiples
;;
;; Returns: count + the primes found from i on
(defun scan (i count)
  (cond ((> i SIZE) count)
        ((aref flags i)
         (let ((prime (+ i i 3)))
           (strike (+ i prime) prime)
           (scan (1+ i) (1+ count))))
        (t (scan (1+ i) count))))

;; sieve: n rounds, each fills flags and scans
;;
;; Returns: the last round's count
(defun sieve (n count)
  (if (zerop n) count
      (progn
        (dotimes (i SIZEPL) (setf (aref flags i) 1))
        (sieve (1- n) (scan 0 0)))))

(defun main ()
  (print "10 iterations")
  (princ "primes: ")
  (print (sieve 10 0))
  0)
