; test-lisp-colon.l - the op : sub-ops l.bnf emits (ivm.c ivm_colon)
;
; - 1+ 1-: add# (: 1n, : 10 is - 1), the carry and borrow (no 16 bit
;   wrap: sbcl ecl run it too)
; - << >> by a constant 1..15: shl# shr# (: 3n, : 2n), the carry over
;   the byte, 15 the most; by a variable: still op { }
; - nth nthcdr, a constant index: nth# nthcdr# (: 4n, : 5n), 0..15 on a
;   list of 16, nthcdr past the end and nth of it: nil
; - nth nthcdr, a variable index: x 32 x 33 (the lisp lib), 0, the
;   last, past the end; over 255 on a list of 300 (n's high byte)
; - 200 rounds of a sum over all 16 nths: the time
;
; Expected output at each line.

(defun sp (x) (prin1 x) (putchar ' '))

; (n n+1 .. 15)
(defun upto (n) (if (> n 15) nil (cons n (upto (1+ n)))))

(defun sum16 (l)
  (+ (nth 0 l) (nth 1 l) (nth 2 l) (nth 3 l) (nth 4 l) (nth 5 l)
     (nth 6 l) (nth 7 l) (nth 8 l) (nth 9 l) (nth 10 l) (nth 11 l)
     (nth 12 l) (nth 13 l) (nth 14 l) (nth 15 l)))

(defun main ()
  (sp (1+ 41)) (sp (1- 43)) (sp (1+ 255)) (sp (1- 256))
  (sp (1+ 511)) (sp (1- 512))
  (terpri)                               ; 42 42 256 255 512 511
  (let ((k 3))
    (sp (<< 1 1)) (sp (<< 3 4)) (sp (<< 255 1)) (sp (<< 1 15))
    (sp (>> 32768 15)) (sp (>> 1000 3)) (sp (>> 256 1)) (sp (>> 255 1))
    (sp (<< 5 k)) (sp (>> 40 k))
    (terpri))                            ; 2 48 510 32768 1 125 128 127 40 5
  (let ((l (upto 0)))
    (sp (nth 0 l)) (sp (nth 1 l)) (sp (nth 2 l)) (sp (nth 3 l))
    (sp (nth 4 l)) (sp (nth 5 l)) (sp (nth 6 l)) (sp (nth 7 l))
    (terpri)                             ; 0 1 2 3 4 5 6 7
    (sp (nth 8 l)) (sp (nth 9 l)) (sp (nth 10 l)) (sp (nth 11 l))
    (sp (nth 12 l)) (sp (nth 13 l)) (sp (nth 14 l)) (sp (nth 15 l))
    (terpri)                             ; 8 9 10 11 12 13 14 15
    (sp (car (nthcdr 0 l))) (sp (car (nthcdr 3 l)))
    (sp (car (nthcdr 15 l))) (sp (cdr (nthcdr 15 l)))
    (terpri)                             ; 0 3 15 0
    (let ((s (upto 10)))
      (sp (nthcdr 6 s)) (sp (nth 6 s)) (sp (nth 15 s))
      (sp (car (nthcdr 5 s))))
    (terpri)                             ; 0 0 0 15
    (let ((i 0) (z 15) (p 99))
      (sp (nth i l)) (sp (nth z l)) (sp (nth p l))
      (sp (car (nthcdr z l))) (sp (nthcdr p l))
      (setq i 7) (sp (+ (nth i l) (car (nthcdr i l)))))
    (terpri)                             ; 0 15 0 15 0 14
    (let ((b nil) (k 299))
      (dotimes (j 300) (setq b (cons j b)))
      (sp (nth k b)) (sp (car (nthcdr 290 b))) (sp (nth 256 b))
      (sp (nth 300 b)))
    (terpri)                             ; 0 9 43 0
    (let ((t2 0))
      (dotimes (i 200) (setq t2 (+ t2 (sum16 l))))
      (print t2))))                      ; 24000
