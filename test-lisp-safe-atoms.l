; test-lisp-safe-atoms.l - SAFE: symbols, 'foo intern symbol-name
;; parse.x -DSAFE
;
; 'foo is a static symbol (one per name, its name as written: case
; sensitive, |a b| and a\ b quote), intern finds it by name (or makes a
; new one). car: its value.
;
; Fails (TODO.md, Lisp SAFE): intern (x 38) is ivm.c's only: zsim (the
; JIT build fails) and arm (segfault). zsim: the data is not at 0 mod 4
; ((symbolp 'foo) is nil there).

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

    ; t is a symbol too
    (b (symbolp t)) (b (eq t (< 1 2)))
    (terpri)))                                ; 11
