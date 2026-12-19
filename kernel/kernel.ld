OUTPUT_ARCH(riscv)
ENTRY(_entry)

SECTIONS
{
  /* OpenSBI jumps here in supervisor mode */
  . = 0x80200000;
  .text : { *(.text.entry) *(.text .text.*) }
  . = ALIGN(4096);
  .rodata : { *(.srodata .srodata.*) *(.rodata .rodata.*) }
  . = ALIGN(4096);
  .data : { *(.sdata .sdata.*) *(.data .data.*) }
  .bss : {
    __bss_start = .;
    *(.sbss .sbss.*) *(.bss .bss.*) *(COMMON)
    __bss_end = .;
  }
  . = ALIGN(4096);
  end = .;
}
