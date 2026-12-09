; test-lisp-closure.l - closures (step 1: captures by value, read only)
;
; A lambda that reads a variable of a function around it is a closure,
; (#'f v0 v1 ..): f's vector (its call number) and the values when
; it is made. So it works after that function returned, each one its
; own values. A list, not a CL vector.
; - mkadd: two closures, each its own n
; - two captured variables
; - compose: closures captured by a closure, applied in it
; - curry: a closure made in a closure, a captures through the middle
; - map1 with a closure, and with a plain #'name and a lambda without
;   captures (no closure: its vector)
;
; Expected output at each line.

(defun map1 (f l) (if l (cons (funcall f (car l)) (map1 f (cdr l)))))
(defun dbl (x) (* x 2))

(defun mkadd (n) (lambda (x) (+ x n)))
(defun mk2 (a b) (lambda (x) (+ (* a x) b)))
(defun compose (f g) (lambda (x) (funcall f (funcall g x))))
(defun curry (a) (lambda (b) (lambda (c) (+ a (+ b c)))))

(defun main ()
  (let ((a5 (mkadd 5)) (a10 (mkadd 10)))
    (print (funcall a5 1))               ; 6
    (print (funcall a10 1))              ; 11
    (print (funcall a5 2)))              ; 7
  (let ((m (mk2 2 3)))
    (print (funcall m 4)))               ; 11
  (let ((h (compose (mkadd 1) (mkadd 100))))
    (print (funcall h 0)))               ; 101
  (let* ((c0 (curry 1)) (c1 (funcall c0 20)))
    (print (funcall c1 300)))            ; 321
  (let ((r (map1 (mkadd 3) (list 1 2))))
    (print (car r))                      ; 4
    (print (cadr r)))                    ; 5
  (print (cadr (map1 #'dbl (list 1 2))))      ; 4
  (print (cadr (map1 (lambda (x) (+ x 1)) (list 1 2)))))  ; 3
