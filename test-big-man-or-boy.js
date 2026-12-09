// test-big-man-or-boy.js - test-big-man-or-boy.l in JavaScript (ptest's
// node row): man or boy, k = 0 .. 10, 200 times, the last one printed
function a(k, x1, x2, x3, x4, x5) {
  function b() { k = k - 1; return a(k, b, x1, x2, x3, x4); }
  return k <= 0 ? x4() + x5() : b();
}
const one = () => 1, mone = () => -1, zero = () => 0;
for (let r = 0; r < 199; r++)
  for (let k = 0; k <= 10; k++) a(k, one, mone, mone, one, zero);
for (let k = 0; k <= 10; k++) console.log(100 + a(k, one, mone, mone, one, zero));
