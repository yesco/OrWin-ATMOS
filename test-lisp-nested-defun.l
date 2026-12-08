; test-lisp-nested-defun.l - nested functions: defun in a defun, flet
;
; Static, no closures: the inner function's free variables are the
; outer one's slots (a fixed frame), read and set in place.
; - a generic map1 (recursive, an apply) with an inner function that
;   reads the outer one's parameter
; - an inner function that sets the outer one's let variable
; - flet, its function called directly (no #')
; - an outer local after the inner function (its frame in the middle
;   of the outer's slots)
; - two inner functions, one inside the other (the innermost reads the
;   outermost's parameter)
;
; Expected output at each line.

(defun map1 (f l) (if l (cons (f (car l)) (map1 f (cdr l)))))
(defun walk (f l) (while l (f (car l)) (setq l (cdr l))))

(defun scale (l k)
  (defun mul (x) (* x k))
  (map1 #'mul l))

(defun total (l)
  (let ((s 0))
    (defun add (x) (setq s (+ s x)))
    (walk #'add l)
    s))

(defun sq1 (k)
  (flet ((sq (x) (* x x)))
    (+ (sq k) 1)))

(defun after (a)
  (defun twice (x) (* x 2))
  (let ((b (+ a 1)))
    (+ (twice a) (twice b))))

(defun deep (l n)
  (defun outer1 (x)
    (defun inner1 (y) (+ y n))
    (inner1 (* x 10)))
  (map1 #'outer1 l))

(defun main ()
  (let ((r (scale (list 1 2 3) 10)))
    (print (car r))                      ; 10
    (print (caddr r)))                   ; 30
  (print (total (list 1 2 3 4)))         ; 10
  (print (sq1 7))                        ; 50
  (print (after 5))                      ; 22
  (let ((d (deep (list 1 2) 3)))
    (print (car d))                      ; 13
    (print (cadr d))))                   ; 23
