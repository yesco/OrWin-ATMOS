; test-lisp-cxr.l - c[ad]{2,4}r (op : C..R) and a tree walked by them
;
; - every c[ad]{2,4}r on a full binary cons tree whose leaves are their
;   path: car 2v, cdr 2v+1 from v 1 at the root (the rightmost letter is
;   the first step: cadr is 1 then 0: 110 = 6). Each a distinct leaf
; - a search tree, a node (key left right): 250 keys put in with rplaca
;   (3 conses each), then each key's depth found, 10 rounds: cadr caddr
;   all the way down
;
; Expected output at each line.

(defun tree (n v)
  (if (= n 0) v (cons (tree (1- n) (* 2 v)) (tree (1- n) (1+ (* 2 v))))))

(defun insert (tr k)
  (let ((n tr) (done 0))
    (while (not done)
      (if (< k (car n))
          (if (cadr n) (setq n (cadr n))
              (progn (rplaca (cdr n) (list k nil nil)) (setq done 1)))
          (if (caddr n) (setq n (caddr n))
              (progn (rplaca (cddr n) (list k nil nil)) (setq done 1)))))
    tr))

(defun depth (n k d)
  (cond ((null n) 0)
        ((= k (car n)) d)
        ((< k (car n)) (depth (cadr n) k (1+ d)))
        (t (depth (caddr n) k (1+ d)))))

(defun sp (x) (prin1 x) (putchar ' '))

(defun main ()
  (let ((x (tree 2 1)))
    (sp (caar x)) (sp (cdar x)) (sp (cadr x)) (sp (cddr x))
    (terpri))                            ; 4 5 6 7
  (let ((x (tree 3 1)))
    (sp (caaar x)) (sp (cdaar x)) (sp (cadar x)) (sp (cddar x))
    (sp (caadr x)) (sp (cdadr x)) (sp (caddr x)) (sp (cdddr x))
    (terpri))                            ; 8 9 10 11 12 13 14 15
  (let ((x (tree 4 1)))
    (sp (caaaar x)) (sp (cdaaar x)) (sp (cadaar x)) (sp (cddaar x))
    (sp (caadar x)) (sp (cdadar x)) (sp (caddar x)) (sp (cdddar x))
    (terpri)                             ; 16 17 18 19 20 21 22 23
    (sp (caaadr x)) (sp (cdaadr x)) (sp (cadadr x)) (sp (cddadr x))
    (sp (caaddr x)) (sp (cdaddr x)) (sp (cadddr x)) (sp (cddddr x))
    (terpri))                            ; 24 25 26 27 28 29 30 31
  (let ((tr (list 97 nil nil)) (s 0))
    (dotimes (i 249) (insert tr (mod (* (+ i 2) 97) 251)))
    (print (depth tr 97 0))              ; 0
    (print (depth tr 0 0))               ; 0 (not in it)
    (dotimes (r 10)
      (dotimes (k 251) (incf s (depth tr k 0))))
    (print s)))
