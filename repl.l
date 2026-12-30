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
; - a tail (if's branch, a body's last form, a closure's body): (ev ..)
;   last, our T: a goto, no frame. A loop in the REPL's Lisp (a tail
;   call) runs in constant stack
;
; What's different from the page:
; - numbers: themselves. nil is 0, t is t. A string: its address, a
;   number (read.l). print princ prin1: one read as a string (strs) as
;   its chars, putz puts: any number as one
; - a variable: the alist a first, then its global value (its car)
; - lambda, defun: a closure (closure params body a), its a where it
;   was made (lexical: no FUNARG problem), its body forms a progn
; - the special forms and primitives: their symbol's value a code
;   (codes): one lookup, not a compare per name. A code's clause: j
;   counted down to it, (zerop (decf j)) each, no number constants (a
;   number is one, 128 at most, frames and constants 254)
; - a primitive's args: in x y, not a list: a loop of them conses
;   nothing (no GC yet). + - * .. on more than two: folded
; - arrays (defarray): in mem, the value its index there; a word one's
;   + 16384, 2 bytes an element (mref mset)
; - labels: its functions' cells onto a, each closure made in it (no
;   label: define is global, a function sees itself)
;
; ./mclisp: read.l + repl.l, -DSAFE. A line is read, each form in it
; evaluated, its value printed; a list goes on over lines. ^D (the end)
; quits.
;
; More than the page: see codes. (oblist): all the symbols.
;
; ./mclisp FOO.l ...: FOO.l compiled in, before this file (cat), and
; TMP/mclisp-bind.l (made by ./mclisp): binds gives each defun's symbol
; a code (30200 + i), callc calls the function j. Only the user facing
; level pays: in a compiled function it is compiled

(defarray :char mem 8400)               ; defarray's bytes
(defvar memtop 0)

; an array's value: its index in mem, a word one's + 16384 (2 bytes an
; element, lo hi). Its element i, read / set
(defun mref (x i)
  (if (< x 16384)
      (aref mem (+ x i))
      (let ((k (+ (- x 16384) i i)))
        (+ (aref mem k) (* 256 (aref mem (1+ k)))))))
(defun mset (x i v)
  (if (< x 16384)
      (setf (aref mem (+ x i)) v)
      (let ((k (+ (- x 16384) i i)))
        (setf (aref mem k) (logand v 255))
        (setf (aref mem (1+ k)) (logand (/ v 256) 255))))
  v)

; putz of a char array: its chars in mem, to the 0
(defun mputz (x)
  (while (/= (aref mem x) 0)
    (putchar (aref mem x))
    (incf x))
  x)

; the groups in the string s (< 256 chars: line), read (rd): each its
; symbols' value k, k + 1 ..
;
; Returns: the next k
(defun setcodes (:char* s k)
  (let ((i 0))
    (while (aref s i)
      (setf (aref line i) (aref s i))
      (incf i))
    (setf (aref line i) 0))
  (setq pos 0)
  (skipws)
  (while (/= (peekc) 0)
    (dolist (x (rd)) (setf (car x) k))
    (incf k)
    (skipws))
  k)

; the special forms (30000 + i: ev) and the primitives (30100 + i: prim).
; Strings (read): a symbol in a quote is a constant
(defun codes ()
  (let ((k 0))
    (setcodes "(quote) (if) (lambda) (defun) (define defvar defconstant)
 (defarray) (cond) (progn) (let let*) (setq setf) (incf) (decf) (while)
 (dotimes) (dolist) (when) (unless) (and) (or) (list) (oblist) (push)
 (funcall) (function) (labels flet) (pop)" 30000)
    (setq k (setcodes "(car) (cdr) (aref) (cons) (atom) (eq eql) (null not)
 (+) (-) (*) (/) (mod) (<) (>) (<=) (>=) (=) (/=) (numberp) (symbolp)
 (consp)" 30100))
    (setq k (setcodes "(>>) (<<) (print) (princ prin1) (terpri nl) (putchar) (putz) (puts)
 (putn) (putnl) (1+) (1-) (zerop) (cadr) (cddr) (caar) (rplaca) (rplacd)
 (length) (assoc) (member) (equal) (getchar) (exit) (s<) (s>) (s<=)
 (s>=) (putd)" k))
    ; (a group: < 256 chars, setcodes copies it into line)
    (setq k (setcodes "(logand) (logior) (logxor) (nth) (intern) (symbol-name) (gc)
 (cdar) (nthcdr) (strlen)" k))
    ; the c*r of 3 and 4 letters (cxr): a = 0, d = 1, the first letter
    ; the high bit
    (setq k (setcodes "(caaar) (caadr) (cadar) (caddr) (cdaar) (cdadr) (cddar) (cdddr)" k))
    (setcodes "(caaaar) (caaadr) (caadar) (caaddr) (cadaar) (cadadr) (caddar) (cadddr)
 (cdaaar) (cdaadr) (cdadar) (cdaddr) (cddaar) (cddadr) (cdddar) (cddddr)" k)))

; (cxr k n x): x's c*r of n letters, k's bits the letters (1: d), its
; last letter the low bit (applied first)
(defun cxr (k n x)
  (dotimes (i n)
    (setq x (if (zerop (logand k 1)) (car x) (cdr x)))
    (setq k (/ k 2)))
  x)

; a type in a binding, (:char* n v): a symbol whose name starts with :
(defun typep (x)
  (and (symbolp x) (let ((:char* n (symbol-name x))) (= (aref n 0) 58))))

; print x: a string read (strs) as its chars
(defun pr (x)
  (if (and (numberp x) (member x strs)) (putz x) (prin1 x)))

; putz x: a symbol its name, a string read (strs) its address, a char
; array (its index, below memtop) its chars in mem, else an address
(defun pz (x)
  (cond ((symbolp x) (putz (symbol-name x)))
        ((and (numberp x) (not (member x strs)) (< x memtop)) (mputz x))
        ((numberp x) (putz x))
        (t (prin1 x))))

; >> << by a count y (SAFE: l.bnf shifts by a constant only)
(defun shr (x n) (dotimes (i n) (setq x (/ x 2))) x)
(defun shl (x n) (dotimes (i n) (setq x (* x 2))) x)

; the primitive j (codes, - 30100) on x y
(defun prim (j x y)
  (cond ((zerop j) (car x))
        ((zerop (decf j)) (cdr x))
        ((zerop (decf j)) (mref x y))
        ((zerop (decf j)) (cons x y))
        ((zerop (decf j)) (atom x))
        ((zerop (decf j)) (eq x y))
        ((zerop (decf j)) (null x))
        ((zerop (decf j)) (+ x y))
        ((zerop (decf j)) (- x y))
        ((zerop (decf j)) (* x y))
        ((zerop (decf j)) (/ x y))
        ((zerop (decf j)) (mod x y))
        ((zerop (decf j)) (< x y))
        ((zerop (decf j)) (> x y))
        ((zerop (decf j)) (<= x y))
        ((zerop (decf j)) (>= x y))
        ((zerop (decf j)) (= x y))
        ((zerop (decf j)) (/= x y))
        ((zerop (decf j)) (numberp x))
        ((zerop (decf j)) (symbolp x))
        ((zerop (decf j)) (consp x))
        ((zerop (decf j)) (shr x y))
        ((zerop (decf j)) (shl x y))
        ((zerop (decf j)) (pr x) (nl) x)                ; print
        ((zerop (decf j)) (pr x) x)                     ; princ prin1
        ((zerop (decf j)) (nl) nil)                     ; terpri nl
        ((zerop (decf j)) (putchar x) x)
        ((zerop (decf j)) (pz x) x)                     ; putz
        ((zerop (decf j)) (pz x) (nl) x)                ; puts
        ((zerop (decf j)) (putn x) x)
        ((zerop (decf j)) (putnl x) x)
        ((zerop (decf j)) (1+ x))
        ((zerop (decf j)) (1- x))
        ((zerop (decf j)) (zerop x))
        ((zerop (decf j)) (cadr x))
        ((zerop (decf j)) (cddr x))
        ((zerop (decf j)) (caar x))
        ((zerop (decf j)) (rplaca x y))
        ((zerop (decf j)) (rplacd x y))
        ((zerop (decf j)) (length x))
        ((zerop (decf j)) (assoc x y))
        ((zerop (decf j)) (member x y))
        ((zerop (decf j)) (equal x y))
        ((zerop (decf j)) (getchar))
        ((zerop (decf j)) (exit x))
        ((zerop (decf j)) (s< x y))
        ((zerop (decf j)) (s> x y))
        ((zerop (decf j)) (s<= x y))
        ((zerop (decf j)) (s>= x y))
        ((zerop (decf j)) (putd x) x)
        ((zerop (decf j)) (logand x y))
        ((zerop (decf j)) (logior x y))
        ((zerop (decf j)) (logxor x y))
        ((zerop (decf j)) (nth x y))
        ((zerop (decf j)) (if x (intern x) nil))        ; nil: rdstr's 64+
        ((zerop (decf j)) (setq y (symbol-name x))      ; prints as chars
         (unless (member y strs) (setq strs (cons y strs)))
         y)
        ((zerop (decf j)) (gc x))                       ; 0 minor, else major
        ((zerop (decf j)) (cdar x))
        ((zerop (decf j)) (nthcdr x y))
        ((zerop (decf j))                               ; strlen: a :char
         (setq y 0)                                     ; array's, to its 0
         (while (/= (aref mem (+ x y)) 0) (incf y))
         y)
        ((< (decf j) 8) (cxr j 3 x))                    ; caaar .. cdddr
        ((< (setq j (- j 8)) 16) (cxr j 4 x))           ; caaaar .. cddddr
        (t nil)))

; x := v, x a variable (in a, else its global) or a place (aref ..)
; (car ..) (cdr ..): f its head's value (codes), y c its args' values
(defun store (x f y c v a)
  (cond ((symbolp x)
         (setq c (assoc x a))
         (if c (setf (cdr c) v) (setf (car x) v)))
        ((= f 30102) (mset y c v))
        ((= f 30100) (setf (car y) v))
        ((= f 30101) (setf (cdr y) v)))
  v)

; eval[e;a], apply in it. A tail (if's branch, a body's last form, a
; closure's body): (ev ..) last, our T: a goto, no frame
(defun ev (e a)
  (let ((f nil) (j 0) (x nil) (y nil) (l nil) (c nil) (v nil))
    (cond

      ; atom[e]: a number (nil, a string too), t, a variable: a, then its
      ; global
      ((numberp e) e)
      ((eq e t) t)
      ((symbolp e)
       (setq c (assoc e a))
       (if c (cdr c) (car e)))

      ; a primitive: its args in x y, the rest folded
      ((progn (setq f (ev (car e) a))
              (setq j (if (numberp f) (- f 30100) 1000))
              (and (>= f 30100) (< j 100)))
       (setq l (cdr e))
       (when l (setq x (ev (car l) a)) (setq l (cdr l)))
       (when l (setq y (ev (car l) a)) (setq l (cdr l)))
       ; (- x): 0 - x (one arg)
       (when (and (= j 8) (null (cdr (cdr e)))) (setq y x) (setq x 0))
       (setq v (prim j x y))
       (while l
         (setq y (ev (car l) a))
         (setq v (prim j v y))
         (setq l (cdr l)))
       v)

      ; a compiled function (./mclisp FOO.l: binds, 30200 + i): its
      ; args, callc (TMP/mclisp-bind.l)
      ((and (numberp f) (>= f 30200))
       (setq x (cons 0 0))
       (setq y x)
       (dolist (z (cdr e))
         (setq v (ev z a))
         (setf (cdr y) (cons v nil))
         (setq y (cdr y)))
       (setq l (cdr x))
       (callc (- f 30200) (car l) (cadr l) (caddr l) (cadddr l)))

      ; apply a closure: its params bound to the args onto its a, its
      ; body (a tail)
      ((and (consp f) (eq (car f) 'closure))
       (setq x (cadddr f))
       (setq l (cdr e))
       (dolist (p (cadr f))
         (setq y (ev (car l) a))
         (setq x (cons (cons p y) x))
         (setq l (cdr l)))
       (setq l (caddr f))
       (while (cdr l)
         (ev (car l) x)
         (setq l (cdr l)))
       (ev (car l) x))

      ; not a special form
      ((not (and (numberp f) (>= f 30000) (< f 30100)))
       (putz "not a function: ")
       (prin1 (car e))
       (nl)
       nil)

      ; the special forms (codes): j counts down to its code
      ((zerop (setq j (- f 30000))) (cadr e))                   ; quote
      ((zerop (decf j))                                         ; if
       (ev (if (ev (cadr e) a) (caddr e) (cadddr e)) a))
      ((zerop (decf j)) (list 'closure (cadr e) (cddr e) a))    ; lambda
      ((zerop (decf j))                                         ; defun
       (setf (car (cadr e)) (list 'closure (caddr e) (cdddr e) a))
       (cadr e))
      ((zerop (decf j))                                         ; define ..
       (setf (car (cadr e)) (ev (caddr e) a))
       (cadr e))

      ; (defarray [:char] name n): n bytes of mem (:char), else n words
      ; (2 bytes each, its value + 16384: mref), 0. n a list, '(2 3 5):
      ; its length, its values
      ((zerop (decf j))
       (setq l (cdr e))
       (setq c (cddr l))
       (when c (setq l (cdr l)))
       (setq x (ev (cadr l) a))
       (when (consp x) (setq v x) (setq x (length v)))
       (unless c (setq x (+ x x)))
       (if (> (+ memtop x) 8400)
           (progn (putz "no room: ") nil)
           (progn
             (setf (car (car l)) (if c memtop (+ memtop 16384)))
             (dotimes (i x) (setf (aref mem (+ memtop i)) 0))
             (setq memtop (+ memtop x))
             (setq x 0)
             (dolist (z v) (mset (car (car l)) x z) (incf x))
             (car l))))

      ; evcon: the first clause whose test is true, its body (a tail)
      ((zerop (decf j))
       (setq c (cdr e))
       (while (and c (not (setq x (ev (caar c) a))))
         (setq c (cdr c)))
       (setq l (cdar c))
       (if l
           (progn
             (while (cdr l)
               (ev (car l) a)
               (setq l (cdr l)))
             (ev (car l) a))
           x))

      ; progn, let let* (the bindings onto a), when unless: a body.
      ; let's values in the a around it (x), let*'s each in the a so far
      ; (f: which one, one code for both)
      ((or (zerop (decf j))
           (and (zerop (decf j))
                (progn
                  (setq x a)
                  (setq f (eq (car e) 'let))
                  (dolist (p (cadr e))
                    (when (and (consp p) (typep (car p))) (setq p (cdr p)))
                    (setq y (if (consp p) (ev (cadr p) (if f x a)) nil))
                    (setq a (cons (cons (if (consp p) (car p) p) y) a)))
                  (setq v t)))
           (and (= j 7) (ev (cadr e) a))
           (and (= j 8) (not (ev (cadr e) a))))
       (setq l (if (and (zerop j) (not v)) (cdr e) (cddr e)))
       (while (cdr l)
         (ev (car l) a)
         (setq l (cdr l)))
       (ev (car l) a))
      ((or (= j 7) (= j 8)) nil)

      ; setq setf, incf decf (j 1 2): store. More pairs: the rest, a
      ; tail
      ((< (decf j) 3)
       (setq x (cadr e))
       (setq v (ev (if (zerop j) (caddr e) x) a))
       (unless (zerop j)
         (setq y (if (cddr e) (ev (caddr e) a) 1))
         (setq v (if (= j 1) (+ v y) (- v y))))
       (when (consp x)
         (setq f (ev (car x) a))
         (setq y (ev (cadr x) a))
         (setq c (ev (caddr x) a)))
       (store x f y c v a)
       (if (and (zerop j) (cdddr e))
           (ev (cons (car e) (cdddr e)) a)
           v))

      ((zerop (setq j (- j 3)))                                 ; while
       (while (ev (cadr e) a)
         (dolist (z (cddr e)) (ev z a)))
       nil)

      ; dotimes dolist: its variable's cell onto a, set each time
      ((zerop (decf j))
       (setq c (cons (car (cadr e)) 0))
       (setq x (cons c a))
       (dotimes (i (ev (cadr (cadr e)) a))
         (setf (cdr c) i)
         (dolist (z (cddr e)) (ev z x)))
       nil)
      ((zerop (decf j))
       (setq c (cons (car (cadr e)) 0))
       (setq x (cons c a))
       (setq l (ev (cadr (cadr e)) a))
       (while l
         (setf (cdr c) (car l))
         (dolist (z (cddr e)) (ev z x))
         (setq l (cdr l)))
       nil)

      ; and or (j 3 4): the first false / true, else the last
      ((< j 5)
       (setq v (= j 3))
       (setq l (cdr e))
       (while l
         (setq v (ev (car l) a))
         (setq l (if (eq (not v) (= j 3)) nil (cdr l))))
       v)

      ; evlis: consed on at the tail
      ((= j 5)
       (setq x (cons 0 0))
       (setq y x)
       (dolist (z (cdr e))
         (setq v (ev z a))
         (setf (cdr y) (cons v nil))
         (setq y (cdr y)))
       (cdr x))

      ; (push v place): (setq place (cons v place)), a tail. The last
      ; two by name: j is not 0 here (when unless take no decf)
      ((eq (car e) 'push)
       (ev (list 'setq (caddr e) (list 'cons (cadr e) (caddr e))) a))

      ; (pop place): its car, place set to its cdr
      ((eq (car e) 'pop)
       (setq v (ev (cadr e) a))
       (ev (list 'setq (cadr e) (list 'quote (cdr v))) a)
       (car v))

      ; (funcall f x ..): as (f x ..), f's value applied (a tail).
      ; (function f), #'f: f's value (a function is a value)
      ((eq (car e) 'funcall) (ev (cdr e) a))
      ((eq (car e) 'function) (ev (cadr e) a))

      ; (labels ((f params body ..) ..) body ..): each f's cell onto a,
      ; its closure made in that a (it sees itself, the others), then
      ; the body (a tail). flet: made in the a around it (not itself)
      ((or (eq (car e) 'labels) (eq (car e) 'flet))
       (setq x a)
       (dolist (d (cadr e)) (setq x (cons (cons (car d) nil) x)))
       (setq f (if (eq (car e) 'flet) a x))
       (dolist (d (cadr e))
         (setf (cdr (assoc (car d) x)) (list 'closure (cadr d) (cddr d) f)))
       (setq l (cddr e))
       (while (cdr l)
         (ev (car l) x)
         (setq l (cdr l)))
       (ev (car l) x))

      ; all the symbols (the oblist, a chain): a list of it
      (t
       (setq x (oblist))
       (while x
         (setq v (cons x v))
         (setq x (cdr x)))
       v))))

; read a line, eval each form in it, print its value. *echo* nil: no
; prompt, no values (a program's output only: ptest's mclisp)
(defvar echo 0)
(defun main ()
  (let ((v nil))
    (codes)
    (binds)
    (setq echo (intern "*echo*"))
    (setf (car echo) t)
    (putz "> ")
    (while (more)
      (skipws)
      (while (/= (peekc) 0)
        (setq v (ev (rd) nil))
        (when (car echo) (pr v) (nl))
        (skipws))
      (when (car echo) (putz "> ")))
    (when (car echo) (nl))))
