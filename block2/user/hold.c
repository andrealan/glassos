// hold KB T [W [compact|show]]: waits W ticks, grows its heap by KB kilobytes,
// keeps the memory for T ticks and exits. Several holds started together
// fill the segment memory and leave holes when they exit: external
// fragmentation (OSTEP ch. 16.6). If sbrk fails, it shows the segment
// memory; with "compact" it then asks the kernel to compact and tries again.
// With "show" it shows the segment memory after taking the heap.
#include "user.h"

int main(int argc, char **argv)
{
  if (argc < 3) {
    printf("usage: hold KB TICKS [WAIT [compact|show]]\n");
    exit(1);
  }
  long kb = atoi(argv[1]);
  int t = atoi(argv[2]), w = argc > 3 ? atoi(argv[3]) : 0;
  int compact = argc > 4 && strcmp(argv[4], "compact") == 0;
  int show = argc > 4 && strcmp(argv[4], "show") == 0;
  if (w)
    sleep(w);
  char *h = sbrk(kb * 1024);
  if (h == (char *)-1) {
    printf("pid %d: sbrk(%ld KB) failed: no hole is big enough\n", getpid(), kb);
    sysctl(SC_SEGSHOW, 0, 0);
    if (!compact)
      exit(1);
    printf("pid %d: compaction: %ld pages moved\n", getpid(), sysctl(SC_COMPACT, 0, 0));
    h = sbrk(kb * 1024);
    if (h == (char *)-1) {
      printf("pid %d: sbrk failed again\n", getpid());
      exit(1);
    }
  }
  for (long i = 0; i < kb * 1024; i += 4096)
    h[i] = 1;
  printf("pid %d: %ld KB of heap\n", getpid(), kb);
  if (compact || show)
    sysctl(SC_SEGSHOW, 0, 0);
  if (t)
    sleep(t);
  exit(0);
}
