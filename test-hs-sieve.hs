-- test-hs-sieve.hs - the classical Haskell sieve, as it is written:
--
--   sieve (p:xs) = p : sieve [x | x <- xs, x `mod` p /= 0]
--
-- Lazy: each prime found adds a filter on the stream after it, a
-- closure (p and the list it filters). At the end a chain of them,
-- one a prime (53 here, 1899 at the byte-sieve's size); each number
-- flows through it and is dropped or counted, so the live memory is
-- the chain, not the list. Trial division, not the byte-sieve's
-- crossing out (Melissa O'Neill, "The Genuine Sieve of
-- Eratosthenes"): the same count, 1,511 tests here.
--
-- KNOWN LIMITATION (hs.bnf, to do): needs a list comprehension (or
-- filter and a lambda), several equations, [a .. b], length. The
-- strict first order one that compiles today: test-hs-sieve-strict.hs

sieve :: [Int] -> [Int]
sieve [] = []
sieve (p:xs) = p : sieve [x | x <- xs, x `mod` p /= 0]

-- the odd primes to n (2 not counted, as the byte-sieve's)
oddPrimes :: Int -> Int
oddPrimes n = length (sieve [2 .. n]) - 1

main :: IO ()
main = do
  putStr "odd primes to 255:\t53\n\t\t"
  print (oddPrimes 255)
