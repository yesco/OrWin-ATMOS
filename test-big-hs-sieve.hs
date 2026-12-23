-- test-big-hs-sieve.hs - test-hs-sieve.hs (the lazy one-liner) at the
-- byte-sieve's size: 2 .. 16383, 10 rounds, its output (primes:
-- 1899). A test-big-*: native only (arm, GHC). At the end a chain of
-- 1899 filters (closures); 1.83 M `mod` tests a round.
--
-- KNOWN LIMITATION (hs.bnf, to do): as test-hs-sieve.hs. Strict, what
-- compiles today: test-big-hs-sieve-strict.hs

sieve :: [Int] -> [Int]
sieve [] = []
sieve (p:xs) = p : sieve [x | x <- xs, x `mod` p /= 0]

oddPrimes :: Int -> Int
oddPrimes n = length (sieve [2 .. n]) - 1

-- k rounds, the last one's count. The n < 0 guard reads each round's
-- count: GHC is lazy, without it only the last round would run
rounds :: Int -> Int -> Int
rounds k n
  | n < 0     = 0
  | k == 0    = n
  | otherwise = rounds (k - 1) (oddPrimes 16383)

main :: IO ()
main = do
  putStrLn "10 iterations"
  putStr "primes: "
  print (rounds 10 0)
