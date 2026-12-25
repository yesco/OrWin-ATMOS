-- test-big-hs-sieve-strict-limitedrecur.hs - the reversing,
-- tail call only drops (test-hs-sieve-strict-limitedrecur.hs) at the
-- byte-sieve's size: the odd numbers 3 .. 16383, 10 rounds, its
-- output (primes: 1899). A test-big-*: native only (arm, GHC): the
-- list is 54.6 KB live at most (16 bit IVM: 64 KB in all), 1.83 M
-- `rem` tests and 3.6 M conses a round.

odds :: Int -> Int -> [Int] -> [Int]
odds a b acc = if b < a then acc else odds a (b - 2) (b : acc)

drops :: Int -> [Int] -> [Int] -> [Int]
drops p xs acc = case xs of
  [] -> acc
  (x:ys) -> if x `rem` p == 0 then drops p ys acc else drops p ys (x : acc)

rev :: [Int] -> [Int] -> [Int]
rev xs acc = case xs of
  [] -> acc
  (y:ys) -> rev ys (y : acc)

sieve :: [Int] -> Int -> Int
sieve xs n = case xs of
  [] -> n
  (p:ys) -> sieve (rev (drops p ys []) []) (n + 1)

-- k rounds, the last one's count. The n < 0 guard reads each round's
-- count: GHC is lazy, without it only the last round would run
rounds :: Int -> Int -> Int
rounds k n
  | n < 0     = 0
  | k == 0    = n
  | otherwise = rounds (k - 1) (sieve (odds 3 16383 []) 0)

main :: IO ()
main = do
  putStrLn "10 iterations"
  putStr "primes: "
  print (rounds 10 0)
