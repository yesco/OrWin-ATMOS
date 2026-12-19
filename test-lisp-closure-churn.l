; test-lisp-closure-churn.l - closures made and dropped, far more than
; the heap holds: the GC must free their blocks
;
; mkadd makes a closure each call: a cons (vector . block) and its
; block, a heap copy of mkadd's frame (a GC object, GC_K_CLO). 4000 are
; made, called once, dropped. On the 6502 (zsim: 57.8 KB of heap, ~20 B
; a closure, ~80 KB in all) it runs out of memory unless the dead
; blocks are collected (GC-DESIGN.md "NEXT": the objects). Two are kept
; across all of it, still right at the end: a block marked through its
; closure's cons.
;
; Expected output:
;   4000   the closures that added right
;   6      a kept one: (funcall a5 1)
;   11     the other: (funcall a10 1)

(defun mkadd (n) (lambda (x) (+ x n)))

(defun main ()
  (let ((a5 (mkadd 5)) (a10 (mkadd 10)) (ok 0))
    (dotimes (i 4000)
      (let ((f (mkadd i)))
        (if (= (funcall f 1) (+ i 1)) (incf ok))))
    (print ok)
    (print (funcall a5 1))
    (print (funcall a10 1))))
