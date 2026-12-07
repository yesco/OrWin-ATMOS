; test-lisp-funcall.l - the minimal APPLY test (ops e f)
;
; A call of a function value:
; - #'name: a const vector (inc is vector 0: the 6502 JIT's startup JMP
;   shares that word of its vector table, apply needs its own copy)
; - one and two args (the earlier ones staged on the proxy frame)
; - a function in a variable: its vector looked up at run time
; - a tail apply (f): call2's (f a b)
;
; Expected output at each line.

(defun inc (x) (1+ x))
(defun add (a b) (+ a b))
(defun call2 (f a b) (f a b))

(defun main ()
  (print (funcall #'inc 41))             ; 42
  (print (funcall #'add 20 22))          ; 42
  (let ((g #'inc))
    (print (g 1)))                       ; 2
  (print (call2 #'add 3 4)))             ; 7
