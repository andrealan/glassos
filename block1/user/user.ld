OUTPUT_ARCH(riscv)
ENTRY(_start)

PHDRS {
  text   PT_LOAD FLAGS(5);   /* R X */
  rodata PT_LOAD FLAGS(4);   /* R   */
  data   PT_LOAD FLAGS(6);   /* R W */
}

SECTIONS
{
  . = 0x40001000;
  .text : { *(.text.start) *(.text .text.*) } :text
  . = ALIGN(4096);
  .rodata : { *(.srodata .srodata.*) *(.rodata .rodata.*) } :rodata
  . = ALIGN(4096);
  .data : { *(.sdata .sdata.*) *(.data .data.*) } :data
  .bss : { *(.sbss .sbss.*) *(.bss .bss.*) *(COMMON) } :data
  /DISCARD/ : { *(.eh_frame) *(.comment) }
}
