// test-strlen-in-c.c - test speed of strlen 
// to compare with test-strlen-in-c.c)

#include <stdio.h>
//#include <string.h>
#include <stdint.h>

const int count = 10000;

char* mylen;

int my_strlen(char* s) {
  int len = 0;

  // TODO: ???
  //for( ; *s++ ; 0) ++len;

  while(*s++) len++;

  return len;
}

int main(void) {
  int i;
  int s = 0;

  mylen = (char*)"Guess my length!";
  
  for(i = 0; i < count; i++) {
    s += my_strlen((i & 3) + mylen);
  }
  
  putn(s);
}
