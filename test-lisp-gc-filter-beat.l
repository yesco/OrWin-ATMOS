; test-lisp-gc-filter-beat.l - gc-filter with a beat: (gc 0) a round
;; ptest: no cl ((gc 0) and the counts it prints: ours, CL has no gc)
;
; A list of 1500 numbers lives all the run: the old data. Each round:
;
; - filter: the numbers x mod 3 = r, a new list (~500 cells)
; - map: each + 1, another new list (~500)
; - sum: the result, then both lists dropped
;
; 100 rounds: ~100,000 conses, the live set ~1500 cells + a round's
; temporaries. A major collection marks the 1500 every time, a minor
; one only the temporaries alive at that moment.
;
; Expected output at each line.

;; a pseudo random list of n numbers 0 .. 210
(defun randoms (n)
  (let ((l nil) (x 1))
    (dotimes (i n)
      (setq x (mod (+ (* x 13) 7) 211))
      (push x l))
    l))

;; the numbers x of l with x mod 3 = r, a new list (reversed)
(defun filter3 (l r)
  (let ((o nil))
    (while l
      (if (= (mod (car l) 3) r) (push (car l) o))
      (setq l (cdr l)))
    o))

;; each + 1, a new list (reversed)
(defun inc1 (l)
  (let ((o nil))
    (while l (push (+ (car l) 1) o) (setq l (cdr l)))
    o))

;; the sum mod 10007 (SAFE's 15 bits)
(defun lsum (l)
  (let ((s 0))
    (while l (setq s (mod (+ s (car l)) 10007)) (setq l (cdr l)))
    s))

;; the rounds: a filter, a map, a sum each, the lists dropped
(defun main ()
  (let ((db (randoms 1500)) (tot 0))
    (dotimes (i 100)
      (setq tot (mod (+ tot (lsum (inc1 (filter3 db (mod i 3))))) 10007))
      (gc 0))
    (print tot)))
