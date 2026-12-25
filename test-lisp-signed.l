; test-lisp-signed.l - s< s<= s> s>= (signed everywhere) and putd (a
; number, signed): l.bnf's \ ops. The plain < > and print are
; unsigned on the 16 bit VMs, signed on arm: not tested here (they
; differ by backend)
;
; - putd: -5 -1 3 -8
; - s<: 1 0 0
; - s<=: 1 1 0
; - s>: 1 0 1
; - s>=: 1 1 0
; - the right an expression (compared swapped): 1 0
;
; Expected output at each line.

(defun sp (x) (putd x) (putchar ' '))
(defun b (c) (if c 1 0))

(defun main ()
  (let ((m (- 0 5)) (p 3) (z 0))
    (sp m) (sp (- 0 1)) (sp p) (sp (- m p))
    (terpri)                                ; -5 -1 3 -8
    (sp (b (s< m p))) (sp (b (s< p m))) (sp (b (s< m m)))
    (terpri)                                ; 1 0 0
    (sp (b (s<= m p))) (sp (b (s<= m m))) (sp (b (s<= p m)))
    (terpri)                                ; 1 1 0
    (sp (b (s> p m))) (sp (b (s> m p))) (sp (b (s> z m)))
    (terpri)                                ; 1 0 1
    (sp (b (s>= p m))) (sp (b (s>= m m))) (sp (b (s>= m z)))
    (terpri)                                ; 1 1 0
    (sp (b (s< m (+ p 1)))) (sp (b (s> (- 0 9) (- m 1))))
    (terpri)))                              ; 1 0
