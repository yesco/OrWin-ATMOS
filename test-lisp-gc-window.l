; test-lisp-gc-window.l - a sliding window over a long list, results kept
;
; A list of 1500 numbers lives all the run. A window of 3 slides over
; it, a new list each step (short-lived). A function of the window
; makes a few values (short-lived work), or nil; the non-nil ones are
; appended at the result's tail (rplacd: a store into an older cell).
;
; 10 passes: the input old, the windows young and dead, the results
; growing (they survive). Expected output at each line.

;; a pseudo random list of n numbers 0 .. 210
(defun randoms (n)
  (let ((l nil) (x 1))
    (dotimes (i n)
      (setq x (mod (+ (* x 13) 7) 211))
      (push x l))
    l))

;; the window's values: its a + b, b + c, c + a when a + b + c is even
;; (a new list), else nil
(defun f3 (w)
  (let ((a (car w)) (b (cadr w)) (c (car (cddr w))))
    (if (= (mod (+ a b c) 2) 0)
        (list (+ a b) (+ b c) (+ c a))
        nil)))

;; one pass: each window's values appended at the result's tail; the
;; result's length
(defun pass (l)
  (let ((head (cons 0 nil)) (tail nil) (v nil) (n 0))
    (setq tail head)
    (while (cddr l)
      (setq v (f3 (list (car l) (cadr l) (car (cddr l)))))
      (while v
        (rplacd tail (cons (car v) nil))
        (setq tail (cdr tail))
        (incf n)
        (setq v (cdr v)))
      (setq l (cdr l)))
    n))

(defun main ()
  (let ((db (randoms 1500)) (tot 0))
    (dotimes (i 10)
      (setq tot (+ tot (pass db))))
    (print tot)))
