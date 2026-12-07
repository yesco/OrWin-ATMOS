; test-lisp-apply-perf.l - APPLY (ops e f) in a loop, for its speed
;
; 1000 rounds of: a one-arg apply, a two-arg apply (one arg staged on
; the proxy frame), a function in a variable, and a tail apply (f).
; Each round adds 1 + 2 + 1 + 3 = 7 to n.
;
; Expected output at each line.

(defun inc (x) (1+ x))
(defun add (a b) (+ a b))
(defun call2 (f a b) (f a b))

(defun main ()
  (let ((n 0) (g #'inc))
    (dotimes (i 1000)
      (setq n (funcall #'inc n))
      (setq n (funcall #'add n 2))
      (setq n (g n))
      (setq n (call2 #'add n 3)))
    (print n)))                          ; 7000
