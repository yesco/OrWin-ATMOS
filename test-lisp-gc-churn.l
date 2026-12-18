; test-lisp-gc-churn.l - cons churn: big lists copied, reversed, sorted
;
; A list of 200 numbers lives all the run (it must survive every
; collection). Each round makes garbage from it:
;
; - copy: 200 new cells, built at the tail (rplacd)
; - rev: 200 more
; - sort: a merge sort, ~1,600 cells (each merge pass a new list)
;
; 60 rounds: ~120,000 conses, the live set ~200..800 cells. Loops (a
; tail call would do as well: a loop on the 6502), no recursion 200 deep
; down a list. The numbers stay small (0 .. 210: SAFE's 15 bits).
;
; Expected output at each line.

;; a pseudo random list of n numbers 0 .. 210
(defun randoms (n)
  (let ((l nil) (x 1))
    (dotimes (i n)
      (setq x (mod (+ (* x 13) 7) 211))
      (push x l))
    l))

;; a copy of l, built at its tail
(defun copy (l)
  (if (null l) nil
      (let ((head (cons (car l) nil)) (tail nil))
        (setq tail head)
        (setq l (cdr l))
        (while l
          (rplacd tail (cons (car l) nil))
          (setq tail (cdr tail))
          (setq l (cdr l)))
        head)))

(defun rev (l)
  (let ((r nil))
    (while l (push (car l) r) (setq l (cdr l)))
    r))

(defun len (l)
  (let ((n 0))
    (while l (incf n) (setq l (cdr l)))
    n))

;; two sorted lists merged into a new one
(defun merge2 (a b)
  (let ((head (cons 0 nil)) (tail nil))
    (setq tail head)
    (while (and a b)
      (if (<= (car a) (car b))
          (progn (rplacd tail (cons (car a) nil)) (setq a (cdr a)))
          (progn (rplacd tail (cons (car b) nil)) (setq b (cdr b))))
      (setq tail (cdr tail)))
    (while a (rplacd tail (cons (car a) nil)) (setq tail (cdr tail)) (setq a (cdr a)))
    (while b (rplacd tail (cons (car b) nil)) (setq tail (cdr tail)) (setq b (cdr b)))
    (cdr head)))

;; a merge sort, bottom up: runs of 1 merged in pairs till one is left
(defun msort (l)
  (let ((runs nil) (next nil))
    (while l (push (cons (car l) nil) runs) (setq l (cdr l)))
    (while (cdr runs)
      (setq next nil)
      (while runs
        (if (cdr runs)
            (progn (push (merge2 (car runs) (cadr runs)) next)
                   (setq runs (cddr runs)))
            (progn (push (car runs) next) (setq runs nil))))
      (setq runs next))
    (car runs)))

;; 1 if l is in order, else 0
(defun sorted (l)
  (let ((ok 1))
    (while (cdr l)
      (if (> (car l) (cadr l)) (setq ok 0))
      (setq l (cdr l)))
    ok))

;; how many places a and b are the same
(defun same (a b)
  (let ((n 0))
    (while (and a b)
      (if (= (car a) (car b)) (incf n))
      (setq a (cdr a))
      (setq b (cdr b)))
    n))

(defun main ()
  (let ((keep (randoms 200)) (s nil) (ok 0))
    (dotimes (r 60)
      (setq s (msort (rev (copy keep))))
      (incf ok (sorted s)))
    (print (len keep))                       ; 200
    (print (same keep (copy keep)))          ; 200
    (print (same keep (rev (rev keep))))     ; 200
    (print ok)                               ; 60
    (print (len s))                          ; 200
    (print (car s))                          ; the smallest
    (print (car (rev s)))))                  ; the largest
