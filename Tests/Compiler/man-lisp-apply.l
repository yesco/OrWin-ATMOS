; man-lisp-apply.l - MeteoriC-man.md, Lisp: functions as values
;
; - #'name of a defun, in a variable, called by funcall or by (f ..)
; - mapcar / fold are user functions (no built in ones)
; - car, print ... are forms, not functions: wrap them in a defun
;
; Each ";=> text" is a line the program prints, in order (run.sh).

(defun sq (x) (* x x))
(defun add (a b) (+ a b))
(defun car1 (x) (car x))
(defun show1 (x) (prin1 x) (putchar ' ') x)

(defun mapcar (f xs)
  (if (null xs)
      nil
      (cons (f (car xs)) (mapcar f (cdr xs)))))

(defun fold (f acc xs)
  (if (null xs) acc (fold f (f acc (car xs)) (cdr xs))))

(defun twice (f x) (f (f x)))

(defun main ()
  (print (funcall #'sq 4))               ;=> 16
  (print (funcall #'add 20 22))          ;=> 42
  (let ((g #'sq))
    (print (g 5)))                       ;=> 25
  (print (twice #'sq 3))                 ;=> 81
  (print (fold #'add 0 (list 1 2 3 4)))  ;=> 10
  ; an apply in an apply's arguments: a let first (else wrong, quirks)
  (let ((f #'add) (x 0))
    (setq x (f 1 2))
    (print (f 10 x)))                    ;=> 13
  (mapcar #'show1 (mapcar #'sq (list 1 2 3)))
  (terpri)                               ;=> 1 4 9
  (mapcar #'show1 (mapcar #'car1 (list (list 1 2) (list 3))))
  (terpri))                              ;=> 1 3
