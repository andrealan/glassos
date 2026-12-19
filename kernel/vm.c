// Memoria virtuale con Sv39 (OSTEP cap. 18-20).
//
// Nel blocco 1 la paginazione è solo l'infrastruttura che serve a fork():
// ogni processo ha il proprio spazio di indirizzamento.
// Il blocco 2 la renderà visibile (vmmap, page fault, swap).
//
// Organizzazione della tabella radice (512 voci da 1 GB ciascuna):
//   indice 0: dispositivi (UART...), gigapagina del kernel, senza bit U
//   indice 1: memoria utente, pagine da 4 KB
//   indice 2: RAM, gigapagina del kernel con mappatura identica (VA = PA)
#include "defs.h"
#include "riscv.h"

pagetable_t kernel_pt;

void kvminit(void)
{
  kernel_pt = kalloc();
  kernel_pt[0] = PA2PTE(0) | PTE_V | PTE_R | PTE_W | PTE_A | PTE_D;
  kernel_pt[2] = PA2PTE(0x80000000UL) | PTE_V | PTE_R | PTE_W | PTE_X | PTE_A | PTE_D;
  kvmuse(kernel_pt);
}

void kvmuse(pagetable_t pt)
{
  w_satp(MAKE_SATP(pt));
  sfence_vma();
}

// Trova la PTE di livello 0 per va, creando le tabelle intermedie se alloc.
static pte_t *walk(pagetable_t pt, uint64 va, int alloc)
{
  for (int level = 2; level > 0; level--) {
    pte_t *pte = &pt[PX(level, va)];
    if (*pte & PTE_V) {
      if (*pte & (PTE_R | PTE_W | PTE_X))
        return 0;   // gigapagina del kernel: non è memoria utente
      pt = (pagetable_t)PTE2PA(*pte);
    } else {
      if (!alloc)
        return 0;
      pagetable_t n = kalloc();
      if (!n)
        return 0;
      *pte = PA2PTE(n) | PTE_V;
      pt = n;
    }
  }
  return &pt[PX(0, va)];
}

pagetable_t uvmcreate(void)
{
  pagetable_t pt = kalloc();
  if (!pt)
    return 0;
  pt[0] = kernel_pt[0];
  pt[2] = kernel_pt[2];
  return pt;
}

// Alloca una pagina fisica e la mappa all'indirizzo utente va.
int uvmmap(pagetable_t pt, uint64 va, int perm)
{
  if (va < USER_BASE || va >= USER_TOP)
    return -1;
  pte_t *pte = walk(pt, va, 1);
  if (!pte || (*pte & PTE_V))
    return -1;
  void *mem = kalloc();
  if (!mem)
    return -1;
  *pte = PA2PTE(mem) | perm | PTE_V | PTE_A | PTE_D;
  return 0;
}

static void freetree(pagetable_t t, int level)
{
  for (int i = 0; i < 512; i++) {
    pte_t pte = t[i];
    if (!(pte & PTE_V))
      continue;
    if (level == 0)
      kfree((void *)PTE2PA(pte));
    else
      freetree((pagetable_t)PTE2PA(pte), level - 1);
  }
  kfree(t);
}

// Libera tutta la memoria utente e la tabella radice.
void uvmfree(pagetable_t pt)
{
  if (pt[1] & PTE_V)
    freetree((pagetable_t)PTE2PA(pt[1]), 1);
  kfree(pt);
}

static int copytree(pagetable_t src, pagetable_t dst, int level)
{
  for (int i = 0; i < 512; i++) {
    pte_t pte = src[i];
    if (!(pte & PTE_V))
      continue;
    void *mem = kalloc();
    if (!mem)
      return -1;
    if (level == 0) {
      memmove(mem, (void *)PTE2PA(pte), PGSIZE);
      dst[i] = PA2PTE(mem) | PTE_FLAGS(pte);
    } else {
      dst[i] = PA2PTE(mem) | PTE_V;
      if (copytree((pagetable_t)PTE2PA(pte), mem, level - 1) < 0)
        return -1;
    }
  }
  return 0;
}

// fork(): copia pagina per pagina la memoria utente (il copy-on-write è un esercizio futuro).
int uvmcopy(pagetable_t old, pagetable_t new)
{
  if (!(old[1] & PTE_V))
    return 0;
  pagetable_t t = kalloc();
  if (!t)
    return -1;
  new[1] = PA2PTE(t) | PTE_V;
  return copytree((pagetable_t)PTE2PA(old[1]), t, 1);
}

// Indirizzo fisico della pagina utente che contiene va, controllando i permessi.
static uint64 userpage(pagetable_t pt, uint64 va, int need)
{
  if (va < USER_BASE || va >= USER_TOP)
    return 0;
  pte_t *pte = walk(pt, va, 0);
  if (!pte || !(*pte & PTE_V) || (*pte & need) != need)
    return 0;
  return PTE2PA(*pte);
}

// Il kernel vede tutta la RAM a indirizzi fisici, quindi copia
// attraverso l'indirizzo fisico della pagina utente.
static int copyto(pagetable_t pt, uint64 dstva, const void *src, uint64 len, int need)
{
  const char *s = src;
  while (len > 0) {
    uint64 va0 = PGROUNDDOWN(dstva);
    uint64 pa = userpage(pt, va0, need);
    if (!pa)
      return -1;
    uint64 n = PGSIZE - (dstva - va0);
    if (n > len)
      n = len;
    memmove((void *)(pa + (dstva - va0)), s, n);
    len -= n;
    s += n;
    dstva += n;
  }
  return 0;
}

int copyout(pagetable_t pt, uint64 dstva, const void *src, uint64 len)
{
  return copyto(pt, dstva, src, len, PTE_U | PTE_W);
}

// Come copyout ma ignora il permesso di scrittura: serve a exec per caricare il codice.
int copyout_raw(pagetable_t pt, uint64 dstva, const void *src, uint64 len)
{
  return copyto(pt, dstva, src, len, PTE_U);
}

int copyin(pagetable_t pt, void *dst, uint64 srcva, uint64 len)
{
  char *d = dst;
  while (len > 0) {
    uint64 va0 = PGROUNDDOWN(srcva);
    uint64 pa = userpage(pt, va0, PTE_U | PTE_R);
    if (!pa)
      return -1;
    uint64 n = PGSIZE - (srcva - va0);
    if (n > len)
      n = len;
    memmove(d, (void *)(pa + (srcva - va0)), n);
    len -= n;
    d += n;
    srcva += n;
  }
  return 0;
}

int copyinstr(pagetable_t pt, char *dst, uint64 srcva, uint64 max)
{
  for (uint64 i = 0; i < max; i++) {
    if (copyin(pt, &dst[i], srcva + i, 1) < 0)
      return -1;
    if (dst[i] == 0)
      return 0;
  }
  return -1;
}
