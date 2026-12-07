; test-bench-lisp-car.l - car (op : C..R, 1 step) in a loop, for its speed
;
; - 10000 rounds of 3 (car l) on (7 8 9)
; - 10000 rounds of (car (car tr)), 2 ops : on ((5 6) 7): not caar
;
; Expected output at each line.

(defun main ()
  (let ((l (list 7 8 9)) (tr (cons (list 5 6) (list 7))) (x 0))
    (dotimes (i 10000)
      (setq x (car l))
      (setq x (car l))
      (setq x (car l)))
    (print x)                            ; 7
    (dotimes (i 10000)
      (setq x (car (car tr))))
    (print x)))                          ; 5
