-- test-hs-sieve-strict.hs - the classical Haskell sieve (each prime
-- drops its multiples from the rest of the list: trial division by
-- filtering, Turner's), written strict and first order: what hs.bnf
-- compiles today. drops is filter: x : drops p ys, a recursion level
-- an element kept (to 127 here): the 6502 JIT hangs past 62 (its
-- hardware stack, test-lisp-recurse-deep.l), the VMs and arm run
-- it. The 6502's: test-hs-sieve-strict-limitedrecur.hs (tail calls
-- only, the list reversed).
--
-- Not the byte-sieve's algorithm: it tests each number by `rem`
-- against every prime below its smallest factor (1,511 tests here,
-- 1.83 M at the byte-sieve's 16383), where the byte-sieve crosses
-- out. The same count. Small, to 255: the 6502's memory and time
-- (the whole list live, 840 B at most; 1,511 tests, about 10 M
-- zsim cycles, as the byte-sieve's 11.6 M). The byte-sieve's size:
-- test-big-hs-sieve-strict.hs (arm), the lazy one-liner:
-- test-hs-sieve.hs.

-- the odd numbers a, a + 2 .. b (built from the top)
odds :: Int -> Int -> [Int] -> [Int]
odds a b acc = if b < a then acc else odds a (b - 2) (b : acc)

-- xs without p's multiples (non-tail: a level an element kept)
drops :: Int -> [Int] -> [Int]
drops p xs = case xs of
  [] -> []
  (x:ys) -> if x `rem` p == 0 then drops p ys else x : drops p ys

-- the head is a prime: counted, its multiples dropped from the rest
sieve :: [Int] -> Int -> Int
sieve xs n = case xs of
  [] -> n
  (p:ys) -> sieve (drops p ys) (n + 1)

main :: IO ()
main = do
  putStr "odd primes to 255:\t53\n\t\t"
  print (sieve (odds 3 255 []) 0)
