; test-lisp-man-or-boy.l - Knuth's man or boy test (1964)
;
; b is a closure: it sets a's k (shared by every call of it, not a
; copy), and passes itself to the next a. a recurses through b, a b
; runs again while it runs: each a has its own frame, each b its own
; k. test-lisp-man-or-boy.js: the same, to compare (node .. 6).
;
; Values are unsigned words (16 bits, arm's 64): k <= 0 is 0 or above
; 1000 (k goes below 0; CL: below 0; k is never above 10), -1 computed
; (arm: not 65535),
; the results printed + 100 (-67 is 33).
;
; k = 0 .. 6: the 6502 JIT's stack (k = 7 is 64 calls deep, return
; addresses on the 256 byte stack). k = 10 (-67):
; test-big-man-or-boy.l (a benchmark: 200 times, the native ones).
;
; Expected output: k = 0 .. 6

(defun zero () 0)
(defun one () 1)
(defun mone () (- (zero) 1))   ; -1 at run time (arm's words: 64 bits)

(defun a (k x1 x2 x3 x4 x5)
  (labels ((b () (setq k (- k 1)) (a k #'b x1 x2 x3 x4)))
    (if (or (zerop k) (> k 1000) (< k 0)) (+ (funcall x4) (funcall x5)) (b))))

(defun main ()
  (dotimes (k 7)
    (print (+ 100 (a k #'one #'mone #'mone #'one #'zero)))))
