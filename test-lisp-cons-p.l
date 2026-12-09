;; test-lisp-cons-p.l - a grammar word is one word: (cons p 1) is a cons
;; of p, not (consp 1). parse.c skipped spaces before each literal char,
;; "cons p" matched l.bnf's consp
;; parse.x -DSAFE

(defun main ()
  (let ((p 5) (q 7))
    (putnl (car (cons p 1)))            ; 5
    (putnl (cdr (cons p 1)))            ; 1
    (putnl (car (cons p q)))))          ; 5
