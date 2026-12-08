; test-lisp-lambda.l - lambda, a function's name as its value
;
; lambda: a nested function without a name, static (no closures): its
; free variables are the outer function's slots. Its value is its
; vector, as #'name.
; - (lambda (x) ..) and #'(lambda ..) given to a generic map1 (apply)
; - a lambda reading the outer function's parameter
; - a lambda setting the outer function's let variable
; - two lambdas in one function
; - a lambda in a variable, called (apply)
; - a function's name alone as its value (not CL: ";; cl" makes it so
;   on sbcl / ecl)
;
; Expected output at each line.

(defun map1 (f l) (if l (cons (f (car l)) (map1 f (cdr l)))))
(defun walk (f l) (while l (f (car l)) (setq l (cdr l))))
(defun dbl (x) (* x 2))
;; cl (define-symbol-macro dbl #'dbl)

(defun scale (l k)
  (map1 (lambda (x) (* x k)) l))

(defun total (l)
  (let ((s 0))
    (walk #'(lambda (x) (setq s (+ s x))) l)
    s))

(defun two (l)
  (+ (car (map1 (lambda (x) (+ x 1)) l))
     (cadr (map1 (lambda (x) (- x 1)) l))))

(defun main ()
  (let ((r (scale (list 1 2 3) 10)))
    (print (car r))                      ; 10
    (print (caddr r)))                   ; 30
  (print (total (list 1 2 3 4)))         ; 10
  (print (two (list 5 7)))               ; 12
  (let ((f (lambda (a b) (+ a b))))
    (print (f 20 22)))                   ; 42
  (print (cadr (map1 dbl (list 1 2 3)))))  ; 4
