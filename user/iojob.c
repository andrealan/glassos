// iojob C I R: per R volte usa C tick di CPU e poi fa "I/O" (dorme I tick).
// Serve per vedere come MLFQ tratta i job interattivi (OSTEP cap. 8).
#include "user.h"

int main(int argc, char **argv)
{
  if (argc < 4) {
    printf("uso: iojob <tick CPU> <tick I/O> <ripetizioni>\n");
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
