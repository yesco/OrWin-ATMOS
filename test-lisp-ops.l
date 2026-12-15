; test-lisp-ops.l - the \ op plain l.bnf emits: (- x) is \- (was S t,
; L 0, - t). SAFE's: test-lisp-safe-ops.l. Expected: test-lisp-ops.out

(defun pr (x) (putnl x))

(defun main ()
  (let ((a 7) (b 3))
    (pr (- (- a)))                     ; 7
    (pr (+ 10 (- b)))                  ; 7
    (pr (- 20 (- (- a b))))            ; 24
    (pr (* (- (- a)) 2))))             ; 14
