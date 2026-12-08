; man-lisp-err.l - MeteoriC-man.md, Lisp: what is not supported (yet)
;
; Lisp stops at its first error, so each program is its own part,
; between ";;; --- name" lines (run.sh splits them). Each must be
; rejected (no .ivm).

;;; --- lambda
(defun main () (print (funcall (lambda (x) (1+ x)) 1)))

;;; --- nested-defun
(defun main () (defun g (x) x) (print (g 1)))

;;; --- flet
(defun main () (flet ((g (x) x)) (print (g 1))))

;;; --- quoted-list
(defun main () (print (car '(1 2))))

;;; --- symbol
(defun main () (print 'foo))

;;; --- function-car
(defun main () (print (funcall #'car (list 1 2))))

;;; --- builtin-mapcar
(defun sq (x) (* x x))
(defun main () (print (car (mapcar #'sq (list 2)))))

;;; --- apply
(defun add (a b) (+ a b))
(defun main () (print (apply #'add (list 1 2))))

;;; --- call-before-defun
(defun main () (print (g 1)))
(defun g (x) x)

;;; --- mutual-recursion
(defun a (n) (if (= n 0) 0 (b (1- n))))
(defun b (n) (a n))
(defun main () (print (a 3)))

;;; --- defvar-function
(defun sq (x) (* x x))
(defvar g #'sq)
(defun main () (print (g 3)))

;;; --- dash-name
(defun my-fn (x) x)
(defun main () (print (my-fn 1)))

;;; --- compare-3
(defun main () (print (< 1 2 3)))

;;; --- setq-pairs
(defun main () (let ((a 0) (b 0)) (setq a 1 b 2) (print b)))

;;; --- incf-car
(defun main () (let ((l (list 1))) (incf (car l)) (print (car l))))

;;; --- let-no-value
(defun main () (let (x) (print x)))

;;; --- big-number
(defun main () (print 70000))

;;; --- optional
(defun f (a &optional b) a)
(defun main () (print (f 1)))

;;; --- consp
(defun main () (print (consp (list 1))))

;;; --- block-comment
#| a comment |#
(defun main () (print 1))
