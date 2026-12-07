; test-big-lisp-cxr.l - test-lisp-cxr.l's search tree, 10000 rounds
;
; A test-big-*: long enough to time, ptest runs it on the native
; backends only (the sum is past 16 bits). A node is (key left right):
; 250 keys put in with rplaca, then each key's depth found by cadr caddr
; all the way down, 10000 rounds.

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

(defun main ()
  (let ((tr (list 97 nil nil)) (s 0))
    (dotimes (i 249) (insert tr (mod (* (+ i 2) 97) 251)))
    (dotimes (r 10000)
      (dotimes (k 251) (incf s (depth tr k 0))))
    (print s)))                          ; 17510000
