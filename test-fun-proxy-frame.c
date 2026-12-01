// test-fun-proxy-frame.c - a recursive call's staged args vs main's locals
//
// A 2 param self call (R / T) stages its first arg on the tail proxy
// frame (recurse_ensure). A parse alt that made the proxy and then
// failed rolled next_slot back below it (recurse_vec stays): main's
// frame was packed onto the proxy, sort's staged arg landed on main's
// r. The loop ran once: it printed 5, not 0 1 2.
// Now (slot_past_proxy) a frame steps over the proxy's slots.
//
// Prints:
//   proxy:	0 1 2
//   		0 1 2

#include <stdio.h>
#include <stdlib.h>

int *a;

void sort(int lo, int hi) {
  int m;
  if (lo >= hi) return;
  a[lo] = hi;
  m = (lo + hi) / 2;
  sort(lo, m);
  sort(m + 1, hi);
}

int main() {
  int r;
  a = malloc(20);
  putz("proxy:\t0 1 2\n\t\t");
  for (r = 0; r < 3; r++) { sort(0, 6); putn(r); }
  putchar('\n');
  return 0;
}
