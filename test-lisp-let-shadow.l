; test-lisp-let-shadow.l - a let binding whose init reads the name
; it shadows, (let ((x (+ x 1))) ..): the outer x
;
; l.bnf's bindings declare the new x hidden (\`-, sym_find skips it)
; and show it after its value is stored (\`=, parse.c decl_show):
; let*'s (rule v) after each binding, let's (rule V) after the last.
; Was \+: the value read the new, still empty slot (1, 2 3, 10, 3),
; and let was let* (2 2). The REPL (repl.l, mclisp): let's values in
; the a around it. The same for hs.bnf's x <- e
; (test-hs-st-bind-shadow.hs).
;
; - let, the outer x: 6
; - let*, y then z from the new y: 14 15
; - a parameter shadowed: 11
; - a let inside the init: 4
; - let's values read the outer x, let*'s the new one: 1 2
;
; Expected output at each line.

(defun sp (x) (prin1 x) (putchar ' '))

(defun f (n) (let ((n (+ n 10))) n))

(defun main ()
  (let ((x 5))
    (let ((x (+ x 1)))
      (sp x)))
  (terpri)                               ; 6
  (let ((y 7))
    (let* ((y (* y 2))
           (z (+ y 1)))
      (sp y) (sp z)))
  (terpri)                               ; 14 15
  (sp (f 1))
  (terpri)                               ; 11
  (let ((a 3))
    (let ((a (+ (let ((b 1)) b) a)))
      (sp a)))
  (terpri)                               ; 4
  (let ((x 1))
    (let ((x 2) (y x)) (sp y))
    (let* ((x 2) (y x)) (sp y)))
  (terpri))                              ; 1 2
