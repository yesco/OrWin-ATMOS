-- test-hs-list.hs - hs.bnf's lists: [] : [a, b], case on [] and
-- (x:xs) (either order, _), recursion over a list (R), with an
-- accumulator (a tail call: T), a list built and walked. At most 50
-- deep: the 6502 JIT hangs past 62 (test-lisp-recurse-deep.l)
import Control.Monad (forM_)

putn :: Int -> IO ()
putn x = putStr (show x ++ " ")

-- the elements, a space after each, then a newline
putList :: [Int] -> IO ()
putList xs = case xs of
  [] -> putStrLn ""
  (y:ys) -> do
    putn y
    putList ys

sumL :: [Int] -> Int
sumL xs = case xs of
  [] -> 0
  (y:ys) -> y + sumL ys

len :: [Int] -> Int -> Int
len xs n = case xs of
  (_:ys) -> len ys (n + 1)
  [] -> n

rev :: [Int] -> [Int] -> [Int]
rev xs acc = case xs of
  [] -> acc
  (y:ys) -> rev ys (y : acc)

upto :: Int -> Int -> [Int]
upto a b = if a > b then [] else a : upto (a + 1) b

dbl :: [Int] -> [Int]
dbl xs = case xs of
  [] -> []
  (y:ys) -> y * 2 : dbl ys

evens :: [Int] -> [Int]
evens xs = case xs of
  [] -> []
  (y:ys)
    | y `rem` 2 == 0 -> y : evens ys
    | otherwise      -> evens ys

main :: IO ()
main = do
  putStr "literal:\t1 2 3\n\t\t"
  putList [1, 2, 3]
  putStr "cons:\t\t0 1 2 3\n\t\t"
  putList (0 : [1, 2, 3])
  putStr "sum len:\t6 3 0 0\n\t\t"
  putn (sumL [1, 2, 3])
  putn (len [7, 8, 9] 0)
  putn (sumL [])
  print (len [] 0)
  putStr "upto:\t\t1 2 3 4 5\n\t\t"
  putList (upto 1 5)
  putStr "rev:\t\t5 4 3 2 1\n\t\t"
  putList (rev (upto 1 5) [])
  putStr "dbl:\t\t2 4 6\n\t\t"
  putList (dbl [1, 2, 3])
  putStr "evens:\t\t2 4 6 8 10\n\t\t"
  putList (evens (upto 1 10))
  putStr "sum 1..50:\t1275\n\t\t"
  print (sumL (upto 1 50))
