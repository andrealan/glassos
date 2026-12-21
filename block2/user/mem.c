// mem [N]: the program from chapters 2 and 13 of OSTEP (mem.c).
// Allocates an integer, prints its address and increments it N times.
// Run two at once (mem & mem): same virtual address, two different integers,
// because each process has its own address space.
#include "user.h"

int main(int argc, char **argv)
{
  int n = argc > 1 ? atoi(argv[1]) : 5;
  int *p = malloc(sizeof(int));
  if (!p) {
    printf("mem: malloc failed\n");
    exit(1);
  }
  printf("(%d) address pointed to by p: 0x%lx\n", getpid(), (unsigned long)p);
  *p = 0;
  for (int i = 0; i < n; i++) {
    sleep(100);   // 1 second
    *p = *p + 1;
    printf("(%d) p: %d\n", getpid(), *p);
  }
  exit(0);
}
