// wset N R: a job whose working set is N heap pages. It goes round its N
// pages R times and uses 1 tick of CPU on each page, like "job".
// Run two at once with fewer frames than their working sets together
// ("vm frames=4 disk=2", then "wset 3 10 & wset 3 10"): they keep taking
// pages from each other, and spend their time waiting for the disk
// (thrashing, OSTEP ch. 22.10).
#include "user.h"

// One tick of CPU. Unlike burn(1), it does not declare a burst, so the
// scheduler can take the CPU away at the end of the tick: the two jobs
// really interleave, page after page.
static void tick(void)
{
  long t = getruntime();
  while (getruntime() == t)
    for (volatile int i = 0; i < 10000; i++)
      ;
}

int main(int argc, char **argv)
{
  if (argc != 3) {
    printf("usage: wset PAGES ROUNDS\n");
    exit(1);
  }
  int n = atoi(argv[1]), rounds = atoi(argv[2]);
  char *heap = sbrk((long)n * 4096);
  if (heap == (char *)-1) {
    printf("wset: sbrk failed\n");
    exit(1);
  }
  for (int r = 0; r < rounds; r++)
    for (int i = 0; i < n; i++) {
      heap[(long)i * 4096] += 1;
      tick();
    }
  sysctl(SC_VMSTAT, getpid(), 0);
  exit(0);
}
