; test-lisp-labels.l - labels, flet with several functions
;
; Each function is a nested one (static, no closures): it sees the
; outer function's variables, itself (recursion: R, a self tail call:
; T) and the ones before it. A later one is not seen yet.
; - labels: a recursive fact, then a function calling it and reading
;   the outer function's parameter
; - fib: two recursive calls in one expression, its frame saved (R)
; - a self tail call (T) adding the outer function's let variable
; - flet: two functions (CL: they don't see each other, so they don't)
;
; Expected output at each line.

(defun f1 (k)
  (labels ((fact (n) (if (= n 0) 1 (* n (fact (- n 1)))))
           (addk (x) (+ (fact x) k)))
    (addk 5)))

(defun f2 (m)
  (labels ((fib (n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2))))))
    (+ (fib 10) m)))

(defun f3 (n)
  (let ((k 3))
    (labels ((cnt (i acc) (if (= i 0) acc (cnt (- i 1) (+ acc k)))))
      (cnt n 0))))

(defun f4 (a)
  (flet ((dbl (x) (* x 2))
         (inc (x) (+ x a)))
    (inc (dbl 10))))

(defun main ()
  (print (f1 3))                         ; 123
  (print (f2 1))                         ; 56
  (print (f3 5))                         ; 15
  (print (f4 7)))                        ; 27
