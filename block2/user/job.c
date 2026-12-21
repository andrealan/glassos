// job N: uses N ticks of CPU and exits. It is the "job" of the OSTEP simulators.
#include "user.h"

int main(int argc, char **argv)
{
  if (argc < 2) {
    printf("usage: job <CPU ticks>\n");
    exit(1);
  }
  burn(atoi(argv[1]));
  exit(0);
}
