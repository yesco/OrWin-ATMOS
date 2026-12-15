; test-lisp-safe-ops.l - the \ ops l.bnf SAFE emits: * / >> are \x \d
; \] (one op each: tagged), (- x) \-. Unsigned (no -DIVM_SIGNED): as
; the old : 21 * / / : 31 / : 2n #. Expected: test-lisp-safe-ops.out
;; parse.x -DSAFE

(defun pr (x) (putnl x))

(defun main ()
  (let ((a 1000) (b 7))
    (pr (* a b))                       ; 7000
    (pr (* 123 45))                    ; 5535
    (pr (/ a b))                       ; 142
    (pr (/ 16383 2))                   ; 8191
    (pr (mod a b))                     ; 6
    (pr (>> a 3))                      ; 125
    (pr (>> 16383 13))                 ; 1
    (pr (>> a 1))                      ; 500
    (pr (- (- a)))                     ; 1000
    (pr (+ a (- b)))))                 ; 993
