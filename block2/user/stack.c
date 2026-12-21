// stack: unbounded recursion, 1 KB per call. The stack is 16 KB; below it
// there is a guard page that is never mapped: touching it ends the process
// with "stack overflow" instead of silently overwriting the heap.
#include "user.h"

__attribute__((noinline)) static int deep(int depth)
{
  volatile char buf[1024];
  buf[0] = depth;
  printf("depth %d, buf at 0x%lx\n", depth, (unsigned long)buf);
  if (depth == 1000)   // never reached: the stack ends long before
    return 0;
  return deep(depth + 1) + buf[0];
}

int main(void)
{
  return deep(1);
}
