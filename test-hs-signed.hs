-- test-hs-signed.hs - hs.bnf's signed builtins (MeteoriC.hs): `slt`
-- `sle` `sgt` `sge` and putd, signed everywhere (the \ ops). The
-- plain < > and show are unsigned on the 16 bit VMs, signed on arm:
-- not tested here (they differ by backend). Each line: the expected
-- values, then ours
import MeteoriC (slt, sle, sgt, sge, putd)

-- a number, signed, and a space
sp :: Int -> IO ()
sp x = do
  putd x
  putStr " "

b2i :: Bool -> Int
b2i c = if c then 1 else 0

main :: IO ()
main = do
  let m = 0 - 5
      p = 3
      z = 0
  putStr "putd:\t\t-5 -1 3 -8\n\t\t"
  sp m
  sp (0 - 1)
  sp p
  sp (m - p)
  putStrLn ""
  putStr "slt:\t\t1 0 0\n\t\t"
  sp (b2i (m `slt` p))
  sp (b2i (p `slt` m))
  sp (b2i (m `slt` m))
  putStrLn ""
  putStr "sle:\t\t1 1 0\n\t\t"
  sp (b2i (m `sle` p))
  sp (b2i (m `sle` m))
  sp (b2i (p `sle` m))
  putStrLn ""
  putStr "sgt:\t\t1 0 1\n\t\t"
  sp (b2i (p `sgt` m))
  sp (b2i (m `sgt` p))
  sp (b2i (z `sgt` m))
  putStrLn ""
  putStr "sge:\t\t1 1 0\n\t\t"
  sp (b2i (p `sge` m))
  sp (b2i (m `sge` m))
  sp (b2i (m `sge` z))
  putStrLn ""
  putStr "swapped:\t1 0\n\t\t"
  sp (b2i (m `slt` (p + 1)))
  sp (b2i ((0 - 9) `sgt` (m - 1)))
  putStrLn ""
