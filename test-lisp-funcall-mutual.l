; test-lisp-funcall-mutual.l - KNOWN BUG (to fix): mutual recursion
; through funcall
;
; A compiled defun can't call one defined after it (no forward calls),
; so mutual recursion goes through a value: #'od passed along, called
; by funcall. Each call re-enters a running function in its one static
; frame (no R save: that's for a direct self call), n and the return
; are overwritten: it hangs, even when every call is a tail call (od
; ev), at -O0 too. test-lisp-apply-recurse.l: the same through apply.
; In ./mclisp's REPL (interpreted, define lambda) it works.
;
; Fix idea: a dynamic call (funcall apply e f) saves the callee's
; frame and puts it back, as R (TODO.md).
;
; Expected output at each line.

(defun ev (n o) (if (= n 0) 1 (funcall o (- n 1) o)))   ; even: 1
(defun od (n o) (if (= n 0) 0 (ev (- n 1) o)))          ; odd: 1, even: 0

(defun cnt (n o) (if (= n 0) 0 (+ 1 (funcall o (- n 1) o))))

(defun main ()
  (putnl (od 7 #'od))                    ; 1
  (putnl (od 8 #'od))                    ; 0
  (putnl (cnt 5 #'cnt)))                 ; 5
