; test-lisp-let-shadow.l - KNOWN BUG (to fix): a let binding whose
; init reads the name it shadows, (let ((x (+ x 1))) ..)
;
; What goes wrong: l.bnf's v=($T\+$E)[S\2]\< declares the new x (\+,
; match_ident_decl in parse.c) before its init is parsed, so the init
; reads the new, still empty slot, not the outer x. And let is let*:
; (let ((x 2) (y x)) ..) gives y the new x (2, CL 1).
;
; The fix idea: \`- declares the name hidden (sym_find skips it), \`=
; after the init makes it visible (Jonas's design, 2026-12-24). The
; same for hs.bnf's x <- e (test-hs-st-bind-shadow.hs).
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
