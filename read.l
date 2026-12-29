; read.l - the Lisp reader, on a line: (rd) reads the next form
;
; SAFE (-DSAFE): tagged values, symbols. ./mclisp puts it before repl.l
; (no load yet: cat).
;
; The line is in line (readline), pos the next char. A form:
; - ( ... ): a list, the forms in it (no dotted pairs)
; - 'x: (quote x), #'x: (function x)
; - 'c': the char c, its code (as ours, not CL)
; - digits: a number
; - "text": a string, its address (as a number, no strings yet). \n \t
;   \x: newline tab x. Kept: the name of a symbol (intern), in strs;
;   64 chars or more: nil (a name's most is 63)
; - else: a symbol, its name as written (case sensitive, intern):
;   |a b| any chars to the next |, \x the char x. nil t: nil t
; - ; to the end: a comment
;
; A list not closed at the line's end goes on on the next line (more:
; readline). The end of the input (^D) closes it.

(defarray :char line 256)
(defarray :char tok 128)
(defvar pos 0)
(defvar strs nil)                       ; the strings read

; the next line into line (nil: the end)
(defun more ()
  (setq pos 0)
  (/= (readline line 256) (- 0 1)))

; the char at pos (0: the end)
(defun peekc () (aref line pos))

; skip spaces (and control chars), a ; comment to the end
(defun skipws ()
  (while (and (/= (peekc) 0) (<= (peekc) 32))
    (incf pos))
  (when (= (peekc) 59)                  ; ;
    (while (/= (peekc) 0) (incf pos)))
  0)

; skipws, on to the next lines (in a list)
(defun skipwsl ()
  (skipws)
  (while (and (= (peekc) 0) (more))
    (skipws))
  0)

; ends an atom: the end, a space, ( ) ' " ;
(defun delim (c)
  (or (= c 0) (<= c 32) (= c '(') (= c ')') (= c 39) (= c 34) (= c 59)))

; "text" (pos: its "): the address of its chars, a symbol's name
(defun rdstr ()
  (let ((n 0) (c 0) (s 0))
    (incf pos)
    (while (and (/= (peekc) 0) (/= (peekc) 34))
      (setq c (peekc))
      (incf pos)
      (when (and (= c 92) (/= (peekc) 0))           ; \
        (setq c (peekc))
        (incf pos)
        (cond ((= c 'n') (setq c 10))
              ((= c 't') (setq c 9))))
      (when (< n 127)
        (setf (aref tok n) c)
        (incf n)))
    (when (= (peekc) 34) (incf pos))
    (setf (aref tok n) 0)
    ; kept as a symbol's name: 63 bytes at most. Longer: nil, as intern
    ; of it (no other room: SAFE has no address into an array)
    (setq s (intern tok))
    (when s
      (setq s (symbol-name s))
      (unless (member s strs) (setq strs (cons s strs))))
    s))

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

          ; 'c': its code, 'x: (quote x)
          ((and (= c 39) (/= (aref line (+ pos 1)) 0)
                (= (aref line (+ pos 2)) 39))
           (setq pos (+ pos 3))
           (aref line (- pos 2)))
          ((= c 39)
           (incf pos)
           (list 'quote (rd)))
          ((and (= c 35) (= (aref line (+ pos 1)) 39))    ; #'x
           (setq pos (+ pos 2))
           (list 'function (rd)))

          ((= c 34) (rdstr))

          ; a list: its forms, consed on at the tail
          ((= c '(')
           (incf pos)
           (let ((head (cons 0 0)) (tl 0))
             (setq tl head)
             (skipwsl)
             (while (and (/= (peekc) ')') (/= (peekc) 0))
               (setf (cdr tl) (cons (rd) 0))
               (setq tl (cdr tl))
               (skipwsl))
             (when (= (peekc) ')') (incf pos))
             (cdr head)))

          ; a stray ): skipped, nil
          ((= c ')')
           (incf pos)
           nil)

          (t (rdatom)))))
