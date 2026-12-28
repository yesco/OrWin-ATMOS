;; test-lisp-safe-car-num.l - SAFE: car / cdr of no pointer (low bit 0: nil,
;; a number) is nil, of t too. Host VM: a test, arm: tbz (+ t's cmp).
;; Fails on the 6502 JIT: its car reads at any address (TODO.md)
;; parse.x -DSAFE
;; ptest: no cl ((car 7) nil: CL's a type error)

(defun b (x) (putchar (if x '1' '0')))

(defun main ()
  (let ((n 30100) (l '(1 2)))
    (b (null (car n))) (b (null (cdr n)))            ; 11
    (b (null (car 2))) (b (null (cdr 7)))            ; 11
    (b (null (car t))) (b (null (cdr t)))            ; 11
    (b (null (cadr (car l))))                         ; 1: (car 1)
    (b (null (cddr l))) (nl)))                        ; 1
