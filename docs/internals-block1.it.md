*[English](internals-block1.md) | Italiano*

# GlassOS, blocco 1: dispensa sugli internals

Questa dispensa descrive come è fatto dentro il blocco 1 di GlassOS:
- come si costruisce l'immagine del kernel;
- come avviene l'avvio, passo per passo;
- come si inizializza la memoria e come nasce lo spazio di indirizzamento di un processo;
- come è implementata la limited direct execution: trap, chiamate di sistema, timer;
- quali chiamate di sistema e quali interrupt ci sono, e come funziona la UART;
- quali sono i file principali e le strutture dati;
- come funzionano i percorsi fondamentali: chiamata di sistema, timer, context switch, `fork`/`exec`/`wait`.

Riferimenti: OSTEP capitoli 4-9 (processi, API dei processi, limited direct
execution, scheduling, MLFQ, lottery) e 18-20 (paginazione), lezioni 1-3 del corso.
Per l'uso del sistema e le demo vedi il [README](../README.it.md).

---

## 1. Il quadro generale

GlassOS gira su una macchina RISC-V a 64 bit emulata da QEMU. Ci sono quattro
livelli, ognuno con il proprio privilegio:

```
┌──────────────────────────────────────────────┐
│ U-mode   programmi utente: init, sh, job ... │  user/
├──────────────────────────────────────────────┤
│ S-mode   kernel GlassOS                      │  kernel/
├──────────────────────────────────────────────┤
│ M-mode   OpenSBI (firmware)                  │  fornito da QEMU (-bios default)
├──────────────────────────────────────────────┤
│ QEMU     macchina "virt": CPU, 128 MB, UART  │
└──────────────────────────────────────────────┘
```

- **U-mode** (User): i programmi non possono toccare l'hardware né la memoria del kernel.
- **S-mode** (Supervisor): il kernel gestisce processi, memoria e trap.
- **M-mode** (Machine): OpenSBI, il firmware. Avvia la macchina e offre al kernel pochi
  servizi tramite l'istruzione `ecall`: programmare il timer e spegnere.

Il kernel è **monolitico** (tutto in un unico programma) e gira su **una sola
CPU**. Esegue con gli interrupt spenti, tranne nel ciclo idle dello scheduler:
per questo nel blocco 1 non servono lock.

### Le cartelle

```
glassos/
├── kernel/     il kernel (circa 2050 righe di C e assembly)
├── user/       programmi utente e una piccola libreria C
├── include/    syscall.h: numeri delle chiamate di sistema, condiviso
├── lib/        format.c: il printf usato sia dal kernel sia dai programmi
├── tools/      gantt.py (traccia → Gantt) e run.sh (esegue le demo)
├── demos/      script delle demo
└── Makefile
```

---

## 2. Come si costruisce l'immagine

`make` produce un unico file, `build/kernel.elf`, che contiene **sia il kernel sia
i programmi utente**. Non c'è un file system (arriva nel blocco 5), quindi i
programmi vengono incorporati nel kernel:

```
 user/init.c ─┐
 user/sh.c   ─┤  gcc + user/user.ld        build/user/init, sh, job ...
 user/job.c  ─┼─────────────────────────►  (file ELF, indirizzo 0x40001000)
 ...         ─┘  + start.S, usys.S, ulib.c          │
                                                    │ Makefile genera
                                                    ▼
                                           build/userprogs.S
                                           (.incbin di ogni programma
                                            + la tabella progtab)
                                                    │
 kernel/*.c, kernel/*.S ─┐                          │
 lib/format.c           ─┼── gcc + kernel/kernel.ld ┴──►  build/kernel.elf
                         │   (indirizzo 0x80200000)       build/kernel.asm
```

- `kernel/kernel.ld` (linker script) mette il kernel a `0x80200000`, l'indirizzo dove
  OpenSBI salta. Definisce anche i simboli `__bss_start`, `__bss_end` ed `end`,
  quest'ultimo la fine del kernel, da cui parte la memoria libera.
- `user/user.ld` mette ogni programma a `0x40001000`, nello spazio utente, con tre
  segmenti separati: codice (R X), costanti (R), dati (R W).
- `exec()` cerca i programmi per nome nella tabella `progtab`.
- `build/kernel.asm` è il disassemblato del kernel con il sorgente C accanto: utile con gdb.

---

## 3. L'avvio, passo per passo

```
 QEMU accende la CPU
   │  (pc = 0x1000, ROM di reset di QEMU)
   ▼
 ┌─ M-mode ── OpenSBI (0x80000000) ─────────────────────────────────────────┐
 │  inizializza la macchina e la UART, protegge la propria memoria,         │
 │  stampa "OpenSBI ... Domain0 ... Boot HART ...", delega le trap a S-mode │
 │  salta a 0x80200000 in S-mode con a0 = id CPU, a1 = device tree          │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ S-mode ── kernel/entry.S: _entry ───────────────────────────────────────┐
 │  1. azzera la .bss (variabili globali non inizializzate)                 │
 │  2. sp = stack0_top (uno stack da 16 KB per l'avvio)                     │
 │  3. call main                                                            │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ kernel/main.c: main(hartid, dtb) ───────────────────────────────────────┐
 │  kprintf    "GlassOS - a glass-box operating system for OSTEP"           │
 │  sbiinit()     sbi.c     versione di OpenSBI, hart, device tree          │
 │  imageinfo()   main.c    sezioni dell'immagine del kernel                │
 │  uartinit()    uart.c    la UART è già configurata da OpenSBI            │
 │  kinit()       kalloc.c  tutta la RAM libera in una free list di pagine  │
 │  kvminit()     vm.c      tabella delle pagine del kernel; attiva Sv39    │
 │  procinit()    proc.c    tabella dei processi: tutti UNUSED              │
 │  sched_init()  sched.c   politica iniziale: round robin, quanto 1        │
 │  trapinit()    trap.c    stvec = kernelvec (dove saltare per le trap)    │
 │  timerinit()   trap.c    primo interrupt del timer tra 10 ms; abilita    │
 │  progsinit()   exec.c    elenca i programmi incorporati nel kernel       │
 │  userinit()    proc.c    crea il processo 1 ed esegue kexec("init")      │
 │  scheduler()   proc.c    ciclo infinito: non ritorna mai                 │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ primo context switch ───────────────────────────────────────────────────┐
 │  scheduler() sceglie init → swtch() → forkret() → usertrapret()          │
 │  → userret: ricarica i registri, sret                                    │
 │  la CPU passa in U-mode all'indirizzo 0x40001000                         │
 └──────────────────────────────────────────────────────────────────────────┘
   ▼
 ┌─ U-mode ─────────────────────────────────────────────────────────────────┐
 │  init: _start (user/start.S) → main() → fork() → il figlio fa exec("sh") │
 │  sh:   "GlassOS shell: type 'help' ..."  →  prompt  glass$               │
 └──────────────────────────────────────────────────────────────────────────┘
```

Il primo processo non nasce con `fork`: `userinit()` lo costruisce a mano.
Al suo primo turno parte da `forkret()`, lo stesso punto di ogni figlio appena
creato, che lo "fa tornare" in modalità utente come se fosse appena uscito da una trap.

### Che cosa si vede all'avvio

Ogni funzione di inizializzazione stampa una riga `[boot]` con il nome del
componente, il capitolo di OSTEP che implementa e i dati reali di questa
macchina. Ecco l'output dopo le righe di OpenSBI (la versione di OpenSBI e gli
indirizzi dipendono da QEMU e dalla build):

```
GlassOS - a glass-box operating system for OSTEP
[boot] sbi      ch. 6     OpenSBI v1.3 in M-mode, SBI spec 1.0, hart 0, device tree 0x87e00000
[boot] kernel   -         image 0x80200000-0x80277000, 476 KB: text 14, rodata 161, data 1, bss 292 KB
[boot] kernel   ch. 6     S-mode, .bss cleared, boot stack stack0 (16 KB)
[boot] uart     ch. 36    16550 at 0x10000000, polled, set up by OpenSBI
[boot] kalloc   ch. 17    free list 0x80277000-0x88000000: 32137 pages of 4 KB (125 MB)
[boot] vm       ch. 18-20 kernel page table 0x87fff000: devices 0-1 GB, RAM 2-3 GB (identity)
[boot] vm       ch. 18-20 Sv39 on, satp 0x8000000000087fff; user space 0x40000000-0x80000000
[boot] proc     ch. 4     32 slots at 0x8026e160, kernel stacks 32 x 8 KB at 0x8022e160
[boot] sched    ch. 7-9   policy rr q=1; plugins: fifo sjf stcf rr mlfq lottery
[boot] trap     ch. 6     stvec = kernelvec 0x80203260; uservec 0x802032c0, userret 0x80203342
[boot] trap     ch. 6     14 system calls: number in a7, arguments in a0-a5
[boot] timer    ch. 6     100 Hz, 1 tick = 10 ms = 100000 cycles at 10 MHz, via SBI
[boot] exec     ch. 5     6 programs in .rodata: init sh job iojob cpu forkdemo
[boot] proc     ch. 4-5   pid 1 init: page table 0x87ffd000, 10 pages, entry 0x40001000, sp 0x7fffffe0
[boot] sched    ch. 6-7   scheduler loop: interrupts on only when idle
```

| Riga | Funzione | Che cosa dice |
|---|---|---|
| `sbi` | `sbiinit` (`sbi.c`) | chiede a OpenSBI, con la sua estensione "base", versione e implementazione. `hart` e `device tree` sono i valori di `a0` e `a1` passati da OpenSBI a `_entry`, che arrivano intatti a `main` |
| `kernel` | `imageinfo` (`main.c`) | dimensione delle sezioni, dai simboli definiti in `kernel.ld`. `rodata` è grande perché contiene i programmi utente |
| `uart` | `uartinit` (`uart.c`) | la seriale non va programmata: lo ha già fatto il firmware |
| `kalloc` | `kinit` (`kalloc.c`) | l'intervallo della free list e il numero di pagine (§4.3) |
| `vm` | `kvminit` (`vm.c`) | dove sta la tabella del kernel (la prima pagina data da `kalloc`, la più alta della RAM) e il valore di `satp` (§4.4): `8` in cima è la modalità Sv39, il resto è il numero di pagina della tabella |
| `proc` | `procinit` (`proc.c`) | la tabella dei processi e gli stack del kernel, entrambi nella `.bss` |
| `sched` | `sched_init` (`sched.c`) | la politica iniziale e i plugin disponibili |
| `trap` | `trapinit` (`trap.c`) | gli indirizzi dei tre punti d'ingresso e uscita delle trap (§5) |
| `timer` | `timerinit` (`trap.c`) | la frequenza del tick (§5.5) |
| `exec` | `progsinit` (`exec.c`) | i programmi che `exec` può caricare |
| `proc` | `userinit` (`proc.c`) | il primo processo e le 10 pagine che usa (§4.5) |
| `sched` | `main` | da qui in poi il kernel vive nel ciclo dello scheduler |

La corrispondenza completa tra capitoli e componenti è nella tabella del
[README](../README.it.md#capitoli-di-ostep-e-componenti-di-glassos).

La memoria dopo l'avvio, e come si arriva lì, è descritta in dettaglio nel §4.

---

## 4. La memoria: inizializzazione e spazi di indirizzamento

Riferimenti: OSTEP cap. 13 (spazi di indirizzamento), 17 (free list), 18-20 (paginazione).
File coinvolti:

| File | Che cosa fa per la memoria |
|---|---|
| `kernel/kernel.ld` | decide dove stanno codice, dati e `.bss` del kernel; definisce `end` |
| `kernel/entry.S` | azzera la `.bss`, prepara lo stack di avvio `stack0` |
| `kernel/param.h` | `PHYSTOP` (fine della RAM), `USER_BASE`, `USER_TOP`, `USTACK_PAGES` |
| `kernel/riscv.h` | bit delle PTE (`PTE_V`, `PTE_R` ...), macro `PX`, `PA2PTE`, `MAKE_SATP` |
| `kernel/kalloc.c` | allocatore di pagine fisiche: `kinit`, `kalloc`, `kfree` |
| `kernel/vm.c` | tabelle delle pagine Sv39: `kvminit`, `walk`, `uvmcreate`, `uvmmap`, `uvmcopy`, `uvmfree`, `copyin`, `copyout` |
| `kernel/exec.c` | costruisce lo spazio di un programma: segmenti ELF, stack, `argv` |
| `kernel/proc.c` | stack del kernel di ogni processo (`kstacks`), `allocproc`, `freeproc` |

### 4.1 La RAM fisica, chi la usa

QEMU con `-m 128M` mette la RAM da `0x80000000` a `0x88000000` (`PHYSTOP`).
Carica `kernel.elf` agli indirizzi scritti nel file ELF, cioè quelli decisi da
`kernel/kernel.ld`. I valori qui sotto sono quelli della build attuale
(si leggono nella riga `[boot] kernel` o con `nm build/kernel.elf`):

| Indirizzi | Contenuto | Dimensione |
|---|---|---|
| `0x80000000`-`0x8005ffff` | OpenSBI: codice e dati del firmware, protetti (vedi sotto) | 384 KB |
| `0x80200000` | `.text`: codice del kernel, `_entry` per primo | 14 KB |
| `0x80204000` | `.rodata`: costanti del kernel **e i file ELF dei programmi utente** (`build/userprogs.S`), con la tabella `progtab` | 160 KB |
| `0x8022d000` | `.data`: variabili globali inizializzate | < 1 KB |
| `0x8022e000` | `.bss`: `kstacks` (32 stack da 8 KB = 256 KB), `procs[32]`, `stack0` (16 KB) | 292 KB |
| `0x80277000` = `end` | **inizio della memoria libera**, fino a `PHYSTOP` | 32137 pagine (125,5 MB) |

All'avvio OpenSBI stampa le regioni che protegge con la PMP (Physical Memory
Protection), per esempio:

```
Domain0 Region01 : 0x0000000080040000-0x000000008005ffff M: (R,W) S/U: ()
Domain0 Region02 : 0x0000000080000000-0x000000008003ffff M: (R,X) S/U: ()
Domain0 Next Address : 0x0000000080200000
```

`S/U: ()` significa che dalla modalità S e U quelle pagine non si possono
né leggere né scrivere: anche il kernel è "ospite" del firmware.

Il quadro completo, fisico e virtuale:

```
 RAM fisica                          Spazio di ogni processo (virtuale)
 0x88000000 ┌───────────────────┐    0x80000000 ┌───────────────────┐
            │ pagine libere     │               │ stack (4 pagine)  │
            │ (free list di     │    0x7fffc000 ├───────────────────┤
            │ kalloc, ~125 MB)  │               │ (non mappato)     │
        end ├───────────────────┤               ├───────────────────┤
            │ kernel, programmi │               │ dati, costanti,   │
            │ ELF, stack del    │               │ codice            │
            │ kernel            │    0x40001000 ├───────────────────┤
 0x80200000 ├───────────────────┤               │ (pagina vuota)    │
            │ OpenSBI           │    0x40000000 └───────────────────┘
 0x80000000 └───────────────────┘
                                                + il kernel (RAM e dispositivi),
                                                  mappato senza bit U
```

### 4.2 Passo 1: la `.bss` e lo stack di avvio (`entry.S`)

Quando OpenSBI salta a `_entry` la paginazione è spenta: ogni indirizzo è un
indirizzo fisico. Prima di eseguire C servono due cose:

1. **azzerare la `.bss`**, da `__bss_start` a `__bss_end`. Il C presume che le
   variabili globali senza inizializzatore valgano 0: la `freelist` di
   `kalloc`, lo stato `UNUSED` (= 0) di tutti i `procs[]`, `ticks`...
   Nessuno l'ha fatto al posto nostro.
2. **uno stack**: `sp = stack0_top`, 16 KB riservati nella `.bss` stessa.
   Lo usano `main` e poi il ciclo dello scheduler per tutta la vita del sistema.

Gli stack del kernel dei processi **non si allocano**: sono un array statico
`kstacks[NPROC][8192]` in `proc.c`, e `allocproc()` assegna al processo
`i` lo stack `kstacks[i]`.

### 4.3 Passo 2: la free list delle pagine fisiche (`kalloc.c`)

```c
struct run { struct run *next; };   // sta DENTRO la pagina libera
static struct run *freelist;

void kinit(void) {
  for (p = PGROUNDUP(end); p + PGSIZE <= PHYSTOP; p += PGSIZE)
    kfree((void *)p);               // 32137 volte
}
```

- Non serve memoria aggiuntiva per sapere quali pagine sono libere: i primi
  8 byte di ogni pagina libera contengono il puntatore alla successiva
  (OSTEP cap. 17, "embedding a free list").
- `kfree` inserisce in testa, `kalloc` toglie dalla testa: è una pila (LIFO).
  Siccome `kinit` libera le pagine in ordine crescente, la prima pagina data
  da `kalloc` è l'ultima della RAM, `0x87fff000`, e poi si scende.
- `kalloc` **azzera** ogni pagina che consegna. Serve a tre cose: una tabella
  delle pagine nuova ha tutte le voci non valide; la `.bss` di un programma
  parte da zero senza codice apposta; un processo non può leggere i dati
  lasciati da un processo terminato.
- `kfree` controlla che l'indirizzo sia allineato e dentro `[end, PHYSTOP)`:
  un errore qui diventa subito un `panic` invece di una corruzione silenziosa.

Da notare: OpenSBI passa al kernel il device tree in `a1` (`Next Arg1` =
`0x87e00000`, in cima alla RAM). GlassOS non lo legge, perché conosce gli
indirizzi della macchina da `param.h`, quindi tratta anche quella zona come
libera e prima o poi la sovrascrive.

### 4.4 Passo 3: la tabella delle pagine del kernel e Sv39 (`vm.c`)

**Come traduce Sv39.** Un indirizzo virtuale usa 39 bit: tre indici da 9 bit e
uno scostamento da 12 bit. Ogni tabella è una pagina da 4 KB con 512 voci (PTE)
da 8 byte.

```
 VA 0x40001000 = │ VPN[2]=1 │ VPN[1]=0 │ VPN[0]=1 │ offset 0x000 │
                    9 bit      9 bit      9 bit      12 bit

 satp ─► radice ──[1]──► tabella L1 ──[0]──► tabella L0 ──[1]──► pagina fisica
         [0] dispositivi  (foglia: gigapagina da 1 GB)
         [2] RAM          (foglia: gigapagina da 1 GB)
```

Una PTE contiene il numero della pagina fisica (`PA2PTE(pa)` = `pa >> 12 << 10`)
e 10 bit di flag:

| Bit | Nome | Significato |
|---|---|---|
| 0 | `V` | voce valida |
| 1, 2, 3 | `R`, `W`, `X` | lettura, scrittura, esecuzione. **Se sono tutti 0 la voce punta alla tabella del livello sotto**; se almeno uno è 1 è una foglia |
| 4 | `U` | accessibile dalla modalità utente |
| 6, 7 | `A`, `D` | usata, modificata: GlassOS li mette subito a 1, così l'hardware non deve aggiornarli |

`PX(level, va)` estrae l'indice del livello dato. Una foglia nella tabella
radice mappa 1 GB in un colpo solo (gigapagina).

**`kvminit()`** costruisce una tabella con due sole voci:

```c
kernel_pt = kalloc();                        // la pagina 0x87fff000
kernel_pt[0] = PA2PTE(0)          | V R W   | A D;   // 0-1 GB: UART e altri dispositivi
kernel_pt[2] = PA2PTE(0x80000000) | V R W X | A D;   // 2-3 GB: tutta la RAM
kvmuse(kernel_pt);   // csrw satp, (8 << 60) | (kernel_pt >> 12) ; sfence.vma
```

- La RAM è mappata con **mappatura identica**: indirizzo virtuale = indirizzo
  fisico. Per questo l'istruzione che segue `csrw satp` continua a funzionare:
  il `pc` era un indirizzo fisico ed è anche un indirizzo virtuale valido.
  Per lo stesso motivo il kernel può usare i puntatori fisici restituiti da
  `kalloc` così come sono.
- Nessuna delle due voci ha il bit `U`: dal codice utente sono inaccessibili.
- `8 << 60` in `satp` seleziona la modalità Sv39; `sfence.vma` svuota la TLB.
- Dopo `kvminit` il kernel gira sempre con la paginazione attiva.

### 4.5 Passo 4: lo spazio di indirizzamento di un processo

Ogni processo ha la sua tabella radice, creata da `uvmcreate()`:

```c
pt = kalloc();
pt[0] = kernel_pt[0];   // stessi dispositivi
pt[2] = kernel_pt[2];   // stessa RAM
// pt[1], il gigabyte 0x40000000-0x7fffffff, è la memoria del processo
```

Le voci 0 e 2 sono condivise: quando arriva una trap il kernel è già mappato e
non serve cambiare `satp`. Lo scheduler carica la tabella del processo con
`kvmuse(p->pagetable)` prima di `swtch` e torna a `kernel_pt` dopo.

**`kexec()`** riempie la voce 1 a partire dal file ELF:

1. per ogni segmento `PT_LOAD` del file, per ogni pagina: `uvmmap(pt, va, perm)`,
   che chiama `walk(pt, va, 1)` per creare le tabelle intermedie mancanti,
   prende una pagina con `kalloc` e scrive la PTE foglia. I permessi vengono
   dai flag del segmento: codice `R X U`, costanti `R U`, dati `R W U`;
2. copia i byte del file con `copyout_raw` (il codice non è scrivibile, quindi
   serve una copia che ignori `W`). La parte oltre `filesz`, la `.bss` del
   programma, resta a zero perché `kalloc` azzera;
3. mappa 4 pagine di stack sotto `USER_TOP` (`0x7fffc000`-`0x7fffffff`, `R W U`);
4. copia gli argomenti in cima allo stack. Per `job 30`:

```
 0x80000000  USER_TOP
 0x7ffffff0  "job\0"
 0x7fffffe0  "30\0"
 0x7fffffc0  argv[] = { 0x7ffffff0, 0x7fffffe0, 0 }   ◄── sp, a1
                                                          a0 = argc = 2
```

5. solo alla fine, quando nulla può più fallire, sostituisce la tabella vecchia
   e la libera con `uvmfree`. Se qualcosa va storto prima, il processo
   conserva la sua memoria e `exec` restituisce -1.

Così è fatta la tabella di `init` dopo `kexec`:

```
 radice (1 pagina)
 ├── [0] gigapagina dispositivi       (del kernel, senza U)
 ├── [2] gigapagina RAM               (del kernel, senza U)
 └── [1] tabella L1 (1 pagina)
      ├── [0]   tabella L0 (1 pagina)       copre 0x40000000-0x401fffff
      │          ├── [1] codice    0x40001000   R X U
      │          └── [2] costanti  0x40002000   R U
      └── [511] tabella L0 (1 pagina)       copre 0x7fe00000-0x7fffffff
                 └── [508..511] stack  0x7fffc000-0x7fffffff   R W U
```

In tutto 10 pagine: 4 di tabelle, 2 di programma, 4 di stack. Si può
verificare: all'avvio la riga `[boot] kalloc` mostra 32137 pagine, e il
comando `ps` subito dopo mostra `free physical pages: 32115`. La differenza, 22 pagine, è
`kernel_pt` (1) + `init` (10) + `sh` (11: ha anche una pagina di dati).

### 4.6 `fork` e la liberazione della memoria

- `uvmcopy()` (in `kfork`) duplica **tutto** l'albero della voce 1: per ogni
  tabella e ogni pagina ne alloca una nuova, copia i 4 KB e mantiene gli
  stessi flag. Padre e figlio hanno quindi pagine fisiche diverse agli stessi
  indirizzi virtuali. È la copia "eager": il copy-on-write è un esercizio futuro.
- `uvmfree()` percorre l'albero della voce 1 con `freetree` e rende ogni
  pagina a `kfree`, tabelle comprese. Le voci 0 e 2 non si toccano: sono del
  kernel. Viene chiamata in `exec` (tabella vecchia) e in `wait`
  (`freeproc`, quando il padre raccoglie lo zombie).

### 4.7 Come il kernel legge la memoria dell'utente: `copyin` e `copyout`

`write(1, buf, n)` passa al kernel un **indirizzo virtuale dell'utente**.
Il kernel non lo usa mai come puntatore:

```c
static uint64 userpage(pagetable_t pt, uint64 va, int need) {
  if (va < USER_BASE || va >= USER_TOP) return 0;   // solo il gigabyte utente
  pte = walk(pt, va, 0);
  if (!pte || !(*pte & PTE_V) || (*pte & need) != need) return 0;
  return PTE2PA(*pte);                              // indirizzo fisico
}
```

`copyin` chiede `U|R`, `copyout` chiede `U|W`, e poi copiano usando
l'**indirizzo fisico**, che il kernel vede grazie alla mappatura identica della RAM.
I motivi sono due:

- **sicurezza:** se il kernel dereferenziasse `buf` così com'è, un programma
  potrebbe passare un indirizzo del kernel (che è mappato!) e farsi
  scrivere o leggere memoria riservata. `userpage` accetta solo indirizzi
  utente con i permessi giusti;
- **hardware:** con il bit `SUM` di `sstatus` a 0 (GlassOS non lo attiva mai),
  la modalità S non può accedere alle pagine con bit `U`. Un accesso diretto
  causerebbe una page fault nel kernel.

---

## 5. La limited direct execution in dettaglio

Riferimento: OSTEP cap. 6. L'idea: il programma gira **direttamente** sulla
CPU, alla massima velocità, ma con dei **limiti**. Ci sono due problemi da
risolvere:

1. **Operazioni riservate:** il programma non deve poter fare I/O, cambiare la
   tabella delle pagine o spegnere la macchina. Gira in U-mode e, quando ha
   bisogno del kernel, fa una trap.
2. **Riprendere la CPU:** il kernel non è in esecuzione mentre gira il
   programma. Come fa a riprendere il controllo se il programma non lo
   restituisce? Con l'interrupt del timer.

### 5.1 Dai concetti di OSTEP a RISC-V e GlassOS

| Concetto in OSTEP | In RISC-V | In GlassOS |
|---|---|---|
| user mode / kernel mode | U-mode / S-mode; la modalità precedente è in `sstatus.SPP` | |
| trap table, impostata all'avvio | registro `stvec`: l'indirizzo dove saltare per **tutte** le trap | `trapinit()` (`kernelvec`), `usertrapret()` (`uservec`) |
| istruzione trap | `ecall` | `user/usys.S` |
| return-from-trap | `sret` | fine di `userret` in `kernelvec.S` |
| numero della chiamata di sistema | registro `a7`; argomenti in `a0`-`a5`; risultato in `a0` | `syscall()` in `syscall.c` |
| kernel stack del processo | | `kstacks[i]`, indirizzo in `trapframe.kernel_sp` |
| salvataggio dei registri nella trap | l'hardware salva **solo** `pc`, causa e modalità | `uservec` salva tutti i 31 registri nel `trapframe` |
| interrupt del timer | `sie.STIE`, richiesta a OpenSBI | `timerinit()`, `clockintr()`, `sbi_set_timer()` |
| context switch | | `swtch.S`, chiamato da `sched()` e `scheduler()` |

### 5.2 I registri di controllo (CSR) coinvolti

| CSR | Chi lo scrive | Contenuto |
|---|---|---|
| `stvec` | kernel | indirizzo del gestore delle trap: `uservec` se si torna in U-mode, `kernelvec` mentre si è nel kernel |
| `sepc` | hardware nella trap, kernel prima di `sret` | il `pc` dove la trap è avvenuta / dove `sret` tornerà |
| `scause` | hardware | il motivo: 8 = `ecall` da U-mode, timer = interrupt (bit alto a 1) + 5, 13/15 = page fault ... |
| `stval` | hardware | informazione extra, per esempio l'indirizzo che ha causato la page fault |
| `sstatus` | entrambi | `SIE`: interrupt abilitati in S-mode; `SPIE`: valore di `SIE` prima della trap; `SPP`: modalità prima della trap (0 = U) |
| `sscratch` | kernel | in U-mode contiene l'indirizzo del `trapframe` del processo |
| `sie` | kernel | quali interrupt sono abilitati; GlassOS accende solo `STIE` (timer) |
| `satp` | kernel | la tabella delle pagine in uso (vedi §4.4) |

Le funzioni `r_sepc()`, `w_stvec()` ... sono in `kernel/riscv.h`: ognuna è una
sola istruzione `csrr` o `csrw`.

### 5.3 Che cosa fa l'hardware, e che cosa no

Quando avviene una trap, la CPU esegue in un colpo solo:

```
 sepc  ← pc                  (dove riprendere)
 scause, stval ← motivo
 sstatus.SPP  ← modalità corrente (U = 0)
 sstatus.SPIE ← sstatus.SIE
 sstatus.SIE  ← 0            (interrupt spenti)
 modalità     ← S
 pc           ← stvec
```

E con `sret`, il contrario:

```
 pc           ← sepc
 modalità     ← sstatus.SPP
 sstatus.SIE  ← sstatus.SPIE
```

Tutto il resto lo fa il software. In particolare **la CPU non salva nessun
registro generale e non cambia stack**: in x86, come descritto da OSTEP, una
parte di questo lavoro la fa l'hardware; in RISC-V se ne occupa `uservec`.

### 5.4 Viaggio di una chiamata di sistema, istruzione per istruzione

**1. Il programma (U-mode).** `write(1, "ciao", 4)` è una normale chiamata di
funzione: il compilatore mette gli argomenti in `a0`, `a1`, `a2` e salta a
`write`, definita in `user/usys.S`:

```asm
write: li a7, SYS_write    # numero della chiamata di sistema
       ecall               # trap: la CPU passa in S-mode e salta a stvec
       ret                 # si arriva qui dopo sret, con il risultato in a0
```

**2. `uservec` (`kernel/kernelvec.S`), ancora con i registri del programma.**
Il problema: per salvare i registri serve un registro che contenga
l'indirizzo dove salvarli, ma tutti i registri contengono valori del
programma. La soluzione è `sscratch`, preparato in anticipo con l'indirizzo
del `trapframe`:

```asm
uservec:
    csrrw a0, sscratch, a0   # scambio: a0 = &trapframe, sscratch = a0 dell'utente
    sd ra, 0(a0)             # salva ra, sp, gp, ... t6 negli offset del trapframe
    sd sp, 8(a0)
    ...
    csrr t0, sscratch        # recupera l'a0 originale
    sd t0, 72(a0)
    ld sp, 256(a0)           # sp = trapframe.kernel_sp: ora siamo sullo stack del kernel
    call usertrap
```

Gli offset (0, 8, ..., 248 = `epc`, 256 = `kernel_sp`) devono coincidere con
l'ordine dei campi di `struct trapframe` in `proc.h`: il commento lì avverte di non cambiarlo.

**3. `usertrap()` (`kernel/trap.c`), in C sullo stack del kernel.**

```c
w_stvec((uint64)kernelvec);   // da qui in poi, una trap andrebbe a kernelvec
p->tf.epc = r_sepc();         // dove era il programma
if (r_scause() == SCAUSE_ECALL_U) {
  p->tf.epc += 4;             // al ritorno, salta l'istruzione ecall
  syscall();
} ...
usertrapret();
```

- `stvec` cambia per primo: `uservec` presume che `sscratch` contenga il
  trapframe, cosa che nel kernel non è più vera.
- `sepc` viene copiato nel trapframe perché il processo potrebbe cedere la
  CPU (per esempio con `sleep`) e un altro processo sovrascriverebbe `sepc`.
- `+4`: senza, il programma rieseguirebbe `ecall` all'infinito.

**4. `syscall()` (`kernel/syscall.c`).** Legge il numero da `tf->a7` e gli
argomenti da `tf->a0`, `tf->a1` ...: sono i valori salvati da `uservec`. Per
`SYS_write` chiama `sys_write`, che copia il buffer con `copyin` (§4.7) e lo
scrive sulla UART. Il risultato va in `tf->a0`, che `userret` caricherà in `a0`.

**5. `usertrapret()` (`kernel/trap.c`), il ritorno.**

```c
intr_off();                       // nessun interrupt mentre si preparano i CSR
w_stvec((uint64)uservec);         // la prossima trap arriverà da U-mode
w_sscratch((uint64)&p->tf);       // per il prossimo csrrw di uservec
x = r_sstatus();
x &= ~SSTATUS_SPP;                // sret tornerà in U-mode
x |= SSTATUS_SPIE;                // con gli interrupt abilitati
w_sstatus(x);
w_sepc(p->tf.epc);                // dove riprendere
userret(&p->tf);
```

**6. `userret` (`kernel/kernelvec.S`).** Ricarica tutti i registri dal
trapframe, `a0` per ultimo perché contiene l'indirizzo del trapframe, ed
esegue `sret`. La CPU torna in U-mode all'istruzione dopo `ecall`.

Riassunto:

```
 U  user/usys.S      li a7, SYS_write ; ecall
 ─────────────────── la CPU passa in S-mode e salta a stvec = uservec ─────────
 S  kernelvec.S      uservec: salva i registri nel trapframe, passa allo stack del kernel
    trap.c           usertrap: scause = 8 (ecall dall'utente) → epc += 4
    syscall.c        syscall: legge a7 → sys_write → copyin + uart_putc
    trap.c           usertrapret: stvec = uservec, sscratch = trapframe, sepc = epc
    kernelvec.S      userret: ricarica i registri ; sret
 ─────────────────── la CPU torna in U-mode, all'istruzione dopo ecall ────────
 U  il risultato è in a0
```

### 5.5 Il timer: come il kernel riprende la CPU

**Preparazione.** `timerinit()` chiede a OpenSBI il primo interrupt tra 10 ms
(`sbi_set_timer(r_time() + TIMEBASE / TICK_HZ)`, cioè 100 000 cicli del timer
da 10 MHz) e accende `STIE` in `sie`. Il kernel non può programmare il timer
da solo: il registro di confronto è accessibile solo in M-mode, quindi
`sbi_set_timer` fa una `ecall` verso OpenSBI (estensione SBI "TIME"). Quando il
momento arriva, OpenSBI segnala alla modalità S un interrupt del timer.

**Quando può arrivare.** Gli interrupt sono abilitati (`SIE` = 1) solo in due
situazioni:
- mentre gira un programma utente: `usertrapret` mette `SPIE` = 1, e `sret` lo copia in `SIE`;
- nel ciclo idle dello scheduler (`intr_on()` dopo `wfi`), quando nessuno è pronto.

In tutto il resto del codice del kernel `SIE` è 0: una trap lo spegne in
automatico e nessuno lo riaccende. Per questo il kernel non viene mai
interrotto a metà di una sua operazione.

**Che cosa succede a ogni tick.** L'hardware entra in `uservec` come per una
chiamata di sistema; `usertrap` trova `scause` = timer e fa:

```c
clockintr();                       // nuovo interrupt tra 10 ms, ticks++, sveglia chi dorme
p->runtime++;
int preempt = policy->tick(p);     // la politica decide: 1 = togli la CPU
if (preempt)
  yield(ENQ_PREEMPT);              // p torna in coda, sched() → swtch → scheduler
usertrapret();                     // eseguito quando p tornerà in esecuzione
```

Qui `epc` **non** aumenta di 4: il programma è stato interrotto prima di
eseguire l'istruzione a `sepc` e deve eseguirla al ritorno.

```
 U  il programma sta calcolando
 ─────────────────── interrupt del timer → uservec ────────────────────────────
 S  usertrap: scause = timer
      clockintr():   riprogramma il timer, ticks++,
                     rilascia i job trattenuti, legge la tastiera,
                     sveglia chi ha finito sleep, boost MLFQ
      p->runtime++
      policy->tick(p) == 1 ?  ──sì──►  yield(): p in coda, sched() → scheduler
                     │ no
      usertrapret → il programma riprende da dove era stato interrotto
```

### 5.6 Il protocollo completo, come nella Figura 6.3 di OSTEP

Il processo A viene interrotto dal timer e la CPU passa al processo B:

| Hardware | Kernel (S-mode) | Programma (U-mode) |
|---|---|---|
| | **all'avvio:** `trapinit` scrive `stvec`; `timerinit` chiede il primo tick | |
| | crea A (`allocproc`, `kexec`); `scheduler` sceglie A, `swtch` → `forkret` → `usertrapret` → `userret` → `sret` | |
| modalità ← U, `pc` ← `sepc` | | A esegue |
| **interrupt del timer:** `sepc` ← `pc`, `SPP` ← U, `SIE` ← 0, modalità ← S, `pc` ← `stvec` | | |
| | `uservec` salva i registri di A in `A->tf`, passa allo stack del kernel di A | |
| | `usertrap` → `clockintr`; `policy->tick(A)` = 1 → `yield` | |
| | `swtch(&A->ctx, &cpu0.ctx)`: salva i registri del kernel di A, riprende lo scheduler | |
| | `scheduler`: `pick` → B; `kvmuse(B->pagetable)`; `swtch(&cpu0.ctx, &B->ctx)` | |
| | B riprende dentro la **sua** `usertrap`, dove si era fermato → `usertrapret` → `userret` → `sret` | |
| modalità ← U, `pc` ← `sepc` di B | | B esegue |

Ci sono due salvataggi di registri, come in OSTEP: il **trapframe** (registri
utente, salvati da `uservec`) e il **context** (registri del kernel, salvati
da `swtch`). Vedi la tabella nel §8.

### 5.7 Le eccezioni: la protezione in azione

Se il programma fa qualcosa di vietato (istruzione illegale, accesso a una
pagina senza bit `U`, scrittura sul codice), la CPU fa una trap con
`scause` = 2, 12, 13 o 15. `usertrap` non ha un caso per queste cause, quindi:

```
[kernel] pid 5 (prog): store page fault, sepc=0x40001010 stval=0x80200000: process killed
```

e chiama `kexit(-1)`. Il kernel resta in piedi e la shell riceve il codice di
uscita da `wait`. È la risposta di OSTEP alla domanda "che cosa succede se un
processo prova a fare qualcosa che non deve".

### 5.8 Il primo ingresso in modalità utente

All'avvio non c'è nessuna trap da cui "tornare": il kernel ne **simula** una
(OSTEP la chiama "return-from-trap" all'avvio). `allocproc()` mette
`ctx.ra = forkret` e `ctx.sp` = cima dello stack del kernel; `kexec()` mette
nel trapframe `epc` = indirizzo di partenza del programma, `sp` = stack
utente, `a0`/`a1` = `argc`/`argv`. Quando lo scheduler fa `swtch` verso il
nuovo processo, il `ret` finale di `swtch` salta a `forkret()`, che chiama
`usertrapret()`: da lì in poi il percorso è identico al ritorno da una
chiamata di sistema. Ogni figlio creato da `fork` parte nello stesso modo, con
`a0` = 0 nel trapframe.

### 5.9 `kernelvec`: le trap dentro il kernel

`kernelvec` gestisce le trap che arrivano mentre si è già in S-mode. In
GlassOS succede solo nel ciclo idle dello scheduler, l'unico punto del kernel
con gli interrupt accesi. Salva i registri temporanei sullo stack corrente,
chiama `kerneltrap()` (che gestisce solo il timer: qualunque altra causa è un
bug del kernel e produce un `panic`), ripristina e fa `sret`.

---

## 6. Chiamate di sistema, interrupt e console

Il §5 spiega il **meccanismo** con cui un programma entra nel kernel. Questa
sezione elenca **che cosa** può chiedere (le chiamate di sistema), **quali
eventi** interrompono la CPU (gli interrupt) e come funziona l'unico
dispositivo di GlassOS, la UART.

### 6.1 Le 14 chiamate di sistema

I numeri sono in `include/syscall.h` (condiviso da kernel e programmi), le
funzioni utente in `user/usys.S` (una per chiamata: `li a7, N; ecall; ret`), i
prototipi in `user/user.h`. Lo smistamento è lo `switch` di `syscall()` in
`kernel/syscall.c`.

| N. | Chiamata (lato utente) | Nel kernel | Che cosa fa | OSTEP |
|---|---|---|---|---|
| 1 | `exit(status)` | `kexit` | termina il processo: diventa ZOMBIE e sveglia il padre. Non ritorna | cap. 5 |
| 2 | `fork()` | `kfork` | copia memoria e registri; 0 al figlio, pid del figlio al padre | cap. 5 |
| 3 | `wait(&status)` | `kwait` | aspetta un figlio ZOMBIE, ne copia il codice di uscita e ne libera la memoria | cap. 5 |
| 4 | `exec(nome, argv)` | `sys_exec` → `kexec` | sostituisce la memoria con un programma di `progtab`; copia gli argomenti con `copyinstr` | cap. 5 |
| 5 | `getpid()` | `p->pid` | il pid del processo | cap. 4 |
| 6 | `write(fd, buf, n)` | `sys_write` | solo fd 1 e 2: copia `buf` a blocchi di 128 byte con `copyin` e lo manda alla UART | cap. 6 |
| 7 | `read(fd, buf, n)` | `console_read` | solo fd 0: si blocca finché non c'è una riga intera, poi la copia con `copyout` | cap. 6 |
| 8 | `sleep(n)` | `sys_sleep` | si blocca per `n` tick (stato SLEEPING) | cap. 4 |
| 9 | `uptime()` | `ticks` | i tick trascorsi dall'avvio | |
| 10 | `yield()` | `yield` | cede volontariamente la CPU (evento YIELD) | cap. 6 |
| 11 | `getruntime()` | `p->runtime` | i tick di CPU usati dal processo | cap. 7 |
| 12 | `sysctl(chiave, a, b)` | `sched_ctl` | le "manopole" dello scheduler e della traccia (§6.2) | cap. 7-9 |
| 13 | `ps()` | `procdump` | stampa la tabella dei processi e le pagine libere | |
| 14 | `halt()` | `sbi_shutdown` | spegne la macchina con l'estensione SRST di OpenSBI; QEMU termina | |

Regole comuni:
- il numero va in `a7`, gli argomenti in `a0`-`a5`, il risultato torna in `a0`;
- -1 indica un errore (puntatore non valido, fd non supportato, programma inesistente);
- un numero sconosciuto non manda in crash il kernel: stampa
  `unknown system call` e restituisce -1;
- gli indirizzi passati dal programma non vengono mai usati come puntatori:
  passano sempre da `copyin`, `copyout` o `copyinstr` (§4.7).

Mancano tutte le chiamate legate ai file (`open`, `close`, `dup`, `pipe`,
`link`, `unlink`...), oltre a `kill` e `sbrk`: non c'è ancora un file system né
memoria dinamica. Arriveranno con i blocchi 2 (`sbrk`), 3 (`clone`, lock) e
5 (file).

### 6.2 `sysctl`: una chiamata, molte manopole

Invece di aggiungere una chiamata di sistema per ogni parametro, GlassOS ne usa
una sola con una chiave (`SC_*` in `include/syscall.h`). I comandi `sched`,
`trace` e la sintassi `t=300 job ...` della shell passano tutti da qui.

| Chiave | Argomenti | Effetto |
|---|---|---|
| `SC_POLICY` | `a` = politica (`SP_FIFO` ... `SP_LOTTERY`) | cambia politica; le code si ricostruiscono |
| `SC_QUANTUM` | `a` = tick | quanto di tempo (RR, MLFQ, lottery) |
| `SC_ALLOT` | `a` = quanti | allotment di MLFQ per livello |
| `SC_BOOST` | `a` = tick (0 = mai) | periodo del boost di MLFQ |
| `SC_LEVELS` | `a` = numero | code di MLFQ |
| `SC_STAY` | `a` = 0 o 1 | 1 = vecchia regola 4 di MLFQ, "imbrogliabile" |
| `SC_SEED` | `a` = seme | generatore casuale della lottery |
| `SC_TICKETS` | `a` = pid, `b` = biglietti | biglietti della lottery |
| `SC_HINT` | `a` = pid, `b` = durata | l'"oracolo" di SJF e STCF |
| `SC_BURST` | `a` = tick | burst dichiarato dal processo (§5.5, fine del job sul tick) |
| `SC_GATE` | `a` = 0 o 1 | il cancello della shell: trattiene i nuovi processi (HELD) |
| `SC_TRACE` | `a` = 0 o 1 | accende o spegne le righe `@` |
| `SC_SHOW` | | stampa la configurazione dello scheduler |

### 6.3 Come si aggiunge una chiamata di sistema

Quattro file, per esempio per `getppid()`:

1. `include/syscall.h`: `#define SYS_getppid 15` e `SYS_COUNT` a 15;
2. `user/usys.S`: `SYSCALL(getppid)`;
3. `user/user.h`: `int getppid(void);`
4. `kernel/syscall.c`: `case SYS_getppid: r = p->parent ? p->parent->pid : 0; break;`

Il Makefile ricompila tutto; la riga `[boot] trap` mostrerà 15 chiamate.

### 6.4 Le sorgenti di interrupt

RISC-V prevede tre tipi di interrupt per la modalità S. GlassOS ne abilita
**uno solo**: in `timerinit()` accende soltanto il bit `STIE` di `sie`.

| Tipo | `scause` | In GlassOS |
|---|---|---|
| **Timer** (STI) | interrupt, codice 5 | **sì**: 100 al secondo (1 tick = 10 ms), richiesti a OpenSBI con `sbi_set_timer` |
| Software (SSI) | interrupt, codice 1 | no: serve a far comunicare le CPU, arriverà con il multicore (blocco 3) |
| Esterni (SEI), dai dispositivi tramite il controller PLIC | interrupt, codice 9 | no: la UART lavora in polling; gli interrupt dei dispositivi sono previsti nel blocco 4 |

Le altre trap sono **eccezioni**, causate dall'istruzione in esecuzione:

| `scause` | Eccezione | Che cosa fa GlassOS |
|---|---|---|
| 8 | `ecall` dalla modalità U | chiamata di sistema (§5.4) |
| 2 | istruzione illegale | termina il processo (§5.7) |
| 12, 13, 15 | page fault in esecuzione, lettura, scrittura | termina il processo (§5.7) |
| qualunque | eccezione dentro il kernel | `panic` |

L'interrupt del timer può arrivare solo in due punti: mentre gira un programma
utente (`uservec` → `usertrap`) o nel ciclo idle dello scheduler
(`kernelvec` → `kerneltrap`). Nel resto del kernel gli interrupt sono spenti
(§5.5). `uptime()` conta i tick dall'avvio, `getruntime()` quelli in cui il
processo era in esecuzione.

### 6.5 La UART: l'unico dispositivo

```
[boot] uart     ch. 36    16550 at 0x10000000, polled, set up by OpenSBI
```

La UART (Universal Asynchronous Receiver-Transmitter) è una porta seriale: è il
canale da cui passa tutto quello che vedi e scrivi.

**Perché la UART.**
- È il dispositivo più semplice: la 16550 della macchina `virt` di QEMU si
  usa con tre registri a indirizzi fissi, e `kernel/uart.c` è una trentina di
  righe. Uno schermo e una tastiera veri richiederebbero un driver per il
  framebuffer, i font, il protocollo della tastiera.
- QEMU con `-nographic` (nel Makefile) collega la UART a stdin e stdout del
  terminale: scrivi nel terminale ed è come digitare su una tastiera collegata
  alla seriale. Per questo `tools/run.sh` può mandare i comandi delle demo in
  pipe e salvarne l'output.
- È già pronta: OpenSBI la usa per il suo banner, quindi velocità e formato
  sono impostati. `uartinit()` non programma niente.
- Anche i sistemi veri hanno una console seriale (in Linux `console=ttyS0`),
  perché funziona prima di qualunque altro driver.

**I registri usati** (`UART0` = `0x10000000`, mappato dalla voce 0 della
tabella del kernel, §4.4):

| Registro | Offset | Uso |
|---|---|---|
| `THR` (Transmit Holding Register) | 0, in scrittura | il byte da trasmettere |
| `RHR` (Receive Holding Register) | 0, in lettura | il byte ricevuto |
| `LSR` (Line Status Register) | 5 | bit 0 = è arrivato un byte; bit 5 = si può trasmettere |

**Polling, non interrupt.** Il driver controlla `LSR` in un ciclo:
`uart_putc` aspetta che il bit 5 sia a 1 e poi scrive `THR` (convertendo
`\n` in `\r\n` per il terminale); `uart_getc` restituisce `RHR` se il bit 0 è
a 1, altrimenti -1. Usare gli interrupt richiederebbe di programmare il PLIC,
un gestore per l'interrupt della UART e un buffer: è il materiale del
capitolo 36 (polling contro interrupt), lasciato al blocco 4.

**Il viaggio di un carattere in uscita** (`printf` in un programma):

```
 U  printf → write(1, buf, n) → ecall
 S  sys_write: copyin a blocchi di 128 byte → uart_putc per ogni byte
    uart_putc: aspetta LSR bit 5 → scrive THR
 QEMU  il byte appare sul terminale
```

Anche il kernel scrive sulla UART con `kprintf`: messaggi `[boot]`, righe
`@` della traccia, `ps`, `panic`.

**Il viaggio di un carattere in ingresso** (`kernel/console.c`):

```
 QEMU   premi un tasto: il byte entra nella coda di ricezione della UART
        (ci resta finché qualcuno non lo legge)
 U      la shell chiama read(0, buf, n)
 S      console_read: nessuna riga pronta → reader_waiting = 1, sleep
 S      a ogni tick, clockintr → console_poll():
          c'è qualcuno in attesa? sì → legge RHR finché ci sono byte:
            eco del carattere sul terminale, gestione del backspace,
            aggiunta al buffer della riga (128 caratteri)
          arrivato '\n' → riga pronta → wakeup
 S      console_read si risveglia → copyout della riga nel buffer della shell
 U      read restituisce il numero di byte
```

Due conseguenze da notare:
- l'eco e la lettura avvengono al tick, quindi con un ritardo di al massimo
  10 ms, che a mano non si nota;
- `console_poll` legge la UART **solo se qualcuno aspetta input**. Mentre un
  job è in esecuzione, i comandi scritti in anticipo restano nella coda della
  UART e la shell li riceve quando torna a chiedere una riga. Così le demo
  possono mandare tutti i comandi insieme.

---

## 7. I file principali

Le righe indicano la dimensione approssimativa. ★ = da leggere per primi.

### Avvio e trap (OSTEP cap. 6)

| File | Righe | Ruolo | Funzioni chiave |
|---|---|---|---|
| `kernel/entry.S` | 23 | primo codice eseguito | `_entry` |
| `kernel/main.c` | 39 | sequenza di inizializzazione | `main` |
| ★ `kernel/trap.c` | 122 | gestione di chiamate di sistema, timer ed eccezioni | `usertrap`, `usertrapret`, `kerneltrap`, `clockintr` |
| ★ `kernel/kernelvec.S` | 128 | salvataggio e ripristino dei registri nelle trap | `uservec`, `userret`, `kernelvec` |
| `kernel/syscall.c` | 89 | tabella delle chiamate di sistema | `syscall`, `sys_exec`, `sys_write` |

### Processi e scheduling (OSTEP cap. 4-9)

| File | Righe | Ruolo | Funzioni chiave |
|---|---|---|---|
| ★ `kernel/proc.h` | 61 | `struct proc`, `trapframe`, `context` | |
| ★ `kernel/proc.c` | 292 | ciclo di vita dei processi e ciclo dello scheduler | `scheduler`, `kfork`, `kexit`, `kwait`, `sleep`, `wakeup`, `yield` |
| ★ `kernel/swtch.S` | 35 | il context switch | `swtch` |
| `kernel/exec.c` | 127 | caricatore di programmi ELF | `kexec` |
| `kernel/sched.h` | 43 | interfaccia delle politiche | `struct sched_policy` |
| `kernel/sched.c` | 173 | code, cambio di politica, `sysctl` | `sched_ctl`, `q_push`, `q_pop` |
| `kernel/sched_fifo.c` | 13 | FIFO (cap. 7) | |
| `kernel/sched_sjf.c` | 43 | SJF e STCF (cap. 7) | `pick`, `stcf_tick` |
| `kernel/sched_rr.c` | 22 | round robin (cap. 7) | `tick` |
| ★ `kernel/sched_mlfq.c` | 90 | MLFQ con le 5 regole (cap. 8) | `tick`, `global_tick` |
| `kernel/sched_lottery.c` | 56 | lottery (cap. 9) | `pick` |

### Memoria (OSTEP cap. 17-20)

| File | Righe | Ruolo | Funzioni chiave |
|---|---|---|---|
| `kernel/kalloc.c` | 43 | allocatore di pagine fisiche con free list | `kinit`, `kalloc`, `kfree` |
| `kernel/vm.c` | 205 | tabelle Sv39 e copie tra kernel e utente | `walk`, `uvmcopy`, `uvmfree`, `copyin`, `copyout` |
| `kernel/riscv.h` | 54 | registri di controllo (CSR) e macro delle PTE | |

### Dispositivi e supporto

| File | Ruolo |
|---|---|
| `kernel/uart.c` | driver della seriale 16550, in polling |
| `kernel/console.c` | lettura di una riga dalla tastiera, con eco |
| `kernel/sbi.c` | chiamate a OpenSBI: timer e spegnimento |
| `kernel/printf.c` | `kprintf`, `panic` e `trace` (le righe `@ ...`) |
| `kernel/param.h` | costanti: numero di processi, indirizzi, frequenza del timer |
| `kernel/defs.h` | prototipi di tutte le funzioni del kernel |

### Spazio utente

| File | Ruolo |
|---|---|
| `user/start.S` | `_start`: chiama `main(argc, argv)` e poi `exit` |
| `user/usys.S` | una funzione per chiamata di sistema: `li a7, N; ecall; ret` |
| `user/ulib.c` | mini libreria C: stringhe, `printf`, `burn` |
| ★ `user/sh.c` | la shell: `fork`, `exec`, `wait`, comandi interni |
| `user/init.c` | primo processo: avvia la shell e adotta gli orfani |
| `user/job.c`, `iojob.c`, `cpu.c`, `forkdemo.c` | carichi di lavoro per le demo |

---

## 8. Le strutture dati

### `struct proc` (`kernel/proc.h`)

```c
struct proc {
  enum procstate state;     // UNUSED, USED, HELD, RUNNABLE, RUNNING, SLEEPING, ZOMBIE
  int pid;  char name[16];  struct proc *parent;
  void *chan;               // su cosa dorme
  pagetable_t pagetable;    // la sua memoria
  struct trapframe tf;      // registri utente, salvati a ogni trap
  struct context ctx;       // registri del kernel, salvati da swtch
  uint64 t_arrive, t_first, t_end, runtime;   // statistiche per le metriche
  int level, tickets; long hint; ...          // campi delle politiche
};
```

Tutti i processi stanno in un array fisso, `procs[32]`. Ogni processo ha anche
uno stack del kernel da 8 KB.

### Due insiemi di registri salvati

| | `trapframe` | `context` |
|---|---|---|
| Quando si salva | il programma entra nel kernel (trap) | il kernel cede la CPU (`swtch`) |
| Chi lo salva | `uservec` in `kernelvec.S` | `swtch` in `swtch.S` |
| Quanti registri | tutti i 31 + `epc` (dove riprendere) | 14 (`ra`, `sp`, `s0`-`s11`) |
| A cosa serve | tornare al programma utente | tornare dentro il kernel, dove si era fermato |

### Gli stati di un processo

```
           fork()                  scelto dallo scheduler
 [HELD] ──────────► [RUNNABLE] ─────────────────────► [RUNNING]
                     ▲     ▲  ◄──── tick: la politica ──┘ │  │
                     │     │        toglie la CPU         │  │
                     │     └──── wakeup ◄── [SLEEPING] ◄──┘  │  sleep, wait, lettura
                                                             │
                                          exit() ──► [ZOMBIE] ──► wait() del padre ──► [UNUSED]
```

`HELD` è lo stato dei processi trattenuti dal "cancello" della shell: con
`job 30 & job 5` vengono rilasciati tutti insieme all'inizio del tick successivo.

### `struct sched_policy` (`kernel/sched.h`)

```c
struct sched_policy {
  const char *name;
  void (*init)(void);                        // svuota le code
  void (*enqueue)(struct proc *p, int why);  // p diventa pronto
  struct proc *(*pick)(void);                // sceglie il prossimo
  int (*tick)(struct proc *cur);             // a ogni tick: 1 = togli la CPU
  void (*global_tick)(void);                 // opzionale (boost MLFQ)
};
```

Il ciclo dello scheduler conosce solo queste cinque funzioni: ogni politica è
un "plugin" in un suo file.

---

## 9. I percorsi fondamentali

La chiamata di sistema e l'interrupt del timer sono descritti passo per passo nel §5.

### 9.1 Context switch

```
 processo A (nel kernel)          scheduler (stack0)                processo B
 ───────────────────────          ──────────────────                ──────────
 yield() / sleep() / exit()
 sched():
   swtch(&A->ctx, &cpu.ctx) ───►  ritorna dal suo swtch
                                  kvmuse(kernel_pt)
                                  p = policy->pick()   → B
                                  kvmuse(B->pagetable)  (+ sfence.vma)
                                  swtch(&cpu.ctx, &B->ctx) ───────►  ritorna dal
                                                                     suo swtch
```

`swtch` salva 14 registri nel `context` del vecchio, carica quelli del nuovo
e fa `ret`. Siccome `ra` e `sp` sono cambiati, quel `ret` continua nel codice
dell'altro processo.

### 9.2 `fork`, `exec`, `exit`, `wait`

```
 kfork()   allocproc() → nuova struct proc, pid, stack del kernel, tabella vuota
           uvmcopy()   → copia pagina per pagina la memoria del padre
           tf figlio = tf padre, ma a0 = 0   (il figlio vede fork() == 0)
           HELD se il cancello è chiuso, altrimenti RUNNABLE

 kexec()   cerca il programma in progtab, controlla l'intestazione ELF
           tabella nuova: un segmento ELF alla volta (uvmmap + copia)
           stack di 4 pagine con argv; epc = indirizzo di partenza
           sostituisce la tabella vecchia e la libera

 kexit()   gli orfani passano a init; stato ZOMBIE; sveglia il padre
 kwait()   trova un figlio ZOMBIE → copia il codice di uscita → freeproc()
           (la memoria si libera qui: chi esce sta ancora usando la sua tabella)
```

### 9.3 Come si osserva tutto: la traccia

Con `trace on`, il kernel chiama `trace()` in ogni punto di decisione e stampa
righe come `@ t=48 cpu=0 RUN pid=4 level=0`. `tools/gantt.py` le legge, ricostruisce
per ogni job gli intervalli in cui era in esecuzione, pronto o bloccato, e
calcola tempo di risposta, turnaround e attesa (cap. 7).

| Evento | Dove nasce | Significato |
|---|---|---|
| `ARRIVE` | `make_runnable` | un processo entra per la prima volta in coda |
| `RUN` | `scheduler` | un processo riceve la CPU |
| `PREEMPT` / `YIELD` | `yield` | perde la CPU / la cede |
| `BLOCK` / `WAKE` | `sleep` / `make_runnable` | si blocca / torna pronto |
| `EXEC`, `SPAWN`, `EXIT` | `kexec`, `kfork`, `kexit` | ciclo di vita |
| `PRIO`, `BOOST`, `LOTTERY` | politiche MLFQ e lottery | decisioni della politica |

---

## 10. Domande di ripasso

1. Perché il kernel viene collegato all'indirizzo `0x80200000` e non a `0x80000000`?
2. Che cosa succederebbe se `_entry` non azzerasse la `.bss`?
3. Qual è la differenza tra `trapframe` e `context`? Chi salva ciascuno?
4. Perché `usertrap` aggiunge 4 a `epc` per le chiamate di sistema ma non per il timer?
5. Il primo processo non è creato da `fork`: come arriva in modalità utente?
6. Perché la memoria di un processo terminato si libera in `wait` e non in `exit`?
7. Come fa un programma a non poter leggere la memoria del kernel, se il kernel è mappato nella sua tabella?
8. In quale funzione una politica decide di togliere la CPU a un processo? E chi la chiama?
9. Perché nel blocco 1 non servono lock?
10. Perché `uservec` comincia con `csrrw a0, sscratch, a0` invece di salvare subito i registri?
11. Perché `usertrap` come prima cosa scrive `kernelvec` in `stvec`?
12. La memoria dell'utente è mappata anche mentre gira il kernel: perché `sys_write` usa `copyin` invece di leggere direttamente `buf`?
13. Dopo `csrw satp` in `kvminit` la paginazione è attiva: perché l'istruzione successiva viene trovata, invece di causare una page fault?
14. All'avvio ci sono 32137 pagine libere, con la shell al prompt 32115. Da dove viene la differenza?
15. Che cosa succede se un programma esegue `ecall` con `a7` = 99?
16. Perché `console_poll` legge la UART solo quando qualcuno è in attesa di input?
17. Quali interrupt sono abilitati in GlassOS? Come arriva al kernel un tasto premuto?

<details>
<summary><b>Soluzioni</b></summary>

1. Perché da `0x80000000` a circa `0x80060000` c'è OpenSBI, che protegge la
   propria memoria. Per convenzione OpenSBI salta a `0x80200000` (lo si vede
   nella riga "Domain0 Next Address" all'avvio).
2. Le variabili globali partirebbero con valori casuali: per esempio la free
   list di `kalloc` o gli stati dei processi in `procs[]`. Il C garantisce che
   le globali partano da zero, e qui non c'è un sistema operativo sotto che lo faccia.
3. Il `trapframe` contiene tutti i registri del programma utente e lo salva
   `uservec` quando il programma entra nel kernel. Il `context` contiene solo
   i 14 registri callee-saved del kernel e lo salva `swtch` quando il kernel
   cede la CPU a un altro processo.
4. Dopo una chiamata di sistema il programma deve riprendere dall'istruzione
   **successiva** a `ecall` (ogni istruzione è lunga 4 byte). Con il timer il
   programma è stato interrotto a metà del lavoro e deve rieseguire proprio
   l'istruzione che non aveva ancora eseguito.
5. `userinit()` crea la `struct proc` e carica `init` con `kexec()`. Il suo
   `context` ha `ra = forkret`, quindi al primo `swtch` lo scheduler
   "ritorna" in `forkret()`, che chiama `usertrapret()`: questo esegue `sret`
   verso l'indirizzo di partenza del programma.
6. Durante `exit` il processo è ancora in esecuzione e usa la propria tabella
   delle pagine (è quella scritta in `satp`) e il proprio stack del kernel.
   Non può liberarli mentre li sta usando: lo fa il padre in `wait`.
7. Le pagine del kernel non hanno il bit **U**. L'hardware genera un'eccezione
   se il codice in modalità utente accede a una pagina senza U, e il kernel
   termina il processo.
8. Nella funzione `tick` della politica (per esempio `tick` in
   `sched_rr.c`). La chiama `usertrap` in `trap.c` a ogni interrupt del timer;
   se restituisce 1, `usertrap` chiama `yield()`.
9. C'è una sola CPU, e il kernel gira con gli interrupt spenti, tranne nel
   ciclo idle dello scheduler, dove non tocca strutture condivise. Quindi due
   esecuzioni del codice del kernel non possono mai sovrapporsi. Nel blocco 3,
   con più CPU, questa garanzia sparisce.
10. Per salvare i registri serve un registro che contenga l'indirizzo del
    trapframe, ma tutti e 31 contengono valori del programma che non si
    possono perdere. `csrrw` scambia in un'unica istruzione `a0` con
    `sscratch`, dove `usertrapret` aveva messo l'indirizzo del trapframe: ora
    `a0` punta al trapframe e il vecchio `a0` è al sicuro in `sscratch`.
11. Perché `uservec` vale solo per le trap che arrivano da U-mode: presume che
    `sscratch` contenga il trapframe e che si debba cambiare stack. Se nel
    kernel avvenisse una trap con `stvec` ancora uguale a `uservec`, il kernel
    sovrascriverebbe il trapframe con i propri registri. `kernelvec` invece
    salva sullo stack corrente.
12. Per sicurezza: `buf` potrebbe essere un indirizzo del kernel (mappato in
    ogni processo) e il kernel finirebbe per leggere o scrivere memoria
    riservata per conto del programma. `copyin` accetta solo indirizzi del
    gigabyte utente con i bit `U` e `R`. In più, con `sstatus.SUM` = 0, la
    modalità S non può accedere alle pagine con bit `U`.
13. Perché la RAM è mappata con mappatura identica: il `pc` era un indirizzo
    fisico, e lo stesso numero come indirizzo virtuale porta alla stessa
    pagina fisica.
14. 22 pagine: 1 per `kernel_pt`; 10 per `init` (4 di tabelle, codice,
    costanti, 4 di stack); 11 per `sh` (le stesse più una pagina di dati).
    La copia di `init` fatta da `fork` per creare la shell è stata liberata
    da `exec("sh")`.
15. `syscall()` non trova il numero nello `switch`: stampa
    `unknown system call`, mette -1 in `tf->a0` e il programma continua.
    Il kernel non si fida mai dei valori che arrivano dal programma.
16. Così i caratteri scritti mentre gira un job restano nella coda della UART
    e arrivano alla shell nell'ordine giusto quando chiede la riga
    successiva. Se il kernel li leggesse sempre, dovrebbe conservarli in un
    buffer suo e farne l'eco nel mezzo dell'output del job.
17. Solo l'interrupt del timer (bit `STIE` di `sie`). Un tasto non genera
    interrupt: il byte resta nella UART finché `console_poll`, chiamata da
    `clockintr` a ogni tick, non lo legge da `RHR`. È polling, con un ritardo
    massimo di 10 ms.

</details>
