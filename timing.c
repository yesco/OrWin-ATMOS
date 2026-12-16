// timing.c: CPU time per stage in us, HOST only
//
// Included by parse.c (the compiler) and ivm.c (the JIT: ivm-jit.x,
// jit-arm.x, and ivm-image.c, ivm-jit.c in it). Once: parse.c with
// RUN includes ivm.c too.
//
//   TIMING("name", clk)       a lap: counted in the total
//   TIMING_SKIP("name", clk)  a lap: shown, not in the total
//   TIMING_INIT()             start the clock (the first lap)
//   TIMING_TOTAL()            the counted laps added
//
// A lap prints the us since clk was last set, then restarts clk.
//
// - on with -t (parse.x) or -T (ivm.c's builds), or if the environment
//   has TIMING set
// - goes to stderr, not ERROUT: the program's output stays clean
// - off in ./parse (cc65, oscar64): the macros are no code at all
// - the total is CPU time: no files read or written, no run (SKIP laps)
//
// Use:
//   TIMING=1 ./parse.x -c c.bnf foo.c
//   ./jit-arm.x -T -tarm -o foo.x foo.ivm
//
#ifndef TIMING_C
#define TIMING_C

#include <stdio.h>
#include <stdlib.h>

// HOST: as bnf2bin.c and ivm.c, same test (defined once)
#if !defined(__CC65__) && !defined(OSCAR64) && !defined(HOST)
  #define HOST
#endif

#ifdef HOST
  #include <time.h>

  #define US_PER_SEC  1000000LL
  #define NS_PER_US   1000LL

  typedef long long usec;

  static usec tclk;                   // the lap clock: restarted by laps
  static usec tsum;                   // the counted laps
  static unsigned char timing_on;     // -t / -T (or the environment)

  // now_us: this process's CPU time in us (clock(), if no such clock)
  static usec now_us(void) {
  #if defined(CLOCK_PROCESS_CPUTIME_ID)
    struct timespec ts;

    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return ts.tv_sec * US_PER_SEC + ts.tv_nsec / NS_PER_US;
  #else
    return (usec)clock() * US_PER_SEC / CLOCKS_PER_SEC;
  #endif
  }

  // timing: print the lap since *clk, then restart *clk
  //   count  1: it goes in the total
  static void timing(const char *name, usec *clk, unsigned char count) {
    static int env = -1;
    usec lap = now_us() - *clk;

    if (env < 0) env = getenv("TIMING") != NULL;
    if (count) tsum += lap;
    if (env || timing_on)
      fprintf(stderr, "--- TIME %-8s %9lld us%s\n", name, lap,
              count ? "" : "  (not counted)");

    // restart after the print: it is not counted
    *clk = now_us();
  }

  // timing_total: the counted laps, in all passes
  static void timing_total(void) {
    if (getenv("TIMING") || timing_on)
      fprintf(stderr, "--- TIME %-8s %9lld us  (cpu, no files)\n",
              "compile", tsum);
  }

  #define TIMING(name, clk)       timing(name, &(clk), 1)
  #define TIMING_SKIP(name, clk)  timing(name, &(clk), 0)
  #define TIMING_INIT()           (tclk = now_us())
  #define TIMING_TOTAL()          timing_total()
#else
  #define TIMING(...)             ((void)0)
  #define TIMING_SKIP(...)        ((void)0)
  #define TIMING_INIT()           ((void)0)
  #define TIMING_TOTAL()          ((void)0)
#endif

#endif // TIMING_C
