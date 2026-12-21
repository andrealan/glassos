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
| 5 | Base & bounds, segmentazione | cap. 15-16 | previsto |
| 6 | Gestione dello spazio libero | cap. 17 | previsto |
| 7 | Paginazione, tabelle multilivello | cap. 18, 20 | fatto |
| 8 | TLB | cap. 19 | previsto |
| 9 | Swap: meccanismi e politiche | cap. 21-22 | allocazione lazy fatta; swap previsto |

- [Uso](#uso)
- [Che cosa c'è di nuovo](#che-cosa-cè-di-nuovo)
- [Dispensa sugli internals](docs/internals-block2.it.md): regioni, `sbrk` e `malloc`, page fault, `vtop` e dimensione delle tabelle delle pagine; con domande di ripasso e risposte

## Uso

```bash
make qemu
make demo D=demos/address-space.txt
```

### Le demo

| Demo | Lezione | Che cosa mostra |
|---|---|---|
| `address-space.txt` | 4 | le regioni di un processo, `mem & mem` (stesso indirizzo, interi diversi), accessi non validi spiegati, stack overflow, heap eager e lazy |
| `paging.txt` | 7 | `vtop` su codice, stack, un indirizzo non mappato e il kernel; dimensione della tabella delle pagine mentre lo heap cresce, confrontata con una tabella lineare |

Tutte le [demo del blocco 1](../block1/README.it.md#le-demo) funzionano anche qui, con gli stessi risultati.

### Comandi nuovi della shell

| Comando | Effetto |
|---|---|
| `vm` | mostra le impostazioni della memoria |
| `vm lazy=0\|1` | pagine dello heap allocate da `sbrk` (0, default) o al primo accesso (1) |
| `vmmap [PID]` | regioni, pagine presenti e dimensione della tabella delle pagine di un processo (default: la shell) |
| `vtop PID INDIRIZZO` | traduce un indirizzo virtuale livello per livello (in esadecimale, `0x...`) |

I [comandi del blocco 1](../block1/README.it.md#i-comandi-della-shell) (`sched`, `trace`, `ps`, ...) non cambiano.

### Programmi nuovi

| Programma | Che cosa fa |
|---|---|
| `mem [N]` | `mem.c` dei capitoli 2 e 13: un intero nello heap, il suo indirizzo, incrementato N volte |
| `heap KB [TOUCH]` | allarga lo heap di KB kilobyte, ne tocca TOUCH, stampa la propria mappa |
| `fault null\|code\|kernel\|heap` | un accesso non valido fatto apposta (`null.c` del capitolo 14 e altro) |
| `stack` | ricorsione finché lo stack arriva alla pagina di guardia |

## Che cosa c'è di nuovo

- **Regioni** (`kernel/vmspace.c`, `struct region` in `kernel/proc.h`): ogni
  processo conosce il suo codice, rodata, dati, heap, pagina di guardia e stack.
- **`sbrk`** e **`malloc`/`free`** utente (`user/umalloc.c`, la free list di K&R).
- **Page fault gestiti**: allocazione lazy dello heap, e un messaggio chiaro
  per segmentation fault, protection fault e stack overflow.
- **`vmmap`** e **`vtop`**: lo spazio di indirizzamento e la tabella delle
  pagine, visibili dalla shell.
- **Eventi della traccia** `SBRK` e `FAULT`.

L'elenco completo dei file modificati è nella
[dispensa, appendice A](docs/internals-block2.it.md#appendice-a-file-nuovi-e-modificati).
Il [laboratorio sulle chiamate di sistema](../block1/docs/lab-syscall.it.md)
del blocco 1 funziona anche qui: i numeri 15-19 restano liberi.
