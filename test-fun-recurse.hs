-- test-fun-recurse.hs - test-fun-recurse.c in Haskell: real
-- recursion (R), fac and fib (not tail calls). The same output: putn
-- putnl as the C's
import Control.Monad (forM_)

fac :: Int -> Int
fac n = if n <= 1 then 1 else n * fac (n - 1)

fib :: Int -> Int
fib n
  | n <= 1    = n
  | otherwise = fib (n - 1) + fib (n - 2)

putn :: Int -> IO ()
putn x = putStr (show x ++ " ")

main :: IO ()
main = do
  putStr "factorial:\t1 1 2 6 24 120 5040\n\t\t"
  forM_ [0 .. 5] $ \i -> putn (fac i)
  print (fac 7)

  putStr "fib:\t\t0 1 1 2 3 5 8 55 610\n\t\t"
  forM_ [0 .. 6] $ \i -> putn (fib i)
  putn (fib 10)
  print (fib 15)
