; man-lisp-list.l - MeteoriC-man.md, Lisp: cons cells and lists
;
; Each ";=> text" is a line the program prints, in order (run.sh).

(defun sp (x) (prin1 x) (putchar ' '))

(defun show (l)
  (princ "(")
  (dolist (x l) (sp x))
  (princ ")")
  (terpri))

(defun rev (l r)
  (while l (push (pop l) r))
  r)

(defun main ()
  (let ((l (list 1 2 3 4)))
    (show l)                             ;=> (1 2 3 4 )
    (show (rev l nil))                   ;=> (4 3 2 1 )
    (sp (car l)) (sp (cadr l)) (sp (caddr l)) (sp (car (cdddr l)))
    (terpri)                             ;=> 1 2 3 4
    (sp (nth 2 l)) (sp (car (nthcdr 3 l))) (sp (length l))
    (terpri)                             ;=> 3 4 4
    (setf (car l) 42)
    (rplaca (cdr l) 43)
    (setf (cdr (cddr l)) nil)
    (show l))                            ;=> (42 43 3 )

  ; nil: car / cdr / nth of nil is nil, past the end too
  (sp (car nil)) (sp (cdr nil)) (sp (cadr nil)) (sp (nth 9 (list 1)))
  (terpri)                               ;=> 0 0 0 0

  ; (cons a b) as a pair
  (sp (car (cons 1 2))) (sp (cdr (cons 1 2)))
  (terpri)                               ;=> 1 2

  ; nested lists, alists
  (let ((tree (list 1 (list 2 3)))
        (al (list (cons 1 10) (cons 2 20))))
    (sp (car (cadr tree)))
    (sp (cdr (assoc 2 al)))
    (sp (car (member 3 (list 1 2 3 4))))
    (terpri))                            ;=> 2 20 3

  ; eq: the same word (the same cell), equal: the same tree
  (sp (eq (list 1) (list 1)))
  (sp (equal (list 1 (list 2)) (list 1 (list 2))))
  (sp (eq 5 5))
  (terpri)                               ;=> 0 1 1

  ; push / pop on a variable
  (let ((s nil))
    (push 1 s) (push 2 s)
    (sp (pop s)) (sp (car s))
    (terpri)))                           ;=> 2 1
