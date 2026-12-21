*[English](internals-block2.md) | Italiano*

# GlassOS, blocco 2: dispensa sugli internals

> Tutti i comandi si danno dalla cartella `block2` del repository.

Il blocco 2 porta GlassOS dalla virtualizzazione della CPU a quella della
**memoria** (OSTEP, capitoli 13-23). Il blocco 2 contiene tutto il blocco 1:
processi, trap, scheduler e demo funzionano come prima, e la
[dispensa del blocco 1](../../block1/docs/internals-block1.it.md) resta il
riferimento per quelle parti. Questa dispensa descrive solo ciò che è nuovo.

**Stato:** le lezioni 4 (spazio di indirizzamento e API della memoria), 5
(base & bounds, segmentazione), 7 (paginazione e tabelle multilivello), 8 (il
TLB) e 9 (swap e politiche di rimpiazzamento) sono pronte, e con la lezione 6
(la gestione dello spazio libero) il blocco 2 è completo. Le sezioni seguono l'ordine in cui
i meccanismi sono costruiti, non quello del libro: il TLB viene dopo lo swap
perché il suo modello usa un meccanismo dello swap (§5.3), e base & bounds e
segmentazione vengono per ultimi perché GlassOS li costruisce sulla
paginazione (§7.1).

## Indice

0. [Che cosa cambia rispetto al blocco 1](#0-che-cosa-cambia-rispetto-al-blocco-1)
1. [Lo spazio di indirizzamento: le regioni](#1-lo-spazio-di-indirizzamento-le-regioni-cap-13) (cap. 13)
2. [L'API della memoria: `sbrk` e `malloc`](#2-lapi-della-memoria-sbrk-e-malloc-cap-14) (cap. 14)
3. [I page fault](#3-i-page-fault-cap-14-e-21) (cap. 14 e 21)
4. [La paginazione vista da dentro: `vtop`](#4-la-paginazione-vista-da-dentro-vtop-cap-18-e-20) (cap. 18 e 20)
5. [Lo swap: meccanismi e politiche](#5-lo-swap-meccanismi-e-politiche-cap-21-e-22) (cap. 21 e 22)
6. [Il TLB](#6-il-tlb-cap-19) (cap. 19)
7. [Base & bounds e segmentazione](#7-base--bounds-e-segmentazione-cap-15-e-16) (cap. 15 e 16)
8. [La gestione dello spazio libero](#8-la-gestione-dello-spazio-libero-cap-17) (cap. 17)
9. [Domande di ripasso](#9-domande-di-ripasso)

Appendici: [A. File nuovi e modificati](#appendice-a-file-nuovi-e-modificati) ·
[B. Chiamate di sistema, chiavi e eventi nuovi](#appendice-b-chiamate-di-sistema-chiavi-ed-eventi-nuovi)

## 0. Che cosa cambia rispetto al blocco 1

Nel blocco 1 la memoria era solo l'infrastruttura che serve a `fork`: ogni
processo aveva la sua tabella delle pagine, `exec` caricava il programma e
uno stack di 16 KB, e qualunque accesso sbagliato uccideva il processo con un
messaggio generico.

Nel blocco 2 il kernel **sa che cosa c'è nello spazio di indirizzamento** di
ogni processo, e lo mostra:

| Prima (blocco 1) | Ora (blocco 2) |
|---|---|
| la memoria di un processo è quella caricata da `exec`, e basta | il processo può crescere: `sbrk` sposta la fine dello heap, `malloc` la usa |
| la tabella delle pagine è l'unica descrizione della memoria | le **regioni** dicono che cosa *può* esserci, la tabella che cosa c'è *adesso* |
| un page fault uccide sempre il processo | un page fault può essere normale: il kernel alloca la pagina e il programma continua (**allocazione lazy**) |
| "load page fault": nessuna spiegazione | il kernel dice perché: nessuna regione, permesso sbagliato, stack esaurito |
| la tabella delle pagine si guarda solo con gdb | `vmmap` mostra regioni e pagine, `vtop` mostra la traduzione livello per livello |
| un processo può usare tutta la memoria libera | con `vm frames=N` lo heap ha N frame: le altre pagine vanno nello **swap**, e una politica di rimpiazzamento sceglie quali |
| il TLB è invisibile | con `vm tlb=N` un **modello del TLB** conta hit e miss delle pagine dello heap |
| solo paginazione | con `vm seg=bb` o `seg=on` i nuovi programmi usano **base & bounds** o **segmenti**, costruiti su memoria contigua |
| `malloc` è una scatola chiusa | `falloc` mostra la lista libera di un heap vero, con le politiche e l'output di `malloc.py`; `vm fit=` sceglie la politica della memoria dei segmenti |

Le righe di avvio del blocco 2 hanno quattro righe in più:

```
[boot] vm       ch. 13-16 regions: code rodata data heap guard stack; heap allocated by sbrk
[boot] swap     ch. 21-22 swap device: 1024 slots of 4 KB (4 MB) in RAM; policies: fifo lru opt clock random
[boot] tlb      ch. 19    software TLB model, off: up to 64 entries, lru fifo random, asid
[boot] seg      ch. 15-17 segment memory 0x87aff000-0x87bff000 (1024 KB) for base and bounds and segments
```

## 1. Lo spazio di indirizzamento: le regioni (cap. 13)

> **In breve.** OSTEP cap. 13 (lo spazio di indirizzamento) e 16 (l'idea di segmento).
> File: `kernel/proc.h` (`struct region`), `kernel/exec.c`, `kernel/vmspace.c`.
> Comando: `vmmap [PID]`.

### 1.1 L'idea

Il capitolo 13 descrive lo spazio di indirizzamento come un insieme di parti:
il codice, lo heap che cresce verso l'alto, lo stack che cresce verso il
basso, e in mezzo uno spazio libero. GlassOS rende questo disegno una
struttura dati: ogni processo ha sei **regioni**, ciascuna con un inizio,
una fine e dei permessi.

```c
enum { RG_CODE, RG_RODATA, RG_DATA, RG_HEAP, RG_GUARD, RG_STACK, NREGION };
struct region {
  uint64 start, end;        // [start, end); vuota se start == end
  int perm;                 // PTE_R, PTE_W, PTE_X
};
// in struct proc:
  struct region rg[NREGION];   // lo heap finisce a rg[RG_HEAP].end, il "break"
  int nfaults;                 // page fault risolti allocando una pagina
```

Le regioni sono la versione software dei **segmenti** del capitolo 16: una
base, un limite e dei permessi. La differenza è che qui non sono l'hardware a
tradurre gli indirizzi (lo fa sempre la paginazione Sv39): servono al kernel
per decidere che cosa fare quando un accesso fallisce (§3).

### 1.2 Come è fatto lo spazio di un processo

```
 0x80000000 ┌─────────────────────┐ USER_TOP
            │ stack, 16 KB   rw-  │ 4 pagine, allocate da exec
 0x7fffc000 ├─────────────────────┤
            │ guardia, 4 KB  ---  │ mai mappata: chi la tocca ha esaurito lo stack
 0x7fffb000 ├─────────────────────┤
            │                     │
            │   spazio libero     │ lo heap può crescere fin qui
            │                     │
            ├─────────────────────┤ ← il "break": fine dello heap, la sposta sbrk
            │ heap           rw-  │ parte vuoto, sulla pagina dopo il programma
            ├─────────────────────┤
            │ data e bss     rw-  │ ┐
            │ rodata         r--  │ ├ i segmenti PT_LOAD del file ELF
            │ codice         r-x  │ ┘
 0x40001000 ├─────────────────────┤
            │ (non mappata)       │
 0x40000000 └─────────────────────┘ USER_BASE
```

`kexec` costruisce le regioni mentre carica il programma: ogni segmento ELF
diventa la regione `code` (se eseguibile), `data` (se scrivibile) o `rodata`.
Lo heap parte vuoto sulla pagina dopo l'ultimo segmento; stack e guardia sono
fissi in cima. `kfork` copia le regioni insieme alla memoria.

### 1.3 Come osservarlo: `vmmap`

```
glass$ vmmap
pid 2 (sh): page table 0x87be8000, heap eager
REGION  START       END         PERM  PAGES  PRESENT  SWAPPED
code    0x40001000  0x400023e2  r-x   2      2        0
rodata  0x40003000  0x40003af8  r--   1      1        0
data    0x40004000  0x40004098  rw-   1      1        0
heap    0x40005000  0x40005000  rw-   0      0        0
guard   0x7fffb000  0x7fffc000  ---   1      0        0
stack   0x7fffc000  0x80000000  rw-   4      4        0
present pages: 8 (32 KB), in swap: 0; page faults resolved: 0
page table: 4 pages (16 KB) = 1 root + 1 level-1 + 2 level-0
a linear table for the same 1 GB would take 262144 entries x 8 bytes = 2048 KB
```

- `PAGES` è quante pagine copre la regione; `PRESENT` quante sono davvero
  nella tabella delle pagine. Per ora coincidono, tranne guardia e heap lazy (§3).
  `SWAPPED` conta le pagine nello swap (§5): sempre 0 finché lo swap è spento.
- `END` è preciso al byte: il codice della shell finisce a `0x400023e2`, a metà
  della seconda pagina.
- La prima riga dice come viene allocato lo heap: `eager` (da `sbrk`), `lazy`
  (§3.3), `managed by swap` (§5), `tracked by the TLB model` (§6),
  `in the base and bounds block` o `a segment` (§7).
- Le ultime due righe riguardano la tabella delle pagine (§4.3).

Con `vmmap PID` si guarda un altro processo; `vmmap` da solo mostra la shell.

## 2. L'API della memoria: `sbrk` e `malloc` (cap. 14)

> **In breve.** OSTEP cap. 14 (l'API della memoria) e 17 (la free list).
> File: `kernel/vmspace.c` (`vmsbrk`), `user/umalloc.c`.
> Programmi: `mem`, `heap`.

### 2.1 L'idea

Un programma chiede memoria con `malloc`, che è una funzione di libreria, non
una chiamata di sistema. La libreria, a sua volta, chiede al kernel di
allargare lo heap con `sbrk` (o `mmap`, in Linux). GlassOS ha le stesse due
metà.

### 2.2 `sbrk`: spostare la fine dello heap

```c
void *sbrk(long n);   // sposta la fine dello heap di n byte; restituisce la fine vecchia
```

`vmsbrk` controlla che la nuova fine resti tra l'inizio dello heap e la
guardia dello stack, poi:

- con `n > 0` e allocazione **eager** (il default): alloca e mappa subito
  tutte le pagine nuove;
- con `n > 0` e allocazione **lazy** (`vm lazy=1`): sposta solo la fine e non
  alloca niente. Le pagine arriveranno al primo accesso, con un page fault (§3.3);
- con `n < 0`: libera le pagine oltre la nuova fine;
- con `n = 0`: restituisce la fine attuale, senza cambiarla.

Ogni chiamata produce l'evento `SBRK pid=.. old=.. new=..` nella traccia.

### 2.3 `malloc` e `free`

`user/umalloc.c` è la free list di Kernighan e Ritchie, una sessantina di
righe:

- i blocchi liberi formano una lista circolare ordinata per indirizzo; ogni
  blocco comincia con un'intestazione di 16 byte (puntatore al successivo e
  dimensione);
- `malloc` sceglie il primo blocco abbastanza grande, partendo da dove si è
  fermata la ricerca precedente (**next fit**, vedi §8.1), e lo divide,
  dando al programma la *coda* del blocco;
- `free` rimette il blocco nella lista e lo unisce ai vicini liberi
  (**coalescing**);
- se nessun blocco basta, `morecore` chiede almeno 4 KB al kernel con `sbrk`.

Le politiche del capitolo 17 (first, best, worst fit, l'ordine della lista,
il coalescing) si provano con `falloc`, che ha le opzioni e l'output del
simulatore `malloc.py` (§8).

### 2.4 Come osservarlo

Il programma `mem` è `mem.c` dei capitoli 2 e 13: alloca un intero, ne
stampa l'indirizzo e lo incrementa ogni secondo.

```
glass$ mem 3 & mem 3
(3) address pointed to by p: 0x40004ff0
(4) address pointed to by p: 0x40004ff0
(3) p: 1
(4) p: 1
...
```

Due processi, **lo stesso indirizzo virtuale**, due interi diversi: ognuno ha
il suo spazio di indirizzamento. L'indirizzo `0x40004ff0` è alla fine della
prima pagina dello heap perché `malloc` consegna la coda del blocco da 4 KB
ottenuto da `sbrk`.

Il programma `heap KB [TOUCH]` allarga lo heap di KB kilobyte, scrive un byte
ogni 4 KB nei primi TOUCH kilobyte e stampa la propria mappa.

## 3. I page fault (cap. 14 e 21)

> **In breve.** OSTEP cap. 14 (errori comuni con la memoria), 21 (il page fault).
> File: `kernel/vmspace.c` (`fault`, `userfault`, `vmfault`), `kernel/trap.c`, `kernel/vm.c` (`userpage`).
> Programmi: `fault`, `stack`, `heap`.

### 3.1 L'idea

Un page fault è la trap che l'hardware solleva quando la traduzione di un
indirizzo fallisce: la pagina non è nella tabella, oppure non ha il permesso
richiesto (scrivere su una pagina di sola lettura), oppure non ha il bit U.
Il capitolo 21 spiega che un page fault non è necessariamente un errore: è il
modo in cui il sistema operativo scopre che serve una pagina che non ha
ancora caricato. Il kernel decide quale dei due casi è guardando le regioni.

### 3.2 La decisione

`usertrap` passa i page fault (`scause` 12, 13, 15) a `userfault`, che chiama
`fault()`:

```
              indirizzo in una regione?
               │no                    │sì
               ▼                      ▼
     segmentation fault      è la guardia dello stack?
                               │sì               │no
                               ▼                 ▼
                       stack overflow   la regione permette l'accesso?
                                          │no                │sì
                                          ▼                  ▼
                                  protection fault   la pagina c'è già?
                                                      │sì          │no
                                                      ▼            ▼
                                              protection fault   alloca la pagina,
                                              (bit della PTE)    sfence.vma, riprova
```

Se la pagina viene allocata, `userfault` ritorna e `usertrapret` riporta il
programma **alla stessa istruzione** (`sepc` non viene incrementato, a
differenza delle chiamate di sistema): questa volta la traduzione riesce.
Altrimenti il kernel stampa il motivo e termina il processo.

### 3.3 Allocazione lazy

Con `vm lazy=1`, `sbrk` non alloca niente: lo heap cresce solo come regione.
La prima volta che il programma tocca una pagina, il page fault trova
l'indirizzo dentro la regione `heap` e alloca la pagina. È la **demand
zero** del capitolo 21 (Linux fa così per tutto lo heap e lo stack).

```
glass$ vm lazy=1
glass$ heap 64 8
...
heap    0x40004000  0x40014000  rw-   16     2
present pages: 9 (36 KB); page faults resolved: 2
```

64 KB di heap, solo 8 KB toccati: 2 pagine su 16. Con `heap 65536 0` il
processo ha 64 MB di heap e nessuna pagina in più. Con `trace on` si vedono
gli eventi:

```
@ t=107 cpu=0 SBRK pid=4 old=0x40004000 new=0x40007000
@ t=107 cpu=0 FAULT pid=4 va=0x40004000 region=heap type=lazy
@ t=107 cpu=0 FAULT pid=4 va=0x40005000 region=heap type=lazy
@ t=107 cpu=0 FAULT pid=4 va=0x40006000 region=heap type=lazy
```

**Anche il kernel può causare il "fault".** Se un programma passa a `read`
o `wait` un buffer nello heap che non ha ancora toccato, il kernel trova la
pagina assente in `copyout`. Non c'è una trap, perché il kernel copia
attraverso l'indirizzo fisico (dispensa del blocco 1, §6.8): `userpage` in
`kernel/vm.c` chiama `vmfault`, che fa lo stesso lavoro di un page fault. Nella
traccia l'evento ha `from=kernel`.

### 3.4 Gli errori, spiegati

Il programma `fault` fa apposta un accesso sbagliato:

| Comando | Che cosa fa | Messaggio del kernel |
|---|---|---|
| `fault null` | legge l'indirizzo 0 | `no region contains this address (segmentation fault)` |
| `fault code` | scrive dentro `main` | `region code is r-x (protection fault)` |
| `fault kernel` | legge `0x80200000`, il kernel | `no region contains this address (segmentation fault)` |
| `fault heap` | legge una pagina oltre la fine dello heap | `no region contains this address (segmentation fault)` |
| `stack` | ricorsione da 1 KB per chiamata | `guard page below the stack (stack overflow)` |

Due casi meritano attenzione:

- **`fault kernel`:** l'indirizzo `0x80200000` è mappato in ogni tabella
  (la gigapagina della RAM), ma senza bit U. L'hardware solleva un page fault
  perché il programma è in U-mode; il kernel non trova nessuna regione.
- **`stack`:** lo stack è di 16 KB e ogni chiamata ne usa circa 1 KB: alla
  quindicesima chiamata la scrittura cade nella pagina di guardia. Senza
  guardia, lo stack scenderebbe in silenzio nello heap, corrompendolo.

## 4. La paginazione vista da dentro: `vtop` (cap. 18 e 20)

> **In breve.** OSTEP cap. 18 (paginazione) e 20 (tabelle multilivello).
> File: `kernel/vmspace.c` (`vtop`, `vmmap`), `kernel/vm.c` (`walk`), `kernel/riscv.h`.
> Comandi: `vtop PID INDIRIZZO`, `vmmap`.

### 4.1 L'idea

Il capitolo 18 traduce un indirizzo dividendolo in numero di pagina virtuale
(VPN) e offset, e cercando il VPN in una tabella. Il capitolo 20 divide il
VPN in più parti, una per livello, così le parti di tabella che non servono
non esistono. Sv39 ha tre livelli: un indirizzo di 39 bit è
`VPN[2] | VPN[1] | VPN[0] | offset`, con 9 + 9 + 9 + 12 bit.

### 4.2 `vtop`: la traduzione passo per passo

`vtop` rifà in software la traduzione dell'hardware e stampa ogni passo:

```
glass$ vtop 2 0x7ffffff0
pid 2 (sh), virtual address 0x7ffffff0
  VPN[2] = 1   VPN[1] = 511   VPN[0] = 511   offset = 0xff0
  level 2: table 0x87be8000 [  1] = 0x0000000021ef9c01 V---------  -> table 0x87be7000
  level 1: table 0x87be7000 [511] = 0x0000000021ef8401 V---------  -> table 0x87be1000
  level 0: table 0x87be1000 [511] = 0x0000000021ef80d7 VRW-U-AD--  -> page 0x87be0000
  physical address 0x87be0ff0
```

- Ogni riga è un accesso a memoria che l'hardware fa per tradurre: tre
  accessi per ogni indirizzo, ed è per questo che serve il TLB (lezione 8).
- I bit sono `V R W X U G A D`, più `T S`, due bit che l'hardware lascia al
  software e che usa lo swap (§5.2). Una PTE con solo `V` punta alla tabella del
  livello sotto; una con `R`, `W` o `X` è una **foglia** e punta alla pagina.
- La PTE contiene il numero della pagina fisica spostato di 10 bit:
  `0x21ef80d7 >> 10 << 12 = 0x87be0000`.

Altri casi utili:

| Indirizzo | Che cosa si vede |
|---|---|
| `0x40001000` | il codice: foglia `VR-XU-AD--` |
| `0x50000000` | nessuna regione: la tabella di livello 1 ha la voce 128 vuota, `not valid` |
| `0x80200000` | il kernel: foglia già al livello 2, una **gigapagina** senza bit U |

### 4.3 Tabelle più piccole: i numeri

Le ultime righe di `vmmap` contano le pagine usate dalla tabella e le
confrontano con una tabella lineare per lo stesso gigabyte di spazio utente
(262144 pagine × 8 byte = 2 MB). Misure reali, con `vm lazy=1`:

| Programma | Heap | Pagine presenti | Tabella delle pagine |
|---|---|---|---|
| `heap 4 4` | 4 KB | 8 | 4 pagine = 16 KB |
| `heap 4096 4096` | 4 MB, tutti toccati | 1031 | 6 pagine = 24 KB |
| `heap 65536 0` | 64 MB, nessuno toccato | 7 | 4 pagine = 16 KB |
| `heap 65536 65536` | 64 MB, tutti toccati | 16391 | 36 pagine = 144 KB |

Una tabella di livello 0 copre 2 MB (512 pagine): la tabella cresce con la
memoria **usata**, non con quella possibile. Anche con 64 MB pieni, 144 KB
contro i 2048 KB di una tabella lineare.

## 5. Lo swap: meccanismi e politiche (cap. 21 e 22)

> **In breve.** OSTEP cap. 21 (lo swap: i meccanismi) e 22 (le politiche).
> File: `kernel/swap.c`, `kernel/swap.h`, `kernel/replace.c`, `kernel/vmspace.c` (`fault`).
> Comandi: `vm frames=N replace=P disk=T seed=S`, `vmstat [PID]`. Programmi: `refs`, `wset`.
> Strumento: `tools/paging.py`, che `run.sh` chiama da solo.

### 5.1 L'idea

Finora ogni pagina dello heap aveva il suo frame di memoria fisica, finché
c'era memoria libera. Il capitolo 21 permette allo spazio di indirizzamento di
essere **più grande della memoria fisica**: le pagine che non ci stanno vanno
su un *dispositivo di swap*, e tornano con un page fault quando servono. Il
capitolo 22 si chiede quale pagina mandare via quando la memoria è piena: la
**politica di rimpiazzamento**.

In GlassOS il limite si fissa a mano, così bastano poche pagine per vedere
succedere tutto:

```
glass$ vm frames=3 replace=lru disk=0
memory: lazy=0 (heap pages allocated at the first access)
swap: frames=3 replace=lru disk=0
```

- `frames=N` dà alle pagine di heap di **tutti** i processi N frame fisici
  (al massimo 256). `frames=0` (il default) spegne lo swap: il blocco 2
  funziona come nel §3.
- `replace=` sceglie la politica: `fifo`, `lru`, `opt`, `clock`, `random`.
- `disk=T`: ogni page-in o page-out costa T tick (§5.7). `seed=S` fissa il
  seme di `random`.

Lo swap gestisce solo lo heap: codice, dati e stack restano in memoria, così
i conteggi sono quelli dei riferimenti del programma, come negli homework di
OSTEP. Con `frames` > 0 lo heap è sempre lazy: `sbrk` non alloca niente.

All'avvio:

```
[boot] swap     ch. 21-22 swap device: 1024 slots of 4 KB (4 MB) in RAM; policies: fifo lru opt clock random
```

Il "disco" sono 4 MB di RAM messi da parte all'avvio (`swapslot[]`): un disco
vero arriva nel blocco 4. La sua lentezza si simula con `disk=T`.

### 5.2 Dove sta una pagina: la PTE

Una pagina dello heap può essere in tre stati. Il kernel li scrive nella PTE,
usando due dei bit che RISC-V lascia al software (8 e 9, la `T` e la `S` di
`vtop`):

| Stato | PTE | `vtop` |
|---|---|---|
| mai toccata | 0 | `not valid` |
| in memoria (residente) | `TRK` + il PPN del frame; `V` solo se è la pagina "calda" | `VRW-U-ADT-` o `-RW-U-ADT-` |
| nello swap | `SWAP` + il **numero dello slot** al posto del PPN; `V` = 0 | `-RW-U-AD-S` |

È il *present bit* del capitolo 21: con `V` = 0 l'hardware solleva un page
fault, e il kernel trova la posizione della pagina nella PTE stessa, come
dice il libro (l'indirizzo sul disco va dove starebbe il PFN).

I frame sono descritti dalla **tabella dei frame** (`frames[]` in
`kernel/swap.h`): per ogni frame, il processo e la pagina che lo usano,
quando è stata caricata (`loaded`), quando è stata usata l'ultima volta
(`lastref`) e il bit `use` per il clock. Le politiche leggono solo questa
tabella.

### 5.3 Vedere ogni riferimento: la pagina "calda"

LRU ha bisogno di sapere **ogni** volta che una pagina viene usata, ma
l'hardware non dice niente quando una traduzione riesce. L'hardware vero
accende il bit A (accessed), che l'algoritmo del clock legge; per confrontare
GlassOS con `paging-policy.py` riferimento per riferimento serve di più.

La soluzione: delle pagine di heap residenti di ogni processo, **una sola è
valida** nella tabella, quella "calda" (`p->hot`). Passare a un'altra pagina
provoca un fault anche se la pagina è in memoria. Il kernel conta il
riferimento (**hit**), rende invalida la pagina vecchia e valida la nuova, e
il programma continua. Finché il programma resta sulla stessa pagina, non
paga niente.

Costa una trap ogni volta che il programma cambia pagina, e dà la sequenza
esatta dei riferimenti (la *reference stream*) su cui lavora il simulatore
di OSTEP.

### 5.4 Il page fault, dallo swap

Quando lo swap è attivo, `fault()` (§3.2) passa i fault dello heap a
`swapfault()`:

```
          la PTE ha TRK? (la pagina è in memoria)
           │sì                          │no
           ▼                            ▼
  hit: lastref, use = 1          miss: c'è un frame libero?
  diventa la pagina calda         │no                         │sì
                                  ▼                           │
                     repl->pick() sceglie una vittima         │
                     page-out: contenuto → slot libero,       │
                     PTE ← SWAP + slot, frame libero          │
                                  └──────────────┬────────────┘
                                                 ▼
                          la PTE ha SWAP? page-in: slot → frame, slot liberato
                          altrimenti una pagina di zeri (demand zero)
                          PTE ← TRK + frame; diventa la pagina calda
                          disk > 0: il processo aspetta il disco
```

Ogni riferimento dà un evento `REF`, ogni page-out un `EVICT`:

```
@ t=7 cpu=0 REF pid=3 page=0 miss victim=- mem=0
@ t=7 cpu=0 REF pid=3 page=1 miss victim=- mem=0,1
@ t=7 cpu=0 EVICT pid=3 page=0 slot=0
@ t=7 cpu=0 REF pid=3 page=2 miss victim=0 mem=1,2
```

`page` conta le pagine dall'inizio dello heap, come le numera
`paging-policy.py`. `mem` elenca i frame nell'ordine della politica (per LRU
dal meno al più recentemente usato, altrimenti in ordine di caricamento). Una
pagina di un altro processo compare come `pid:pagina`.

Il resto del kernel sa dello swap in pochi punti:

- **`fork`** (`copytree` in `kernel/vm.c`): le pagine del figlio gestite
  dallo swap vengono copiate in slot nuovi (`swapdup`). Il figlio le porta in
  memoria con dei page fault, quando servono.
- **`exit` ed `exec`**: `swapforget` libera i frame; `freetree` libera gli
  slot delle pagine nello swap.
- **`sbrk` con argomento negativo**: `swaprelease` libera frame e slot.
- **`copyin`/`copyout`**: `userpage` chiama `vmfault`, che gestisce anche lo
  swap. Se un programma fa `wait(&status)` con `status` nello swap, il kernel
  riporta in memoria la pagina per scriverci il risultato.

### 5.5 Le politiche

Le cinque politiche sono plugin, come gli scheduler del blocco 1: una
`struct repl_policy { name, pick }` in `kernel/replace.c`. `pick` guarda la
tabella dei frame e restituisce la vittima.

| Politica | Vittima | OSTEP |
|---|---|---|
| `fifo` | la pagina caricata per prima (`loaded` più piccolo) | §22.3 |
| `lru` | la pagina usata meno di recente (`lastref` più piccolo) | §22.5 |
| `opt` | la pagina che servirà più avanti nel futuro (Belady) | §22.2 |
| `clock` | una lancetta gira sui frame: con `use` = 1 la pagina ha una seconda possibilità e `use` torna a 0; la prima con `use` = 0 è la vittima | §22.8 |
| `random` | una pagina qualunque (generatore xorshift, `vm seed=N`) | §22.4 |

**OPT deve conoscere il futuro.** Come faceva SJF nel blocco 1, è il
programma a dirlo al kernel in anticipo: `refs` passa la sua lista di pagine
con `sysctl(SC_FUTURE, lista, n)`, e `opt_pick` cerca il prossimo uso di ogni
pagina a partire dal riferimento corrente. Le pagine degli altri processi
contano come "mai più usate". A parità vince la pagina caricata per ultima,
come in `paging-policy.py`.

### 5.6 La demo: GlassOS contro `paging-policy.py`

`refs` tocca le pagine del suo heap nell'ordine dato:

```
refs 0,1,2,0,1,3,0,3,1,2,1    le pagine, in ordine (l'esempio del cap. 22)
refs loop 5 4                 le pagine 0..4, quattro volte (il carico "looping")
```

`tools/run.sh demos/swap.txt` esegue l'esempio del capitolo 22 con ogni
politica e 3 frame. Poi `tools/paging.py` ricostruisce dagli eventi `REF`
l'output di `paging-policy.py -c` e stampa il comando equivalente:

```
== Experiment 2: replace=lru frames=3, pid 4 ==
Access: 0  MISS LRU ->          [0] <- MRU Replaced:- [Hits:0 Misses:1]
Access: 1  MISS LRU ->       [0, 1] <- MRU Replaced:- [Hits:0 Misses:2]
Access: 2  MISS LRU ->    [0, 1, 2] <- MRU Replaced:- [Hits:0 Misses:3]
Access: 0  HIT  LRU ->    [1, 2, 0] <- MRU Replaced:- [Hits:1 Misses:3]
Access: 1  HIT  LRU ->    [2, 0, 1] <- MRU Replaced:- [Hits:2 Misses:3]
Access: 3  MISS LRU ->    [0, 1, 3] <- MRU Replaced:2 [Hits:2 Misses:4]
...
FINALSTATS hits 6   misses 5   hitrate 54.55

Same experiment in OSTEP (vm-beyondphys-policy):
  ./paging-policy.py -a 0,1,2,0,1,3,0,3,1,2,1 -p LRU -C 3 -c
```

I risultati (hit rate, misurati):

| Carico | FIFO | LRU | OPT | Clock | Random |
|---|---|---|---|---|---|
| `0,1,2,0,1,3,0,3,1,2,1`, 3 frame | 36.36 | 54.55 | 54.55 | 36.36 | 45.45 |
| `loop 5 4`, 4 frame | 0 | 0 | 60 | 0 | 45 |

- **FIFO, LRU e OPT sono identici** a `paging-policy.py`, riga per riga.
- **Clock** in `paging-policy.py` sceglie a caso quali pagine guardare;
  GlassOS ha una lancetta vera. Su questi carichi ogni pagina viene riusata
  prima che la lancetta torni da lei, quindi i bit `use` sono tutti accesi e
  clock dà lo stesso risultato di FIFO. Si confronta l'andamento, non ogni
  riferimento.
- **Random** usa un generatore diverso: stesso ordine di grandezza, scelte
  diverse.
- **Il loop** è il caso del §22.6: con una pagina in meno del ciclo, LRU e
  FIFO buttano fuori sempre la pagina che serve subito dopo (0%), mentre OPT
  tiene il 60% e perfino random fa meglio di LRU.

`vmstat` mostra i totali di tutti i processi (dall'ultimo `vm frames=` o
`replace=`), e `vmstat PID` quelli di un processo. Dopo la demo del
thrashing (§5.7):

```
glass$ vmstat
60 references, 0 hits, 60 misses, hit rate 0.00%
page-ins 54, page-outs 56; frames 0/4; swap slots 0/1024
```

### 5.7 Il thrashing e il costo del disco

Con `disk=T`, ogni page-in e ogni page-out blocca il processo per T tick
(`BLOCK why=swap` nella traccia, `w` nel Gantt), e intanto gira un altro
processo. È il §21.3: mentre un processo aspetta il disco, la CPU va a un
altro.

`wset N R` è un job con un working set di N pagine: le gira R volte, usando
un tick di CPU per pagina. `demos/thrashing.txt` ne lancia due, con 3 pagine
ciascuno, in round robin:

```
vm frames=6 replace=lru disk=2      i due working set ci stanno: 6 pagine
wset 3 10 & wset 3 10
vm frames=4                         non ci stanno: 4 frame per 6 pagine
wset 3 10 & wset 3 10
```

| Frame | Hit rate | Finiscono entrambi a | CPU usata |
|---|---|---|---|
| 6 | 90% (solo i primi 3 riferimenti sono miss) | t = 60 | 60 tick |
| 4 | 0%: ogni riferimento è un miss | t = 170 | 60 tick |

Con 4 frame i due job si rubano le pagine a vicenda: ogni pagina portata in
memoria viene buttata fuori prima di essere riusata. Il lavoro di CPU è lo
stesso, ma il tempo quasi triplica e se ne va ad aspettare il disco. È il
**thrashing** (§22.10): i working set dei processi in esecuzione non stanno
in memoria. I rimedi del libro sono eseguire meno processi (*admission
control*) o comprare memoria: qui, `wset 3 10` da solo con 4 frame torna al 90%.

## 6. Il TLB (cap. 19)

> **In breve.** OSTEP cap. 19 (paginazione: traduzioni più veloci, il TLB).
> File: `kernel/tlb.c`, `kernel/swap.c` (`swapfault`), `kernel/proc.c` (`scheduler`), `kernel/vm.c` (`kvmuse`).
> Comandi: `vm tlb=N tlbreplace=P asid=0|1`, `vmstat`. Programmi: `tlb`, `wset`.

### 6.1 L'idea

`vtop` (§4.2) mostra il prezzo della paginazione: ogni indirizzo costa tre
accessi alla tabella delle pagine prima dell'accesso vero. Il **TLB** è una
piccola cache di traduzioni dentro la CPU: con un hit la traduzione è
immediata, con un miss si percorre la tabella e la traduzione entra nel TLB,
al posto di un'altra.

In RISC-V il TLB è **gestito dall'hardware** (OSTEP §19.3): a un miss è la
CPU stessa a percorrere la tabella Sv39, come in x86. Al kernel resta un
solo compito: quando cambia una PTE o la tabella delle pagine, deve dire alla
CPU che le traduzioni vecchie non valgono più, con l'istruzione `sfence.vma`.
GlassOS lo fa dopo ogni modifica a una PTE (page fault, `sbrk`, swap) e in
`kvmuse`, a ogni context switch: GlassOS non usa il campo ASID di `satp`,
quindi un cambio di processo svuota tutto il TLB.

### 6.2 Perché un modello, e come vede gli accessi

Il TLB che QEMU emula non si può osservare: nessuna istruzione dice se una
traduzione è stata un hit o un miss, e i tempi di QEMU non hanno niente a che
fare con una CPU vera (l'homework del capitolo misura i tempi su una
macchina vera). Per questo GlassOS ha un **modello software** di TLB, in
`kernel/tlb.c`, per le pagine dello heap (come un TLB dei dati: codice e
stack non si contano).

Il modello vede gli accessi con il trucco dello swap (§5.3): delle pagine di
heap di ogni processo solo quella "calda" è valida, quindi ogni cambio di
pagina dà un fault e `swapfault()` chiama `tlbref()`. Gli accessi di fila
alla stessa pagina sono sempre hit, perché la voce è appena stata usata:
basta contare i cambi di pagina.

Per restare esatto il modello rispetta una regola: **una pagina calda valida
è sempre nel TLB**. Quando una voce esce dal TLB (rimpiazzamento, flush,
page-out), la sua pagina smette di essere valida nella tabella, così il
prossimo accesso dà un fault e il modello conta un miss.

```
glass$ vm tlb=8
memory: lazy=0 (heap pages allocated at the first access)
swap: frames=0 (no limit: swap off) replace=fifo disk=0
tlb: 8 entries, replace=lru, asid=0 (flush on every context switch)
```

- `tlb=N`: voci del modello (al massimo 64; 0 = spento, il default).
- `tlbreplace=lru|fifo|random`: chi esce quando il TLB è pieno (§19.7).
- `asid=0|1`: se le voci portano l'ASID del processo (§6.5).

All'avvio:

```
[boot] tlb      ch. 19    software TLB model, off: up to 64 entries, lru fifo random, asid
```

### 6.3 Località spaziale: l'array del §19.2

L'esempio del libro scorre un array di 10 interi su pagine di 16 byte.
`tlb array N SIZE OFF` fa lo stesso con pagine di 4 KB: scalando tutto di
256, gli elementi diventano di 1024 byte e l'array comincia a 1024 byte
dall'inizio di una pagina.

```
glass$ tlb array 10 1024 1024
array of 10 elements of 1024 bytes, from byte 1024 of page 0
  a[0]  page 0  miss
  a[1]  page 0  hit
  a[2]  page 0  hit
  a[3]  page 1  miss
  ...
  a[7]  page 2  miss
  a[8]  page 2  hit
  a[9]  page 2  hit
 pages  accesses  misses  hit rate  memory accesses per access
     3        10       3   70.00%     1.90
```

Miss, hit, hit, miss, hit, hit, hit, miss, hit, hit: 70%, come nel libro.
L'ultima colonna è il costo: ogni accesso è un accesso alla memoria, più tre
per ogni miss (il percorso della tabella). Senza TLB sarebbe 4.

### 6.4 La dimensione del TLB: l'homework del cap. 19

L'homework misura, su una macchina vera, il tempo per accesso al crescere
delle pagine toccate: quando le pagine superano le voci del TLB il tempo fa
un salto. `tlb sweep MAX R` fa lo stesso contando i miss invece dei
nanosecondi: un intero per pagina, R giri dopo un giro di riscaldamento, per
1, 2, 4, ... MAX pagine.

Con `vm tlb=8` (misurato):

| Pagine | Hit rate LRU | Hit rate random |
|---|---|---|
| 1, 2, 4, 8 | 100% | 100% |
| 16 | 0% | 18% |
| 32 | 0% | 2% |
| 64 | 0% | 0% |

- Il gradino sta alla dimensione del TLB: è così che l'homework la trova.
- Con LRU, appena le pagine superano le voci, l'hit rate crolla a 0: è il
  carico **looping** del §5.6, in cui LRU butta fuori sempre la pagina che
  serve subito dopo. Random peggiora più dolcemente. OSTEP §19.7 cita
  proprio questo caso.

### 6.5 Context switch e ASID

Il TLB contiene traduzioni di uno spazio di indirizzamento: la pagina 0 dello
heap del processo 3 e la pagina 0 del processo 4 hanno lo stesso VPN e frame
diversi. OSTEP §19.5 dà due soluzioni: svuotare il TLB a ogni cambio, o
marcare ogni voce con un **ASID** (address space identifier). Con `asid=0`
il modello svuota il TLB a ogni cambio (evento `TLBFLUSH`); con `asid=1` una
voce vale solo per il processo con il suo ASID (in GlassOS, il pid).

`demos/tlb.txt` esegue due `wset 4 20` (4 pagine ciascuno, una pagina per
tick) in round robin:

| Configurazione | Hit rate di ciascun job |
|---|---|
| `tlb=8 asid=0`, `q=1` | 0%: a ogni tick un cambio, a ogni cambio un flush |
| `tlb=8 asid=0`, `q=10` | 60%: un flush ogni 10 tick, poi 4 miss per riempire |
| `tlb=8 asid=1`, `q=1` | 95%: le 8 pagine dei due ci stanno, solo i primi 4 miss |
| `tlb=4 asid=1`, `q=1` | 0%: gli ASID non fanno spazio, 8 pagine in 4 voci |

`vmstat` riassume:

```
glass$ vmstat
TLB 160 lookups, 152 hits, 8 misses, hit rate 95.00%
context switches 164, TLB flushes 0
```

### 6.6 Swap e TLB insieme

Quando lo swap manda fuori una pagina, la traduzione nel TLB non vale più:
`evict()` chiama `tlbinval()` (su un multiprocessore sarebbe un *TLB
shootdown*). Lo stesso succede quando `sbrk` riduce lo heap e quando un
processo termina.

I due possono essere attivi insieme (`vm frames=3 tlb=4`). I conteggi sono
diversi: lo swap conta i riferimenti del programma, il TLB conta anche gli
accessi dopo un flush. Per esempio, con `disk=1` il processo aspetta il
disco, gira la shell, e al ritorno il TLB è stato svuotato: un miss del TLB
in più sulla stessa pagina, mentre per lo swap è sempre lo stesso
riferimento.

| Evento | Quando |
|---|---|
| `TLB pid= page= hit` / `miss victim=pid:pagina\|-` | ogni ricerca nel modello |
| `TLBFLUSH pid=` | flush a un context switch (`asid=0`) |
| `TLBPOLICY size= replace= asid=` | a `vm tlb=` |

## 7. Base & bounds e segmentazione (cap. 15 e 16)

> **In breve.** OSTEP cap. 15 (traduzione degli indirizzi: base e bounds) e 16 (segmentazione).
> File: `kernel/seg.c`, `kernel/seg.h`, `kernel/exec.c`, `kernel/vmspace.c` (`vmsbrk`, i messaggi).
> Comandi: `vm seg=off|bb|on asize=KB`, `segs [PID]`, `xlate PID INDIRIZZO`, `compact`. Programmi: `seginfo`, `hold`.

### 7.1 L'idea, e come la realizza GlassOS con la paginazione

Il capitolo 15 riloca un intero processo con due registri: ogni indirizzo si
traduce come `fisico = virtuale + base`, dopo aver controllato che
`virtuale < bounds`. Il capitolo 16 dà a ogni **segmento** (codice, heap,
stack) la sua coppia di registri: i segmenti possono stare ovunque in
memoria, lo spazio libero tra heap e stack non occupa memoria fisica, e ogni
segmento ha i suoi permessi.

La MMU di RISC-V fa solo paginazione: non ha registri base e bounds né una
tabella dei segmenti. GlassOS ottiene lo stesso comportamento con la
paginazione. Ogni segmento riceve un blocco di memoria fisica **contigua**,
e le sue pagine sono mappate in ordine, così che

```
indirizzo fisico = base + (indirizzo virtuale - inizio del segmento)
```

esattamente come lo calcolerebbe il registro base. Oltre la dimensione del
segmento non c'è mappatura: l'accesso dà un fault, ed è il controllo dei
bounds. Qui la tabella delle pagine riproduce soltanto quello che
calcolerebbe l'hardware dei cap. 15-16, e `xlate` lo mostra, indirizzo per
indirizzo.

I blocchi vengono dalla **memoria dei segmenti**: 1 MB di RAM contigua messo
da parte all'avvio e assegnato first fit (il primo buco abbastanza grande),
a meno che `vm fit=` non scelga un'altra politica (§8.6):

```
[boot] seg      ch. 15-17 segment memory 0x87aff000-0x87bff000 (1024 KB) for base and bounds and segments
```

`vm seg=` vale per i programmi lanciati dopo: la shell continua a usare la
paginazione. I segmenti non si combinano con lo swap e il modello del TLB
(`frames` e `tlb` devono essere 0).

### 7.2 Base & bounds

```
glass$ vm seg=bb asize=64
segments: base and bounds, address space 64 KB (asize=)
glass$ seginfo
pid 3 (seginfo): base and bounds
  base 0x87aff000  bounds 0x10000 (64 KB)  virtual 0x40000000-0x40010000
-- main (code)
pid 3 (seginfo), virtual address 0x40001a08
  offset = 0x40001a08 - 0x40000000 = 0x1a08  < bounds 0x10000: ok
  physical = base 0x87aff000 + 0x1a08 = 0x87b00a08
  page table: 0x87b00a08 (the same)
...
-- 1 MB into the address space
pid 3 (seginfo), virtual address 0x40100000
  offset = 0x40100000 - 0x40000000 = 0x100000  >= bounds 0x10000: out of bounds, exception
```

- Lo spazio di indirizzamento è di `asize` KB (64 di default, al massimo
  1024): il codice in basso, lo stack in cima (`0x40010000`), lo heap in
  mezzo, come nella Figura 15.1. Lo spazio utente comincia a `0x40000000`,
  quindi l'offset è `virtuale - 0x40000000`: per il processo del libro
  partirebbe da 0.
- **Lo spazio libero costa memoria.** `vmmap` lo conta:

  ```
  glass$ heap 16 16
  ...
  base and bounds: 16 pages allocated, 5 of them in no region (unused: page 0, the free space between heap and stack)
  ```

  È lo spreco che il cap. 15.5 fa notare e che porta alla segmentazione.
- **Nessuna protezione dentro il blocco.** Tutto è mappato `rwx`: `fault
  heap` legge oltre la fine dello heap e `fault code` scrive dentro `main`,
  ed entrambi dicono `still alive?`. Non c'è neanche la pagina di guardia
  sotto lo stack: uno stack overflow finirebbe in silenzio nello heap. Si
  fermano solo gli indirizzi oltre i bounds.
- Lo heap non può crescere oltre lo stack: `heap 64 64` fallisce, perché
  tutto lo spazio di indirizzamento è di 64 KB.

### 7.3 La segmentazione

```
glass$ vm seg=on
glass$ seginfo
pid 7 (seginfo): segmentation
SEGMENT  VIRTUAL                BASE        SIZE    GROWS     PROT
code     0x40001000-0x40003000  0x87aff000    8 KB  positive  r-x
heap     0x40003000-0x40005000  0x87b05000    8 KB  positive  rw-
stack    0x7fffc000-0x80000000  0x87b05000   16 KB  negative  rw-
```

È la tabella dei segmenti delle Figure 16.3-16.5. Il segmento code contiene
il codice e i dati in sola lettura, il segmento heap i dati e lo heap
(cresce con `sbrk`), il segmento stack lo stack, che **cresce verso il
basso**: la sua base è l'indirizzo fisico della cima, e un indirizzo al suo
interno ha un offset negativo rispetto alla cima:

```
pid 7 (seginfo), virtual address 0x7fffff3c
  segment stack, grows negative: offset = 0x7fffff3c - 0x80000000 = -0xc4, |offset| <= size 0x4000
  physical = base 0x87b05000 - 0xc4 = 0x87b04f3c
```

Il libro sceglie il segmento con i bit alti dell'indirizzo; GlassOS cerca il
segmento il cui intervallo lo contiene, e il risultato è lo stesso.

Qui bounds e permessi funzionano:

| Programma | Base & bounds | Segmentazione |
|---|---|---|
| `fault heap` | `read 0`, `still alive?` | `in no segment, or beyond its size (segmentation fault)` |
| `fault code` | la scrittura riesce | `segment code is r-x (protection fault)` |
| `stack` | finirebbe nello heap | `below the stack segment (stack overflow)` |

Lo spazio libero tra heap e stack ora non occupa memoria. Ed è da qui che
viene il nome "segmentation fault": un accesso fuori da tutti i segmenti.

### 7.4 Un segmento che cresce, e la frammentazione esterna

`sbrk` fa crescere il segmento heap (`segsbrk`). Se le pagine subito dopo il
suo blocco sono libere, cresce sul posto; altrimenti il kernel cerca un buco
abbastanza grande, ci copia il segmento e ne cambia la base (evento
`SEGMOVE`): il processo non se ne accorge, cambia solo la sua traduzione. Se
nessun buco è abbastanza grande, `sbrk` fallisce (evento `SEGFAIL`), **anche
se la memoria libera nel complesso basterebbe**. È la **frammentazione
esterna** (cap. 16.6).

`demos/segmentation.txt` la mostra con `hold KB T W`, che aspetta W tick,
prende KB di heap e li tiene per T tick. Quattro processi prendono 200 KB
ciascuno, due terminano dopo 10 tick, e a t=30 un quinto chiede 300 KB:

```
pid 14: sbrk(300 KB) failed: no hole is big enough
segment memory 0x87aff000-0x87bff000: 256 pages of 4 KB, first fit
  0x87aff000  jjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjj.......
  0x87b3f000  ..................................................llllllllllllll
  0x87b7f000  lllllllllllllllllllllllllllllllllllllllllll.....................
  0x87bbf000  ....................................nnnnnnn.....................
  ...
free: 540 KB in 3 holes, the largest 228 KB
```

Ogni carattere è una pagina: la lettera è il processo (`a` = pid 1, `j` = pid
10), `.` è libera. Ci sono 540 KB liberi, ma il buco più grande è di 228 KB.

La **compattazione** (`compact`, o `hold ... compact`) sposta tutti i blocchi
verso l'inizio della memoria dei segmenti, così lo spazio libero diventa un
solo buco. Per ogni blocco copia la memoria e cambia la base:

```
pid 14: compaction: 64 pages moved
pid 14: 300 KB of heap
  0x87aff000  jjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjjlllllll
  0x87b3f000  llllllllllllllllllllllllllllllllllllllllllllllllllnnnnnnnnnnnnnn
  0x87b7f000  nnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnnn
  0x87bbf000  nnnn............................................................
free: 240 KB in 1 hole, the largest 240 KB
```

64 pagine copiate per soddisfare una richiesta: la compattazione funziona, ma
costa, e il libro propone invece politiche di posizionamento migliori
(first fit, best fit, worst fit: §8).

### 7.5 Fork, exec ed exit

- `exec` costruisce il programma con pagine normali, poi `segconvert` dà a
  ogni segmento il suo blocco, ci copia le pagine e libera le vecchie. Se un
  blocco non ci sta, `exec` fallisce e resta il programma vecchio.
- `fork` di un processo segmentato fa lo stesso per il figlio: stessi
  indirizzi virtuali (`mem & mem` stampa lo stesso indirizzo), blocchi
  diversi.
- I blocchi appartengono a una tabella delle pagine: `uvmfree` li libera
  (`segfreeall`) quando il processo termina o cambia programma. `freetree`
  non restituisce a `kalloc` le pagine della memoria dei segmenti.

| Evento | Quando |
|---|---|
| `SEGMOVE pid= seg= from= to= pages=` | un segmento si sposta (crescita dello heap o compattazione) |
| `SEGFAIL ... pages= free= largest=` | nessun buco è abbastanza grande |
| `COMPACT pages=` | dopo una compattazione: le pagine spostate |

## 8. La gestione dello spazio libero (cap. 17)

> **In breve.** OSTEP cap. 17 (la gestione dello spazio libero).
> File: `user/falloc.c`, `user/umalloc.c`, `kernel/seg.c` (`arenaalloc`). Demo: [`demos/freespace.txt`](../demos/freespace.txt).
> Comandi: `vm fit=first|best|worst|next`. Programmi: `falloc`, `hold ... show`.

### 8.1 L'idea, e i tre allocatori di GlassOS

Chi distribuisce memoria di **dimensione variabile** deve tenere traccia dei
pezzi liberi, scegliere quale usare per ogni richiesta e rimettere insieme
quelli restituiti. Se sceglie male, la memoria libera si spezza in pezzi
troppo piccoli per essere usati: la **frammentazione esterna**. Il capitolo
17 studia le politiche (best, worst, first e next fit), l'ordine della lista
e il coalescing.

GlassOS ha tre allocatori, e solo due hanno questo problema:

| Allocatore | Che cosa distribuisce | Spazio libero | Politica |
|---|---|---|---|
| `kalloc` (kernel) | pagine di 4 KB, tutte uguali | una lista di pagine | la prima della lista: va bene qualunque pagina, quindi niente frammentazione esterna |
| `malloc` (`user/umalloc.c`) | byte, in unità di 16, dentro l'heap | una lista circolare ordinata per indirizzo, dentro i blocchi liberi | **next fit**, con splitting e coalescing (K&R) |
| memoria dei segmenti (`kernel/seg.c`) | blocchi di pagine contigue per i segmenti | i buchi fra i blocchi | `vm fit=first\|best\|worst\|next` (§8.6) |

`malloc` è l'allocatore di Kernighan e Ritchie: `freep` ricorda dove si è
fermata l'ultima ricerca, e la successiva parte da lì. È il **next fit**: le
ricerche si distribuiscono su tutta la lista invece di ripassare sempre dai
pezzetti rimasti all'inizio.

### 8.2 `falloc`: una lista libera in memoria vera

Per provare le politiche del capitolo 17 GlassOS ha `falloc`, un programma
utente che gestisce un heap preso con `sbrk` con le opzioni e l'output del
simulatore dell'homework, `malloc.py`:

```
falloc [-S size] [-b base] [-H header] [-a align] [-p BEST|WORST|FIRST]
       [-l ADDRSORT|SIZESORT+|SIZESORT-|INSERT-FRONT|INSERT-BACK] [-C]
       -A +10,-0,+20,...      le operazioni, come malloc.py -A
   or  -n ops [-r range] [-P percent] [-s seed]    operazioni casuali
```

La differenza dal simulatore è che la memoria è vera:

- l'heap è di `S` **unità di 16 byte**; gli indirizzi si stampano come
  `base` + unità, così coincidono con quelli di `malloc.py`;
- la lista libera sta **dentro la memoria libera**, come in §17.2: ogni
  pezzo libero comincia con una `struct node { size, next }`, e un'unità di
  16 byte è esattamente lo spazio di un nodo. La lista non costa memoria in
  più;
- con `-H` maggiore di 0 ogni pezzo allocato comincia con una
  `struct header { size, magic }` (Figura 17.2): `free` legge lì la
  dimensione e controlla il numero magico, quindi un puntatore sbagliato
  viene rifiutato. Con `-H 0` le dimensioni stanno in una tabella, come fa
  `malloc.py`;
- i dati di ogni pezzo sono riempiti con `0xa5`, e `free` controlla che ci
  siano ancora: se la lista libera avesse sovrascritto un pezzo allocato, si
  vedrebbe.

Un'allocazione scorre la lista contando gli elementi che guarda, sceglie un
pezzo con la politica e lo **divide** (splitting): il resto rimane nella
lista allo stesso posto, oppure il pezzo esce dalla lista se va bene
esattamente. Una `free` rimette il pezzo nell'ordine scelto con `-l` e, con
`-C`, unisce i vicini nella lista che sono vicini anche in memoria.

L'output è uguale a quello di `malloc.py -c`, riga per riga: abbiamo
confrontato dieci configurazioni (le tre politiche, i cinque ordini della
lista, con e senza coalescing, intestazioni e allineamento). Ogni esecuzione
finisce con il comando per ripeterla nel simulatore:

```
Same operations in OSTEP (vm-freespace):
  ./malloc.py -S 100 -b 1000 -H 0 -a -1 -p BEST -l ADDRSORT -A +10,+20,+5,-1,+15,-0,+3,-2,+30,+8,-4,+2 -c
```

### 8.3 Best, worst e first fit sulle stesse operazioni

La demo esegue le stesse 12 operazioni su un heap di 100 unità con le tre
politiche. Le prime quattro sono uguali per tutte; le differenze cominciano
con `Alloc(15)`, quando la lista contiene un pezzo da 20 e uno da 65:

```
policy BEST:  ptr[3] = Alloc(15) returned 1010 (searched 2 elements)
              Free List [ Size 2 ]: [ addr:1025 sz:5 ][ addr:1035 sz:65 ]
policy WORST: ptr[3] = Alloc(15) returned 1035 (searched 2 elements)
              Free List [ Size 2 ]: [ addr:1010 sz:20 ][ addr:1050 sz:50 ]
policy FIRST: ptr[3] = Alloc(15) returned 1010 (searched 1 elements)
              Free List [ Size 2 ]: [ addr:1025 sz:5 ][ addr:1035 sz:65 ]
```

Il best fit prende il pezzo più piccolo che basta, il worst fit il più
grande, il first fit il primo che trova. Best e worst devono guardare tutta
la lista; il first fit si ferma prima. Alla fine:

| Politica | Ultima allocazione (`Alloc(2)`) | Lista libera finale |
|---|---|---|
| BEST | 1008, il pezzo da 2 esatto | 4 pezzi: 3, 2, 5, 35 |
| WORST | 1083, tagliato dal più grande | 5 pezzi: 10, 12, 5, 3, 15 |
| FIRST | 1000, tagliato dal primo pezzo | 5 pezzi: 1, 7, 5, 5, 27 |

Il worst fit non conserva nessun pezzo grande: tagliando sempre il più
grande, consuma proprio i pezzi che servirebbero a una richiesta grande.

### 8.4 Il coalescing

Senza coalescing la memoria restituita resta a pezzi. Con 30 unità, tre
allocazioni da 10 e tre `free`:

```
falloc -S 30 -p FIRST -A +10,+10,+10,-0,-1,-2,+25
Free List [ Size 3 ]: [ addr:1000 sz:10 ][ addr:1010 sz:10 ][ addr:1020 sz:10 ]
ptr[3] = Alloc(25) returned -1 (searched 3 elements)
```

Tutta la memoria è libera, ma la richiesta da 25 fallisce: tre pezzi da 10
non sono uno da 30. Con `-C` ogni `free` unisce il pezzo ai suoi vicini:

```
Free(ptr[1])            Free List [ Size 1 ]: [ addr:1000 sz:20 ]
Free(ptr[2])            Free List [ Size 1 ]: [ addr:1000 sz:30 ]
ptr[3] = Alloc(25) returned 1000 (searched 1 elements)
```

Il coalescing è facile quando la lista è ordinata per indirizzo
(`ADDRSORT`): i vicini in memoria sono vicini anche nella lista, e basta
guardare l'elemento successivo. Con un altro ordine l'unione non li vede.

### 8.5 1000 operazioni casuali

La demo esegue poi 1000 operazioni casuali (dimensioni da 1 a 30, metà
allocazioni e metà `free`) su un heap di 1000 unità. I numeri casuali
vengono dal generatore di `falloc`, quindi non sono quelli di
`malloc.py -s`: queste esecuzioni si confrontano fra politiche, non con il
simulatore.

| `falloc -S 1000 -n 1000 -r 30` | Fallite | Elementi guardati per allocazione | Lista libera alla fine |
|---|---|---|---|
| `-p BEST` | 35 su 531 | 105 | 188 pezzi, 663 unità libere, il più grande 20 |
| `-p WORST` | 418 su 709 | 182 | 281 pezzi, **1000** unità libere, il più grande 7 |
| `-p FIRST` | 58 su 531 | 98 | 276 pezzi, 938 unità libere, il più grande 20 |
| `-p BEST -C` | 14 su 531 | 8 | 16 pezzi, 281 unità libere, il più grande 74 |
| `-p WORST -C` | 18 su 531 | 11 | 22 pezzi, 311 unità libere, il più grande 31 |
| `-p FIRST -C` | 12 su 531 | 5 | 25 pezzi, 184 unità libere, il più grande 28 |
| `-p FIRST -l SIZESORT- -C` | 380 su 690 | 111 | 263 pezzi, 1000 unità libere, il più grande 7 |

(Il numero di allocazioni cambia quando molte falliscono, perché una `free`
casuale può liberare solo ciò che è allocato.)

- Senza coalescing la lista si riempie di pezzetti: centinaia di pezzi, e
  ogni allocazione ne scorre un centinaio.
- Il worst fit senza coalescing è il caso peggiore: alla fine **tutto**
  l'heap è libero, in 281 pezzi da al massimo 7 unità, e 418 richieste sono
  fallite. È frammentazione esterna allo stato puro.
- Il coalescing cambia tutto: una ventina di pezzi, pochi fallimenti e
  ricerche di 5-11 elementi. Con il coalescing le tre politiche si
  avvicinano.
- Il coalescing ha bisogno della lista ordinata per indirizzo. Con
  `SIZESORT-` i vicini in memoria non sono quasi mai vicini nella lista, e il
  risultato è come senza coalescing. E il first fit su una lista ordinata
  per dimensione decrescente prende il pezzo più grande: *è* il worst fit.

### 8.6 Le politiche nel kernel: `vm fit=`

Anche la memoria dei segmenti del §7 è un allocatore di dimensione
variabile, e `vm fit=first|best|worst|next` ne sceglie la politica
(`SC_SEGFIT`, Appendice B). `arenaalloc` costruisce la lista dei buchi in
ordine di indirizzo e ne sceglie uno; il next fit parte dal primo buco dopo
la fine dell'allocazione precedente.

La demo costruisce la stessa situazione per ogni politica. Cinque `hold`
prendono il loro heap a t=1..5 (200, 220, 200, 100 e 88 KB); quelli da 220 e
100 KB escono dopo 10 tick, lasciando un buco da 224 KB e uno da 104 KB
(l'heap ha una pagina in più di quanto chiesto). A t=20 un processo chiede
80 KB, a t=30 un altro 220 KB:

```
vm seg=on fit=best
hold 200 60 1 & hold 220 10 2 & hold 200 60 3 & hold 100 10 4 & hold 88 60 5 & hold 80 60 20 show & hold 220 0 30 show
```

| `vm fit=` | Dove vanno gli 80 KB | Libero dopo | 220 KB a t=30 |
|---|---|---|---|
| `first` | nel buco da 224 KB, il primo | 316 KB in 6 buchi, il più grande 140 | `sbrk(220 KB) failed: no hole is big enough` |
| `best` | nel buco da 104 KB, il più piccolo che basta | 316 KB in 6 buchi, il più grande **224** | `220 KB of heap` |
| `worst` | nel buco da 224 KB, il più grande | il più grande 140 | fallisce |
| `next` | nel buco da 224 KB, il primo dopo l'ultima allocazione | il più grande 140 | fallisce |

La memoria libera è la stessa, 316 KB, in tutti e quattro i casi; cambia
*come* è tagliata. Il best fit conserva intero il buco grande e lascia
invece una scheggia da 20 KB. Non è una vittoria in generale: con altre
richieste (domanda 28) il best fit perde, e la lezione del capitolo è che
nessuna politica è la migliore per ogni sequenza.

Le lettere della mappa sono `'a' + (pid-1) % 26`: dopo la `z` ricominciano
dalla `a`.

## 9. Domande di ripasso

1. Che differenza c'è tra una regione e una pagina presente nella tabella? Come può esserci una senza l'altra?
2. Perché dopo un page fault risolto il programma ripete la stessa istruzione, mentre dopo una chiamata di sistema riparte dall'istruzione successiva?
3. `fault kernel` legge un indirizzo che è mappato nella tabella delle pagine del processo. Perché c'è comunque un page fault?
4. Che cosa succederebbe allo stack senza la pagina di guardia?
5. Con l'allocazione lazy, un programma passa a `read()` un buffer nello heap che non ha mai toccato. Chi alloca la pagina, e come?
6. Perché `mem & mem` stampa lo stesso indirizzo nei due processi?
7. Quanti accessi alla memoria servono per tradurre un indirizzo in Sv39? E per un indirizzo del kernel?
8. Con `heap 65536 65536` la tabella delle pagine occupa 36 pagine. Da dove viene il numero 36?
9. Con lo swap attivo, una pagina dello heap che è in memoria può comunque causare un page fault. Quando, e perché GlassOS lo fa apposta?
10. Dove scrive il kernel la posizione nello swap di una pagina che non è in memoria? Perché può usare quel campo?
11. Su `refs loop 5 4` con 4 frame LRU ottiene 0% di hit e random il 45%. Perché la politica "più furba" fa peggio?
12. Perché OPT non si può usare in un sistema vero? Come fa GlassOS a eseguirla?
13. Nella demo del thrashing la CPU usata è la stessa con 6 e con 4 frame, ma il tempo quasi triplica. Dove va il tempo, e che cosa potrebbe fare il sistema operativo?
14. Nell'esempio dell'array l'hit rate è 70%. Quanto sarebbe con elementi di 2048 byte? E con l'array che comincia all'inizio di una pagina?
15. Perché `tlb sweep` trova la dimensione del TLB? Perché il gradino è più netto con LRU che con random?
16. Il kernel vero svuota il TLB a ogni context switch (`kvmuse`). Che cosa servirebbe per evitarlo, e che cosa cambierebbe nella demo del §6.5?
17. Con `asid=1` e 4 voci, due `wset 4 20` fanno 0%. Perché gli ASID non aiutano?
18. Quando lo swap manda fuori una pagina, perché la sua traduzione deve uscire dal TLB? Che cosa succederebbe altrimenti?
19. Con base & bounds, `fault code` scrive dentro `main` e il processo continua. Perché? Quale meccanismo del capitolo 16 lo ferma?
20. Con `vm seg=bb asize=64`, `vmmap` di `heap 16 16` dice che 5 delle 16 pagine non sono in nessuna regione. Che cosa sono, e perché la segmentazione non le spreca?
21. Traduci a mano l'indirizzo `0x7ffff000` con la tabella dei segmenti del §7.3. Perché l'offset è negativo?
22. Nella demo della frammentazione ci sono 540 KB liberi e una richiesta di 300 KB fallisce. Come è possibile? Quanto costa la compattazione?
23. Quando il kernel sposta un segmento (`SEGMOVE`), che cosa cambia per il processo, e che cosa no?
24. Anche `kalloc` tiene una lista libera, ma non ha mai frammentazione esterna. Perché? Dove sta la lista libera di `falloc`, e quanta memoria costa?
25. Nel §8.3 `Alloc(15)` guarda 2 elementi con best e worst fit e 1 con il first fit. Perché? Quale politica conserva i pezzi grandi per dopo?
26. Nel §8.4 sono libere 30 unità e `Alloc(25)` fallisce. Perché? Perché il coalescing è semplice con `ADDRSORT` e quasi inutile con `SIZESORT-`?
27. Senza coalescing, il worst fit finisce con tutto l'heap libero e 418 richieste fallite. Com'è possibile?
28. Nel §8.6 il best fit è l'unico che soddisfa la richiesta da 220 KB. Trovate buchi e richieste per cui il best fit fallisce e il first fit no.
29. `malloc` in `umalloc.c` usa il next fit. Che cosa guadagna rispetto al first fit, e che cosa può perdere?

<details>
<summary><b>Risposte</b></summary>

1. La regione dice che cosa il programma *può* usare; la tabella che cosa è
   *presente adesso*. Con l'allocazione lazy una pagina dello heap è nella
   regione ma non nella tabella finché non viene toccata. Il contrario non
   succede: ogni pagina presente appartiene a una regione.
2. La chiamata di sistema è un'istruzione eseguita (`ecall`): ripeterla
   rifarebbe la chiamata, quindi `sepc` va avanti di 4. Il page fault
   interrompe un'istruzione che non è riuscita: dopo aver allocato la pagina
   bisogna rieseguirla, quindi `sepc` resta com'è.
3. La gigapagina del kernel non ha il bit U: in U-mode l'hardware rifiuta
   l'accesso con un page fault. Il kernel non trova nessuna regione che
   contenga l'indirizzo e termina il processo.
4. La ricorsione scenderebbe nello spazio libero e, se lo heap fosse grande,
   dentro lo heap, sovrascrivendo dati senza nessun errore. Con la guardia il
   primo accesso oltre lo stack è un page fault riconoscibile.
5. Il kernel, in `copyout`: `userpage` trova la pagina assente, vede che il
   processo in esecuzione è quello giusto e chiama `vmfault`, che fa lo stesso
   lavoro di un page fault (evento `FAULT ... from=kernel`).
6. Ognuno ha la propria tabella delle pagine: lo stesso indirizzo virtuale
   corrisponde a due pagine fisiche diverse. Entrambi eseguono lo stesso
   programma, con lo stesso layout, e `malloc` fa le stesse scelte.
7. Tre, uno per livello, più l'accesso al dato. Per un indirizzo del kernel
   basta uno, perché la foglia è già al livello 2 (gigapagina).
8. 1 radice + 1 tabella di livello 1 + 34 di livello 0. Ogni tabella di
   livello 0 copre 2 MB. Lo heap va da `0x40004000` a `0x44004000`: 64 MB che,
   partendo 16 KB dopo l'inizio di una tabella, ne toccano 33 (la prima è
   condivisa con il codice). La trentaquattresima è quella dello stack, in cima
   allo spazio utente.
9. Quando il programma passa a un'altra pagina residente: solo la pagina
   "calda" è valida, quindi toccarne un'altra dà un fault. Il kernel conta il
   riferimento (un hit) e sposta la pagina calda. Lo fa per vedere ogni
   riferimento, che serve a LRU e al confronto con `paging-policy.py`:
   l'hardware non dice niente quando una traduzione riesce.
10. Nella PTE stessa: il bit `SWAP` è acceso, `V` è spento, e il numero dello
    slot va al posto del PPN. Con `V` = 0 l'hardware ignora il resto della
    PTE, quindi il kernel può usarla come vuole (OSTEP §21.2).
11. Nel loop ogni pagina serve di nuovo proprio quando è la più vecchia: LRU
    (e FIFO) buttano fuori esattamente la pagina che servirà subito dopo.
    Random a volte butta fuori una pagina che serve più tardi, e qualche hit
    lo conserva.
12. Bisogna conoscere i riferimenti futuri. GlassOS li chiede al programma in
    anticipo (`SC_FUTURE`), come SJF faceva con la durata dei job nel blocco
    1: `refs` conosce la sua lista. Un programma vero non la conosce, quindi
    OPT serve solo come metro di paragone per le altre politiche.
13. Ad aspettare il disco: ogni riferimento è un miss, e ogni miss costa un
    page-out e un page-in (2 tick ciascuno). I due working set (6 pagine) non
    stanno in 4 frame. Il sistema può eseguire meno processi insieme
    (admission control: un `wset` da solo fa il 90%), o avere più memoria.
14. Con elementi di 2048 byte ce ne sono 2 per pagina: `tlb array 10 2048 1024`
    tocca 5 pagine, 5 miss su 10, 50%. Con l'array all'inizio di una pagina
    (`OFF` = 0) i 10 elementi di 1024 byte riempiono le pagine 0 e 1 e metà
    della 2: sempre 3 miss, 70%. Più gli elementi sono grandi, meno località
    spaziale c'è.
15. Finché le pagine stanno nel TLB, dopo il giro di riscaldamento non ci
    sono miss; appena sono più delle voci, le pagine si fanno concorrenza.
    Con LRU e un ciclo ogni pagina viene buttata fuori poco prima di
    servire di nuovo, quindi l'hit rate cade da 100% a 0 in un colpo; random
    a volte tiene una pagina che serve, e cala gradualmente.
16. Bisognerebbe mettere un ASID in `satp` (RISC-V ha un campo di 16 bit
    apposta) e usare `sfence.vma` con quell'ASID solo quando cambia una
    pagina di quel processo. Nella demo è il caso `asid=1`: l'hit rate passa
    da 0% a 95%.
17. I due job insieme toccano 8 pagine, e il TLB ha 4 voci: con gli ASID le
    voci non vengono più svuotate, ma restano troppo poche. Con LRU e due
    cicli alternati ogni voce viene sostituita prima di essere riusata.
18. Perché il frame viene liberato e riusato per un'altra pagina: una voce
    rimasta nel TLB permetterebbe al processo di leggere e scrivere quel
    frame, che ora è la pagina di qualcun altro. Per questo `evict()` chiama
    `tlbinval()`, e il kernel vero fa `sfence.vma`.
19. Base & bounds proteggono solo i bordi dello spazio di indirizzamento:
    dentro il blocco ogni indirizzo è valido e tutto è scrivibile, codice
    compreso. La segmentazione dà a ogni segmento i suoi permessi (bit di
    protezione, cap. 16.5): il segmento code è `r-x`, e la scrittura è un
    protection fault.
20. Sono la pagina 0 dello spazio di indirizzamento, che nessun programma
    usa (il codice comincia a `0x40001000`), e lo spazio libero tra heap e
    stack (4 pagine): base & bounds allocano tutto lo spazio di
    indirizzamento, usato o no. Con la segmentazione lo spazio libero sta tra
    due segmenti e non occupa memoria fisica.
21. `0x7ffff000` sta nel segmento stack (`0x7fffc000-0x80000000`). Lo stack
    cresce verso il basso: offset = `0x7ffff000 - 0x80000000` = -`0x1000`, e
    `0x1000` sta nella dimensione `0x4000`. Fisico = base `0x87b05000` -
    `0x1000` = `0x87b04000`. La base dello stack è la sua cima, e gli
    indirizzi al suo interno stanno sotto.
22. I 540 KB sono divisi in tre buchi, il più grande di 228 KB: un segmento
    ha bisogno di memoria **contigua**, quindi nessuno di essi può contenere
    300 KB. È la frammentazione esterna. La compattazione copia 64 pagine
    (256 KB) e aggiorna le basi e le tabelle delle pagine dei processi spostati.
23. Per il processo non cambia niente di visibile: gli indirizzi virtuali, e
    quindi i suoi puntatori, restano gli stessi. Cambia la base del segmento,
    e con lei l'indirizzo fisico di ogni pagina (le PTE). È questo che rende
    possibile la rilocazione (cap. 15.3).
24. `kalloc` distribuisce pagine tutte della stessa dimensione: qualunque
    pagina libera soddisfa qualunque richiesta, quindi la memoria libera non
    è mai "nei pezzi sbagliati". La frammentazione esterna richiede
    richieste di dimensione variabile. La lista libera di `falloc`, come
    quella di `malloc`, sta dentro i pezzi liberi stessi (una `struct node`
    all'inizio di ognuno): non costa memoria in più, ed è per questo che
    un'unità (16 byte) è il pezzo più piccolo.
25. Best e worst fit devono guardare tutta la lista per sapere qual è il
    pezzo più piccolo o più grande; il first fit si ferma al primo che basta,
    qui il primo. Il best fit conserva i pezzi grandi, perché usa il più
    piccolo che basta; il worst fit è quello che li consuma.
26. La memoria è libera, ma in tre pezzi da 10 che la lista tiene separati:
    nessun pezzo ha 25 unità. Con la lista ordinata per indirizzo i vicini in
    memoria sono adiacenti nella lista, e basta guardare l'elemento
    successivo per trovarli. Con `SIZESORT-` due vicini in memoria non sono
    quasi mai uno accanto all'altro nella lista, e non vengono uniti.
27. Il worst fit taglia sempre il pezzo più grande: i pezzi grandi diventano
    tanti pezzi medi, poi tanti piccoli. Senza coalescing i pezzi restituiti
    non vengono mai rimessi insieme: alla fine ci sono 281 pezzi da al
    massimo 7 unità. Tutto l'heap è libero, ma una richiesta da 8 unità
    fallisce: è la frammentazione esterna nella sua forma più pura.
28. Per esempio un buco da 200 KB seguito da uno da 150 KB, e le richieste
    100, 100, 150. Best fit: il primo 100 va nel buco da 150 (ne restano 50),
    il secondo in quello da 200 (ne restano 100), e 150 non trova posto.
    First fit: 100 e 100 entrambi nel buco da 200, e 150 va nel buco da 150.
    Il best fit lascia schegge troppo piccole; nessuna politica vince su
    ogni sequenza.
29. Le ricerche partono da dove si è fermata la precedente, quindi non
    ripassano sempre dai pezzetti rimasti all'inizio della lista, e le
    allocazioni si distribuiscono su tutto l'heap: le ricerche sono più
    brevi. Può perdere perché taglia anche i pezzi grandi alla fine
    dell'heap, che il first fit lascerebbe interi.

</details>

## Appendice A. File nuovi e modificati

| File | Che cosa cambia |
|---|---|
| `kernel/vmspace.c` | **nuovo**: regioni, page fault, `sbrk`, `vmmap`, `vtop`, la chiave `lazy` |
| `kernel/swap.c`, `kernel/swap.h` | **nuovi**: tabella dei frame, dispositivo di swap, `swapfault`, page-in e page-out, le chiavi dello swap |
| `kernel/replace.c` | **nuovo**: le politiche di rimpiazzamento `fifo`, `lru`, `opt`, `clock`, `random` |
| `kernel/tlb.c` | **nuovo**: il modello del TLB: ricerca, rimpiazzamento, flush, ASID, le chiavi del TLB |
| `kernel/seg.c`, `kernel/seg.h` | **nuovi**: memoria dei segmenti, base & bounds, segmenti, crescita, compattazione, `segs` e `xlate`; le politiche di posizionamento first, best, worst e next fit (`arenaalloc`, la chiave `fit`) |
| `kernel/proc.h` | `struct region`, `rg[NREGION]` e `nfaults` in `struct proc`; la pagina calda, i contatori e i riferimenti futuri per lo swap |
| `kernel/exec.c` | costruisce le regioni dai segmenti ELF; libera i frame dell'immagine vecchia; con base & bounds mette lo stack in cima al blocco, poi `segconvert` |
| `kernel/proc.c` | `kfork` copia le regioni e i segmenti; `freeproc` libera i frame; `scheduler` chiama `tlbswitch` |
| `kernel/main.c` | chiama `swapinit`, `tlbinit` e `seginit` |
| `kernel/trap.c` | i page fault (`scause` 12, 13, 15) vanno a `userfault` |
| `kernel/vm.c` | `walk` esportata, `uvmunmap`, `userpage` alloca le pagine lazy; fork ed exit sanno delle pagine nello swap; le pagine della memoria dei segmenti non tornano a `kalloc` |
| `kernel/syscall.c`, `kernel/sched.c` | tre chiamate nuove; le chiavi della memoria vanno a `vmctl` |
| `user/umalloc.c` | **nuovo**: `malloc` e `free` (next fit, coalescing) |
| `user/falloc.c` | **nuovo**: una lista libera in memoria vera con le opzioni e l'output di `malloc.py` (§8.2) |
| `user/mem.c`, `heap.c`, `fault.c`, `stack.c`, `refs.c`, `wset.c`, `tlb.c`, `seginfo.c`, `hold.c` | **nuovi**: i programmi delle demo (`hold ... show` stampa la mappa della memoria dei segmenti) |
| `user/sh.c` | comandi `vm` (con `fit=`), `vmmap`, `vtop`, `vmstat`, `segs`, `xlate`, `compact` |
| `user/repltest.c`, `cowtest.c`, `buddytest.c`, `buddy.c`, `buddy.h` | **nuovi**: i verificatori dei laboratori e lo scheletro dell'allocatore buddy ([lab-replace](lab-replace.it.md), [lab-cow](lab-cow.it.md), [lab-buddy](lab-buddy.it.md)); `struct repl_policy` ha un campo `byref`, per il laboratorio sulle politiche |
| `tools/paging.py` | **nuovo**: ricostruisce l'output di `paging-policy.py` dagli eventi `REF`; lo chiama `run.sh` |
| `demos/address-space.txt`, `segmentation.txt`, `freespace.txt`, `paging.txt`, `tlb.txt`, `swap.txt`, `thrashing.txt` | **nuove**: le demo delle lezioni 4, 5, 6, 7, 8 e 9 |

## Appendice B. Chiamate di sistema, chiavi ed eventi nuovi

| Chiamata | Numero | Che cosa fa |
|---|---|---|
| `sbrk(n)` | 20 | sposta la fine dello heap; restituisce la fine vecchia, -1 in caso di errore |
| `vmmap(pid)` | 21 | stampa regioni, pagine presenti e dimensione della tabella (0 = sé stesso) |
| `vtop(pid, va)` | 22 | stampa la traduzione di `va` livello per livello |

I numeri da 15 a 19 restano liberi per i laboratori.

| Chiave `sysctl` | Comando | Effetto |
|---|---|---|
| `SC_LAZY` (14) | `vm lazy=0\|1` | allocazione dello heap con `sbrk` o al primo accesso |
| `SC_VMSHOW` (15) | `vm` | stampa la configurazione |
| `SC_FRAMES` (16) | `vm frames=N` | frame per le pagine dello heap (0 = swap spento, al massimo 256); azzera i contatori |
| `SC_REPLACE` (17) | `vm replace=P` | politica di rimpiazzamento: `RP_FIFO` 0, `RP_LRU` 1, `RP_OPT` 2, `RP_CLOCK` 3, `RP_RANDOM` 4; azzera i contatori |
| `SC_DISK` (18) | `vm disk=T` | tick per ogni page-in o page-out |
| `SC_VMSTAT` (19) | `vmstat [PID]` | stampa riferimenti, hit e miss (di tutti i processi, o di uno); con b = 1 non stampa niente e restituisce i miss del processo a (0 = il chiamante), per `repltest` |
| `SC_FUTURE` (20) | (lo usa `refs`) | la lista dei riferimenti futuri del chiamante, per OPT |
| `SC_VMSEED` (21) | `vm seed=N` | seme della politica `random` |
| `SC_TLB` (22) | `vm tlb=N` | voci del modello del TLB (0 = spento, al massimo 64); lo svuota e azzera i contatori |
| `SC_TLBREPL` (23) | `vm tlbreplace=P` | rimpiazzamento nel TLB: `TP_LRU` 0, `TP_FIFO` 1, `TP_RANDOM` 2 |
| `SC_ASID` (24) | `vm asid=0\|1` | voci marcate con l'ASID (1) o flush a ogni context switch (0) |
| `SC_TLBSTAT` (25) | (lo usa `tlb`) | restituisce i miss del TLB del chiamante; -1 se il modello è spento |
| `SC_SEGMODE` (26) | `vm seg=off\|bb\|on asize=KB` | come vengono messi in memoria i prossimi programmi: `SEG_OFF` 0 (paginazione), `SEG_BB` 1, `SEG_ON` 2 |
| `SC_SEGSHOW` (27) | `segs [PID]` | tabella dei segmenti di un processo; con 0, la mappa della memoria dei segmenti |
| `SC_XLATE` (28) | `xlate PID INDIRIZZO` | traduzione con base & bounds o con la tabella dei segmenti |
| `SC_COMPACT` (29) | `compact` | compatta la memoria dei segmenti; restituisce le pagine spostate |
| `SC_SEGFIT` (30) | `vm fit=first\|best\|worst\|next` | politica della memoria dei segmenti: `FIT_FIRST` 0, `FIT_BEST` 1, `FIT_WORST` 2, `FIT_NEXT` 3 |
| `SC_FREEPAGES` (31) | (usata da `cowtest`) | restituisce le pagine fisiche libere di `kalloc` |

| Evento | Quando |
|---|---|
| `SBRK pid= old= new=` | ogni `sbrk` |
| `FAULT pid= va= region= type=` | ogni page fault; `type` è `lazy` (risolto), `segv`, `prot`, `stack` o `nomem`; `from=kernel` se viene da `copyin`/`copyout`. Con lo swap attivo, i fault dello heap risolti danno invece `REF` |
| `REF pid= page= hit\|miss victim= mem=` | ogni riferimento a una pagina di heap gestita dallo swap (§5.4) |
| `EVICT pid= page= slot=` | ogni page-out |
| `VMPOLICY replace= frames= disk=` | a `trace on` e a ogni cambio della configurazione dello swap |
| `BLOCK pid= why=swap` | il processo aspetta il disco (`disk` > 0) |
| `TLB pid= page= hit\|miss victim=` | ogni ricerca nel modello del TLB (§6) |
| `TLBFLUSH pid=` | il TLB del modello viene svuotato a un context switch |
| `TLBPOLICY size= replace= asid=` | a `vm tlb=` |
| `SEGMOVE pid= seg= from= to= pages=` | un segmento si sposta in un altro blocco (§7.4) |
| `SEGFAIL ... pages= free= largest=` | nessun buco è abbastanza grande per un segmento |
| `COMPACT pages=` | dopo una compattazione |
