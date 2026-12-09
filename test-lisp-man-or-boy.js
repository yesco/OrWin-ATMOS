// test-lisp-man-or-boy.js - the same test in JavaScript, to compare:
//   node test-lisp-man-or-boy.js 6  | diff - test-lisp-man-or-boy.out
//   (k = 10, a benchmark: test-big-man-or-boy.js)
function a(k, x1, x2, x3, x4, x5) {
  function b() { k = k - 1; return a(k, b, x1, x2, x3, x4); }
  return k <= 0 ? x4() + x5() : b();
}
const one = () => 1, mone = () => -1, zero = () => 0;
const top = +(process.argv[2] || 6);
for (let k = 0; k <= top; k++) console.log(100 + a(k, one, mone, mone, one, zero));
