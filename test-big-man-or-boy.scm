;; test-big-man-or-boy.scm - test-big-man-or-boy.l in Scheme (ptest's
;; guile row): man or boy, k = 0 .. 10, 200 times, the last one printed
(define (a k x1 x2 x3 x4 x5)
  (define (b) (set! k (- k 1)) (a k b x1 x2 x3 x4))
  (if (<= k 0) (+ (x4) (x5)) (b)))
(define (one) 1)
(define (mone) -1)
(define (zero) 0)
(do ((r 0 (+ r 1))) ((= r 199))
  (do ((k 0 (+ k 1))) ((> k 10))
    (a k one mone mone one zero)))
(do ((k 0 (+ k 1))) ((> k 10))
  (display (+ 100 (a k one mone mone one zero)))
  (newline))
