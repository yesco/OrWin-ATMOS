; test-lisp-man-or-boy.l - Knuth's man or boy test (1964)
;
; b is a closure: it sets a's k (shared by every call of it, not a
; copy), and passes itself to the next a. a recurses through b, a b
; runs again while it runs: each a has its own frame, each b its own
; k. test-lisp-man-or-boy.js: the same, to compare.
;
; Values are unsigned 16 bit words: k <= 0 is 0 or above 32767 (k goes
; below 0), the results printed + 100 (-67 is 33).
;
; Expected output: k = 0 .. 10

(defun one () 1)
(defun mone () -1)
(defun zero () 0)

(defun a (k x1 x2 x3 x4 x5)
  (labels ((b () (setq k (- k 1)) (a k #'b x1 x2 x3 x4)))
    (if (or (zerop k) (> k 32767)) (+ (funcall x4) (funcall x5)) (b))))

(defun main ()
  (dotimes (k 11)
    (print (+ 100 (a k #'one #'mone #'mone #'one #'zero)))))
