; test.l - the Lisp front end (l.bnf). Expected output at each line
(defconstant N 10)
(defvar total 0)
(defarray squares N)
(defarray :char buf 8)
(defarray primes '(2 3 5 7 11))

(defun fac (n)
  (if (<= n 1)
      1
      (* n (fac (- n 1)))))

(defun fib (n)
  (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2)))))

; tail calls
(defun len (l acc)
  (if (null l) acc (len (cdr l) (1+ acc))))

(defun gcd (a b)
  (cond ((= b 0) a)
        (t (gcd b (mod a b)))))

(defun sum (l)
  (let ((s 0))
    (dolist (x l) (incf s x))
    s))

(defun append2 (a b)
  (if a (cons (car a) (append2 (cdr a) b)) b))

(defun rev (l r)
  (while l (push (pop l) r))
  r)

(defun show (l)
  (princ "(")
  (dolist (x l) (prin1 x) (putchar ' '))
  (princ ")")
  (terpri))

(defun sq (x) (* x x))
(defun add3 (a b c) (+ a b c))

(defun main ()
  (print (fac 5))                        ; 120
  (print (fib 12))                       ; 144
  (print (gcd 1071 462))                 ; 21
  (let ((l (list 1 2 3 4)))
    (show l)                             ; (1 2 3 4 )
    (print (len l 0))                    ; 4
    (print (sum l))                      ; 10
    (show (append2 l (list 9 8)))        ; (1 2 3 4 9 8 )
    (show (rev l nil))                   ; (4 3 2 1 )
    (print (car l))                      ; 1
    (print (cadr l))                     ; 2
    (print (car (cddr l)))               ; 3
    (setf (car l) 42)
    (rplaca (cdr l) 43)
    (show l))                            ; (42 43 3 4 )
  (dotimes (i N) (setf (aref squares i) (sq i)))
  (print (aref squares 7))               ; 49
  (dotimes (i 5) (incf total (aref primes i)))
  (print total)                          ; 28
  (setf (aref buf 0) 'h')
  (setf (aref buf 1) 'i')
  (setf (aref buf 2) 0)
  (princ buf) (terpri)                   ; hi
  (print (strlen buf))                   ; 2
  (print (add3 (sq 2) (sq 3) (sq 4)))    ; 29
  (print (add3 1 (add3 2 3 4) 5))        ; 15
  (print (- 100 (* 3 4) 5))              ; 83
  (print (- (- 7) 1))                    ; 65528
  (print (/ (+ 50 50) (- 10 3)))         ; 14
  (print (<< 1 (+ 2 2)))                 ; 16
  ; if / and / or must not write into a variable
  (let ((x 7) (y 0))
    (print (if y x 5))                   ; 5
    (print x)                            ; 7
    (print (if x x 5))                   ; 7
    (print (or x 9))                     ; 7
    (print (or y 9))                     ; 9
    (print y)                            ; 0
    (print x)                            ; 7
    (print (and x 3))                    ; 3
    (print (and y 3))                    ; 0
    (print (when x 4))                   ; 4
    (print (when y 4))                   ; 0
    (print (unless y 4))                 ; 4
    (print (cond (y 1) (x x) (t 3)))     ; 7
    (print x))                           ; 7
  (print (len (list 1 2 3 4 5 6 7 8) 0))); 8
