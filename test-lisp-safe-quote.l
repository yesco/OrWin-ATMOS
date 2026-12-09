; test-lisp-safe-quote.l - SAFE: quoted lists '(a 1 (b c)), (quote x)
;; parse.x -DSAFE
;
; A quoted list is consed at run time: a new one each time it's
; evaluated (no static conses yet). nil and t in it are nil and t, an
; atom its symbol (tree is not t + ree).

; a test's t / nil as 1 / 0; pr a number (putchar putnl: no x 39, every backend)
(defun b (x) (putchar (if x '1' '0')))
(defun pr (x) (putnl x))

(defun main ()
  (let ((l '(a 1 (b c) nil t tree 32767)))
    (pr (length l))                          ; 7
    (b (eq (car l) 'a))
    (b (eq (car (caddr l)) 'b))
    (b (null (nth 3 l)))
    (b (eq (nth 4 l) t))
    (b (eq (nth 5 l) 'tree))
    (terpri)                                    ; 11111
    (pr (cadr l))                            ; 1
    (pr (nth 6 l))                           ; 32767
    (b (eq (quote a) 'a))
    (b (consp (quote (1 2))))
    (b (null '()))
    (b (eq 'nil nil))
    (b (eq 't t))
    (terpri)                                    ; 11111

    ; nested, equal
    (b (equal '(1 (2 (3)) x) (list 1 (list 2 (list 3)) 'x)))
    (b (equal '(1 2) '(1 3)))
    (terpri)))                                  ; 10
