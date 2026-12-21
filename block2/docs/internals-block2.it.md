*[English](internals-block2.md) | Italiano*

# GlassOS, blocco 2: dispensa sugli internals

> Tutti i comandi si danno dalla cartella `block2` del repository.

Il blocco 2 porta GlassOS dalla virtualizzazione della CPU a quella della
**memoria** (OSTEP, capitoli 13-23). Il blocco 2 contiene tutto il blocco 1:
processi, trap, scheduler e demo funzionano come prima, e la
[dispensa del blocco 1](../../block1/docs/internals-block1.it.md) resta il
riferimento per quelle parti. Questa dispensa descrive solo ciò che è nuovo.

**Stato:** le lezioni 4 (spazio di indirizzamento e API della memoria), 7
(paginazione e tabelle multilivello) e 9 (swap e politiche di rimpiazzamento)
sono pronte. Seguiranno base & bounds e segmentazione (lezione 5), gestione
dello spazio libero (6) e TLB (8).

## Indice

0. [Che cosa cambia rispetto al blocco 1](#0-che-cosa-cambia-rispetto-al-blocco-1)
1. [Lo spazio di indirizzamento: le regioni](#1-lo-spazio-di-indirizzamento-le-regioni-cap-13) (cap. 13)
2. [L'API della memoria: `sbrk` e `malloc`](#2-lapi-della-memoria-sbrk-e-malloc-cap-14) (cap. 14)
3. [I page fault](#3-i-page-fault-cap-14-e-21) (cap. 14 e 21)
4. [La paginazione vista da dentro: `vtop`](#4-la-paginazione-vista-da-dentro-vtop-cap-18-e-20) (cap. 18 e 20)
5. [Lo swap: meccanismi e politiche](#5-lo-swap-meccanismi-e-politiche-cap-21-e-22) (cap. 21 e 22)
6. [Domande di ripasso](#6-domande-di-ripasso)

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

Le righe di avvio del blocco 2 hanno due righe in più:

```
[boot] vm       ch. 13-16 regions: code rodata data heap guard stack; heap allocated by sbrk
[boot] swap     ch. 21-22 swap device: 1024 slots of 4 KB (4 MB) in RAM; policies: fifo lru opt clock random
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
  (§3.3) o `managed by swap` (§5).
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
- `malloc` sceglie il primo blocco abbastanza grande (**first fit**) e lo
  divide, dando al programma la *coda* del blocco;
- `free` rimette il blocco nella lista e lo unisce ai vicini liberi
  (**coalescing**);
- se nessun blocco basta, `morecore` chiede almeno 4 KB al kernel con `sbrk`.

La lezione 6 renderà questa parte un plugin con first, best e worst fit,
come nel simulatore `malloc.py`.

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

## 6. Domande di ripasso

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

</details>

## Appendice A. File nuovi e modificati

| File | Che cosa cambia |
|---|---|
| `kernel/vmspace.c` | **nuovo**: regioni, page fault, `sbrk`, `vmmap`, `vtop`, la chiave `lazy` |
| `kernel/swap.c`, `kernel/swap.h` | **nuovi**: tabella dei frame, dispositivo di swap, `swapfault`, page-in e page-out, le chiavi dello swap |
| `kernel/replace.c` | **nuovo**: le politiche di rimpiazzamento `fifo`, `lru`, `opt`, `clock`, `random` |
| `kernel/proc.h` | `struct region`, `rg[NREGION]` e `nfaults` in `struct proc`; la pagina calda, i contatori e i riferimenti futuri per lo swap |
| `kernel/exec.c` | costruisce le regioni dai segmenti ELF; libera i frame dell'immagine vecchia |
| `kernel/proc.c` | `kfork` copia le regioni; `freeproc` libera i frame |
| `kernel/main.c` | chiama `swapinit` |
| `kernel/trap.c` | i page fault (`scause` 12, 13, 15) vanno a `userfault` |
| `kernel/vm.c` | `walk` esportata, `uvmunmap`, `userpage` alloca le pagine lazy; fork ed exit sanno delle pagine nello swap |
| `kernel/syscall.c`, `kernel/sched.c` | tre chiamate nuove; le chiavi della memoria vanno a `vmctl` |
| `user/umalloc.c` | **nuovo**: `malloc` e `free` |
| `user/mem.c`, `heap.c`, `fault.c`, `stack.c`, `refs.c`, `wset.c` | **nuovi**: i programmi delle demo |
| `user/sh.c` | comandi `vm`, `vmmap`, `vtop`, `vmstat` |
| `tools/paging.py` | **nuovo**: ricostruisce l'output di `paging-policy.py` dagli eventi `REF`; lo chiama `run.sh` |
| `demos/address-space.txt`, `paging.txt`, `swap.txt`, `thrashing.txt` | **nuove**: le demo delle lezioni 4, 7 e 9 |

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
| `SC_VMSTAT` (19) | `vmstat [PID]` | stampa riferimenti, hit e miss (di tutti i processi, o di uno) |
| `SC_FUTURE` (20) | (lo usa `refs`) | la lista dei riferimenti futuri del chiamante, per OPT |
| `SC_VMSEED` (21) | `vm seed=N` | seme della politica `random` |

| Evento | Quando |
|---|---|
| `SBRK pid= old= new=` | ogni `sbrk` |
| `FAULT pid= va= region= type=` | ogni page fault; `type` è `lazy` (risolto), `segv`, `prot`, `stack` o `nomem`; `from=kernel` se viene da `copyin`/`copyout`. Con lo swap attivo, i fault dello heap risolti danno invece `REF` |
| `REF pid= page= hit\|miss victim= mem=` | ogni riferimento a una pagina di heap gestita dallo swap (§5.4) |
| `EVICT pid= page= slot=` | ogni page-out |
| `VMPOLICY replace= frames= disk=` | a `trace on` e a ogni cambio della configurazione dello swap |
| `BLOCK pid= why=swap` | il processo aspetta il disco (`disk` > 0) |
