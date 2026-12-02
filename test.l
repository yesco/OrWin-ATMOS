; Tiny Lisp demo for the IVM / l.bnf

(defun null (x)
  (eq x nil))

(defun mapcar (f xs)
  (if (null xs)
      nil
      (cons (f (car xs))
            (mapcar f (cdr xs)))))

(defun length (xs)
  (if (null xs)
      0
      (+ 1 (length (cdr xs)))))

(defun reverse (xs)
  (reverse-aux xs nil))

(defun reverse-aux (xs acc)
  (if (null xs)
      acc
      (reverse-aux (cdr xs) (cons (car xs) acc))))

(defun main ()
  (setq numbers (list 1 2 3 4 5))

  (print "original: ")
  (print numbers)
  (terpri)

  (print "length: ")
  (print (length numbers))
  (terpri)

  (print "reversed: ")
  (print (reverse numbers))
  (terpri)

  (print "doubled: ")
  (print (mapcar (lambda (n) (* n 2)) numbers))
  (terpri)

  0)   ; return code
