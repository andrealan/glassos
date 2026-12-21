// Trap handling: system calls, timer, exceptions (OSTEP ch. 6).
#include "defs.h"
#include "riscv.h"
#include "proc.h"
#include "sched.h"
#include "../include/syscall.h"

uint64 ticks;

extern char kernelvec[], uservec[];
void userret(struct trapframe *tf) __attribute__((noreturn));

void trapinit(void)
{
  w_stvec((uint64)kernelvec);
  bootlog("trap", "ch. 6", "stvec = kernelvec 0x%lx; uservec 0x%lx, userret 0x%lx",
          (uint64)kernelvec, (uint64)uservec, (uint64)userret);
  bootlog("trap", "ch. 6", "%d system calls: number in a7, arguments in a0-a5", SYS_COUNT);
}

void timerinit(void)
{
  sbi_set_timer(r_time() + TIMEBASE / TICK_HZ);
  w_sie(r_sie() | SIE_STIE);
  bootlog("timer", "ch. 6", "%d Hz, 1 tick = %d ms = %lu cycles at %lu MHz, via SBI",
          TICK_HZ, 1000 / TICK_HZ, TIMEBASE / TICK_HZ, TIMEBASE / 1000000);
}

static const char *excname(uint64 scause)
{
  switch (scause) {
  case 0: return "instruction address misaligned";
  case 1: return "instruction access fault";
  case 2: return "illegal instruction";
  case 3: return "breakpoint";
  case 4: return "load address misaligned";
  case 5: return "load access fault";
  case 6: return "store address misaligned";
  case 7: return "store access fault";
  case 12: return "instruction page fault";
  case 13: return "load page fault";
  case 15: return "store page fault";
  default: return "exception";
  }
}

// Timer interrupt: the kernel takes back control of the CPU.
static void clockintr(void)
{
  sbi_set_timer(r_time() + TIMEBASE / TICK_HZ);
  ticks++;
  if (release_pending)
    release_held();   // the shell's jobs arrive on this tick boundary
  console_poll();
  wake_timers();
  if (policy->global_tick)
    policy->global_tick();
}

// Trap coming from a user program.
void usertrap(void)
{
  w_stvec((uint64)kernelvec);
  struct proc *p = myproc();
  p->tf.epc = r_sepc();
  uint64 scause = r_scause();

  if (scause == SCAUSE_ECALL_U) {
    p->tf.epc += 4;   // on return, skip the ecall instruction
    syscall();
  } else if (scause == SCAUSE_TIMER) {
    clockintr();
    p->runtime++;
    int preempt = policy->tick(p);   // the policy decides whether to take the CPU away
    // The process has just finished the CPU burst it declared: within
    // microseconds it will exit or do I/O. We do not interrupt it, so the
    // end of the job falls on the tick, as in the OSTEP simulators.
    if (p->burst_end && p->runtime >= p->burst_end) {
      p->burst_end = 0;
      preempt = 0;
    }
    if (preempt)
      yield(ENQ_PREEMPT);
  } else if (scause == 12 || scause == 13 || scause == 15) {
    userfault(p, scause, r_stval());   // page fault: kernel/vmspace.c
  } else {
    kprintf("[kernel] pid %d (%s): %s, sepc=%p stval=%p: process killed\n",
            p->pid, p->name, excname(scause), r_sepc(), r_stval());
    kexit(-1);
  }
  usertrapret();
}

// Return to the user program.
void usertrapret(void)
{
  struct proc *p = myproc();
  intr_off();
  w_stvec((uint64)uservec);
  w_sscratch((uint64)&p->tf);
  uint64 x = r_sstatus();
  x &= ~SSTATUS_SPP;   // sret returns to user mode
  x |= SSTATUS_SPIE;   // with interrupts enabled
  w_sstatus(x);
  w_sepc(p->tf.epc);
  userret(&p->tf);
}

// Trap taken while in the kernel (only in the scheduler's idle loop).
void kerneltrap(void)
{
  uint64 sepc = r_sepc();
  uint64 sstatus = r_sstatus();
  uint64 scause = r_scause();
  if (scause == SCAUSE_TIMER) {
    clockintr();
  } else {
    kprintf("kerneltrap: %s scause=%p sepc=%p stval=%p\n", excname(scause),
            scause, sepc, r_stval());
    panic("unexpected trap in the kernel");
  }
  w_sepc(sepc);
  w_sstatus(sstatus);
}
