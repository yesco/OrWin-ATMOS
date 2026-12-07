;;; cl-prelude.lisp - our Lisp (l.bnf) on a Common Lisp (ptest: sbcl ecl)
;;;
;;; ptest writes NAME.cl.lisp: this file, then the test (its 'c' chars as
;;; their codes, its defun names shadowed). Read case-sensitive (:invert,
;;; N isn't n), in package ML (the prelude: ML-SYS). What differs from CL:
;;;
;;; - 0 is false: if when unless cond and or while not null (and nil
;;;   prints as 0, t as 1)
;;; - (f x) with f a variable calls it (as funcall): defun walks its body
;;; - / is integer, << >>, strlen putchar getchar exit, defarray
;;; - :char :word on a param or let binding: declared (ub8, ub16)
;;;   :char* :word*: none. defarray: its type declaimed, a global (SBCL)
;;;
;;; Numbers are CL's (not 16 bit: (- 0 8) prints -8, not 65528).

(defpackage :ml-sys
  (:use :cl)
  (:shadow #:if #:when #:unless #:cond #:and #:or #:not #:null #:zerop
           #:eq #:/ #:print #:prin1 #:princ #:defun)
  (:export #:if #:when #:unless #:cond #:and #:or #:not #:null #:zerop
           #:eq #:/ #:print #:prin1 #:princ #:defun
           #:while #:<< #:>> #:defarray #:putchar #:getchar #:strlen #:exit))
(in-package :ml-sys)

(declaim (optimize (speed 3) (safety 0) (debug 0)))

;; true: not nil, not 0. A comparison's t / nil as is
(defmacro tru (x)
  (cl:if (cl:and (consp x) (member (car x) '(< > <= >= = /= null not)))
         x
         (let ((v (gensym)))
           `(let ((,v ,x)) (cl:and ,v (cl:not (eql ,v 0)))))))

(defmacro if (c a &optional (b 0)) `(cl:if (tru ,c) ,a ,b))
(defmacro when (c &body b) `(cl:if (tru ,c) (progn ,@b) 0))
(defmacro unless (c &body b) `(cl:if (tru ,c) 0 (progn ,@b)))
(defmacro while (c &body b) `(loop (cl:unless (tru ,c) (return 0)) ,@b))
(defmacro cond (&rest cs)
  `(cl:cond ,@(mapcar (lambda (c) `((tru ,(car c)) ,@(cdr c))) cs)
            (t 0)))
(defmacro and (&rest xs)
  (cl:cond ((cl:null xs) 1)
           ((cl:null (cdr xs)) (car xs))
           (t (let ((v (gensym)))
                `(let ((,v ,(car xs))) (cl:if (tru ,v) (and ,@(cdr xs)) ,v))))))
(defmacro or (&rest xs)
  (cl:cond ((cl:null xs) 0)
           ((cl:null (cdr xs)) (car xs))
           (t (let ((v (gensym)))
                `(let ((,v ,(car xs))) (cl:if (tru ,v) ,v (or ,@(cdr xs))))))))
(defmacro not (x) `(cl:not (tru ,x)))
(defmacro null (x) `(cl:not (tru ,x)))
(defmacro zerop (x) `(cl:not (tru ,x)))
(defmacro eq (a b) `(eql ,a ,b))
(defmacro << (a b) `(ash ,a ,b))
(defmacro >> (a b) `(ash ,a (- ,b)))
(defmacro / (a &rest bs)
  (cl:if (cl:null bs) a `(/ (truncate ,a ,(car bs)) ,@(cdr bs))))

;; (defarray a N) (defarray :char buf N) (defarray v '(1 2 3)): its
;; type declaimed (an aref on it inline, not a generic call), on SBCL a
;; defglobal (not special: no thread-local lookup on each use)
(defmacro defarray (&rest xs)
  (let* ((ch (cl:eq (car xs) :char))
         (xs (cl:if (keywordp (car xs)) (cdr xs) xs))
         (name (car xs)) (n (cadr xs))
         (ty (cl:if ch '(unsigned-byte 8) t)))
    `(progn
      (declaim (type (simple-array ,ty (*)) ,name))
      (#+sbcl sb-ext:defglobal #-sbcl defparameter ,name
       ,(cl:if (cl:and (consp n) (cl:eq (car n) 'quote))
               `(make-array ,(length (cadr n)) :element-type ',ty
                            :initial-contents ',(cadr n))
               `(make-array ,n :element-type ',ty :initial-element 0))))))

;; output: nil 0, t 1, a string, a :char array up to its 0
(cl:defun out (x)
  (cl:cond ((cl:null x) (write-string "0"))
           ((cl:eq x t) (write-string "1"))
           ((stringp x) (write-string x))
           ((typep x '(array (unsigned-byte 8)))
            (loop for c across x until (eql c 0) do (write-char (code-char c))))
           (t (cl:princ x)))
  x)
(cl:defun prin1 (x) (out x))
(cl:defun princ (x) (out x))
(cl:defun print (x) (out x) (terpri) x)
(cl:defun putchar (c) (write-char (code-char c)) c)
(cl:defun getchar () (let ((c (read-char *standard-input* nil))) (cl:if c (char-code c) 65535)))
(cl:defun strlen (a) (cl:or (position 0 a) (length a)))
(cl:defun exit (&optional (n 0))
  (finish-output)
  #+sbcl (sb-ext:exit :code n :abort t) #-sbcl (ext:quit n))

;; defun: (v args) with v a variable is a funcall. A :word :char on a
;; param or a let binding: declared (our words are unsigned 16 bit;
;; :char* :word*: none)
(eval-when (:compile-toplevel :load-toplevel :execute)
(cl:defun cl-type (k)
  (cl:cond ((cl:eq k :word) '(unsigned-byte 16))
           ((cl:eq k :char) '(unsigned-byte 8))))
(cl:defun typed (xs)
  "(:word a b :char c) -> (a b c) ((declare (type (unsigned-byte 16) a) ...))"
  (let ((names '()) (decls '()) (ty nil))
    (dolist (x xs)
      (cl:if (keywordp x)
             (setq ty (cl-type x))
             (progn (push x names)
                    (cl:when ty (push `(type ,ty ,x) decls))
                    (setq ty nil))))
    (values (reverse names)
            (cl:when decls `((declare ,@(reverse decls)))))))
(cl:defun walk (x env)
  (cl:cond ((atom x) x)
           ((member (car x) '(quote function)) x)
           ((member (car x) '(let let*))
            (let ((env2 env) (decls '()))
              `(,(car x)
                ,(mapcar (lambda (b)
                           (let* ((ty (cl:and (consp b) (keywordp (car b))
                                              (cl-type (car b))))
                                  (b (cl:if (cl:and (consp b) (keywordp (car b))) (cdr b) b)))
                             (cl:when ty (push `(type ,ty ,(car b)) decls))
                             (prog1 (cl:if (consp b) (list (car b) (walk (cadr b) (cl:if (cl:eq (car x) 'let*) env2 env))) b)
                               (push (cl:if (consp b) (car b) b) env2))))
                         (cadr x))
                ,@(cl:when decls `((declare ,@decls)))
                ,@(walk-list (cddr x) env2))))
           ((member (car x) '(dotimes dolist))
            `(,(car x) (,(car (cadr x)) ,(walk (cadr (cadr x)) env))
              ,@(walk-list (cddr x) (cons (car (cadr x)) env))))
           ((cl:eq (car x) 'cond)
            `(cond ,@(mapcar (lambda (c) (walk-list c env)) (cdr x))))
           ((cl:and (symbolp (car x)) (member (car x) env))
            `(funcall ,(car x) ,@(walk-list (cdr x) env)))
           (t (walk-list x env))))
(cl:defun walk-list (xs env) (mapcar (lambda (x) (walk x env)) xs)))

(defmacro defun (name params &body body)
  (multiple-value-bind (ps decls) (typed params)
    `(cl:defun ,name ,ps ,@decls ,@(walk-list body ps))))

;; the test's package: CL, with ours over it. Its defun names its own
;; (they may be CL's, as mapcar)
(defpackage :ml
  (:use :cl :ml-sys)
  (:shadowing-import-from :ml-sys #:if #:when #:unless #:cond #:and #:or
                          #:not #:null #:zerop #:eq #:/ #:print #:prin1
                          #:princ #:defun)
  (:shadow
           ;; ptest: the test's defun names
           ))
(in-package :ml)

;; the test, read case-sensitive
(eval-when (:compile-toplevel :load-toplevel :execute)
  (setf (readtable-case *readtable*) :invert))
