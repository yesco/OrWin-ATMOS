; test-lisp-safe-types.l - SAFE: the type tests numberp consp atom symbolp
;; parse.x -DSAFE
;; ptest: no cl ((numberp nil) t, (symbolp nil) nil: SAFE's, not CL's)
;
; t is 1 (a symbol), nil 0 (also the number 0): (numberp nil) is t,
; (symbolp nil) nil, unlike Common Lisp.

; a test's t / nil as 1 / 0; pr a number (putchar putnl: no x 39, every backend)
(defun b (x) (putchar (if x '1' '0')))
(defun pr (x) (putnl x))

(defun show (x)
  (b (numberp x)) (b (consp x)) (b (atom x)) (b (symbolp x))
  (terpri))

(defun main ()
  (show 42)                         ; 1010
  (show 0)                          ; 1010
  (show 32767)                      ; 1010
  (show (list 1 2))                 ; 0100
  (show (cons 1 2))                 ; 0100
  (show (cdr (list 1 2)))           ; 0100
  (show t)                          ; 0011
  (show nil)                        ; 1010
  (show (< 1 2))                    ; 0011
  (show (> 1 2))                    ; 1010

  ; in an if, cond
  (let ((l (list 1 (list 2 3) 4)) (n 0))
    (dolist (x l)
      (if (consp x) (incf n 10) (incf n 1)))
    (pr n)                       ; 12
    (pr (cond ((numberp (car l)) 7) (t 8)))))   ; 7
