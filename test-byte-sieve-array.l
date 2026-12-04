;; same as test-byte-sieve-array.c
;;
;; from wikipedia byte sieve: flags a static array (byte-sieve-primes.c:
;; malloc). Expected: 10 iterations, primes: 1899
;; -

(defconstant SIZE 8190)
(defconstant SIZEPL (+ 1 SIZE))

(defarray :char flags SIZEPL)

(defun sieve () (let ((i 0) (prime 0) (k 0) (count 0) (iter 0))
  (print "10 iterations")

  (dotimes (iter 10) 
    (setf count 0)

    ;; TODO: recognized as memset! save bytes and time!
    (dotimes (i SIZEPL) (setf (aref flags i) 1))
    
    (dotimes (i SIZEPL) (progn
      (cond ((aref flags i)
	     (setf prime (+ i i 3))
	     (setf k (+ i prime))
	     (while (<= k SIZE)
	       (setf (aref flags k) 0)
	       (setf k (+ k prime)))
	     (setf count (+ 1 count)))))))

  (princ "primes: ")
  (print count)
  0))

(defun main ()
  (sieve))

