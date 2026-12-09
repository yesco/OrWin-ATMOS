; test-lisp-apply-recurse.l - a function called again through apply, while it runs
;
; (f f (- n 1)) with f #'s: s runs again in its own static frame, no R
; save (that's for a direct self call only): its return address and n
; are overwritten, it hangs (at -O0 too). Through another function the
; same: a -> (apply) b -> a.
;
; Expected output at each line.

(defun s (f n)
  (if (= n 0) 0
    (let ((x (* n 10)))
      (+ (f f (- n 1)) x))))

(defun a (f n)
  (if (= n 0) 0
    (let ((x (* n 10)))
      (+ (f f (- n 1)) x))))

(defun b (g n)
  (if (= n 0) 0
    (let ((y (+ n 1000)))
      (+ (a g (- n 1)) y))))

(defun main ()
  (print (s #'s 1))        ; 10
  (print (s #'s 3))        ; 30 + 20 + 10
  (print (a #'b 4)))       ; 40 + 1003 + 20 + 1001
