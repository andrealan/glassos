*[English](internals-block2.md) | Italiano*

# GlassOS, blocco 2: dispensa sugli internals

> Tutti i comandi si danno dalla cartella `block2` del repository.

Il blocco 2 porta GlassOS dalla virtualizzazione della CPU a quella della
**memoria** (OSTEP, capitoli 13-23). Il blocco 2 contiene tutto il blocco 1:
processi, trap, scheduler e demo funzionano come prima, e la
[dispensa del blocco 1](../../block1/docs/internals-block1.it.md) resta il
riferimento per quelle parti. Questa dispensa descrive solo ciò che è nuovo.

**Stato:** le lezioni 4 (spazio di indirizzamento e API della memoria) e 7
(paginazione e tabelle multilivello) sono pronte. Seguiranno base & bounds e
segmentazione (lezione 5), gestione dello spazio libero (6), TLB (8) e swap (9).

## Indice

0. [Che cosa cambia rispetto al blocco 1](#0-che-cosa-cambia-rispetto-al-blocco-1)
1. [Lo spazio di indirizzamento: le regioni](#1-lo-spazio-di-indirizzamento-le-regioni-cap-13) (cap. 13)
2. [L'API della memoria: `sbrk` e `malloc`](#2-lapi-della-memoria-sbrk-e-malloc-cap-14) (cap. 14)
3. [I page fault](#3-i-page-fault-cap-14-e-21) (cap. 14 e 21)
4. [La paginazione vista da dentro: `vtop`](#4-la-paginazione-vista-da-dentro-vtop-cap-18-e-20) (cap. 18 e 20)
5. [Domande di ripasso](#5-domande-di-ripasso)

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

Le righe di avvio del blocco 2 hanno una riga in più:

```
[boot] vm       ch. 13-16 regions: code rodata data heap guard stack; heap allocated by sbrk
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
pid 2 (sh): page table 0x87fe8000, heap eager
REGION  START       END         PERM  PAGES  PRESENT
code    0x40001000  0x4000227a  r-x   2      2
rodata  0x40003000  0x40003860  r--   1      1
data    0x40004000  0x40004098  rw-   1      1
heap    0x40005000  0x40005000  rw-   0      0
guard   0x7fffb000  0x7fffc000  ---   1      0
stack   0x7fffc000  0x80000000  rw-   4      4
present pages: 8 (32 KB); page faults resolved: 0
page table: 4 pages (16 KB) = 1 root + 1 level-1 + 2 level-0
a linear table for the same 1 GB would take 262144 entries x 8 bytes = 2048 KB
```

- `PAGES` è quante pagine copre la regione; `PRESENT` quante sono davvero
  nella tabella delle pagine. Per ora coincidono, tranne guardia e heap lazy (§3).
- `END` è preciso al byte: il codice della shell finisce a `0x4000227a`, a metà
  della seconda pagina.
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
  level 2: table 0x87fe8000 [  1] = 0x0000000021ff9c01 V-------  -> table 0x87fe7000
  level 1: table 0x87fe7000 [511] = 0x0000000021ff8401 V-------  -> table 0x87fe1000
  level 0: table 0x87fe1000 [511] = 0x0000000021ff80d7 VRW-U-AD  -> page 0x87fe0000
  physical address 0x87fe0ff0
```

- Ogni riga è un accesso a memoria che l'hardware fa per tradurre: tre
  accessi per ogni indirizzo, ed è per questo che serve il TLB (lezione 8).
- I bit sono `V R W X U G A D`. Una PTE con solo `V` punta alla tabella del
  livello sotto; una con `R`, `W` o `X` è una **foglia** e punta alla pagina.
- La PTE contiene il numero della pagina fisica spostato di 10 bit:
  `0x21ff80d7 >> 10 << 12 = 0x87fe0000`.

Altri casi utili:

| Indirizzo | Che cosa si vede |
|---|---|
| `0x40001000` | il codice: foglia `VR-XU-AD` |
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

## 5. Domande di ripasso

1. Che differenza c'è tra una regione e una pagina presente nella tabella? Come può esserci una senza l'altra?
2. Perché dopo un page fault risolto il programma ripete la stessa istruzione, mentre dopo una chiamata di sistema riparte dall'istruzione successiva?
3. `fault kernel` legge un indirizzo che è mappato nella tabella delle pagine del processo. Perché c'è comunque un page fault?
4. Che cosa succederebbe allo stack senza la pagina di guardia?
5. Con l'allocazione lazy, un programma passa a `read()` un buffer nello heap che non ha mai toccato. Chi alloca la pagina, e come?
6. Perché `mem & mem` stampa lo stesso indirizzo nei due processi?
7. Quanti accessi alla memoria servono per tradurre un indirizzo in Sv39? E per un indirizzo del kernel?
8. Con `heap 65536 65536` la tabella delle pagine occupa 36 pagine. Da dove viene il numero 36?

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

</details>

## Appendice A. File nuovi e modificati

| File | Che cosa cambia |
|---|---|
| `kernel/vmspace.c` | **nuovo**: regioni, page fault, `sbrk`, `vmmap`, `vtop`, la chiave `lazy` |
| `kernel/proc.h` | `struct region`, `rg[NREGION]` e `nfaults` in `struct proc` |
| `kernel/exec.c` | costruisce le regioni dai segmenti ELF |
| `kernel/proc.c` | `kfork` copia le regioni |
| `kernel/trap.c` | i page fault (`scause` 12, 13, 15) vanno a `userfault` |
| `kernel/vm.c` | `walk` esportata, `uvmunmap`, `userpage` alloca le pagine lazy |
| `kernel/syscall.c`, `kernel/sched.c` | tre chiamate nuove; le chiavi della memoria vanno a `vmctl` |
| `user/umalloc.c` | **nuovo**: `malloc` e `free` |
| `user/mem.c`, `heap.c`, `fault.c`, `stack.c` | **nuovi**: i programmi delle demo |
| `user/sh.c` | comandi `vm`, `vmmap`, `vtop` |
| `demos/address-space.txt`, `paging.txt` | **nuove**: le demo delle lezioni 4 e 7 |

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

| Evento | Quando |
|---|---|
| `SBRK pid= old= new=` | ogni `sbrk` |
| `FAULT pid= va= region= type=` | ogni page fault; `type` è `lazy` (risolto), `segv`, `prot`, `stack` o `nomem`; `from=kernel` se viene da `copyin`/`copyout` |
