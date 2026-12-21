// repltest: checks the lab "two replacement policies" (docs/lab-replace.md).
// It runs three reference strings with each policy and compares the misses
// with those of paging-policy.py (OSTEP ch. 22 homework). It also builds and
// runs before the lab is done: a policy that does not exist yet is reported
// as "not implemented".
#include "user.h"

#ifndef RP_MRU
#define RP_MRU   5   // the numbers the lab asks for
#endif
#ifndef RP_UNOPT
#define RP_UNOPT 6
#endif

struct test {
  const char *name;
  int frames;
  int refs[24], n;
};

static struct test tests[] = {
  { "the example of ch. 22 (0,1,2,0,1,3,0,3,1,2,1), 3 frames", 3,
    { 0, 1, 2, 0, 1, 3, 0, 3, 1, 2, 1 }, 11 },
  { "a loop over 5 pages, 4 times, 4 frames", 4,
    { 0, 1, 2, 3, 4, 0, 1, 2, 3, 4, 0, 1, 2, 3, 4, 0, 1, 2, 3, 4 }, 20 },
  { "20 references to 8 pages, 4 frames", 4,
    { 3, 7, 1, 3, 0, 5, 7, 2, 1, 3, 4, 5, 0, 1, 7, 6, 2, 3, 1, 5 }, 20 },
};
#define NTEST ((int)(sizeof(tests) / sizeof(tests[0])))

struct policy {
  const char *name;
  int rp;
  int misses[NTEST];   // from ./paging-policy.py -a ... -p NAME -C frames -c
};

static struct policy policies[] = {
  { "FIFO", RP_FIFO, { 7, 20, 16 } },
  { "LRU", RP_LRU, { 5, 20, 19 } },
  { "OPT", RP_OPT, { 5, 8, 11 } },
  { "MRU", RP_MRU, { 5, 8, 13 } },
  { "UNOPT", RP_UNOPT, { 9, 20, 19 } },
};
#define NPOL ((int)(sizeof(policies) / sizeof(policies[0])))

static int nok, nfail;

// Runs one reference string in a child process: the child's heap is the
// only one the swap manages, as with "refs". Returns its misses.
static int run(struct test *t)
{
  int pid = fork();
  if (pid == 0) {
    int maxpage = 0;
    for (int i = 0; i < t->n; i++)
      if (t->refs[i] > maxpage)
        maxpage = t->refs[i];
    char *heap = sbrk((long)(maxpage + 1) * 4096);
    if (heap == (char *)-1)
      exit(255);
    sysctl(SC_FUTURE, (long)t->refs, t->n);   // for OPT and UNOPT
    for (int i = 0; i < t->n; i++)
      heap[(long)t->refs[i] * 4096] += 1;
    exit(sysctl(SC_VMSTAT, 0, 1));             // my misses
  }
  int st = -1;
  wait(&st);
  return st;
}

int main(void)
{
  for (int k = 0; k < NPOL; k++) {
    struct policy *pol = &policies[k];
    printf("[%s]\n", pol->name);
    if (sysctl(SC_REPLACE, pol->rp, 0) < 0) {
      printf("  --    not implemented (vm replace: policy %d does not exist)\n", pol->rp);
      continue;
    }
    for (int i = 0; i < NTEST; i++) {
      struct test *t = &tests[i];
      sysctl(SC_FRAMES, t->frames, 0);
      int m = run(t);
      int ok = m == pol->misses[i];
      printf("  %s  %s: %d misses", ok ? "OK  " : "FAIL", t->name, m);
      if (!ok)
        printf(" (paging-policy.py: %d)", pol->misses[i]);
      printf("\n");
      if (ok) nok++; else nfail++;
    }
  }
  sysctl(SC_FRAMES, 0, 0);
  sysctl(SC_REPLACE, RP_FIFO, 0);
  printf("repltest: %d OK, %d FAIL\n", nok, nfail);
  exit(0);
}
