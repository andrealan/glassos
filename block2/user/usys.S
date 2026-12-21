#include "../include/syscall.h"
#define SYSCALL(name) \
    .globl name; name: li a7, SYS_##name; ecall; ret

SYSCALL(exit)
SYSCALL(fork)
SYSCALL(wait)
SYSCALL(exec)
SYSCALL(getpid)
SYSCALL(write)
SYSCALL(read)
SYSCALL(sleep)
SYSCALL(uptime)
SYSCALL(yield)
SYSCALL(getruntime)
SYSCALL(sysctl)
SYSCALL(ps)
SYSCALL(halt)
SYSCALL(sbrk)
SYSCALL(vmmap)
SYSCALL(vtop)
