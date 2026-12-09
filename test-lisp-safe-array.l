;; test-lisp-safe-array.l - SAFE arrays: a size and an initializer are
;; numbers (n << 1 in SAFE), the array holds n: :char 4 is 4 bytes, not 8,
;; '(1 2 300) holds 300, not 600
;; parse.x -DSAFE

(defarray v '(1 2 300))
(defarray :char c '(7 200))
(defarray :char buf 4)
(defarray w 3)

(defun main ()
  (putn (aref v 0)) (putn (aref v 2))                   ; 1 300
  (putn (aref c 0)) (putn (aref c 1))                   ; 7 200
  (setf (aref buf 3) 9) (setf (aref w 2) 1000)
  (putn (aref buf 3)) (putnl (aref w 2)))               ; 9 1000
