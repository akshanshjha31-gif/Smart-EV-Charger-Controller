/*
 * Linker script for STM32F103C8 (64 KB Flash, 20 KB SRAM).
 *
 * Flash map:
 *   0x08000000 - 0x0800FBFF  FLASH   63 KB  vector table, code, constants, .data init
 *   0x0800FC00 - 0x0800FFFF  CONFIG   1 KB  configuration record (one erase page)
 * CONFIG is a separate region, so the linker reports an overflow error instead of ever
 * placing code in the page that flash_storage.c erases.
 *
 * No heap: dynamic allocation is not used (NFR-02) and _sbrk always fails.
 */

ENTRY(Reset_Handler)

_estack = ORIGIN(RAM) + LENGTH(RAM);   /* initial stack pointer: top of SRAM */
_Min_Stack_Size = 0x800;               /* 2 KB reserved; checked at link time */

MEMORY
{
  FLASH  (rx)  : ORIGIN = 0x08000000, LENGTH = 63K
  CONFIG (r)   : ORIGIN = 0x0800FC00, LENGTH = 1K
  RAM    (xrw) : ORIGIN = 0x20000000, LENGTH = 20K
}

_config_start = ORIGIN(CONFIG);
_config_end   = ORIGIN(CONFIG) + LENGTH(CONFIG);

SECTIONS
{
  .isr_vector :
  {
    . = ALIGN(4);
    KEEP(*(.isr_vector))
    . = ALIGN(4);
  } >FLASH

  .text :
  {
    . = ALIGN(4);
    *(.text)
    *(.text*)
    *(.glue_7)
    *(.glue_7t)
    *(.eh_frame)
    KEEP(*(.init))
    KEEP(*(.fini))
    . = ALIGN(4);
    _etext = .;
  } >FLASH

  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)
    *(.rodata*)
    . = ALIGN(4);
  } >FLASH

  .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >FLASH
  .ARM :
  {
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
  } >FLASH

  .preinit_array :
  {
    PROVIDE_HIDDEN (__preinit_array_start = .);
    KEEP (*(.preinit_array*))
    PROVIDE_HIDDEN (__preinit_array_end = .);
  } >FLASH
  .init_array :
  {
    PROVIDE_HIDDEN (__init_array_start = .);
    KEEP (*(SORT(.init_array.*)))
    KEEP (*(.init_array*))
    PROVIDE_HIDDEN (__init_array_end = .);
  } >FLASH
  .fini_array :
  {
    PROVIDE_HIDDEN (__fini_array_start = .);
    KEEP (*(SORT(.fini_array.*)))
    KEEP (*(.fini_array*))
    PROVIDE_HIDDEN (__fini_array_end = .);
  } >FLASH

  _sidata = LOADADDR(.data);

  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data)
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } >RAM AT> FLASH

  .bss :
  {
    . = ALIGN(4);
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
  } >RAM

  /* Fails the link if static data leaves less than _Min_Stack_Size for the stack. */
  ._stack_check :
  {
    . = ALIGN(8);
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } >RAM

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
