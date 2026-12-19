// Le chiamate di sistema: il programma esegue "ecall" con il numero in a7
// e gli argomenti in a0..a5; il risultato torna in a0.
#include "defs.h"
#include "riscv.h"
#include "proc.h"
#include "sched.h"
#include "../include/syscall.h"

// Buffer statici: con una CPU sola e il kernel non interrompibile sono sicuri.
static char pathbuf[32];
static char argbuf[MAXARG][64];
static char *kargv[MAXARG + 1];

static long sys_exec(uint64 upath, uint64 uargv)
{
  struct proc *p = myproc();
  if (copyinstr(p->pagetable, pathbuf, upath, sizeof(pathbuf)) < 0)
    return -1;
  int i;
  for (i = 0; i < MAXARG; i++) {
    uint64 uarg;
    if (copyin(p->pagetable, &uarg, uargv + i * sizeof(uint64), sizeof(uarg)) < 0)
      return -1;
    if (uarg == 0)
      break;
    if (copyinstr(p->pagetable, argbuf[i], uarg, sizeof(argbuf[i])) < 0)
      return -1;
    kargv[i] = argbuf[i];
  }
  if (i == MAXARG)
    return -1;
  kargv[i] = 0;
  return kexec(p, pathbuf, kargv);
}

static long sys_write(int fd, uint64 buf, long n)
{
  if (fd != 1 && fd != 2)
    return -1;
  char tmp[128];
  long done = 0;
  while (done < n) {
    long m = n - done < (long)sizeof(tmp) ? n - done : (long)sizeof(tmp);
    if (copyin(myproc()->pagetable, tmp, buf + done, m) < 0)
      return -1;
    for (long i = 0; i < m; i++)
      uart_putc(tmp[i]);
    done += m;
  }
  return n;
}

static long sys_sleep(long n)
{
  struct proc *p = myproc();
  p->wake_at = ticks + n;
  while (ticks < p->wake_at)
    sleep(&ticks, "sleep");
  return 0;
}

void syscall(void)
{
  struct proc *p = myproc();
  struct trapframe *tf = &p->tf;
  long r;
  switch (tf->a7) {
  case SYS_exit:       kexit(tf->a0);
  case SYS_fork:       r = kfork(); break;
  case SYS_wait:       r = kwait(tf->a0); break;
  case SYS_exec:       r = sys_exec(tf->a0, tf->a1); break;
  case SYS_getpid:     r = p->pid; break;
  case SYS_write:      r = sys_write(tf->a0, tf->a1, tf->a2); break;
  case SYS_read:       r = tf->a0 == 0 ? console_read(tf->a1, tf->a2) : -1; break;
  case SYS_sleep:      r = sys_sleep(tf->a0); break;
  case SYS_uptime:     r = ticks; break;
  case SYS_yield:      yield(ENQ_YIELD); r = 0; break;
  case SYS_getruntime: r = p->runtime; break;
  case SYS_sysctl:     r = sched_ctl(tf->a0, tf->a1, tf->a2); break;
  case SYS_ps:         procdump(); r = 0; break;
  case SYS_halt:
    kprintf("GlassOS: spegnimento (tick=%lu)\n", ticks);
    sbi_shutdown();
  default:
    kprintf("pid %d: chiamata di sistema sconosciuta %lu\n", p->pid, tf->a7);
    r = -1;
  }
  tf->a0 = r;
}
