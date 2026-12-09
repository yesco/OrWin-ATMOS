; test-lisp-recurse-proxy-local.l - a local after the tail proxy, kept over a recursive call (-O)
;
; (g acc n) swaps its args: a self-tail call staged on the tail proxy,
; made there, inside g's slots. b comes after it: -O packed b with the
; proxy's cells, out of g's frame, so the recursive (g (- n 1) 0)
; didn't save it: 3003, not 3006 (repl.l's ev at -O the same).
;
; Expected output at each line.

(defun g (n acc)
  (if (= n 0) acc
    (if (> n 100) (g acc n)
      (let ((b (+ n 1000)))
        (+ (g (- n 1) 0) b)))))

(defun main ()
  (print (g 3 0))          ; 1003 + 1002 + 1001
  (print (g 200 5)))       ; (g 5 200): 1005 + 1004 + ... + 1001
