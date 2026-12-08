; test-lisp-char.l - a :char variable holds a byte
;
; KNOWN BUG: a :char let binding and a :char parameter keep the whole
; word (300 stays 300); only setq cuts it to the byte.
;
; - a :char let binding of 300: 44
; - setq of 513: 1 (this one works)
; - a :char parameter given 300: 44
;
; Expected output at each line.

(defun pc (:char c) c)

(defun main ()
  (let ((:char c 300))
    (print c)                            ; 44
    (setq c 513)
    (print c))                           ; 1
  (print (pc 300)))                      ; 44
