OUTPUT_ARCH(riscv)
ENTRY(_entry)

SECTIONS
{
  /* OpenSBI jumps here in supervisor mode */
  . = 0x80200000;
  .text : { *(.text.entry) *(.text .text.*) }
  __text_end = .;
  . = ALIGN(4096);
  __rodata_start = .;
  .rodata : { *(.srodata .srodata.*) *(.rodata .rodata.*) }
  __rodata_end = .;
  . = ALIGN(4096);
  __data_start = .;
  .data : { *(.sdata .sdata.*) *(.data .data.*) }
  __data_end = .;
  .bss : {
    __bss_start = .;
    *(.sbss .sbss.*) *(.bss .bss.*) *(COMMON)
    __bss_end = .;
  }
  . = ALIGN(4096);
  end = .;
}
