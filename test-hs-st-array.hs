-- test-hs-st-array.hs - hs.bnf's STUArray (NEXT-STUArray): newArray
-- (0, n) True / False, readArray, writeArray, the stride forM_
-- [a, b .. c], foldM (a partial application, a lambda) in runST.
-- Each line: the expected values, then ours
import Control.Monad (foldM, forM_)
import Control.Monad.ST (ST, runST)
import Data.Array.ST (STUArray, newArray, readArray, writeArray)

putn :: Int -> IO ()
putn x = putStr (show x ++ " ")

-- c + 1 if a[i] is True
countT :: STUArray s Int Bool -> Int -> Int -> ST s Int
countT a c i = do
  f <- readArray a i
  if f then return (c + 1) else return c

-- 0 .. n all True, the odd ones crossed out: the evens counted
evens :: Int -> Int
evens n = runST $ do
  a <- newArray (0, n) True
  forM_ [1, 3 .. n] $ \k -> writeArray a k False
  foldM (countT a) 0 [0 .. n]

-- 0 .. n all False, every third set from 2: those counted
thirds :: Int -> Int
thirds n = runST $ do
  a <- newArray (0, n) False
  forM_ [2, 5 .. n] $ \k -> writeArray a k True
  foldM (countT a) 0 [0 .. n]

-- a[i] as 1 / 0
bit :: STUArray s Int Bool -> Int -> ST s Int
bit a i = do
  f <- readArray a i
  return (if f then 1 else 0)

-- a[i] written False, read back with a[i + 1]: 0 1
readBack :: Int -> Int
readBack i = runST $ do
  a <- newArray (0, 9) True
  writeArray a i False
  x <- bit a i
  y <- bit a (i + 1)
  return (x * 10 + y)

-- 1 + 2 + .. + n with a lambda
sumTo :: Int -> Int
sumTo n = runST $ foldM (\c i -> return (c + i)) 0 [1 .. n]

main :: IO ()
main = do
  putStr "evens:\t\t6 51 501\n\t\t"
  putn (evens 10)
  putn (evens 100)
  print (evens 1000)
  putStr "thirds:\t\t3 33 333\n\t\t"
  putn (thirds 10)
  putn (thirds 100)
  print (thirds 1000)
  putStr "read back:\t1 1\n\t\t"
  putn (readBack 0)
  print (readBack 5)
  putStr "sum:\t\t55 5050\n\t\t"
  putn (sumTo 10)
  print (sumTo 100)
