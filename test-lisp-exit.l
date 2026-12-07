; test-lisp-exit.l - (exit n): the program ends from any depth, n its
; exit code (0 if left out)
;
; - deep: 5 calls down (not tail calls: a print after each), then
;   (exit 7): the prints after it never run
;
; Expected output at each line.

(defun deep (n)
  (if (= n 0)
      (progn (print 1) (exit 7))         ; 1
      (deep (1- n)))
  (print 99))

(defun main ()
  (print 0)                              ; 0
  (deep 5)
  (print 97))
