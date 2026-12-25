-- MeteoriC.hs - hs.bnf's own builtins, for GHC: a .hs that uses them
-- imports this module (import MeteoriC (slt, putd)), so GHC runs the
-- same file. hs.bnf knows the names (the pre-pass drops the import).
--
-- On the 6502 our < > and print are unsigned (15 bit tagged Ints, as
-- Lisp's); these are signed everywhere. On GHC Int is signed already:
-- they are the plain ones.
module MeteoriC where

-- signed compares: a `slt` b
slt, sle, sgt, sge :: Int -> Int -> Bool
slt = (<)
sle = (<=)
sgt = (>)
sge = (>=)

-- a number, signed
putd :: Int -> IO ()
putd n = putStr (show n)
