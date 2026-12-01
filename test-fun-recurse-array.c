// test-fun-recurse-array.c - recursion with an array parameter
//
// The rax samples 16-quick-sort and 20-heap-sort print garbage on the
// ARM JIT (arm, arm-Or): the array unsorted, its first ~64 elements
// huge 64-bit values. They recurse with the array as a parameter
// (heapify(int arr[], int n, int i), swap(&arr[i], ...)). The VMs get
// them right. This is that shape, small.
//
// Variables, not consts: -O would run it at compile time otherwise.
//
// Prints:
//   array:	9 0 1 2 3 4 5 6 7 8
//   		9 0 1 2 3 4 5 6 7 8

#include <stdio.h>

int a[10];
int x;

// the max of arr[i..n-1], by recursion
int amax(int arr[], int n, int i) {
  int m;
  if (i == (n - 1)) return arr[i];
  m = amax(arr, n, i + 1);
  if (arr[i] > m) return arr[i];
  return m;
}

void swap(int *p, int *q) {
  int t;
  t = *p; *p = *q; *q = t;
}

// reverse arr[i..j], by recursion
void rev(int arr[], int i, int j) {
  if (i >= j) return;
  swap(&arr[i], &arr[j]);
  rev(arr, i + 1, j - 1);
}

int main() {
  int i;
  for (i = 0; i < 10; i++) a[i] = 9 - i;
  x = 10;
  putz("array:\t9 0 1 2 3 4 5 6 7 8\n\t\t");
  putn(amax(a, x, 0));
  rev(a, 1, x - 1);
  for (i = 1; i < 10; i++) putn(a[i]);
  putchar('\n');
  return 0;
}
