; test-bench-lisp-cdr.l - cdr (op d) in a loop, for its speed
;
; - 10000 rounds of (cdr (cdr (cdr l))): 3 d each, on (1 2 3 4)
; - 100 walks of l by cdr: 4 d each, n counts the cells
;
; Expected output at each line.

(defun main ()
  (let ((l (list 1 2 3 4)) (x nil) (n 0))
    (dotimes (i 10000)
      (setq x (cdr (cdr (cdr l)))))
    (print (car x))                      ; 4
    (dotimes (i 100)
      (let ((p l))
        (while p (setq p (cdr p)) (incf n))))
    (print n)))                          ; 400
