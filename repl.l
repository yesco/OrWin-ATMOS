; repl.l - a Lisp interpreter in our Lisp: eval and apply, a REPL
;
; "Maxwell's Equations of Software" (Alan Kay): the half page of the
; LISP 1.5 Programmer's Manual (McCarthy et al, 1962, p. 13) that is a
; whole Lisp, eval and apply, in Lisp. As printed, in M-expressions
; (f[x;y] is (f x y), [p1 -> e1; ...] is (cond (p1 e1) ...)):
;
;   evalquote[fn;x] = apply[fn;x;NIL]
;
;   apply[fn;x;a] =
;        [atom[fn] -> [eq[fn;CAR] -> caar[x];
;                      eq[fn;CDR] -> cdar[x];
;                      eq[fn;CONS] -> cons[car[x];cadr[x]];
;                      eq[fn;ATOM] -> atom[car[x]];
;                      eq[fn;EQ] -> eq[car[x];cadr[x]];
;                      T -> apply[eval[fn;a];x;a]];
;         eq[car[fn];LAMBDA] -> eval[caddr[fn];pairlis[cadr[fn];x;a]];
;         eq[car[fn];LABEL] -> apply[caddr[fn];x;cons[cons[cadr[fn];
;                                                   caddr[fn]];a]]]
;
;   eval[e;a] = [atom[e] -> cdr[assoc[e;a]];
;                atom[car[e]] ->
;                         [eq[car[e];QUOTE] -> cadr[e];
;                          eq[car[e];COND] -> evcon[cdr[e];a];
;                          T -> apply[car[e];evlis[cdr[e];a];a]];
;                T -> apply[car[e];evlis[cdr[e];a];a]]
;
;   evcon[c;a] = [eval[caar[c];a] -> eval[cadar[c];a];
;                 T -> evcon[cdr[c];a]]
;
;   evlis[m;a] = [null[m] -> NIL;
;                 T -> cons[eval[car[m];a];evlis[cdr[m];a]]]
;
; (pairlis and assoc are on p. 12.)
;
;
; HERE
;
; Our Lisp has no mutual recursion (define before use, no prototypes),
; so eval, apply, evcon and evlis are one function, ev:
; - evcon, evlis: loops in it
; - apply: the end of an eval of a call, its body a tail call (a loop)
;
; What's different from the page:
; - numbers: evaluate to themselves. nil is 0, t is t
; - a symbol's global value is its car (the page: its property list,
;   APVAL). A variable: the alist a first, then the global
; - lambda makes a closure, (closure params body a): its a is where it
;   was made (lexical, not the page's dynamic scope: no FUNARG problem)
; - (define name value), (if p a b): more than the page
; - the primitives are symbols whose value is themselves: apply runs a
;   symbol (prim). More than the page's five: + - * < = null numberp
;   symbolp list print
; - no label (define is global: a function sees itself)
;
; ./mclisp: read.l + repl.l, -DSAFE. A line is read, each form in it
; evaluated, its value printed. ^D (the end) quits.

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
          (t (puts "undefined: ") (prin1 f) (nl) nil))))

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
             (t (puts "not a function: ") (prin1 f) (nl) nil))))))

; read a line, eval each form in it, print its value
(defun main ()
  (let ((n 0))
    (prims)
    (puts "> ")
    (setq n (readline line 256))
    (while (/= n (- 0 1))
      (setq pos 0)
      (skipws)
      (while (/= (peekc) 0)
        (print (ev (rd) nil))
        (skipws))
      (puts "> ")
      (setq n (readline line 256)))
    (nl)))
