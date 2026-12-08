; test-lisp-funcall-self.l - (funcall #'f ..) of a defun is a direct call
;
; Inside f itself too (Common Lisp's way to write it): recursion is R,
; a self tail call T, as for (f ..). Not an APPLY (e f): its static
; frame would be overwritten while f is live (it hung).
;
; - recursion through (funcall #'self ..)
; - a self tail call through it, 1000 deep: a loop, no stack
; - funcall #'other: as a plain call
;
; Expected output at each line.

(defun depth (n)
  (if (= n 0) 0 (+ 1 (funcall #'depth (1- n)))))

(defun cnt (n acc)
  (if (= n 0) acc (funcall #'cnt (1- n) (1+ acc))))

(defun add (a b) (+ a b))

(defun main ()
  (print (depth 5))                      ; 5
  (print (cnt 1000 0))                   ; 1000
  (print (funcall #'add 20 22)))         ; 42
