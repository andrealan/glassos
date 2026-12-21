// cowtest: checks the lab "copy-on-write fork" (docs/lab-cow.md).
//   cowtest         the tests
//   cowtest bench   how long fork + exit + wait take with a heap of 1 MB
// Free physical pages are read with sysctl(SC_FREEPAGES): they show what
// fork and the writes after it really cost.
#include "user.h"

#define NPG 256                  // heap pages: 1 MB

static int nok, nfail;
static int status;               // in the data region: a page that fork shares
static volatile int shared = 42; // also in the data region

static long freepages(void) { return sysctl(SC_FREEPAGES, 0, 0); }

static void check(int ok, const char *what)
{
  printf("  %s  %s\n", ok ? "OK  " : "FAIL", what);
  if (ok) nok++; else nfail++;
}

static char *heap;

static int heapok(int delta)    // each page holds its number (+ delta) in its first byte
{
  for (int i = 0; i < NPG; i++)
    if (heap[(long)i * 4096] != (char)(i + delta))
      return 0;
  return 1;
}

static void bench(void)
{
  long t0 = uptime();
  for (int i = 0; i < 50; i++) {
    int pid = fork();
    if (pid == 0)
      exit(0);
    wait(0);
  }
  long t = uptime() - t0;
  printf("cowtest bench: 50 x (fork + exit + wait) with %d KB of heap: %ld ticks, %ld.%ld ticks each\n",
         NPG * 4, t, t / 50, (t * 10 / 50) % 10);
}

int main(int argc, char **argv)
{
  heap = sbrk((long)NPG * 4096);
  if (heap == (char *)-1) {
    printf("cowtest: sbrk failed\n");
    exit(1);
  }
  for (int i = 0; i < NPG; i++)
    heap[(long)i * 4096] = (char)i;
  if (argc == 2 && strcmp(argv[1], "bench") == 0) {
    bench();
    exit(0);
  }

  printf("[1] fork shares the pages instead of copying them\n");
  long before = freepages();
  int pid = fork();
  if (pid == 0) {
    sleep(5);                        // meanwhile the parent counts
    exit(heapok(0) ? 0 : 1);
  }
  long used = before - freepages();
  printf("        fork of a process with %d KB of heap used %ld pages\n", NPG * 4, used);
  check(used < 32, "fork used fewer than 32 pages (the copy would take more than 256)");
  status = -1;
  wait(&status);
  check(status == 0, "the child sees the parent's heap");
  check(freepages() == before, "after exit and wait all the pages are back (no leak)");

  printf("[2] a write gives the writer its own copy\n");
  pid = fork();
  if (pid == 0) {
    long f = freepages();
    heap[5 * 4096] = 99;             // the first write to a shared page
    long g = freepages();
    heap[5 * 4096 + 100] = 1;        // the same page again: already ours
    long h = freepages();
    exit(f - g == 1 && g == h ? 0 : 1);
  }
  wait(&status);
  check(status == 0, "the child's first write costs one page, the second one nothing");
  check(heapok(0), "the parent does not see the child's write");
  pid = fork();
  if (pid == 0) {
    sleep(5);                        // the parent writes meanwhile
    exit(heapok(0) && shared == 42 ? 0 : 1);
  }
  heap[7 * 4096] = 7 + 50;
  shared = 43;                       // a write to the data region
  wait(&status);
  heap[7 * 4096] = 7;
  check(status == 0, "the child does not see the parent's writes (heap and data)");
  check(shared == 43, "the parent sees its own write");

  printf("[3] three processes share the same pages\n");
  before = freepages();
  int a = fork();
  if (a == 0) {
    for (int i = 0; i < NPG; i++)
      heap[(long)i * 4096] += 1;
    sleep(5);
    exit(heapok(1) ? 0 : 1);
  }
  int b = fork();
  if (b == 0) {
    for (int i = 0; i < NPG; i++)
      heap[(long)i * 4096] += 2;
    sleep(5);
    exit(heapok(2) ? 0 : 1);
  }
  int sa = -1, sb = -1, s;
  for (int k = 0; k < 2; k++) {
    int w = wait(&s);
    if (w == a) sa = s;
    if (w == b) sb = s;
  }
  check(sa == 0 && sb == 0 && heapok(0), "each one sees only its own writes");
  check(freepages() == before, "all the pages are back");

  printf("[4] the kernel writes into a shared page\n");
  // The status goes into a heap page that fork shared and that neither
  // process writes: wait() must write there with copyout.
  int *st = (int *)(heap + 9 * 4096 + 8);
  pid = fork();
  if (pid == 0)
    exit(7);
  int w = wait(st);
  check(w == pid && *st == 7, "wait() writes the status into a page shared by fork");

  printf("[5] read-only pages stay read-only\n");
  pid = fork();
  if (pid == 0) {
    *(volatile char *)main = 0;      // write into the code: must be killed
    exit(0);
  }
  wait(&status);
  check(status == -1, "a child that writes into its code is killed (protection fault)");
  check(*(volatile char *)main != 0, "and the parent's code is intact");

  printf("cowtest: %d OK, %d FAIL\n", nok, nfail);
  exit(0);
}
