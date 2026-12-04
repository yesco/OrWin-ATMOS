(defun sq (x) (* x x))
(defun inc (x) (1+ x))
(defun add (a b) (+ a b))
(defun mapcar (f xs)
  (if (null xs)
      nil
      (cons (f (car xs))
            (mapcar f (cdr xs)))))
(defun twice (f x) (f (f x)))
(defun fold (f acc xs)
  (if (null xs) acc (fold f (f acc (car xs)) (cdr xs))))
(defun show (l)
  (dolist (x l) (prin1 x) (putchar ' '))
  (terpri))
(defun main ()
  (show (mapcar #'sq (list 1 2 3 4)))     ; 1 4 9 16
  (show (mapcar #'inc (list 1 2 3)))      ; 2 3 4
  (print (twice #'sq 3))                  ; 81
  (print (funcall #'inc 41))              ; 42
  (print (fold #'add 0 (list 1 2 3 4 5))) ; 15
  (print (funcall #'add 20 22)))          ; 42
