// local stdio.h — shadows the real one 

#if 1

#ifndef putz
  // dependding onplatform puts adds newline (mostly) or not...
//  #define putz puts
#endif

#ifdef __CC65__
  #define __TARGET6502__
  int putchar(int);
//extern void putz(const char* s);
//  int puts(const char*);
  void puts(const char*);
  void putz(const char*);
  extern int getchar();

// Somehow not working with cc65, does't respect/use full path
// TODO: this is a problem for like "printf" etc... we can extern them?

//  #include "/data/data/com.termux/files/usr/share/cc65/include/stdio.h"

#endif

#ifdef __OSCAR64__
  #define __TARGET6502__
  int putchar(char);
  int puts(const char*);

  #include "~/GIT/oscar64/include/stdio.h"
#endif

#endif // 1

#ifndef  __TARGET6502__
  int putchar(int);
  int puts(const char*);

#endif


extern void putn(unsigned int n);
extern void putnl(unsigned int n);
extern void nl(void);

