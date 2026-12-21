# GlassOS

*[English](README.md) | Italiano*

Un sistema operativo giocattolo "di vetro", per mostrare dal vivo i concetti di
[OSTEP](https://pages.cs.wisc.edu/~remzi/OSTEP/). Gira su RISC-V a 64 bit
dentro QEMU, è scritto in C e ogni evento importante esce sulla seriale come
riga di traccia. Uno script Python trasforma la traccia in un diagramma di
Gantt e nelle metriche del libro, e stampa il comando del simulatore OSTEP che
modella lo stesso esperimento.

> **Nota sulla lingua:** messaggi della shell, script delle demo, commenti del
> codice e output del Gantt sono in inglese. La documentazione esiste in
> italiano e in inglese.

- [I blocchi](#i-blocchi)
- [Requisiti](#requisiti)
- [Per cominciare](#per-cominciare)
- [Capitoli di OSTEP e blocchi](#capitoli-di-ostep-e-blocchi)
- [Laboratori](#laboratori)

## I blocchi

Il corso è diviso in cinque blocchi. Ogni blocco è una **cartella separata**
con il suo kernel, i suoi programmi, le sue demo e la sua documentazione:
contiene tutto il blocco precedente più le parti nuove. Un blocco finito non
cambia più, quindi la sua dispensa, i suoi indirizzi e i suoi numeri restano
validi.

| Blocco | Lezioni | OSTEP | Argomento | Cartella | Stato |
|---|---|---|---|---|---|
| 1 | 1-3 | cap. 4-9 | processi, limited direct execution, scheduling | [`block1/`](block1/README.it.md) | completo |
| 2 | 4-9 | cap. 13-23 | memoria: spazi di indirizzamento, paginazione, TLB, swap | [`block2/`](block2/README.it.md) | completo |
| 3 | 10-15 | cap. 10, 26-32 | concorrenza: più CPU, lock, condition variable, semafori | | previsto |
| 4 | 16-18 | cap. 36-38 | dispositivi, dischi, RAID | | previsto |
| 5 | 19-22 | cap. 39-42 | file system | | previsto |

## Requisiti

Ubuntu/Debian, oppure Windows con WSL Ubuntu:

```bash
sudo apt install gcc-riscv64-unknown-elf qemu-system-misc python3 make
```

macOS (Homebrew): il compilatore si chiama `riscv64-elf-gcc`. Il Makefile
riconosce da solo quale nome è installato, quindi gli stessi comandi funzionano
su Linux e su macOS (per forzare un prefisso: ad esempio `make TOOLPREFIX=riscv64-elf- qemu`).

```bash
brew install riscv64-elf-gcc qemu
```

Se Homebrew si ferma con *"Your Command Line Tools (CLT) does not support macOS"*,
bisogna aggiornare gli strumenti da sviluppatore di Apple
(Impostazioni di Sistema → Generali → Aggiornamento software, oppure
`sudo xcode-select --install`) e poi ripetere `brew install`.

## Per cominciare

```bash
cd block1          # oppure block2
make qemu          # avvia la shell; si esce con "halt" o Ctrl-A x
make demo D=demos/fifo-sjf.txt
```

Il README di ogni blocco elenca i suoi comandi, programmi e demo.

## Capitoli di OSTEP e blocchi

I capitoli del blocco 1, con i file che li implementano, sono nel
[README del blocco 1](block1/README.it.md#capitoli-di-ostep-e-componenti-di-glassos).
Gli altri capitoli:

| Cap. | Argomento | Blocco | Componente | Stato | Homework OSTEP |
|---|---|---|---|---|---|
| 13 | Spazi di indirizzamento | 2 | regioni (codice, rodata, dati, heap, guardia, stack), `vmmap` | fatto | |
| 14 | API della memoria | 2 | `sbrk`, `malloc` utente, accessi non validi spiegati dal kernel | fatto | `null.c` |
| 15 | Traduzione degli indirizzi | 2 | modalità base & bounds, `xlate` | fatto | `relocation.py` |
| 16 | Segmentazione | 2 | modalità segmentazione (codice, heap, stack), frammentazione esterna, compattazione | fatto | `segmentation.py` |
| 17 | Gestione dello spazio libero | 2 | `falloc`: lista libera in un heap vero, best / worst / first fit, ordini della lista, coalescing; `vm fit=` per la memoria dei segmenti | fatto | `malloc.py` |
| 18 | Paginazione | 2 | `vtop`: la traduzione livello per livello | fatto | `paging-linear-translate.py` |
| 19 | TLB | 2 | un modello di TLB con contatori di hit e miss: dimensione, LRU / FIFO / random, flush o ASID | fatto | `tlb.c` |
| 20 | Tabelle più piccole | 2 | dimensione della tabella delle pagine in `vmmap`: multilivello e lineare | fatto | `paging-multilevel-translate.py` |
| 21-22 | Swapping | 2 | allocazione lazy, paginazione su richiesta, swap, FIFO / LRU / OPT / clock / random, thrashing | fatto | `mem.c`, `paging-policy.py` |
| 10 | Scheduling multiprocessore | 3 | più CPU, code per CPU | previsto | `multi.py` |
| 26-27 | Thread | 3 | `clone`, thread utente, contatore condiviso senza lock | previsto | `x86.py`, `threads-api` |
| 28 | Lock | 3 | lock test-and-set, ticket, con yield, che dormono | previsto | `x86.py` |
| 29 | Strutture dati con lock | 3 | contatore preciso e approssimato, lista, hash table | previsto | |
| 30 | Condition variable | 3 | `cv_wait` / `cv_signal`, produttore e consumatore | previsto | `threads-cv` |
| 31 | Semafori | 3 | semafori costruiti su lock e CV | previsto | `threads-sema` |
| 32 | Bug di concorrenza | 3 | rilevatore di deadlock sul grafo dell'ordine dei lock | previsto | `threads-bugs` |
| 36 | Dispositivi di I/O | 4 | UART con interrupt, virtio-blk con DMA | previsto | |
| 37 | Dischi | 4 | modello di seek e rotazione, FIFO / SSTF / SCAN | previsto | `disk.py` |
| 38 | RAID | 4 | RAID 0 / 1 / 4 / 5, guasto simulato di un disco | previsto | `raid.py` |
| 39 | File e directory | 5 | `open`, `read`, `write`, `link`, `unlink`, file descriptor | previsto | |
| 40 | Implementazione del file system | 5 | vsfs: superblock, bitmap, inode, `fsdump` | previsto | `vsfs.py` |
| 41 | FFS | 5 | allocazione per gruppi di cilindri | previsto | `ffs.py` |
| 42 | Consistenza dopo un crash | 5 | journaling, crash simulato, `fsck` | previsto | `fsck.py` |

## Laboratori

| Laboratorio | Blocco | OSTEP |
|---|---|---|
| [Una nuova chiamata di sistema](block1/docs/lab-syscall.it.md): `getppid`, `getprocinfo`, il costo di una chiamata di sistema | 1 | cap. 6 |
| [Un allocatore buddy](block2/docs/lab-buddy.it.md): dividere e unire blocchi di 2^k byte, frammentazione interna ed esterna | 2 | cap. 17 |
| [Due politiche di rimpiazzamento](block2/docs/lab-replace.it.md): MRU e UNOPT come plugin, confrontate con `paging-policy.py` | 2 | cap. 22 |
| [`fork` copy-on-write](block2/docs/lab-cow.it.md): contatori dei riferimenti, pagine condivise, il page fault copy-on-write | 2 | cap. 23 |

Le soluzioni stanno in un repository privato separato, per i docenti.
