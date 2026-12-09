; test-lisp-while-entry.l - a while first in a function: a loop back to its entry
;
; The 6502 JIT's loop jumped back onto the function's entry, which
; stores AX (the last param) into its slot: each round set a again (13
; was 0). C has no loop at a function's first byte; Lisp's while does.

(defun count (k a)
  (while k
    (setq a (+ a 1))
    (setq k (- k 1)))
  a)

(defun pairlis (k v a)
  (while k
    (setq a (cons (cons (car k) (car v)) a))
    (setq k (cdr k))
    (setq v (cdr v)))
  a)

(defun main ()
  (print (count 3 10))                                   ; 13
  (print (count 0 7))                                    ; 7
  (let ((al (pairlis (list 1 2) (list 3 4) nil)))
    (print (length al))                                  ; 2
    (print (cdr (assoc 2 al)))))                         ; 4
