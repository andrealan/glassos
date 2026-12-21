# The kernel starts the program here with a0 = argc, a1 = argv.
.section .text.start
.globl _start
_start:
    call main
    call exit      # exit(main's return value)
