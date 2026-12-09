;; test-fun-recurse.l - test-fun-recurse.c in Lisp: real recursion (R),
;; fac and fib (not tail calls). putz putn putnl as the C's

(defun fac (n)
  (if (<= n 1) 1
      (* n (fac (1- n)))))

(defun fib (n)
  (if (<= n 1) n
      (+ (fib (1- n)) (fib (- n 2)))))

(defun main ()
  (putz "factorial:\t1 1 2 6 24 120 5040\n\t\t")
  (dotimes (i 6) (putn (fac i)))
  (putnl (fac 7))

  (putz "fib:\t\t0 1 1 2 3 5 8 55 610\n\t\t")
  (dotimes (i 7) (putn (fib i)))
  (putn (fib 10))
  (putnl (fib 15)))
