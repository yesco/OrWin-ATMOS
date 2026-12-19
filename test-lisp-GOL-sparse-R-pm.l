;;; Sparse Game of Life (60 rows x 80 cols) - R-pentomino
;;; Integer-only, no floats, avoids nested or/and
;;; zsim: fails, merge-lists recurses a list deep (100+), deeper than
;;; the 6502 stack (test-lisp-recurse-deep.l, TODO)

(defun wrap (v m)
  (let ((r (mod v m)))
    (if (< r 0) (+ r m) r)))

(defun cell (x y)
  (+ (* (wrap y 60) 80) (wrap x 80)))

(defun cell-x (c) (mod c 80))
(defun cell-y (c) (/ (- c (mod c 80)) 80))

;;; 1. Expand each live cell into its 8 neighbor coordinates
(defun add-neighbors (c acc)
  (let ((x (cell-x c))
        (y (cell-y c)))
    (cons (cell (- x 1) (- y 1))
    (cons (cell    x    (- y 1))
    (cons (cell (+ x 1) (- y 1))
    (cons (cell (- x 1)    y)
    (cons (cell (+ x 1)    y)
    (cons (cell (- x 1) (+ y 1))
    (cons (cell    x    (+ y 1))
    (cons (cell (+ x 1) (+ y 1)) acc))))))))))

(defun all-neighbors (cells acc)
  (if (null cells)
      acc
      (all-neighbors (cdr cells) (add-neighbors (car cells) acc))))

;;; 2. Pure cons merge-sort (heavy temporary cons churn for GC)
(defun split (lst a b)
  (if (null lst)
      (cons a b)
      (split (cdr lst) b (cons (car lst) a))))

;;; Recursion a list deep (not a tail call): on the compiled 6502
;;; (zsim) it blows the 256 byte hardware stack at ~41 deep (no check:
;;; a crash, or memory overwritten). Gen 1 merges 48. Fine there: with
;;; an accumulator, (cons (car a) acc) a tail call, then (rev acc nil)
;;; at the end
(defun merge-lists (a b)
  (cond ((null a) b)
        ((null b) a)
        ((< (car a) (car b))
         (cons (car a) (merge-lists (cdr a) b)))
        (t
         (cons (car b) (merge-lists a (cdr b))))))

(defun msort (lst)
  (if (null lst)
      nil
      (if (null (cdr lst))
          lst
          (let ((halves (split lst nil nil)))
            (merge-lists (msort (car halves))
                         (msort (cdr halves)))))))

;;; 3. Membership check on sorted live list
(defun member-sorted (x lst)
  (cond ((null lst) nil)
        ((= x (car lst)) 1)
        ((< x (car lst)) nil)
        (t (member-sorted x (cdr lst)))))

;;; 4. Survival rule using explicit if-branches
(defun survives-p (cur count live-cells)
  (if (= count 3)
      1
      (if (= count 2)
          (member-sorted cur live-cells)
          nil)))

;;; 5. Run-length count sorted neighbors & apply Life rules
(defun collect-next (sorted-nbrs live-cells cur count acc)
  (cond ((null sorted-nbrs)
         (if (survives-p cur count live-cells)
             (cons cur acc)
             acc))
        ((= (car sorted-nbrs) cur)
         (collect-next (cdr sorted-nbrs) live-cells cur (+ count 1) acc))
        (t
         (let ((next-acc (if (survives-p cur count live-cells)
                             (cons cur acc)
                             acc)))
           (collect-next (cdr sorted-nbrs) live-cells (car sorted-nbrs) 1 next-acc)))))

(defun rev (lst acc)
  (if (null lst) acc (rev (cdr lst) (cons (car lst) acc))))

(defun step-life (live-cells)
  (if (null live-cells)
      nil
      (let ((sorted (msort (all-neighbors live-cells nil))))
        (rev (collect-next (cdr sorted) live-cells (car sorted) 1 nil) nil))))

;;; 6. Print 60x80 grid and population count each iteration
(defun list-len (lst acc)
  (if (null lst) acc (list-len (cdr lst) (+ acc 1))))

(defun print-row (y x cells)
  (if (= x 80)
      (terpri)
      (progn
        (if (member-sorted (+ (* y 80) x) cells)
            (princ "#")
            (princ "."))
        (print-row y (+ x 1) cells))))

(defun print-rows (y cells)
  (if (= y 60)
      nil
      (progn
        (print-row y 0 cells)
        (print-rows (+ y 1) cells))))

(defun print-board (gen cells)
  (princ "Gen: ") (princ gen)
  (princ "  Pop: ") (princ (list-len cells 0))
  (terpri)
  (print-rows 0 cells)
  (terpri))

;;; 7. Seed R-pentomino at center (40, 30) and run N generations
(defun r-pentomino ()
  (list (cell 40 29) (cell 41 29)
        (cell 39 30) (cell 40 30)
        (cell 40 31)))

(defun run-life (gen max-gens cells)
  (print-board gen cells)
  (if (= gen max-gens)
      (list-len cells 0)
      (if (null cells)
          0
          (run-life (+ gen 1) max-gens (step-life cells)))))

;;; Entry point: main 10 generations (the test: the 6502 sims too),
;;; run 200 (1103 is full stabilization). ./mclisp this.l: (run), or
;;; (main) (the script makes it test-lisp-GOL-sparse-R-pm-main)
(defun run ()
  (run-life 0 200 (r-pentomino)))

(defun main ()
  (run-life 0 10 (r-pentomino)))
