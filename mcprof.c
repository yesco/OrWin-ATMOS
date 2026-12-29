// mcprof: a poor man's sampling profiler (where simpleperf isn't
// allowed: Android's security.perf_harden needs adb). It runs PROG
// under ptrace, stops it every -u microseconds (default 200), counts
// its pc. At the end: the hottest pcs, their share, to stderr (PROG's
// own output untouched). Then llvm-objdump -d PROG shows what's there.
//
//   make mcprof.x
//   ./mcprof.x [-u us] [-n top] PROG [args] >/dev/null
//
// A pc right after an svc: the time in that syscall (a stop is
// delivered when the kernel returns). Linux aarch64 only (the regs'
// layout: user_regs_struct's pc).
#include <elf.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/uio.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <unistd.h>

#define NB 65536                        // the pcs' hash (open addressing)
static unsigned long pcs[NB], cnt[NB], total;

static void add(unsigned long pc) {
  unsigned h = (unsigned)(pc >> 2) % NB;
  while (pcs[h] && pcs[h] != pc) h = (h + 1) % NB;
  pcs[h] = pc; cnt[h]++; total++;
}

static int bycount(const void *a, const void *b) {
  unsigned long x = cnt[*(const unsigned *)a], y = cnt[*(const unsigned *)b];
  return x < y ? 1 : x > y ? -1 : 0;
}

int main(int argc, char **argv) {
  int us = 200, top = 25, st, a = 1;
  unsigned i, n, *ix;
  pid_t p;

  for (; a < argc && argv[a][0] == '-'; a += 2) {
    if (a + 1 >= argc) break;
    if (!strcmp(argv[a], "-u")) us = atoi(argv[a + 1]);
    else if (!strcmp(argv[a], "-n")) top = atoi(argv[a + 1]);
    else break;
  }
  if (a >= argc) {
    fprintf(stderr, "usage: mcprof [-u us] [-n top] PROG [args]\n");
    return 2;
  }

  // the child: traced, then PROG (stops at its exec)
  if (!(p = fork())) {
    ptrace(PTRACE_TRACEME, 0, 0, 0);
    execv(argv[a], argv + a);
    perror(argv[a]);
    _exit(127);
  }
  waitpid(p, &st, 0);
  ptrace(PTRACE_CONT, p, 0, 0);

  // a sample: stop it, its pc, on again (its own signals passed on)
  for (;;) {
    struct user_regs_struct r;
    struct iovec io = { &r, sizeof r };
    usleep(us);
    kill(p, SIGSTOP);
    if (waitpid(p, &st, 0) < 0 || WIFEXITED(st) || WIFSIGNALED(st)) break;
    if (!ptrace(PTRACE_GETREGSET, p, (void *)NT_PRSTATUS, &io)) add(r.pc);
    ptrace(PTRACE_CONT, p, 0,
           WSTOPSIG(st) == SIGSTOP ? 0 : WSTOPSIG(st));
  }

  // the hottest, their share
  for (i = n = 0; i < NB; i++) if (pcs[i]) n++;
  ix = malloc(n * sizeof *ix);
  for (i = n = 0; i < NB; i++) if (pcs[i]) ix[n++] = i;
  qsort(ix, n, sizeof *ix, bycount);
  fprintf(stderr, "--- mcprof: %lu samples, %u pcs, every %d us\n",
          total, n, us);
  for (i = 0; i < n && i < (unsigned)top; i++)
    fprintf(stderr, "%6lu %5.1f%%  %lx\n", cnt[ix[i]],
            100.0 * cnt[ix[i]] / total, pcs[ix[i]]);
  return 0;
}
