; test-lisp-safe.l - SAFE (-DSAFE): tagged numbers n << 1, t = 1
;; parse.x -DSAFE
;; ptest: no cl (15 bit numbers: CL's are bignums)
;
; The same results as unsafe: the tags are invisible to a program that
; only computes with numbers. And (car t) (cdr t) are nil.
;
; Differs on arm: its words are 64 bit (the cell size, TODO), so no wrap
; at 15 bits: (+ 32767 1) is 32768, (- 7 10) huge.

(defconstant N 10)
(defvar total 0)
(defarray v 4)
(defarray :char buf 5)                  ; 4 chars and the 0

; a number (putnl: no x 39, every backend)
(defun pr (x) (putnl x))

(defun fac (n)
  (if (<= n 1) 1 (* n (fac (1- n)))))

(defun main ()
  (pr 42)                              ; 42
  (pr (+ 30000 2767))                  ; 32767
  (pr (+ 32767 1))                     ; 0: wraps at 15 bits
  (pr (- 7 10))                        ; 32765
  (pr (* 6 7))                         ; 42
  (pr (* 2 3 4))                       ; 24
  (pr (/ 100 7))                       ; 14
  (pr (mod 100 7))                     ; 2
  (pr (>> 100 2))                      ; 25
  (pr (>> 7 1))                        ; 3
  (pr (<< 3 4))                        ; 48
  (pr (logand 12 10))                  ; 8
  (pr (logior 12 10))                  ; 14
  (pr (logxor 12 10))                  ; 6
  (pr (1+ 41))                         ; 42
  (pr (1- 43))                         ; 42
  (pr (fac 7))                         ; 5040
  (pr 'A')                             ; 65
  (putchar 'h') (putchar 'i') (terpri)    ; hi

  ; compares: nil 0, t 1
  (pr (if (< 1 2) 10 20))              ; 10
  (pr (if (> 1 2) 10 20))              ; 20
  (pr (if (= (* 2 3) 6) 10 20))        ; 10
  (pr (if t 10 20))                    ; 10

  ; incf decf, dotimes
  (dotimes (i N) (incf total (fac 3)))
  (pr total)                           ; 60
  (decf total)
  (decf total 9)
  (pr total)                           ; 50

  ; arrays: words, bytes
  (dotimes (i 4) (setf (aref v i) (* i 100)))
  (dotimes (i 4) (setf (aref buf i) (+ 'a' i)))
  (pr (+ (aref v 1) (aref v 3)))       ; 400
  (pr (aref buf 2))                    ; 99
  (puts buf)                             ; abcd

  ; lists
  (let ((l (list 1 2 3 4)))
    (pr (length l))                    ; 4
    (pr (nth 2 l))                     ; 3
    (let ((k 3)) (pr (nth k l)))       ; 4
    (pr (car (cdr l))))                ; 2

  ; car / cdr of t: nil, as of nil
  (pr (car t))                         ; 0
  (pr (cdr t))                         ; 0
  (pr (car nil))                       ; 0
  (exit 3))
