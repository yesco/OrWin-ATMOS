; test-lisp-apply-nested.l - an APPLY in the arguments of an APPLY
;
; Every apply stages its earlier args on the same proxy frame. A call
; among the later args may stage on it too: (f 10 (f 1 2)) gave 4 (1 +
; 3), not 13. Now the args staged before such a call go to temps, copied
; to the proxy right before the e (parse.c apply_unstage).
;
; - the inner apply as the last arg
; - as the first arg (it runs before anything is staged)
; - funcall: the same
; - a let first
; - a direct call among the args, it applies inside (at run time)
; - three args, the call in the middle
;
; Expected output at each line.

(defun add (a b) (+ a b))
(defun add3 (a b c) (+ a (+ b c)))
(defun app2 (h a b) (h a b))

(defun main ()
  (let ((f #'add) (g #'add3) (x 0))
    (print (f 10 (f 1 2)))               ; 13
    (print (f (f 1 2) 10))               ; 13
    (print (funcall f 5 (funcall f 1 1))); 7
    (setq x (f 1 2))
    (print (f 10 x))                     ; 13
    (print (f 10 (app2 f 1 2)))          ; 13
    (print (g 100 (f 1 2) 20))))         ; 123
