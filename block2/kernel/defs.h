#ifndef GLASSOS_DEFS_H
#define GLASSOS_DEFS_H
#include "types.h"
#include "param.h"

struct proc;
struct context;
struct trapframe;

// uart.c
void uart_putc(int c);
void uart_puts(const char *s);
int uart_getc(void);
void uartinit(void);

// printf.c
extern int trace_enabled;
void kprintf(const char *fmt, ...);
void trace(const char *fmt, ...);
void bootlog(const char *who, const char *chapter, const char *fmt, ...);
void panic(const char *s) __attribute__((noreturn));

// sbi.c
void sbi_set_timer(uint64 t);
void sbiinit(uint64 hartid, uint64 dtb);
void sbi_shutdown(void) __attribute__((noreturn));

// string.c
void *memset(void *dst, int c, uint64 n);
void *memcpy(void *dst, const void *src, uint64 n);
void *memmove(void *dst, const void *src, uint64 n);
int strcmp(const char *a, const char *b);
int strlen(const char *s);
void safestrcpy(char *dst, const char *src, int n);

// kalloc.c
extern int nfreepages;
void kinit(void);
void *kalloc(void);
void kfree(void *pa);

// vm.c
extern pagetable_t kernel_pt;
void kvminit(void);
void kvmuse(pagetable_t pt);
pagetable_t uvmcreate(void);
void uvmfree(pagetable_t pt);
int uvmcopy(pagetable_t old, pagetable_t new);
int uvmmap(pagetable_t pt, uint64 va, int perm);
void uvmunmap(pagetable_t pt, uint64 from, uint64 to);
pte_t *walk(pagetable_t pt, uint64 va, int alloc);
int copyout(pagetable_t pt, uint64 dstva, const void *src, uint64 len);
int copyout_raw(pagetable_t pt, uint64 dstva, const void *src, uint64 len);
int copyin(pagetable_t pt, void *dst, uint64 srcva, uint64 len);
int copyinstr(pagetable_t pt, char *dst, uint64 srcva, uint64 max);

// proc.c
extern int gate_closed;
extern int release_pending;
struct proc *myproc(void);
void procinit(void);
void userinit(void);
void scheduler(void) __attribute__((noreturn));
void sched(void);
void yield(int why);
void sleep(void *chan, const char *why);
void wakeup(void *chan);
void wake_timers(void);
void make_runnable(struct proc *p, int why);
int kfork(void);
void kexit(int status) __attribute__((noreturn));
int kwait(uint64 addr);
void release_held(void);
struct proc *findproc(int pid);
void procdump(void);

// vmspace.c
extern int mem_lazy;
int vmfault(struct proc *p, uint64 va, int need);
void userfault(struct proc *p, uint64 scause, uint64 va);
long vmsbrk(long n);
long vmctl(int key, long a, long b);
int vmmap(int pid);
int vtop(int pid, uint64 va);

// swap.c
extern int mem_frames;
void swapinit(void);
int swapfault(struct proc *p, uint64 va);
void swapforget(struct proc *p);
void swaprelease(struct proc *p, uint64 from, uint64 to);
void swapfreeslot(uint64 slot);
pte_t swapdup(pte_t pte);
void swapstats(struct proc *p);
long swapctl(int key, long a, long b);
void swaptracepolicy(void);
void swapcool(struct proc *p);
int vmtracked(void);

// seg.c
struct region;
struct segtab;
struct seg;
extern int mem_seg, bb_pages;
void seginit(void);
int inarena(uint64 pa);
void segfreeall(pagetable_t pt);
uint64 segpa(struct seg *s, uint64 va);
int segconvert(pagetable_t pt, struct region *rg, int mode, int bbpages, struct segtab *t);
int segsbrk(struct proc *p, uint64 end);
int segcompact(void);
void segshowmode(void);
long segctl(int key, long a, long b);

// tlb.c
extern int tlb_size;
void tlbinit(void);
void tlbref(struct proc *p, uint64 va);
void tlbswitch(struct proc *p);
void tlbinval(struct proc *p, uint64 va);
void tlbforget(struct proc *p);
void tlbstats(struct proc *p);
void tlbshow(void);
long tlbctl(int key, long a, long b);

// exec.c
int kexec(struct proc *p, const char *path, char **argv);

// swtch.S
void swtch(struct context *old, struct context *new);

// trap.c
extern uint64 ticks;
void trapinit(void);
void timerinit(void);
void usertrapret(void) __attribute__((noreturn));

// syscall.c
void syscall(void);

// console.c
int console_read(uint64 dst, int n);
void console_poll(void);

// sched.c
void sched_init(void);
void progsinit(void);
long sched_ctl(int key, long a, long b);

#endif
