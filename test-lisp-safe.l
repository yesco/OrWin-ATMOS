; test-lisp-safe.l - SAFE (-DSAFE): tagged numbers n << 1, t = 1
;; parse.x -DSAFE
;
; The same results as unsafe: the tags are invisible to a program that
; only computes with numbers. And (car t) (cdr t) are nil.
;
; Fails (TODO.md, Lisp SAFE): zsim (cdr t) is zp03 ($03-$04 not 0s yet),
; arm (car t) segfaults (cbz only guards nil).

(defconstant N 10)
(defvar total 0)
(defarray v 4)
(defarray :char buf 4)

(defun fac (n)
  (if (<= n 1) 1 (* n (fac (1- n)))))

(defun main ()
  (print 42)                              ; 42
  (print (+ 30000 2767))                  ; 32767
  (print (+ 32767 1))                     ; 0: wraps at 15 bits
  (print (- 7 10))                        ; 32765
  (print (* 6 7))                         ; 42
  (print (* 2 3 4))                       ; 24
  (print (/ 100 7))                       ; 14
  (print (mod 100 7))                     ; 2
  (print (>> 100 2))                      ; 25
  (print (>> 7 1))                        ; 3
  (print (<< 3 4))                        ; 48
  (print (logand 12 10))                  ; 8
  (print (logior 12 10))                  ; 14
  (print (logxor 12 10))                  ; 6
  (print (1+ 41))                         ; 42
  (print (1- 43))                         ; 42
  (print (fac 7))                         ; 5040
  (print 'A')                             ; 65
  (putchar 'h') (putchar 'i') (terpri)    ; hi

  ; compares: nil 0, t 1
  (print (if (< 1 2) 10 20))              ; 10
  (print (if (> 1 2) 10 20))              ; 20
  (print (if (= (* 2 3) 6) 10 20))        ; 10
  (print (if t 10 20))                    ; 10

  ; incf decf, dotimes
  (dotimes (i N) (incf total (fac 3)))
  (print total)                           ; 60
  (decf total)
  (decf total 9)
  (print total)                           ; 50

  ; arrays: words, bytes
  (dotimes (i 4) (setf (aref v i) (* i 100)))
  (dotimes (i 4) (setf (aref buf i) (+ 'a' i)))
  (print (+ (aref v 1) (aref v 3)))       ; 400
  (print (aref buf 2))                    ; 99
  (princ buf) (terpri)                    ; abcd

  ; lists
  (let ((l (list 1 2 3 4)))
    (print (length l))                    ; 4
    (print (nth 2 l))                     ; 3
    (let ((k 3)) (print (nth k l)))       ; 4
    (print (car (cdr l))))                ; 2

  ; car / cdr of t: nil, as of nil
  (print (car t))                         ; 0
  (print (cdr t))                         ; 0
  (print (car nil))                       ; 0
  (exit 3))
