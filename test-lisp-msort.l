;; test-lisp-msort.l - a merge sort of conses: merge-lists of two msorts
;; (test-lisp-GOL-sparse-R-pm.l's). The first msort's value was staged
;; in merge-lists' frame, the second msort's own merge-lists staged over
;; it: (5 3 9 1) sorted to (1 1 3). test-fun-straddle-recurse.c
;; parse.x -DSAFE

(defun split (lst a b)
  (if (null lst)
      (cons a b)
      (split (cdr lst) b (cons (car lst) a))))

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

(defun main ()
  (print (msort (list 5 3)))                     ; (3 5)
  (print (msort (list 5 3 9 1)))                 ; (1 3 5 9)
  (print (msort (list 8 2 7 1 9 3 6 4 5))))      ; (1 2 3 4 5 6 7 8 9)
