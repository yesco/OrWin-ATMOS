// test-strlen.c - test speed of strlen 
// to compare with test-strlen-in-c.c)

#include <stdio.h>
#include <string.h>
#include <stdint.h>

int count = 10000;

char* mylen;

int main(void) {
  int i;
  int s = 0;

  mylen =  (char*)"Guess my length!";
  
  for(i = 0; i < count; i++) {
    s += strlen((i & 3) + mylen);
  }
  
  putn(s);
}
