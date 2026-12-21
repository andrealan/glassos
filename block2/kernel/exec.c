// exec() (OSTEP ch. 5): replaces the process's memory with a new program.
//
// There is no file system yet (it arrives in block 5): user programs are
// ELF files embedded in the kernel image (see build/userprogs.S).
#include "defs.h"
#include "riscv.h"
#include "proc.h"
#include "elf.h"
#include "../include/syscall.h"

struct progent {
  const char *name;
  const char *start, *end;
};
extern struct progent progtab[];

static const struct progent *findprog(const char *name)
{
  for (struct progent *e = progtab; e->name; e++)
    if (strcmp(e->name, name) == 0)
      return e;
  return 0;
}

void progsinit(void)
{
  char names[96];
  int n = 0, count = 0;
  for (struct progent *e = progtab; e->name; e++, count++) {
    for (const char *s = e->name; *s && n < (int)sizeof(names) - 2; s++)
      names[n++] = *s;
    names[n++] = ' ';
  }
  names[n > 0 ? n - 1 : 0] = 0;
  bootlog("exec", "ch. 5", "%d programs in .rodata: %s", count, names);
}

int kexec(struct proc *p, const char *path, char **argv)
{
  const struct progent *prog = findprog(path);
  if (!prog)
    return -1;
  const char *img = prog->start;
  Elf64_Ehdr *eh = (Elf64_Ehdr *)img;
  if (eh->magic != ELF_MAGIC)
    return -1;

  pagetable_t pt = uvmcreate();
  if (!pt)
    return -1;
  struct region rg[NREGION];
  memset(rg, 0, sizeof(rg));
  uint64 top = 0;   // end of the loaded segments: the heap starts after it
  // With base and bounds the address space is small: the stack is at its top.
  uint64 stop = mem_seg == SEG_BB ? USER_BASE + (uint64)bb_pages * PGSIZE : USER_TOP;
  struct segtab segs;
  segs.mode = SEG_OFF;

  // Load the program's segments.
  for (int i = 0; i < eh->phnum; i++) {
    Elf64_Phdr *ph = (Elf64_Phdr *)(img + eh->phoff + i * eh->phentsize);
    if (ph->type != PT_LOAD || ph->memsz == 0)
      continue;
    if (ph->memsz < ph->filesz || ph->vaddr < USER_BASE ||
        ph->vaddr + ph->memsz > stop - USTACK_PAGES * PGSIZE)
      goto bad;
    int perm = PTE_U;
    if (ph->flags & PF_R) perm |= PTE_R;
    if (ph->flags & PF_W) perm |= PTE_W;
    if (ph->flags & PF_X) perm |= PTE_X;
    for (uint64 va = PGROUNDDOWN(ph->vaddr); va < ph->vaddr + ph->memsz; va += PGSIZE)
      if (uvmmap(pt, va, perm) < 0)
        goto bad;
    // the part past filesz (.bss) stays zero: kalloc zeroes pages
    if (copyout_raw(pt, ph->vaddr, img + ph->off, ph->filesz) < 0)
      goto bad;
    // The segment becomes a region: code (x), data (w) or rodata.
    struct region *r = &rg[(perm & PTE_X) ? RG_CODE : (perm & PTE_W) ? RG_DATA : RG_RODATA];
    if (r->start == r->end)
      r->start = ph->vaddr;
    r->end = ph->vaddr + ph->memsz;
    r->perm = perm & (PTE_R | PTE_W | PTE_X);
    if (r->end > top)
      top = r->end;
  }
  // The heap starts empty on the page after the program; sbrk() moves its end.
  rg[RG_HEAP].start = rg[RG_HEAP].end = PGROUNDUP(top);
  rg[RG_HEAP].perm = PTE_R | PTE_W;
  rg[RG_STACK].start = stop - USTACK_PAGES * PGSIZE;
  rg[RG_STACK].end = stop;
  rg[RG_STACK].perm = PTE_R | PTE_W;
  rg[RG_GUARD].start = rg[RG_STACK].start - PGSIZE;   // never mapped
  rg[RG_GUARD].end = rg[RG_STACK].start;
  if (mem_seg == SEG_BB)   // the whole block is mapped: no guard page is possible
    rg[RG_GUARD].start = rg[RG_GUARD].end;

  // User stack at the top of the address space.
  for (int i = 1; i <= USTACK_PAGES; i++)
    if (uvmmap(pt, stop - i * PGSIZE, PTE_U | PTE_R | PTE_W) < 0)
      goto bad;

  // Copy the arguments onto the stack: first the strings, then the argv array.
  uint64 sp = stop;
  uint64 ustack[MAXARG + 1];
  int argc;
  for (argc = 0; argv[argc]; argc++) {
    if (argc >= MAXARG)
      goto bad;
    int len = strlen(argv[argc]) + 1;
    sp = (sp - len) & ~0xFUL;
    if (copyout(pt, sp, argv[argc], len) < 0)
      goto bad;
    ustack[argc] = sp;
  }
  ustack[argc] = 0;
  sp = (sp - (argc + 1) * sizeof(uint64)) & ~0xFUL;
  if (copyout(pt, sp, ustack, (argc + 1) * sizeof(uint64)) < 0)
    goto bad;

  // Base and bounds or segments: the pages move to contiguous blocks.
  if (mem_seg && segconvert(pt, rg, mem_seg, bb_pages, &segs) < 0)
    goto bad;

  // Trace: EXEC pid=.. name=.. args=a,b,c
  char args[96];
  int n = 0;
  args[0] = 0;
  for (int i = 1; i < argc; i++) {
    for (char *s = argv[i]; *s && n < (int)sizeof(args) - 2; s++)
      args[n++] = *s;
    if (i < argc - 1 && n < (int)sizeof(args) - 2)
      args[n++] = ',';
    args[n] = 0;
  }

  // Point of no return: replace the old memory.
  pagetable_t old = p->pagetable;
  p->pagetable = pt;
  memmove(p->rg, rg, sizeof(rg));
  p->segs = segs;
  p->nfaults = 0;
  swapforget(p);      // the old heap's frames are free again
  p->refs = p->hits = p->misses = 0;
  p->tlbhits = p->tlbmisses = 0;
  p->nfuture = 0;
  uint64 ksp = p->tf.kernel_sp;
  memset(&p->tf, 0, sizeof(p->tf));
  p->tf.kernel_sp = ksp;
  p->tf.epc = eh->entry;
  p->tf.sp = sp;
  p->tf.a0 = argc;   // main(argc, argv)
  p->tf.a1 = sp;
  safestrcpy(p->name, path, sizeof(p->name));
  if (p == myproc())
    kvmuse(pt);       // the old table was the active one
  if (old)
    uvmfree(old);
  trace("EXEC pid=%d name=%s args=%s", p->pid, p->name, args);
  return argc;

bad:
  uvmfree(pt);
  return -1;
}
