; read.l - the Lisp reader, on a line: (rd) reads the next form
;
; SAFE (-DSAFE): tagged values, symbols. ./mclisp puts it before repl.l
; (no load yet: cat).
;
; The line is in line (readline), pos the next char. A form:
; - ( ... ): a list, the forms in it (no dotted pairs)
; - 'x: (quote x)
; - digits: a number
; - else: a symbol, its name as written (case sensitive, intern):
;   |a b| any chars to the next |, \x the char x. nil t: nil t
; - ; to the end: a comment
;
; A form is on one line: a list not closed by its end is closed there.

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
