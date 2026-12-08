; test-lisp-lib.l - the lisp lib: length member assoc equal (x 34 .. 37)
;
; - length: nil, 3, a list of 300 (over a byte)
; - member: the first, the middle, not there; the tail it gives
; - assoc: a hit, a miss, a nil element skipped
; - equal: trees the same, a leaf different, lengths different,
;   numbers, nil
; - 100 rounds of them on 50 long lists: the time
;
; Expected output at each line.

(defun sp (x) (prin1 x) (putchar ' '))
(defun b (x) (if x 1 0))

; (n n+1 .. m-1), a loop (deep recursion: test-lisp-recurse-deep.l)
(defun range (n m)
  (let ((r nil))
    (while (< n m) (setq m (1- m)) (setq r (cons m r)))
    r))

; ((n . 10n) ..) for n to m-1
(defun alist (n m)
  (let ((r nil))
    (while (< n m) (setq m (1- m)) (setq r (cons (cons m (* 10 m)) r)))
    r))

(defun main ()
  (let ((l (range 1 5)) (big (range 0 300)))
    (sp (length nil)) (sp (length (range 1 4))) (sp (length big))
    (terpri)                             ; 0 3 300
    (sp (car (member 3 l))) (sp (length (member 3 l)))
    (sp (b (eq (member 1 l) l))) (sp (member 9 l)) (sp (car (member 299 big)))
    (terpri)                             ; 3 2 1 0 299
    (let ((al (list (cons 1 10) (cons 2 20) nil (cons 3 30))))
      (sp (cdr (assoc 3 al))) (sp (cdr (assoc 1 al))) (sp (assoc 4 al))
      (terpri))                          ; 30 10 0
    (sp (b (equal (list 1 2 (list 3 4)) (list 1 2 (list 3 4)))))
    (sp (b (equal (list 1 2 (list 3 4)) (list 1 2 (list 3 5)))))
    (sp (b (equal (list 1 2) (list 1 2 3))))
    (sp (b (equal 5 5))) (sp (b (equal nil nil))) (sp (b (equal (list 1) nil)))
    (sp (b (equal big (range 0 300))))
    (terpri)                             ; 1 0 0 1 1 0 1
    (let ((x (range 0 50)) (y (range 0 50)) (a (alist 0 50)) (s 0))
      (dotimes (i 100)
        (setq s (+ s (length x) (car (member 49 x)) (cdr (assoc 49 a))
                   (b (equal x y)))))
      (print s))))                       ; 59000
