// iojob C I R: R times, uses C ticks of CPU and then does "I/O" (sleeps I ticks).
// Shows how MLFQ treats interactive jobs (OSTEP ch. 8).
#include "user.h"

int main(int argc, char **argv)
{
  if (argc < 4) {
    printf("usage: iojob <CPU ticks> <I/O ticks> <rounds>\n");
    exit(1);
  }
  long cpu = atoi(argv[1]), io = atoi(argv[2]), rounds = atoi(argv[3]);
  for (long r = 0; r < rounds; r++) {
    burn(cpu);
    if (r < rounds - 1)
      sleep(io);
  }
  exit(0);
}
