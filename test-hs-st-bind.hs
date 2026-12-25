-- test-hs-st-bind.hs - hs.bnf's x <- e in a do (NEXT-STUArray
-- step 1): the name in the block's scope from there on, as a let.
-- e here is return / pure (IO's; ST's newSTRef comes next).
-- Each line: the expected values, then ours
import Control.Monad (forM_)

putn :: Int -> IO ()
putn x = putStr (show x ++ " ")

sq :: Int -> Int
sq x = x * x

main :: IO ()
main = do
  putStr "bind:\t\t5 11 16\n\t\t"
  x <- return 5
  y <- return (x * 2 + 1)
  z <- pure $ x + y
  putn x
  putn y
  print z

  putStr "call:\t\t49 50\n\t\t"
  a <- return (sq 7)
  putn a
  let b = a + 1
  c <- return b
  print c

  putStr "loop:\t\t1 4 9 16\n\t\t"
  forM_ [1 .. 4] $ \i -> do
    s <- return (i * i)
    putn s
  putStrLn ""

  putStr "nested:\t\t3 7 10\n\t\t"
  p <- return 3
  q <- return (p + 4)
  r <- return (p + q)
  putn p
  putn q
  print r
