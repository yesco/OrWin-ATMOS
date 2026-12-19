;; test-fun-straddle-recurse.l - test-fun-straddle-recurse.c in Lisp: a
;; self call (R) in the args of a plain call to a function its own body
;; calls (mg (ms ..) (ms ..)): mg's staged a went to temps, R saves
;; them. putz putn putnl as the C's

(defun mg (a b) (+ (* a 10) b))

(defun ms (n)
  (if (< n 2) 1
      (mg (ms (- n 1)) (ms (- n 2)))))

(defun h (a b c) (+ a (+ b c)))

(defun tt (n)
  (if (< n 1) 1
      (h n (tt (- n 1)) (+ n 5))))

(defun main ()
  (putz "ms:\t1 1 11 111 1121\n\t\t")
  (dotimes (i 5) (if (< i 4) (putn (ms i)) (putnl (ms i))))
  (putz "t:\t\t1 8 17 28 41\n\t\t")
  (dotimes (i 5) (if (< i 4) (putn (tt i)) (putnl (tt i)))))
