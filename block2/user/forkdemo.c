// forkdemo: fork() and wait() as in chapter 5 of OSTEP (p2.c).
#include "user.h"

int main(void)
{
  printf("hello, I am the parent (pid:%d)\n", getpid());
  int rc = fork();
  if (rc < 0) {
    printf("fork failed\n");
    exit(1);
  } else if (rc == 0) {
    printf("hello, I am the child (pid:%d)\n", getpid());
  } else {
    int rc_wait = wait(0);
    printf("I am the parent of %d (rc_wait:%d) (pid:%d)\n", rc, rc_wait, getpid());
  }
  exit(0);
}
