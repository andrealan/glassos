*[English](lab-cow.md) | Italiano*

# Laboratorio: `fork` copy-on-write

> Tutti i comandi si danno dalla cartella `block2` del repository.

**Capitoli di OSTEP:** 23 (sistemi di memoria virtuale completi: il
copy-on-write in VAX/VMS e in Linux), con il 13 (lo spazio di
indirizzamento) e il 5 (`fork`).
**Prerequisiti:** [dispensa](internals-block2.it.md), §1 (le regioni), §3 (i
page fault) e §7.5 (fork, exec ed exit).
**Tempo:** circa 4 ore.

Oggi `fork` copia tutta la memoria del padre, pagina per pagina (`uvmcopy`
in `kernel/vm.c`). Un processo con 1 MB di heap costa 256 pagine e 256 copie
da 4 KB a ogni `fork`, anche se il figlio chiama `exec` subito dopo e butta
via tutto. Con il **copy-on-write** (OSTEP §23.1 e §23.2) il figlio riceve
una nuova tabella delle pagine che punta alle *stesse* pagine fisiche, tutte
in sola lettura; una pagina si copia solo quando uno dei due processi la
scrive, e solo quella.

Toccherete tutta la catena: l'allocatore delle pagine fisiche, le tabelle
delle pagine, il gestore dei page fault e le funzioni con cui il kernel
scrive nella memoria utente.

## Come verificare il lavoro

Il programma `cowtest` è già nel sistema:

```bash
make demo D=demos/lab-cow.txt
```

oppure `cowtest` nella shell di `make qemu`. Legge il numero di pagine
fisiche libere con `sysctl(SC_FREEPAGES)` per vedere che cosa costano
davvero `fork` e le scritture successive. Prima di cominciare stampa:

```
        fork of a process with 1024 KB of heap used 268 pages
  FAIL  fork used fewer than 32 pages (the copy would take more than 256)
  ...
  FAIL  the child's first write costs one page, the second one nothing
  ...
cowtest: 10 OK, 2 FAIL
```

Alla fine deve stampare `cowtest: 12 OK, 0 FAIL`. Gli altri dieci test
passano già: controllano che il copy-on-write non rompa ciò che oggi
funziona (ogni processo vede solo le proprie scritture, nessuna pagina va
persa, il codice resta in sola lettura).

`cowtest bench` misura 50 `fork` + `exit` + `wait` di un processo con 1 MB
di heap: annotate il risultato prima di cominciare.

Se il kernel va in panic (`*** PANIC`), QEMU resta bloccato: in `make qemu`
si esce con Ctrl-A e poi x; `make demo` si ferma da solo dopo 5 minuti.

**Ambito.** Il copy-on-write riguarda la paginazione con swap e modello del
TLB spenti (`vm frames=0 tlb=0`, il default). Le pagine dello heap gestite
dallo swap si copiano con `swapdup` come oggi, e così le pagine della
memoria dei segmenti (`vm seg=`): lasciate questi due casi come sono.

## Esercizio 1: i contatori dei riferimenti

Una pagina condivisa appartiene a più tabelle delle pagine insieme: si può
liberare solo quando l'ultima la lascia. In `kernel/kalloc.c` aggiungete un
contatore per ogni pagina fisica della RAM (la RAM va da `0x80000000` a
`PHYSTOP`: quanti byte costa un `unsigned char` per pagina?) e queste
funzioni:

```c
void kref(void *pa);    // una tabella delle pagine in più mappa pa
int krefs(void *pa);    // quante tabelle delle pagine mappano pa
```

Poi cambiate le due che esistono:

- `kalloc` restituisce una pagina con contatore 1;
- `kfree` decrementa il contatore e mette la pagina nella lista libera solo
  quando arriva a 0.

Attenzione a `kinit`: chiama `kfree` una volta per ogni pagina della RAM,
quando nessun contatore è ancora stato impostato.

Dichiarate le nuove funzioni in `kernel/defs.h`. Non cambia ancora niente:
`cowtest` deve stampare ancora 10 OK.

## Esercizio 2: `fork` condivide le pagine

Riscrivete il caso di livello 0 di `copytree` in `kernel/vm.c`: invece di
`kalloc` + `memmove`, la PTE del figlio punta alla stessa pagina fisica, e la
pagina riceve un riferimento in più. Se la pagina era scrivibile, *tutte e
due* le PTE, quella del padre e quella del figlio, perdono `PTE_W`.

Domande a cui rispondere prima di scrivere il codice:

1. Come farà il gestore dei page fault a sapere che una pagina in sola
   lettura è una pagina condivisa e non una pagina davvero in sola lettura
   (il codice)? Guardate che cosa dicono le regioni (`p->rg[]`). Perché non
   possiamo usare uno dei bit RSW della PTE (bit 8 e 9), come fa xv6? (§5.2)
2. `kfork` gira sulla tabella delle pagine del padre, che è quella attiva.
   Dopo aver tolto `PTE_W` alle PTE del padre, che cosa deve fare `uvmcopy`,
   e perché? (Pensate al TLB.)

Due eccezioni: le pagine della memoria dei segmenti (`inarena`) si copiano
come oggi, e così le tabelle intermedie (livelli 2 e 1): si condividono solo
le pagine, mai le tabelle.

**Che cosa vedrete** se provate adesso: ogni processo che scrive dopo una
`fork` viene ucciso con un protection fault. Il primo è la shell, al primo
comando, quando scrive sul suo stack dopo aver creato il figlio:

```
[kernel] pid 2 (sh): write at 0x7ffffae0, sepc=...: region stack is rw- (protection fault) ...
```

e il sistema si ferma lì. La regione permette la scrittura, la PTE no: è
proprio il caso che il prossimo esercizio deve gestire.

## Esercizio 3: il page fault copy-on-write

In `fault()` (`kernel/vmspace.c`) il caso "la pagina c'è, ma l'accesso non è
permesso" oggi finisce sempre in `F_PROT`. Aggiungete il caso copy-on-write:
una scrittura, permessa dalla regione, su una pagina che non ha `PTE_W`.

- Se la pagina ha più di un riferimento, chi scrive riceve una copia: una
  pagina nuova, il contenuto copiato, la PTE che punta lì con `PTE_W`, un
  riferimento in meno sulla pagina vecchia.
- Se la pagina ha un solo riferimento, gli altri l'hanno già copiata o sono
  usciti: non c'è niente da copiare, basta ridare `PTE_W`.

Aggiungete un nuovo tipo `F_COW` (che compare come `type=cow` negli eventi
`FAULT` della traccia), e fate in modo che `vmfault` e `userfault` lo
trattino come un successo, come `F_OK`. Con `trace on`, un `cowtest` mostra
i page fault copy-on-write uno per uno.

Domande:

3. Perché "un riferimento in meno" con `kfree`, e non restituire
   direttamente la pagina vecchia alla lista libera?
4. Tre processi condividono una pagina (un padre e due figli). Scrive il
   padre, poi il primo figlio, poi il secondo. Quante copie si fanno? Chi
   tiene la pagina originale?

**Che cosa vedrete** se provate adesso: la shell stampa `glass$` all'infinito,
senza aspettare un comando. Prima di andare avanti provate a spiegare perché:
che cosa fa `read()` con il buffer della shell?

## Esercizio 4: scrive anche il kernel

`copyout` (`kernel/vm.c`) scrive nella memoria utente per conto delle
chiamate di sistema: `read` nel buffer, `wait` nello stato di uscita.
Attraversa la tabella delle pagine con `userpage`, che oggi chiama `vmfault`
solo per le pagine che non ci sono. Una pagina copy-on-write *c'è*, ma senza
`PTE_W`: `userpage` la rifiuta, e la chiamata di sistema fallisce.

Fate in modo che `userpage` chiami `vmfault` anche quando il kernel deve
scrivere una pagina che c'è ma è in sola lettura. Decide `vmfault`, come per
una scrittura dal modo utente: una pagina copy-on-write viene copiata, una
pagina del codice resta rifiutata.

**Verifica:** `cowtest: 12 OK, 0 FAIL`. Il test 4 controlla questo
esercizio: `wait` scrive lo stato in una pagina dello heap condivisa con un
figlio.

## Esercizio 5: quanto vale

5. Rieseguite `cowtest bench` e confrontatelo con il valore annotato. Dove
   va il tempo senza copy-on-write?
6. `fork` è quasi sempre seguita da `exec` (§5 del blocco 1). Quante pagine
   copia ora la shell per eseguire un comando? Usate `trace on` e contate i
   page fault `type=cow` di un `mem` lanciato dalla shell.
7. Lo swap copia ancora le pagine dello heap che gestisce (`swapdup`). Che
   cosa servirebbe per condividere anche quelle? Pensate a una pagina
   condivisa che viene mandata nello swap: le PTE di chi devono cambiare?

## Per andare oltre

- `vmmap` potrebbe dire quante pagine del processo sono condivise: aggiungete
  una colonna, con `krefs`.
- **Pagine di zeri**: con `vm lazy=1` ogni nuova pagina dello heap si alloca
  al primo accesso, anche se viene solo letta. Linux mappa un'unica pagina di
  zeri, in sola lettura, e la copia alla prima scrittura (OSTEP §23.2,
  demand zeroing): con il copy-on-write sono poche righe.
- `vfork` (BSD) non copia nemmeno la tabella delle pagine: il padre aspetta
  che il figlio chiami `exec`. Che cosa può rompere il figlio?

## La soluzione

La soluzione non è in questo repository: chiedetela al docente.
