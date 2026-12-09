; test-lisp-closure.l - closures
;
; A nested function (lambda) that reads a name of a function around it,
; as a value, is a closure: its vector and a heap copy of that
; function's frames (its region), swapped in when it is called. So it
; works after that function returned, each one its own.
; - mkadd: two closures, each its own n
; - two captured variables
; - compose: closures captured by a closure, applied in it
; - curry: a closure made in a closure, a read through the middle one
;   (that one its own copy of the region)
; - map1 with a closure, and with a plain #'name and a lambda without
;   captures (no closure: its vector)
; - counter: a closure that sets its variable, two of them apart
;
; Expected output at each line.

(defun map1 (f l) (if l (cons (funcall f (car l)) (map1 f (cdr l)))))
(defun dbl (x) (* x 2))

(defun mkadd (n) (lambda (x) (+ x n)))
(defun mk2 (a b) (lambda (x) (+ (* a x) b)))
(defun compose (f g) (lambda (x) (funcall f (funcall g x))))
(defun curry (a) (lambda (b) (lambda (c) (+ a (+ b c)))))
(defun counter () (let ((n 0)) (lambda () (setq n (+ n 1)))))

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
  (print (cadr (map1 (lambda (x) (+ x 1)) (list 1 2))))  ; 3
  (let ((c1 (counter)) (c2 (counter)))
    (funcall c1)
    (funcall c1)
    (print (funcall c1))                 ; 3
    (print (funcall c2))))               ; 1
