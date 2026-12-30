; test-lisp-gc-barrier-fresh.l - the eager barrier's worst case
;
; An old list of 300 cells lives all the run. Each round sets every
; cell's car 4 times over, each time to a fresh list of 6 cells:
;
; - the first 3 die at once (the next store)
; - the last one at the next round
;
; The eager barrier (ivm-gc.c gc_wb, the 6502's _opwb): a pointer
; stored into a marked (old) cell marks what it reaches, at the
; store. So each fresh list is old from its store on, kept till a
; major: 1,800 cells a round that die before the next minor.
;
; A logged one (TODO.md, the barrier's worst cases): nothing marked
; at the store, the next minor takes the logged cells' cars: only
; each cell's last list.
;
; 12 rounds: 86,400 conses, 14,400 stores into old cells. The
; numbers stay small (SAFE's 15 bits). Expected output at each line.

;; a list of n zeros
(defun zeros (n)
  (let ((l nil))
    (dotimes (i n) (push 0 l))
    l))

;; a fresh list of k numbers: r + k - 1 .. r
(defun fresh (k r)
  (let ((l nil))
    (dotimes (i k) (push (+ r i) l))
    l))

(defun len (l)
  (let ((n 0))
    (while l (incf n) (setq l (cdr l)))
    n))

;; the cars' lengths, summed
(defun lens (l)
  (let ((n 0))
    (while l (incf n (len (car l))) (setq l (cdr l)))
    n))

;; how many cars' cars are x
(defun heads (l x)
  (let ((n 0))
    (while l
      (if (= (car (car l)) x) (incf n))
      (setq l (cdr l)))
    n))

(defun main ()
  (let ((old (zeros 300)) (l nil))
    (dotimes (r 12)
      (setq l old)
      (while l
        (dotimes (j 4)
          (rplaca l (fresh 6 (+ (* r 4) j))))
        (setq l (cdr l))))
    (print (len old))                        ; 300
    (print (lens old))                       ; 1800
    (print (car (car old)))                  ; 52: round 11's last, 47 + 5
    (print (heads old 52))))                 ; 300
