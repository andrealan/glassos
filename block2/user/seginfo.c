// seginfo: shows its own base and bounds or segment table, and translates a
// few of its own addresses as the hardware of OSTEP ch. 15-16 would.
// Run it after "vm seg=bb" or "vm seg=on".
#include "user.h"

int global = 42;   // in the data: the heap segment with segmentation

int main(void)
{
  int local = 0;   // on the stack
  int pid = getpid();
  char *heap = sbrk(4096);
  if (sysctl(SC_SEGSHOW, pid, 0) < 0) {
    printf("seginfo: this process uses paging: run \"vm seg=bb\" or \"vm seg=on\" first\n");
    exit(1);
  }
  long addr[] = { (long)main, (long)&global, (long)heap, (long)&local,
                  (long)heap + 8192, 0x40100000 };
  const char *what[] = { "main (code)", "global (data)", "heap", "local (stack)",
                         "2 pages past the heap", "1 MB into the address space" };
  for (int i = 0; i < 6; i++) {
    printf("-- %s\n", what[i]);
    sysctl(SC_XLATE, pid, addr[i]);
  }
  exit(0);
}
