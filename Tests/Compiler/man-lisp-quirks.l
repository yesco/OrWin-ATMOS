; man-lisp-quirks.l - MeteoriC-man.md, Lisp: the silent differences
;
; Each compiles and runs, but prints something else than Common Lisp
; (sbcl) would: the sbcl value after the second ;.
;
; Each ";=> text" is a line the program prints, in order (run.sh).

(defun add (a b) (+ a b))

(defun main ()
  ; 16 bit, unsigned: no negatives, no bignums
  (print (- 0 1))                        ;=> 65535 ; sbcl: -1
  (print (- 7))                          ;=> 65529 ; sbcl: -7
  (print (* 300 300))                    ;=> 24464 ; sbcl: 90000
  (print (< (- 0 1) 1))                  ;=> 0 ; sbcl: T

  ; no types at run time: a char is its code, a list its address
  (print (equal 'a' 97))                 ;=> 1 ; sbcl: NIL

  ; :char in a let: not cut to a byte
  (let ((:char c 300))
    (print c))                           ;=> 300

  ; an apply in the arguments of an apply: they share the proxy frame
  (let ((f #'add))
    (print (f 10 (f 1 2))))              ;=> 4 ; sbcl: 13

  ; nil and t are 0 and 1
  (print t)                              ;=> 1 ; sbcl: T
  (print nil))                           ;=> 0 ; sbcl: NIL
