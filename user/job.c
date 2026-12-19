// job N: usa N tick di CPU e termina. È il "job" dei simulatori di OSTEP.
#include "user.h"

int main(int argc, char **argv)
{
  if (argc < 2) {
    printf("uso: job <tick di CPU>\n");
    exit(1);
  }
  burn(atoi(argv[1]));
  exit(0);
}
