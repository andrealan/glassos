// fault KIND: makes an invalid memory access on purpose (OSTEP ch. 14, null.c).
//   fault null     reads address 0                       segmentation fault
//   fault code     writes into its own code              protection fault
//   fault kernel   reads kernel memory (0x80200000)      segmentation fault
//   fault heap     reads just past the end of the heap   segmentation fault
// The kernel kills the process and explains why.
#include "user.h"

int main(int argc, char **argv)
{
  const char *kind = argc > 1 ? argv[1] : "null";
  volatile int *p;
  if (strcmp(kind, "null") == 0) {
    p = 0;
  } else if (strcmp(kind, "code") == 0) {
    p = (int *)(unsigned long)main;
    printf("writing into main(), at 0x%lx\n", (unsigned long)p);
    *p = 0;
  } else if (strcmp(kind, "kernel") == 0) {
    p = (int *)0x80200000UL;
  } else if (strcmp(kind, "heap") == 0) {
    char *brk = sbrk(0);   // the current end of the heap
    sbrk(100);             // 100 bytes: the heap now ends inside a page
    p = (int *)(brk + 4096);
  } else {
    printf("usage: fault null|code|kernel|heap\n");
    exit(1);
  }
  printf("reading 0x%lx\n", (unsigned long)p);
  printf("read %d\n", *p);
  printf("still alive?\n");
  exit(0);
}
