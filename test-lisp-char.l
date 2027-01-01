; test-lisp-char.l - a :char variable holds a byte
;
; A let binding and setq store it by s (its byte, 00yy). A :char
; parameter is not cut: the call stores the argument as any (types are
; advisory, MeteoriC-man.md).
;
; - a :char let binding of 300: 44
; - setq of 513: 1
; - a :char parameter given 300: 300
;
; Expected output at each line.

(defun pc (:char c) c)

(defun main ()
  (let ((:char c 300))
    (print c)                            ; 44
    (setq c 513)
    (print c))                           ; 1
  (print (pc 300)))                      ; 300
