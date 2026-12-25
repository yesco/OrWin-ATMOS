-- test-byte-sieve-prime-inlined.hs - test-byte-sieve-prime.hs
-- with step inlined by hand into foldM's lambda: what inlining a
-- function called from one place would give (2026-12-25: zsim
-- -14%, arm-Or -12%). A reference for a future inliner, the same
-- output as its original.
--
-- The lambda on one line: hs-pre.awk's foldM rewrite (the bounds
-- first) reads one line
import Control.Monad (foldM, forM_)
import Control.Monad.ST (ST, runST)
import Data.Array.ST (STUArray, newArray, readArray, writeArray)

size :: Int
size = 8190

-- one round on the flags: all True, the primes counted (step's
-- body inline: cross out i's prime's odd multiples, count it)
sieve :: STUArray s Int Bool -> Int -> ST s Int
sieve flags n = do
  forM_ [0 .. n] $ \i -> writeArray flags i True
  foldM (\c i -> do { f <- readArray flags i ; if f then do { let { p = i + i + 3 } ; forM_ [i + p, i + p + p .. n] $ \k -> writeArray flags k False ; return (c + 1) } else return c }) 0 [0 .. n]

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
  putStrLn "10 iterations"
  putStr "primes: "
  print (primes 10)
