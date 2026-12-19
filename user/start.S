# Il kernel avvia il programma qui con a0 = argc, a1 = argv.
.section .text.start
.globl _start
_start:
    call main
    call exit      # exit(valore restituito da main)
