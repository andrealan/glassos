// exec() (OSTEP cap. 5): sostituisce la memoria del processo con un nuovo programma.
//
// Non c'è ancora un file system (arriva nel blocco 5): i programmi utente
// sono file ELF incorporati nell'immagine del kernel (vedi build/userprogs.S).
#include "defs.h"
#include "riscv.h"
#include "proc.h"
#include "elf.h"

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

  // Carica i segmenti del programma.
  for (int i = 0; i < eh->phnum; i++) {
    Elf64_Phdr *ph = (Elf64_Phdr *)(img + eh->phoff + i * eh->phentsize);
    if (ph->type != PT_LOAD || ph->memsz == 0)
      continue;
    if (ph->memsz < ph->filesz || ph->vaddr < USER_BASE ||
        ph->vaddr + ph->memsz > USER_TOP - USTACK_PAGES * PGSIZE)
      goto bad;
    int perm = PTE_U;
    if (ph->flags & PF_R) perm |= PTE_R;
    if (ph->flags & PF_W) perm |= PTE_W;
    if (ph->flags & PF_X) perm |= PTE_X;
    for (uint64 va = PGROUNDDOWN(ph->vaddr); va < ph->vaddr + ph->memsz; va += PGSIZE)
      if (uvmmap(pt, va, perm) < 0)
        goto bad;
    // la parte oltre filesz (.bss) resta a zero: kalloc azzera le pagine
    if (copyout_raw(pt, ph->vaddr, img + ph->off, ph->filesz) < 0)
      goto bad;
  }

  // Stack utente in cima allo spazio di indirizzamento.
  for (int i = 1; i <= USTACK_PAGES; i++)
    if (uvmmap(pt, USER_TOP - i * PGSIZE, PTE_U | PTE_R | PTE_W) < 0)
      goto bad;

  // Copia gli argomenti sullo stack: prima le stringhe, poi l'array argv.
  uint64 sp = USER_TOP;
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

  // Traccia: EXEC pid=.. name=.. args=a,b,c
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

  // Punto di non ritorno: sostituisci la vecchia memoria.
  pagetable_t old = p->pagetable;
  p->pagetable = pt;
  uint64 ksp = p->tf.kernel_sp;
  memset(&p->tf, 0, sizeof(p->tf));
  p->tf.kernel_sp = ksp;
  p->tf.epc = eh->entry;
  p->tf.sp = sp;
  p->tf.a0 = argc;   // main(argc, argv)
  p->tf.a1 = sp;
  safestrcpy(p->name, path, sizeof(p->name));
  if (p == myproc())
    kvmuse(pt);       // la vecchia tabella era quella attiva
  if (old)
    uvmfree(old);
  trace("EXEC pid=%d name=%s args=%s", p->pid, p->name, args);
  return argc;

bad:
  uvmfree(pt);
  return -1;
}
