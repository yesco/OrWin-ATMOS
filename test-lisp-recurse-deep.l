; test-lisp-recurse-deep.l - recursion deeper than the 6502 stack
;
; - a sum by recursion (not a tail call): 62 deep works on the 6502
;   JIT, 63 and up hangs (the hardware stack, 4 bytes a level: no
;   check, TODO). The VMs keep R's saves in memory
;
; Expected output at each line.

(defun s (n) (if (= n 0) 0 (+ n (s (1- n)))))

(defun main ()
  (print (s 62))                         ; 1953
  (print (s 63))                         ; 2016
  (print (s 200)))                       ; 20100
