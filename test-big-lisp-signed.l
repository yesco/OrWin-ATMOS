; test-big-lisp-signed.l - a signed image: ./lc gives a test-big-
; -DIVM_SIGNED (BLOB_SIGNED): arm's plain < > } / % signed, . prints
; signed. arm only (test-big: the 6502 doesn't run it). mod and >> as
; C's (truncate, asr), not CL's. Expected: test-big-lisp-signed.out

(defun pr (x) (putnl x))

(defun main ()
  (let ((a (- 0 20)) (b 3))
    (pr a)                             ; -20
    (pr (/ a b))                       ; -6
    (pr (mod a b))                     ; -2
    (pr (>> a 2))                      ; -5
    (pr (if (< a b) 1 0))              ; 1
    (pr (if (> a b) 1 0))              ; 0
    (pr (- a))                         ; 20
    (pr (* a b))))                     ; -60
