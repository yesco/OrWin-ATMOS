-- test-big-byte-sieve.hs - test-byte-sieve-prime.hs, 10000 rounds
-- (native only)
--
-- A test-big-*: long enough to time: ptest runs it on the native
-- backends only. The same sieve as test-big-byte-sieve.c .l, to
-- compare GHC with clang, sbcl and our arm JIT on one program.
-- The array allocated once, foldM's accumulator the count (no
-- STRef)
import Control.Monad (foldM, forM_)
import Control.Monad.ST (ST, runST)
import Data.Array.ST (STUArray, newArray, readArray, writeArray)

size :: Int
size = 8190

-- cross out i's prime's odd multiples, count it
step :: STUArray s Int Bool -> Int -> Int -> Int -> ST s Int
step flags n c i = do
  f <- readArray flags i
  if f
    then do
      let p = i + i + 3
      forM_ [i + p, i + p + p .. n] $ \k ->
        writeArray flags k False
      return (c + 1)
    else return c

-- one round on the flags: all True, the primes counted
sieve :: STUArray s Int Bool -> Int -> ST s Int
sieve flags n = do
  forM_ [0 .. n] $ \i -> writeArray flags i True
  foldM (step flags n) 0 [0 .. n]

-- k rounds on the flags, the last one's count
rounds :: STUArray s Int Bool -> Int -> Int -> ST s Int
rounds flags k c
  | k == 0    = return c
  | otherwise = do
      r <- sieve flags size
      rounds flags (k - 1) r

-- the flags once, then the rounds
primes :: Int -> Int
primes k = runST $ do
  flags <- newArray (0, size) True
  rounds flags k 0

main :: IO ()
main = do
  putStr "primes: "
  print (primes 10000)
