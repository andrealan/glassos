# Primo codice eseguito: OpenSBI ci passa il controllo in modalità S
# con a0 = id della CPU e a1 = device tree.
.section .text.entry
.globl _entry
_entry:
    # azzera la .bss
    la t0, __bss_start
    la t1, __bss_end
1:  bgeu t0, t1, 2f
    sd zero, 0(t0)
    addi t0, t0, 8
    j 1b
2:  la sp, stack0_top
    call main
3:  wfi
    j 3b

.section .bss
.align 12
stack0:
    .space 16384
.globl stack0_top
stack0_top:
