; test-lisp-safe-eval.l - the interpreter (read.l + repl.l, a copy: no
; load yet) on forms from strings: eval apply, closures, recursion
;; parse.x -DSAFE
;; ptest: no cl (SAFE's model: car of a symbol, of nil)
;; ptest: no mclisp (a copy of read.l repl.l: its pos line tok are the REPL's own)
;
; Fails (TODO.md): -O (pc) "constants collided with frames": -O lays
; out every frame end to end before gen_pack, 13 functions + 47 consts
; don't fit (it was compiled wrong, silently, before slot_check).
; zsim: ok built without -z (./ivm-jit.x -tsim6502: its mem[] doesn't
; fit in zero page). arm: no intern print (x 38 39) in its lib.

(defarray :char line 256)
(defarray :char tok 128)
(defvar pos 0)

; the char at pos (0: the end)
(defun peekc () (aref line pos))

; skip spaces (and control chars), a ; comment to the end
(defun skipws ()
  (while (and (/= (peekc) 0) (<= (peekc) 32))
    (incf pos))
  (when (= (peekc) 59)                  ; ;
    (while (/= (peekc) 0) (incf pos)))
  0)

; ends an atom: the end, a space, ( ) ' ;
(defun delim (c)
  (or (= c 0) (<= c 32) (= c '(') (= c ')') (= c 39) (= c 59)))   ; ' ;

; an atom: a number if all digits, else its symbol
(defun rdatom ()
  (let ((n 0) (num 0) (digits t) (bar nil) (c 0))

    ; |a b|: to the next | (124)
    (when (= (peekc) 124)
      (setq bar t)
      (setq digits nil)
      (incf pos))

    ; its chars into tok; \x (92): x
    (while (and (/= (peekc) 0)
                (if bar (/= (peekc) 124) (not (delim (peekc)))))
      (setq c (peekc))
      (incf pos)
      (when (and (= c 92) (/= (peekc) 0))
        (setq c (peekc))
        (incf pos)
        (setq digits nil))
      (if (and (>= c '0') (<= c '9'))
          (setq num (+ (* num 10) (- c '0')))
          (setq digits nil))
      (when (< n 127)
        (setf (aref tok n) c)
        (incf n)))
    (when (and bar (= (peekc) 124))
      (incf pos))
    (setf (aref tok n) 0)

    ; nil t, a number, a symbol
    (cond ((and (not bar) (= n 3) (= (aref tok 0) 'n') (= (aref tok 1) 'i')
                (= (aref tok 2) 'l')) nil)
          ((and (not bar) (= n 1) (= (aref tok 0) 't')) t)
          (digits num)
          (t (intern tok)))))

; the next form (the end: nil)
(defun rd ()
  (skipws)
  (let ((c (peekc)))
    (cond ((= c 0) nil)

          ; 'x: (quote x)
          ((= c 39)
           (incf pos)
           (list 'quote (rd)))

          ; a list: its forms, consed on at the tail
          ((= c '(')
           (incf pos)
           (let ((head (cons 0 0)) (tl 0))
             (setq tl head)
             (skipws)
             (while (and (/= (peekc) ')') (/= (peekc) 0))
               (setf (cdr tl) (cons (rd) 0))
               (setq tl (cdr tl))
               (skipws))
             (when (= (peekc) ')') (incf pos))
             (cdr head)))

          ; a stray ): skipped, nil
          ((= c ')')
           (incf pos)
           nil)

          (t (rdatom)))))

; pairlis[x;y;a]: the pairs (x . y) onto a
(defun pairlis (k v a)
  (while k
    (setq a (cons (cons (car k) (car v)) a))
    (setq k (cdr k))
    (setq v (cdr v)))
  a)

; a primitive f on its args l (apply's atom[fn] part)
(defun prim (f l)
  (let ((x (car l)) (y (cadr l)))
    (cond ((eq f 'car) (car x))
          ((eq f 'cdr) (cdr x))
          ((eq f 'cons) (cons x y))
          ((eq f 'atom) (atom x))
          ((eq f 'eq) (eq x y))
          ((eq f 'null) (null x))
          ((eq f '+) (+ x y))
          ((eq f '-) (- x y))
          ((eq f '*) (* x y))
          ((eq f '<) (< x y))
          ((eq f '=) (= x y))
          ((eq f 'numberp) (numberp x))
          ((eq f 'symbolp) (symbolp x))
          ((eq f 'list) l)
          ((eq f 'print) (print x))
          (t (putz "undefined: ") (prin1 f) (nl) nil))))

; the primitives' values: themselves
(defun prims ()
  (dolist (p '(car cdr cons atom eq null + - * < = numberp symbolp
               list print))
    (setf (car p) p))
  0)

; eval[e;a], apply in it
(defun ev (e a)
  (cond

    ; atom[e]: a number (nil too), t, a variable: a, then its global
    ((numberp e) e)
    ((eq e t) t)
    ((symbolp e)
     (let ((b (assoc e a)))
       (if b (cdr b) (car e))))

    ; the special forms
    ((eq (car e) 'quote) (cadr e))
    ((eq (car e) 'if)
     (if (ev (cadr e) a) (ev (caddr e) a) (ev (cadddr e) a)))
    ((eq (car e) 'lambda) (list 'closure (cadr e) (caddr e) a))
    ((eq (car e) 'define)
     (setf (car (cadr e)) (ev (caddr e) a))
     (cadr e))

    ; evcon: the first clause whose test is true, its value
    ((eq (car e) 'cond)
     (let ((c (cdr e)) (r nil))
       (while c
         (if (ev (caar c) a)
             (progn (setq r (ev (cadar c) a)) (setq c nil))
             (setq c (cdr c))))
       r))

    ; a call: the function, evlis (its args, consed on at the tail),
    ; then apply
    (t
     (let ((f (ev (car e) a)) (h (cons 0 0)) (tl 0))
       (setq tl h)
       (dolist (x (cdr e))
         (setf (cdr tl) (cons (ev x a) nil))
         (setq tl (cdr tl)))
       (cond ((symbolp f) (prim f (cdr h)))
             ((and (consp f) (eq (car f) 'closure))
              (ev (caddr f) (pairlis (cadr f) (cdr h) (cadddr f))))
             (t (putz "not a function: ") (prin1 f) (nl) nil))))))

; s into line, then each form in it: its value printed
(defun run (:char* s)
  (let ((i 0))
    (while (aref s i)
      (setf (aref line i) (aref s i))
      (incf i))
    (setf (aref line i) 0))
  (setq pos 0)
  (skipws)
  (while (/= (peekc) 0)
    (print (ev (rd) nil))
    (skipws)))

(defun main ()
  (prims)
  (run "(car '(a b c)) (cdr '(a b c)) (cons 'x '(y z))")
  (run "(cond ((eq 'a 'b) 'first) ((atom 'a) 'second))")
  (run "((lambda (x y) (cons y x)) 'a 'b)")
  (run "(define fac (lambda (n) (if (= n 0) 1 (* n (fac (- n 1))))))")
  (run "(fac 7)")
  (run "(define map (lambda (f l) (if (null l) nil (cons (f (car l)) (map f (cdr l))))))")
  (run "(map (lambda (x) (* x x)) '(1 2 3 4))")
  (run "(define adder (lambda (n) (lambda (x) (+ x n))))")
  (run "((adder 10) 5) ; a closure")
  (run "(list 1 'two (list 3))"))
