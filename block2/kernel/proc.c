// Processes: creation, fork/exit/wait, sleep/wakeup and the scheduler loop.
// (OSTEP ch. 4, 5, 6)
//
// In block 1 there is a single CPU and the kernel runs with interrupts off,
// except in the scheduler's idle loop. That is why no locks are needed:
// in block 3 we will turn on more CPUs and see what breaks.
#include "defs.h"
#include "riscv.h"
#include "proc.h"
#include "sched.h"

struct proc procs[NPROC];
static struct cpu cpu0;
static char kstacks[NPROC][KSTACK_SIZE] __attribute__((aligned(16)));
static int nextpid = 1;
static struct proc *initproc;
int gate_closed;
int release_pending;   // the gate opens at the start of the next tick

static const char *statename[] = {
  [UNUSED] "unused", [USED] "used", [HELD] "held", [RUNNABLE] "ready",
  [RUNNING] "run", [SLEEPING] "blocked", [ZOMBIE] "zombie",
};

struct proc *myproc(void)
{
  return cpu0.proc;
}

struct proc *findproc(int pid)
{
  for (struct proc *p = procs; p < &procs[NPROC]; p++)
    if (p->state != UNUSED && p->pid == pid)
      return p;
  return 0;
}

// A new process starts here the first time it runs.
static void forkret(void)
{
  usertrapret();
}

static struct proc *allocproc(void)
{
  struct proc *p;
  for (p = procs; p < &procs[NPROC]; p++)
    if (p->state == UNUSED)
      goto found;
  return 0;

found:
  memset(p, 0, sizeof(*p));
  p->pagetable = uvmcreate();
  if (!p->pagetable)
    return 0;
  p->pid = nextpid++;
  p->state = USED;
  p->kstack_top = (uint64)kstacks[p - procs] + KSTACK_SIZE;
  p->tf.kernel_sp = p->kstack_top;
  p->ctx.ra = (uint64)forkret;
  p->ctx.sp = p->kstack_top;
  p->tickets = 100;
  return p;
}

static void freeproc(struct proc *p)
{
  swapforget(p);
  if (p->pagetable)
    uvmfree(p->pagetable);
  p->pagetable = 0;
  p->state = UNUSED;
}

void procinit(void)
{
  for (int i = 0; i < NPROC; i++)
    procs[i].state = UNUSED;
  bootlog("proc", "ch. 4", "%d slots at 0x%lx, kernel stacks %d x %d KB at 0x%lx",
          NPROC, (uint64)procs, NPROC, KSTACK_SIZE / 1024, (uint64)kstacks);
}

// The first process: runs the "init" program.
void userinit(void)
{
  int before = nfreepages;
  struct proc *p = allocproc();
  char *argv[] = { "init", 0 };
  if (!p || kexec(p, "init", argv) < 0)
    panic("userinit");
  initproc = p;
  make_runnable(p, ENQ_ARRIVE);
  bootlog("proc", "ch. 4-5", "pid %d %s: page table 0x%lx, %d pages, entry 0x%lx, sp 0x%lx",
          p->pid, p->name, (uint64)p->pagetable, before - nfreepages, p->tf.epc, p->tf.sp);
}

// p becomes ready and the policy queues it.
void make_runnable(struct proc *p, int why)
{
  p->state = RUNNABLE;
  if (why == ENQ_ARRIVE) {
    p->t_arrive = ticks;
    trace("ARRIVE pid=%d name=%s tickets=%d", p->pid, p->name, p->tickets);
  } else if (why == ENQ_WAKE) {
    trace("WAKE pid=%d", p->pid);
  }
  policy->enqueue(p, why);
}

// The "gate": the shell closes it, creates all the jobs, then opens it again.
// Opening it only sets release_pending: clockintr() calls this function at
// the start of the next tick, so the jobs arrive together exactly on a tick
// boundary, as in the OSTEP simulators. If they arrived mid-tick, the first
// job would be charged a whole tick of CPU for a fraction of one.
void release_held(void)
{
  gate_closed = 0;
  release_pending = 0;
  batch_t0 = ticks;
  int n = 0;
  for (struct proc *p = procs; p < &procs[NPROC]; p++)
    if (p->state == HELD)
      n++;
  trace("BATCH n=%d", n);
  for (;;) {   // in pid order
    struct proc *best = 0;
    for (struct proc *p = procs; p < &procs[NPROC]; p++)
      if (p->state == HELD && (!best || p->pid < best->pid))
        best = p;
    if (!best)
      break;
    make_runnable(best, ENQ_ARRIVE);
  }
}

// Scheduler loop (OSTEP ch. 6-7): asks the policy for the next process
// and hands it the CPU with swtch(). Control comes back here when the
// process gives up the CPU (yield, sleep, exit).
void scheduler(void)
{
  for (;;) {
    intr_off();
    struct proc *p = policy->pick();
    if (!p) {
      // Nothing to do: wait for an interrupt (timer or console).
      wfi();
      intr_on();   // the pending interrupt is taken here
      continue;
    }
    if (p->state != RUNNABLE)
      panic("scheduler: the policy picked a process that is not ready");
    p->state = RUNNING;
    p->slice_used = 0;
    if (!p->ran) {
      p->ran = 1;
      p->t_first = ticks;
    }
    cpu0.proc = p;
    trace("RUN pid=%d level=%d", p->pid, p->level);
    tlbswitch(p);   // the TLB model: a flush, unless it uses ASIDs
    kvmuse(p->pagetable);
    swtch(&cpu0.ctx, &p->ctx);
    kvmuse(kernel_pt);
    cpu0.proc = 0;
  }
}

// Return to the scheduler. The caller has already changed the process state.
void sched(void)
{
  struct proc *p = myproc();
  if (p->state == RUNNING)
    panic("sched: process still RUNNING");
  swtch(&p->ctx, &cpu0.ctx);
}

void yield(int why)
{
  struct proc *p = myproc();
  p->state = RUNNABLE;
  trace("%s pid=%d", why == ENQ_PREEMPT ? "PREEMPT" : "YIELD", p->pid);
  policy->enqueue(p, why);
  sched();
}

void sleep(void *chan, const char *why)
{
  struct proc *p = myproc();
  p->chan = chan;
  p->state = SLEEPING;
  trace("BLOCK pid=%d why=%s", p->pid, why);
  sched();
  p->chan = 0;
}

void wakeup(void *chan)
{
  for (struct proc *p = procs; p < &procs[NPROC]; p++)
    if (p->state == SLEEPING && p->chan == chan)
      make_runnable(p, ENQ_WAKE);
}

// Called on every tick: wakes processes whose sleep(n) is over.
void wake_timers(void)
{
  for (struct proc *p = procs; p < &procs[NPROC]; p++)
    if (p->state == SLEEPING && p->chan == &ticks && p->wake_at <= ticks)
      make_runnable(p, ENQ_WAKE);
}

// fork() (OSTEP ch. 5): copies memory and registers; the child gets 0.
int kfork(void)
{
  struct proc *p = myproc();
  struct proc *np = allocproc();
  if (!np)
    return -1;
  if (uvmcopy(p->pagetable, np->pagetable) < 0) {
    freeproc(np);
    return -1;
  }
  memmove(np->rg, p->rg, sizeof(p->rg));
  // A segmented parent has a segmented child: its copy gets its own blocks.
  if (p->segs.mode && segconvert(np->pagetable, np->rg, p->segs.mode,
                                 (p->segs.s[0].vend - p->segs.s[0].vstart) / PGSIZE, &np->segs) < 0) {
    freeproc(np);
    return -1;
  }
  uint64 ksp = np->tf.kernel_sp;
  np->tf = p->tf;
  np->tf.kernel_sp = ksp;
  np->tf.a0 = 0;
  safestrcpy(np->name, p->name, sizeof(np->name));
  np->parent = p;
  trace("SPAWN pid=%d ppid=%d", np->pid, p->pid);
  if (gate_closed)
    np->state = HELD;
  else
    make_runnable(np, ENQ_ARRIVE);
  return np->pid;
}

void kexit(int status)
{
  struct proc *p = myproc();
  if (p == initproc)
    panic("init exited");
  // orphans are adopted by init
  for (struct proc *c = procs; c < &procs[NPROC]; c++) {
    if (c->state != UNUSED && c->parent == p) {
      c->parent = initproc;
      if (c->state == ZOMBIE)
        wakeup(initproc);
    }
  }
  p->xstate = status;
  p->t_end = ticks;
  p->state = ZOMBIE;
  trace("EXIT pid=%d status=%d runtime=%lu", p->pid, status, p->runtime);
  wakeup(p->parent);
  sched();
  panic("a zombie ran again");
}

// wait(): waits for a child that has exited and frees its resources.
int kwait(uint64 addr)
{
  struct proc *p = myproc();
  for (;;) {
    int have = 0;
    for (struct proc *c = procs; c < &procs[NPROC]; c++) {
      if (c->state == UNUSED || c->parent != p)
        continue;
      have = 1;
      if (c->state == ZOMBIE) {
        int pid = c->pid;
        if (addr && copyout(p->pagetable, addr, &c->xstate, sizeof(int)) < 0)
          return -1;
        freeproc(c);
        return pid;
      }
    }
    if (!have)
      return -1;
    sleep(p, "wait");
  }
}

void procdump(void)
{
  kprintf("PID  PPID  STATE    NAME        CPU(ticks) LEVEL    TICKETS\n");
  for (struct proc *p = procs; p < &procs[NPROC]; p++) {
    if (p->state == UNUSED)
      continue;
    kprintf("%-4d %-5d %-8s %-11s %-10lu %-8d %d\n", p->pid,
            p->parent ? p->parent->pid : 0, statename[p->state], p->name,
            p->runtime, p->level, p->tickets);
  }
  kprintf("free physical pages: %d (%d KB)\n", nfreepages, nfreepages * 4);
}
