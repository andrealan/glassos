# GlassOS, blocco 2: la memoria

*[English](README.md) | Italiano*

Il blocco 2 di [GlassOS](../README.it.md) (lezioni 4-9, capitoli 13-23 di
OSTEP): la virtualizzazione della memoria. Contiene tutto il
[blocco 1](../block1/README.it.md) (processi, trap, le cinque politiche di
scheduling, le demo) più le parti nuove.

Questa cartella è autonoma: tutti i comandi si danno da qui (`cd block2`).
L'installazione è descritta nel [README principale](../README.it.md#requisiti).

**Stato:**

| Lezione | Argomento | OSTEP | Stato |
|---|---|---|---|
| 4 | Spazio di indirizzamento, API della memoria | cap. 13-14 | fatto |
| 5 | Base & bounds, segmentazione | cap. 15-16 | fatto |
| 6 | Gestione dello spazio libero | cap. 17 | previsto |
| 7 | Paginazione, tabelle multilivello | cap. 18, 20 | fatto |
| 8 | TLB | cap. 19 | fatto |
| 9 | Swap: meccanismi e politiche | cap. 21-22 | fatto |

- [Uso](#uso)
- [Che cosa c'è di nuovo](#che-cosa-cè-di-nuovo)
- [Dispensa sugli internals](docs/internals-block2.it.md): regioni, `sbrk` e `malloc`, page fault, `vtop` e dimensione delle tabelle delle pagine, il TLB, swap e politiche di rimpiazzamento, base & bounds e segmentazione; con domande di ripasso e risposte

## Uso

```bash
make qemu
make demo D=demos/address-space.txt
```

### Le demo

| Demo | Lezione | Che cosa mostra |
|---|---|---|
| `address-space.txt` | 4 | le regioni di un processo, `mem & mem` (stesso indirizzo, interi diversi), accessi non validi spiegati, stack overflow, heap eager e lazy |
| `segmentation.txt` | 5 | base & bounds (nessuna protezione dentro il blocco, spazio libero sprecato), segmenti con la loro tabella e i loro permessi, frammentazione esterna e compattazione |
| `paging.txt` | 7 | `vtop` su codice, stack, un indirizzo non mappato e il kernel; dimensione della tabella delle pagine mentre lo heap cresce, confrontata con una tabella lineare |
| `tlb.txt` | 8 | l'array del §19.2 (70% di hit), la dimensione del TLB trovata come nell'homework del cap. 19, context switch con flush o ASID |
| `swap.txt` | 9 | FIFO, LRU, OPT, clock e random sull'esempio del cap. 22 e su un ciclo, con l'output di `paging-policy.py` ricostruito da `tools/paging.py` |
| `thrashing.txt` | 9 | due job i cui working set stanno in 6 frame e non in 4: 90% contro 0% di hit, il tempo quasi triplica |

Tutte le [demo del blocco 1](../block1/README.it.md#le-demo) funzionano anche qui, con gli stessi risultati.

### Comandi nuovi della shell

| Comando | Effetto |
|---|---|
| `vm` | mostra le impostazioni della memoria |
| `vm lazy=0\|1` | pagine dello heap allocate da `sbrk` (0, default) o al primo accesso (1) |
| `vmmap [PID]` | regioni, pagine presenti e dimensione della tabella delle pagine di un processo (default: la shell) |
| `vtop PID INDIRIZZO` | traduce un indirizzo virtuale livello per livello (in esadecimale, `0x...`) |
| `vm frames=N` | dà alle pagine dello heap N frame fisici, il resto va nello swap (0 = swap spento, default) |
| `vm replace=fifo\|lru\|opt\|clock\|random` | politica di rimpiazzamento |
| `vm disk=T` | ogni page-in o page-out costa T tick; `vm seed=N` fissa il seme di `random` |
| `vm tlb=N` | accende un modello di TLB con N voci per le pagine dello heap (0 = spento, default) |
| `vm tlbreplace=lru\|fifo\|random asid=0\|1` | rimpiazzamento nel TLB; ASID (1) o flush a ogni context switch (0) |
| `vm seg=off\|bb\|on [asize=KB]` | come vengono messi in memoria i prossimi programmi: paginazione (default), base & bounds (spazio di indirizzamento di asize KB), segmenti |
| `segs [PID]` | tabella dei segmenti di un processo; senza PID, la mappa della memoria dei segmenti |
| `xlate PID INDIRIZZO` | traduce un indirizzo con base & bounds o con la tabella dei segmenti |
| `compact` | sposta i segmenti uno accanto all'altro (compattazione) |
| `vmstat [PID]` | riferimenti, hit, miss e hit rate dello swap e del TLB (di tutti i processi, o di uno) |

I [comandi del blocco 1](../block1/README.it.md#i-comandi-della-shell) (`sched`, `trace`, `ps`, ...) non cambiano.

### Programmi nuovi

| Programma | Che cosa fa |
|---|---|
| `mem [N]` | `mem.c` dei capitoli 2 e 13: un intero nello heap, il suo indirizzo, incrementato N volte |
| `heap KB [TOUCH]` | allarga lo heap di KB kilobyte, ne tocca TOUCH, stampa la propria mappa |
| `fault null\|code\|kernel\|heap` | un accesso non valido fatto apposta (`null.c` del capitolo 14 e altro) |
| `stack` | ricorsione finché lo stack arriva alla pagina di guardia |
| `refs 0,1,2,...` / `refs loop N R` | tocca le pagine dello heap nell'ordine dato (il `-a` di `paging-policy.py`) |
| `tlb N [R]` / `tlb sweep MAX [R]` / `tlb array N SIZE OFF` | hit rate del TLB: N pagine, una sweep su 1, 2, 4, ... pagine, o l'array del §19.2 |
| `seginfo` | la propria base & bounds o tabella dei segmenti, e alcuni dei suoi indirizzi tradotti |
| `hold KB T [W [compact]]` | aspetta W tick, prende KB di heap, li tiene per T tick: riempie la memoria dei segmenti |
| `wset N R` | un job con un working set di N pagine, R giri, 1 tick di CPU per pagina |

## Che cosa c'è di nuovo

- **Regioni** (`kernel/vmspace.c`, `struct region` in `kernel/proc.h`): ogni
  processo conosce il suo codice, rodata, dati, heap, pagina di guardia e stack.
- **`sbrk`** e **`malloc`/`free`** utente (`user/umalloc.c`, la free list di K&R).
- **Page fault gestiti**: allocazione lazy dello heap, e un messaggio chiaro
  per segmentation fault, protection fault e stack overflow.
- **`vmmap`** e **`vtop`**: lo spazio di indirizzamento e la tabella delle
  pagine, visibili dalla shell.
- **Swap** (`kernel/swap.c`, `kernel/replace.c`): un limite ai frame, un
  dispositivo di swap, page-in e page-out, cinque politiche di rimpiazzamento
  come plugin, una latenza del disco che blocca il processo.
- **Base & bounds e segmenti** (`kernel/seg.c`): blocchi contigui da 1 MB di
  memoria dei segmenti, first fit; segmenti che crescono o si spostano, compattazione.
- **Modello del TLB** (`kernel/tlb.c`): N voci, LRU / FIFO / random, flush
  o ASID a un context switch, invalidazione quando lo swap manda fuori una pagina.
- **Eventi della traccia** `SBRK`, `FAULT`, `REF`, `EVICT`, `VMPOLICY`, `TLB`, `TLBFLUSH`, `SEGMOVE`, `SEGFAIL`, `COMPACT`;
  `tools/paging.py` trasforma `REF` nell'output di `paging-policy.py`.

L'elenco completo dei file modificati è nella
[dispensa, appendice A](docs/internals-block2.it.md#appendice-a-file-nuovi-e-modificati).
Il [laboratorio sulle chiamate di sistema](../block1/docs/lab-syscall.it.md)
del blocco 1 funziona anche qui: i numeri 15-19 restano liberi.
