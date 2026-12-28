; test-lisp-safe-atoms.l - SAFE: symbols, 'foo intern symbol-name
;; parse.x -DSAFE
;; ptest: no cl (a symbol's value its car, intern case sensitive)
;
; 'foo is a static symbol (one per name, its name as written: case
; sensitive, |a b| and a\ b quote), intern finds it by name (or makes a
; new one). car: its value. A name is 0..63 bytes: intern of a longer
; one gives nil.

; a test's t / nil as 1 / 0 (prin1 of t: 0, it untags; TODO: print)
(defun b (x) (prin1 (if x 1 0)))

(defun main ()
  (let ((x 'foo) (y 'foo) (z 'bar))
    (b (eq x y)) (b (eq x z)) (b (symbolp x)) (b (numberp x))
    (b (consp x)) (b (atom x))
    (terpri)                                  ; 101001

    ; intern: the static one, a new one once. Case sensitive
    (b (eq (intern "foo") x))
    (b (eq (intern "bar") z))
    (b (eq (intern "Foo") x))
    (b (eq (intern "new") (intern "new")))
    (b (symbolp (intern "new")))
    (b (eq (intern "new") 'new))
    (terpri)                                  ; 110111

    ; |a b|, a\ b: the same symbol, any chars
    (b (eq '|a b| 'a\ b))
    (b (eq (intern "a b") '|a b|))
    (b (eq 'Foo 'foo))
    (b (eq '|nil| nil))
    (terpri)                                  ; 1100

    ; the value: car
    (setf (car x) 42)
    (print (car 'foo))                        ; 42
    (print (car 'bar))                        ; 0
    (setf (car (intern "new")) 7)
    (print (+ (car 'new) (car y)))            ; 49

    ; the name
    (let ((:char* n (symbol-name 'bar)))
      (princ n) (terpri))                     ; bar
    (let ((:char* n (symbol-name (intern "Hello"))))
      (princ n) (terpri))                     ; Hello

    ; a name of 63 bytes: a symbol; 64 or more: none (nil). Its len
    ; byte 0..63: bits 7, 6 clear (parse.c SYM_MAXLEN)
    (b (symbolp (intern
      "012345678901234567890123456789012345678901234567890123456789012")))
    (b (eq (intern
      "0123456789012345678901234567890123456789012345678901234567890123") nil))
    (terpri)                                  ; 11

    ; t is a symbol too
    (b (symbolp t)) (b (eq t (< 1 2)))
    (terpri)))                                ; 11
