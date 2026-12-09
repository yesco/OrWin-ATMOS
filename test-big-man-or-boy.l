; test-big-man-or-boy.l - Knuth's man or boy test (1964): a benchmark
;
; b is a closure: it sets a's k (shared by every call of it, not a
; copy), and passes itself to the next a. a recurses through b, a b
; runs again while it runs: each a has its own frame, each b its own
; k. test-big-man-or-boy.js: the same in JavaScript (ptest's node).
;
; Values are unsigned words (16 bits, arm's 64): k <= 0 is 0 or above
; 1000 (k goes below 0; CL: below 0; k is never above 10), -1 computed
; (arm: not 65535),
; the results printed + 100 (-67 is 33).
;
; As test-lisp-man-or-boy.l, k = 0 .. 10 (-67: 512 calls deep), 200
; times: 290,000 calls of a, a closure each. No GC: 40 MB of blocks, no
; room in a 6502 (big: the native ones only).
;
; Expected output: k = 0 .. 10, the last time

(defun zero () 0)
(defun one () 1)
(defun mone () (- (zero) 1))   ; -1 at run time (arm's words: 64 bits)

(defun a (k x1 x2 x3 x4 x5)
  (labels ((b () (setq k (- k 1)) (a k #'b x1 x2 x3 x4)))
    (if (or (zerop k) (> k 1000) (< k 0)) (+ (funcall x4) (funcall x5)) (b))))

(defun main ()
  (dotimes (r 199)                       ; 199 times, not printed
    (dotimes (k 11) (a k #'one #'mone #'mone #'one #'zero)))
  (dotimes (k 11)
    (print (+ 100 (a k #'one #'mone #'mone #'one #'zero)))))
