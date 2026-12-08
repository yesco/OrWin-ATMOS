; test-lisp-apply-nested.l - an APPLY in the arguments of an APPLY
;
; KNOWN BUG: every apply stages its earlier args on the same proxy
; frame, so the inner one overwrites the outer one's: (f 10 (f 1 2))
; gives 4 (1 + 3), not 13. The same problem R's save solves for direct
; calls (foo(x, foo(y, z)) in C); e and f don't save.
;
; - the inner apply as the last arg: broken
; - as the first arg: ok (it runs before anything is staged)
; - funcall: the same
; - a let first: ok
;
; Expected output at each line.

(defun add (a b) (+ a b))

(defun main ()
  (let ((f #'add) (x 0))
    (print (f 10 (f 1 2)))               ; 13
    (print (f (f 1 2) 10))               ; 13
    (print (funcall f 5 (funcall f 1 1))); 7
    (setq x (f 1 2))
    (print (f 10 x))))                   ; 13
