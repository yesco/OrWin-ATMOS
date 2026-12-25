-- test-hs-st-bind-shadow.hs - x <- e where e reads an earlier x (a
-- rebinding, Haskell's usual "x <- f x"): the earlier x.
--
-- hs.bnf's d alt \{\'w\`- <- $E[S\1]\`=$d\} declares the new x
-- hidden (\`-, sym_find skips it) and shows it after e (\`=, parse.c
-- decl_show). Was \+: e read the new, still empty slot (1 0). A
-- let's own x is visible in its value: Haskell's let is recursive
-- (let y = y * 2 loops on GHC).
main :: IO ()
main = do
  putStr "rebind:\t\t6 14\n\t\t"
  x <- return 5
  n <- return 1
  x <- return (x + n)
  putStr (show x ++ " ")
  let y = 7
  y <- return (y * 2)
  print y
