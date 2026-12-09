; test-lisp-safe-print.l - SAFE: print prin1 princ of any value (x 39),
; the typed printers putn puts nl
;; parse.x -DSAFE
;
; nil is 0, the number: it prints as 0, in a list too.
;
; Fails (TODO.md, Lisp SAFE): print / intern (x 39 / 38) are ivm.c's
; only (zsim, arm).

(defun main ()
  (print '(a 1 (B c) nil t tree 32767))   ; (a 1 (B c) 0 t tree 32767)
  (print (cons 1 2))                      ; (1 . 2)
  (print 'foo)                            ; foo
  (print '|a b|)                          ; a b
  (print t)                               ; t
  (print nil)                             ; 0
  (print 42)                              ; 42
  (prin1 '(x)) (princ '(Y)) (nl)          ; (x)(Y)
  (putn 7) (puts " seven") (nl)           ; 7 seven
  (print (list (intern "hi") '() (cons 'a (cons 'b 'c)))))   ; (hi 0 (a b . c))
