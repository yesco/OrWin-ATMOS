# RECURSE-ab - the evidence: 6502 JIT, R saves only what's live

For RECURSE.md "6502 JIT: R saves only what's live after the call".
Before: d97eb11's ivm-jit.x. After: the same + the change (ivm-jit.c).
Each test compiled once as ptest does (./pc TMP/test-NAME -c), the
same .ivm run by both JITs: jit (ivm-jit.x NAME.ivm), zit (-z), zsim
(-z -tsim6502 -o NAME.sim; sim65 -c). Every output checked against
TMP/test-NAME.expect (the test's .out, or the sample's).

<!-- toc -->

- [The rows](#the-rows)

<!-- /toc -->

## The rows

```
rows (test x backend): 296  ok both: 249  identical cycles and bytes: 222

WORSE (right -> wrong / timeout / output changed): 0

BETTER (wrong -> right): 0

wrong before AND after (not this change): 30
   test-big-ack                     jit   TIMEOUT
   test-big-ack                     zit   TIMEOUT
   test-big-ack                     zsim  TIMEOUT
   test-big-calls                   jit   TIMEOUT
   test-big-calls                   zit   TIMEOUT
   test-big-calls                   zsim  TIMEOUT
   test-big-collatz                 jit   TIMEOUT
   test-big-collatz                 zit   TIMEOUT
   test-big-collatz                 zsim  TIMEOUT
   test-big-fib                     jit   WRONG
   test-big-fib                     zit   WRONG
   test-big-fib                     zsim  WRONG
   test-big-matmul                  jit   TIMEOUT
   test-big-matmul                  zit   TIMEOUT
   test-big-matmul                  zsim  TIMEOUT
   test-big-qsort                   jit   WRONG
   test-big-qsort                   zit   WRONG
   test-big-qsort                   zsim  WRONG
   test-big-sieve                   jit   TIMEOUT
   test-big-sieve                   zit   TIMEOUT
   test-big-sieve                   zsim  WRONG
   test-byte-sieve-large            jit   TIMEOUT
   test-byte-sieve-large            zit   TIMEOUT
   test-byte-sieve-large            zsim  WRONG
   test-dispatch-switch-ifif        jit   WRONG
   test-dispatch-switch-ifif        zit   WRONG
   test-dispatch-switch-ifif        zsim  WRONG
   test-string                      jit   WRONG
   test-string                      zit   WRONG
   test-string                      zsim  WRONG

SLOWER: 0

BIGGER: 0

FASTER: 25
   test-fun-recurse-two             zit          940 ->        510  -45.74%
   test-fun-recurse-two             jit         1077 ->        587  -45.50%
   test-fun-proxy-frame             zit         8701 ->       6220  -28.51%
   test-fun-proxy-frame             jit        10116 ->       7272  -28.11%
   test-rax-20-heap-sort            zit      1941085 ->    1515769  -21.91%
   test-rax-20-heap-sort            jit      2287398 ->    1798603  -21.37%
   test-fun-proxy-frame             zsim       12569 ->      10085  -19.76%
   test-fun-recurse-array           zit         7176 ->       5912  -17.61%
   test-fun-recurse-array           jit         8286 ->       6853  -17.29%
   test-fun-nested-recurse          zit         7285 ->       6297  -13.56%
   test-rax-20-heap-sort            zsim     3186382 ->    2761297  -13.34%
   test-fun-nested-recurse          jit         8620 ->       7480  -13.23%
   test-fun-recurse                 jit       266010 ->     233015  -12.40%
   test-fun-recurse                 zit       232676 ->     204076  -12.29%
   test-fun-recurse-two             zsim        3703 ->       3273  -11.61%
   test-fun-recurse                 zsim      253189 ->     224589  -11.30%
   test-fun-proxy-clobber           zit         3781 ->       3367  -10.95%
   test-fun-proxy-clobber           jit         4491 ->       4017  -10.55%
   test-fun-recurse-array           zsim       16026 ->      14762  -7.89%
   test-fun-nested-recurse          zsim       19469 ->      18477  -5.10%
   test-fun-proxy-clobber           zsim        9818 ->       9404  -4.22%
   test-rax-16-quick-sort           zit       758977 ->     727057  -4.21%
   test-rax-16-quick-sort           jit       924832 ->     888208  -3.96%
   test-rax-16-quick-sort           zsim     2003257 ->    1971319  -1.59%
   test-peval                       zit         1568 ->       1567  -0.06%

SMALLER: 27
   test-fun-nested-recurse          jit     1525 ->   1493  -32
   test-fun-nested-recurse          zit     1183 ->   1159  -24
   test-fun-nested-recurse          zsim    1519 ->   1495  -24
   test-fun-proxy-clobber           jit      855 ->    771  -84
   test-fun-proxy-clobber           zit      665 ->    601  -64
   test-fun-proxy-clobber           zsim     999 ->    935  -64
   test-fun-proxy-frame             jit      426 ->    342  -84
   test-fun-proxy-frame             zit      342 ->    278  -64
   test-fun-proxy-frame             zsim     781 ->    717  -64
   test-fun-recurse-array           jit      937 ->    805  -132
   test-fun-recurse-array           zit      741 ->    641  -100
   test-fun-recurse-array           zsim     965 ->    865  -100
   test-fun-recurse-two             jit      202 ->    150  -52
   test-fun-recurse-two             zit      168 ->    128  -40
   test-fun-recurse-two             zsim     384 ->    344  -40
   test-fun-recurse                 jit      494 ->    478  -16
   test-fun-recurse                 zit      428 ->    416  -12
   test-fun-recurse                 zsim     757 ->    745  -12
   test-peval                       jit     1159 ->   1139  -20
   test-peval                       zit     1044 ->   1028  -16
   test-peval                       zsim    1376 ->   1360  -16
   test-rax-16-quick-sort           jit     1182 ->   1066  -116
   test-rax-16-quick-sort           zit      928 ->    840  -88
   test-rax-16-quick-sort           zsim    1822 ->   1734  -88
   test-rax-20-heap-sort            jit     1388 ->   1224  -164
   test-rax-20-heap-sort            zit     1123 ->    999  -124
   test-rax-20-heap-sort            zsim    2083 ->   1959  -124
```
