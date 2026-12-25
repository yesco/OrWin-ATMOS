-- test-hs-ops.hs - hs.bnf's operators: Haskell's precedence (* over
-- +, : looser, compares, && over ||), negative numbers, quot rem,
-- let .. in, if. Each line: the expected values, then ours
import Control.Monad (forM_)
import MeteoriC (putd)

-- a number, signed (some are negative: show is unsigned on the 6502)
-- and a space
putn :: Int -> IO ()
putn x = do
  putd x
  putStr " "

b2i :: Bool -> Int
b2i c = if c then 1 else 0

main :: IO ()
main = do
  putStr "prec:\t\t7 9 14 -5 20 2\n\t\t"
  let a = 1
      b = 2
      c = 3
  putn (a + b * c)
  putn ((a + b) * c)
  putn (b * c + a * 8)
  putn (a - b * c)
  putn (a * 2 + b * c * 3)
  print (10 - 5 - 3)

  putStr "quot rem:\t3 1 -3 -1 2\n\t\t"
  putn (10 `quot` 3)
  putn (10 `rem` 3)
  putn ((0 - 10) `quot` 3)
  putn ((0 - 10) `rem` 3)
  print (17 `rem` 5)

  putStr "compare:\t1 0 1 1 0 1\n\t\t"
  putn (b2i (a < b))
  putn (b2i (a > b))
  putn (b2i (a + 1 == b))
  putn (b2i (c /= b))
  putn (b2i (c <= b))
  print (b2i (b * 2 >= c + 1))

  putStr "logic:\t\t1 0 1 1\n\t\t"
  putn (b2i (a < b && b < c))
  putn (b2i (a > b || c < b))
  putn (b2i (a > b || b < c && c > a))
  print (b2i (a == 1 && (b == 9 || c == 3)))

  putStr "let if:\t\t12 -1 5\n\t\t"
  putn (let x = a + 1 in x * 6)
  putn (if c > b then 0 - 1 else 1)
  print (let y = c * 2 in let z = y - 1 in z)
