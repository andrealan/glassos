// systest: checks the lab "a new system call" (docs/lab-syscall.md).
//   systest         runs the tests of exercises 1 and 2
//   systest bench   exercise 4: how much a system call costs
// It also builds before the lab is done: a system call that does not exist
// yet is reported as "not implemented".
#include "user.h"
#include "../include/procinfo.h"

// The two calls of the lab. "weak": if usys.S does not define them yet,
// their address is 0 and the program still links.
int getppid(void);
int getprocinfo(int pid, struct procinfo *pi);
#pragma weak getppid
#pragma weak getprocinfo

static int nok, nfail;

__attribute__((noinline)) static int plain(void)
{
  __asm__ volatile("");
  return 1;
}

static void check(int ok, const char *what)
{
  printf("  %s  %s\n", ok ? "OK  " : "FAIL", what);
  if (ok) nok++; else nfail++;
}

static int streq(const char *a, const char *b) { return strcmp(a, b) == 0; }

static void test_getppid(void)
{
  printf("[exercise 1] getppid()\n");
  if (!getppid) {
    printf("  --    not implemented (SYSCALL(getppid) is missing in user/usys.S)\n");
    return;
  }
  int me = getpid(), pp = getppid();
  check(pp >= 1 && pp != me, "the parent is a real process, different from me");

  // the child's parent is the one who called fork
  int pid = fork();
  if (pid == 0)
    exit(getppid() == me ? 0 : 1);
  int st = -1;
  wait(&st);
  check(st == 0, "in the child, getppid() == the parent's getpid()");

  // an orphan is adopted by init (pid 1)
  pid = fork();
  if (pid == 0) {
    if (fork() == 0) {          // grandchild
      sleep(5);                 // meanwhile its parent has exited
      int ok = getppid() == 1;
      printf("  %s  an orphan has init (pid 1) as parent\n", ok ? "OK  " : "FAIL");
      exit(0);
    }
    exit(0);                    // the child exits at once
  }
  wait(0);
  sleep(10);                    // wait for the grandchild's line
}

static void test_getprocinfo(void)
{
  struct procinfo pi;
  printf("[exercise 2] getprocinfo(pid, &info)\n");
  if (!getprocinfo) {
    printf("  --    not implemented (SYSCALL(getprocinfo) is missing in user/usys.S)\n");
    return;
  }
  int me = getpid();

  memset(&pi, 0x55, sizeof(pi));
  int r = getprocinfo(me, &pi);
  check(r == 0, "getprocinfo(getpid()) returns 0");
  check(pi.pid == me, "pid is mine");
  check(streq(pi.name, "systest"), "name is \"systest\"");
  check(pi.state == PI_RUNNING, "state is PI_RUNNING (I am the one running)");
  if (getppid)
    check(pi.ppid == getppid(), "ppid is the same as getppid()");
  check(pi.tickets > 0, "tickets is positive");

  long before = pi.runtime;
  burn(3);
  getprocinfo(me, &pi);
  check(pi.runtime >= before + 3, "runtime grows after burn(3)");
  check(pi.runtime == getruntime(), "runtime is the same as getruntime()");

  r = getprocinfo(1, &pi);
  check(r == 0 && streq(pi.name, "init"), "pid 1 is init");
  check(pi.ppid == 0, "init has no parent: ppid 0");
  check(pi.state == PI_SLEEPING, "init is PI_SLEEPING (it waits in wait())");

  int pid = fork();
  if (pid == 0)
    exit(0);
  sleep(2);                     // the child has exited, nobody has called wait
  r = getprocinfo(pid, &pi);
  check(r == 0 && pi.state == PI_ZOMBIE, "a child that has exited is PI_ZOMBIE until wait()");
  wait(0);
  check(getprocinfo(pid, &pi) == -1, "after wait() the child no longer exists: -1");

  check(getprocinfo(999, &pi) == -1, "a pid that does not exist: -1");
  check(getprocinfo(0, &pi) == -1, "pid 0: -1");
  check(getprocinfo(-1, &pi) == -1, "negative pid: -1");

  // Bad pointers: the kernel must answer -1, not crash.
  check(getprocinfo(me, (struct procinfo *)0) == -1, "pointer 0 (not mapped): -1");
  check(getprocinfo(me, (struct procinfo *)0x80200000UL) == -1,
        "pointer to the kernel (0x80200000): -1");
  check(getprocinfo(me, (struct procinfo *)(unsigned long)plain) == -1,
        "pointer to the program's code (read-only): -1");
  printf("  (if you read this line, the kernel survived the bad pointers)\n");
}

static void bench(void)
{
  enum { N = 200000 };
  printf("[exercise 4] cost of a system call\n");
  long t0 = uptime();
  for (int i = 0; i < N; i++)
    getpid();
  long t1 = uptime();
  for (long i = 0; i < 100L * N; i++)  // 100 times more: a call is too fast to see
    plain();
  long t2 = uptime();
  long sys = t1 - t0, fn = t2 - t1;     // ticks of 10 ms
  printf("  getpid():      %d calls in %ld ticks = %ld ns per call\n", N, sys, sys * 10000000L / N);
  printf("  function call: %d calls in %ld ticks = %ld ns per call\n", 100 * N, fn, fn * 10000000L / (100L * N));
  printf("  (1 tick = 10 ms; QEMU emulates the CPU, a real one is much faster)\n");
}

int main(int argc, char **argv)
{
  if (argc > 1 && streq(argv[1], "bench")) {
    bench();
    exit(0);
  }
  test_getppid();
  test_getprocinfo();
  printf("systest: %d OK, %d FAIL\n", nok, nfail);
  exit(nfail ? 1 : 0);
}
