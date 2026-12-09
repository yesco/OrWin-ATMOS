;; test-lisp-man-or-boy.scm - test-lisp-man-or-boy.l in Scheme (ptest's
;; guile row): man or boy, k = 0 .. 6
(define (a k x1 x2 x3 x4 x5)
  (define (b) (set! k (- k 1)) (a k b x1 x2 x3 x4))
  (if (<= k 0) (+ (x4) (x5)) (b)))
(define (one) 1)
(define (mone) -1)
(define (zero) 0)
(do ((k 0 (+ k 1))) ((> k 6))
  (display (+ 100 (a k one mone mone one zero)))
  (newline))
