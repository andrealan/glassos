*[English](lab-syscall.md) | Italiano*

# Laboratorio: una nuova chiamata di sistema

> Tutti i comandi si danno dalla cartella `block1` del repository.

**Capitolo di OSTEP:** 6 (limited direct execution).
**Prerequisiti:** dispensa, §4.5 (il viaggio di una chiamata di sistema),
§6.8 (`copyin` e `copyout`) e §7.1-7.2 (le chiamate di sistema e come se ne
aggiunge una).
**Tempo:** circa 2 ore.

Aggiungerai a GlassOS due chiamate di sistema e un programma che le usa, poi
misurerai quanto costa una chiamata di sistema. Lungo la strada toccherai ogni
pezzo del viaggio di una trap: lo stub in assembly che esegue `ecall`, il
numero in `a7`, lo `switch` nel kernel, il valore di ritorno in `a0`, e la
copia sicura dei dati dal kernel allo spazio utente.

## Come verificare

Il programma `systest` è già nel sistema e controlla gli esercizi 1 e 2:

```bash
make demo D=demos/lab-syscall.txt
```

oppure, nella shell di `make qemu`, il comando `systest`. Prima di cominciare
stampa `not implemented` per entrambi gli esercizi; alla fine deve stampare
`systest: 21 OK, 0 FAIL`.

Se il kernel va in panic (`*** PANIC`), QEMU resta fermo: in `make qemu`
esci con Ctrl-A e poi x; `make demo` si ferma da solo dopo 5 minuti.

## Esercizio 1: `getppid()`

```c
int getppid(void);   // pid del processo padre; 0 se non ha padre
```

Usa il numero **15**. Servono quattro modifiche, una per file:

1. `include/syscall.h`: il numero (`SYS_getppid`) e `SYS_COUNT`;
2. `user/usys.S`: lo stub che esegue `ecall`;
3. `user/user.h`: il prototipo, perché i programmi la possano chiamare;
4. `kernel/syscall.c`: il `case` che calcola il risultato.

Suggerimento: guarda come è fatta `getpid`; il padre è in `p->parent`.

**Verifica:** la riga di boot `[boot] trap` deve dire 15 chiamate, e
`systest` deve stampare tre OK per l'esercizio 1. Uno dei test crea un
"orfano": un processo il cui padre termina prima di lui. Quale pid deve
restituire `getppid()` all'orfano, e perché? (dispensa, §3.4)

## Esercizio 2: `getprocinfo(pid, &info)`

```c
#include "../include/procinfo.h"
int getprocinfo(int pid, struct procinfo *pi);   // 0, oppure -1 in caso di errore
```

Usa il numero **16**. La chiamata riempie la `struct procinfo` dell'utente
con le informazioni del processo `pid`: pid, pid del padre, stato, nome, CPU
usata, livello MLFQ e biglietti. La struttura e le costanti `PI_*` sono già
in `include/procinfo.h`, condiviso da kernel e programmi.

Deve restituire -1 se:
- non esiste un processo con quel pid (attenzione agli slot `UNUSED`);
- il puntatore `pi` non è memoria dell'utente in cui si può scrivere.

Questa è la parte importante dell'esercizio. Il kernel riceve un indirizzo
virtuale dal programma, e il programma può passare qualsiasi cosa: 0, un
indirizzo del kernel, il proprio codice. `systest` prova proprio questi tre
casi. Rileggi la §6.8 della dispensa e chiediti:

- che cosa succede se il kernel scrive direttamente all'indirizzo `pi`? (Prova:
  il risultato è istruttivo. Perché va in panic anche con un puntatore *giusto*?)
- quale funzione del kernel controlla che l'indirizzo sia una pagina utente
  scrivibile?

Due dettagli da curare:
- gli argomenti arrivano in `tf->a0` e `tf->a1`;
- la `struct procinfo` contiene byte di riempimento (padding): se non la
  azzeri prima di copiarla, che cosa finisce nello spazio utente?

**Verifica:** `systest` deve stampare 19 OK per l'esercizio 2, e la riga
"the kernel survived the bad pointers".

## Esercizio 3: il programma `pinfo`

Scrivi `user/pinfo.c`, che usa `getprocinfo`:

- `pinfo` senza argomenti stampa sé stesso e poi tutti i suoi antenati, fino a `init`;
- `pinfo PID ...` stampa i processi indicati, o un errore se non esistono.

Per aggiungere un programma al sistema basta il suo nome nella variabile
`UPROGS` del `Makefile`: i programmi sono incorporati nell'immagine del kernel
(non c'è ancora un file system), e la riga `[boot] exec` mostrerà un
programma in più. Un risultato possibile:

```
glass$ pinfo
PID  PPID  STATE    NAME        CPU(ticks) LEVEL  TICKETS
8    2     run      pinfo       0          0      100
2    1     blocked  sh          0          0      100
1    0     blocked  init        0          0      100
```

Domanda: `ps` fa già qualcosa di simile, ma stampa dal kernel. Che differenza
c'è tra una chiamata che stampa (`ps`) e una che restituisce i dati
(`getprocinfo`)? Quale delle due è più utile a un programma?

## Esercizio 4: quanto costa una chiamata di sistema

È il compito a casa del capitolo 6 di OSTEP. Esegui:

```
glass$ systest bench
```

che chiama `getpid()` 200.000 volte e una funzione vuota 20 milioni di volte,
e stampa il tempo per chiamata. Rispondi:

1. Quante volte una chiamata di sistema costa più di una chiamata di
   funzione? Elenca, aiutandoti con la §4.5, il lavoro che la chiamata di
   sistema fa in più.
2. Il tempo si misura in tick da 10 ms: perché il programma ripete la
   chiamata così tante volte? Che cosa succederebbe con 100 chiamate?
3. QEMU emula la CPU istruzione per istruzione. Il rapporto tra i due tempi è
   più affidabile dei tempi assoluti? Perché?

## Per andare oltre

- Perché non aggiungere tutto a `sysctl`, che accetta già una chiave e due
  argomenti? Confronta con `ioctl` in Unix.
- Una chiamata `kill(pid)`: che cosa deve fare il kernel se il processo da
  terminare è `SLEEPING`? E se è `HELD`?
- Che cosa succede se la struct passata a `getprocinfo` è a cavallo di due
  pagine, e la seconda non è mappata? Leggi `copyto` in `kernel/vm.c`.

## La soluzione

La soluzione non è in questo repository: chiedila al docente.
