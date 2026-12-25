; man-lisp-basic.l - MeteoriC-man.md, Lisp: top level, numbers,
; control, variables, strings, output
;
; Each ";=> text" is a line the program prints, in order (run.sh).

(defconstant N 5)
(defconstant TWICE (* 2 N))
(defvar total 0)
(defparameter step 2)
(defvar :char* greeting "hello")
(defarray squares N)
(defarray :char buf 4)
(defarray primes '(2 3 5 7 11))

; a word param, a :char param, a :char* param
(defun fac (n)
  (if (<= n 1) 1 (* n (fac (1- n)))))

(defun say (:char* s :char c)
  (princ s)
  (putchar c)
  (terpri))

; tail position: a self call is a loop (no stack)
(defun gcd (a b)
  (cond ((= b 0) a)
        (t (gcd b (mod a b)))))

(defun sq (x) (* x x))

(defun main ()
  (print (fac 5))                        ;=> 120
  (print (gcd 1071 462))                 ;=> 21
  (print TWICE)                          ;=> 10

  ; + * logand logior logxor: any number of operands, - too
  (print (+ 1 2 3 4))                    ;=> 10
  (print (- 100 (* 3 4) 5))              ;=> 83
  (print (/ 7 2))                        ;=> 3
  (print (mod 7 2))                      ;=> 1
  (print (logand 12 10))                 ;=> 8
  (print (logior 12 10))                 ;=> 14
  (print (logxor 12 10))                 ;=> 6
  (print (<< 1 4))                       ;=> 16
  (print (>> 256 2))                     ;=> 64
  (print (1+ 41))                        ;=> 42

  ; compares are 1 / 0, two operands
  (print (< 1 2))                        ;=> 1
  (print (>= 1 2))                       ;=> 0
  (print (/= 1 2))                       ;=> 1
  (print (zerop 0))                      ;=> 1

  ; if when unless cond and or: a value
  (let ((x 7) (y 0))
    (print (if y x 5))                   ;=> 5
    (print (when x 4))                   ;=> 4
    (print (unless x 4))                 ;=> 0
    (print (or y 9))                     ;=> 9
    (print (and x 3))                    ;=> 3
    (print (cond (y 1) (x x) (t 3))))    ;=> 7

  ; let*: a binding sees the earlier ones (let: the names around)
  (let* ((a 1) (b (+ a 1)))
    (print b))                           ;=> 2

  ; loops
  (dotimes (i N) (setf (aref squares i) (sq i)))
  (print (aref squares 4))               ;=> 16
  (dotimes (i 5) (incf total (aref primes i)))
  (print total)                          ;=> 28
  (incf total step)
  (decf total)
  (print total)                          ;=> 29
  (let ((i 0))
    (while (< i 3) (prin1 i) (incf i))
    (terpri))                            ;=> 012

  ; strings: :char* and :char arrays print as text, chars are numbers
  (princ greeting) (terpri)              ;=> hello
  (print (strlen greeting))              ;=> 5
  (setf (aref buf 0) 'o')
  (setf (aref buf 1) 'k')
  (princ buf) (terpri)                   ;=> ok
  (say "hi" '!')                         ;=> hi!
  (print 'a')                            ;=> 97
  (print "a literal")                    ;=> a literal
  (princ "no newline") (princ 1) (prin1 2)
  (terpri))                              ;=> no newline12
