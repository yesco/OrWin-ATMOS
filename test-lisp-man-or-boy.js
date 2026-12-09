// test-lisp-man-or-boy.js - the same test in JavaScript, to compare:
//   node test-lisp-man-or-boy.js | diff - test-lisp-man-or-boy.out
function a(k, x1, x2, x3, x4, x5) {
  function b() { k = k - 1; return a(k, b, x1, x2, x3, x4); }
  return k <= 0 ? x4() + x5() : b();
}
const one = () => 1, mone = () => -1, zero = () => 0;
for (let k = 0; k <= 10; k++) console.log(100 + a(k, one, mone, mone, one, zero));
