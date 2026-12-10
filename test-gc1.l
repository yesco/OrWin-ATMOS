;; gc1.l - garbage: lists built and dropped, far more than the heap
(defun build (n)
  (let ((l nil))
    (dotimes (i n) (push i l))
    l))

(defun len (l acc)
  (if (null l) acc (len (cdr l) (1+ acc))))

(defun main ()
  (let ((total 0) (keep (build 10)))
    (dotimes (i 1000)
      (incf total (len (build 20) 0)))
    (print total)
    (print (len keep 0))))
