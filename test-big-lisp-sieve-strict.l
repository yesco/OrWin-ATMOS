; test-big-lisp-sieve-strict.l - test-big-hs-sieve-strict.hs in
; strict Lisp, function for function: the odd numbers 3 .. 16383,
; each head a prime, its multiples dropped from the rest, 10 rounds
; (primes: 1899). The same algorithm through l.bnf instead of
; hs.bnf: what the two compilers' code costs for the same work.
; A test-big-*: native only (54.6 KB live at most).

; b, b - 2, .. a in front of acc (tail calls)
(defun odds (a b acc)
  (if (< b a) acc (odds a (- b 2) (cons b acc))))

; xs without p's multiples (non-tail: a level an element kept)
(defun drops (p xs)
  (cond ((null xs) nil)
        ((= (mod (car xs) p) 0) (drops p (cdr xs)))
        (t (cons (car xs) (drops p (cdr xs))))))

; the head is a prime: counted, its multiples dropped from the rest
(defun sieve (xs n)
  (if (null xs) n (sieve (drops (car xs) (cdr xs)) (1+ n))))

(defun main ()
  (let ((n 0))
    (dotimes (k 10) (setq n (sieve (odds 3 16383 nil) 0)))
    (princ "10 iterations") (terpri)
    (princ "primes: ") (print n)))
