// test-sql-prototype-block.c - a prototype block: a query compiled as
// a resumable function, chunks of rows into a buffer, the return word,
// no saved PC (SQL.md PLAN, "The loops resume")
//
// Plain C: gcc test-sql-prototype-block.c putn.c gives the reference output.
// Printed: the return word as M n ($01nn, more) or G n ($80nn, a
// group done), then the rows.
//
// The shape sql.bnf would emit, by hand:
// - q(0, ..): the inits (each from's init / test / step); q(1, cap):
//   run, at most cap rows into buf
// - the return word, lo byte the count: 0 DONE, $01nn n rows (call
//   again), $80nn n rows and a group done
// - the step runs before a return, the cursors are kept (static here,
//   a closure's region later): a call goes in at the top and the
//   tests fall through to where it left off. The outer where is pure:
//   rerun on a call, harmless
//
// q1: select i, j, i * j from int(1, 6) i, int(1, 6) j
//     where i % 3 <> 0 and i <= j and i * j % 4 = 0
// q2: the divisors of 1..10, grouped by i (sorted input: a group ends
//     at the outer step); the caller counts and sums them

#include <stdio.h>

int buf[12];

int q1(int mode, int cap) {
  static int i, j;
  int count;
  if (mode == 0) {
    i = 1;
    j = 1;
    return 0;
  }
  count = 0;
  while (i <= 6) {
    if (i % 3 != 0) {
      while (j <= 6) {
        if (i <= j && i * j % 4 == 0) {
          buf[count * 3] = i;
          buf[count * 3 + 1] = j;
          buf[count * 3 + 2] = i * j;
          ++count;
        }
        ++j;
        if (count == cap)
          return 0x100 | count;
      }
    }
    ++i;
    j = 1;
  }
  if (count)
    return 0x100 | count;
  return 0;
}

int q2(int mode, int cap) {
  static int i, j;
  int count;
  if (mode == 0) {
    i = 1;
    j = 1;
    return 0;
  }
  count = 0;
  while (i <= 10) {
    while (j <= i) {
      if (i % j == 0) {
        buf[count * 2] = i;
        buf[count * 2 + 1] = j;
        ++count;
      }
      ++j;
      // full, but not at the group's end: that one returns below
      if (count == cap && j <= i)
        return 0x100 | count;
    }
    ++i;
    j = 1;
    return 0x8000 | count;
  }
  return 0;
}

// the return word: M n (more) or G n (a group done)
void word(int r) {
  if (r & 0x8000)
    putchar('G');
  else
    putchar('M');
  putchar(' ');
  putn(r & 255);
  putz(": ");
}

int main(void) {
  int r, n, k, cnt, sum;

  q1(0, 0);
  r = q1(1, 3);
  while (r != 0) {
    n = r & 255;
    word(r);
    for (k = 0; k < n; k++) {
      putn(buf[k * 3]);
      putn(buf[k * 3 + 1]);
      putn(buf[k * 3 + 2]);
      putz(" ");
    }
    putchar('\n');
    r = q1(1, 3);
  }
  putz("done\n");

  cnt = 0;
  sum = 0;
  q2(0, 0);
  r = q2(1, 3);
  while (r != 0) {
    n = r & 255;
    for (k = 0; k < n; k++) {
      cnt++;
      sum = sum + buf[k * 2 + 1];
    }
    word(r);
    putn(buf[n * 2 - 2]);
    if (r & 0x8000) {
      putz("divisors ");
      putn(cnt);
      putz("sum ");
      putn(sum);
      cnt = 0;
      sum = 0;
    } else {
      putz("so far ");
      putn(cnt);
    }
    putchar('\n');
    r = q2(1, 3);
  }
  putz("done\n");
  return 0;
}
