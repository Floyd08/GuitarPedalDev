/* stm32h743_renode.ld: linker script for the STM32H743 as Renode emulates it
 *
 * The compiler turns each .c file into an object file full of named sections:
 * code in .text, constants in .rodata, initialised globals in .data, zeroed
 * globals in .bss. This script tells the linker where in the chip's memory each
 * kind of section goes, and defines the symbols startup.c uses to find them.
 *
 * Layout:
 *   FLASH    vector table, code, constants, starting values of .data
 *   DTCM     the stack, which gets all 128 KB to itself
 *   AXISRAM  globals (.data, .bss), then the heap up to the end of the region
 */

/* The ELF's entry point. Renode starts from the vector table instead, but this
 * keeps debuggers and tools pointed at the right place. */
ENTRY(Reset_Handler)

/* How much AXI SRAM to keep free for the heap (malloc, calloc). The link fails
 * if globals leave less than this. */
MIN_HEAP_SIZE = 64K;

/* The chip's memory regions: where each starts, how big it is, and what it
 * may hold (r = read, w = write, x = execute). The addresses come from Renode's
 * platforms/cpus/stm32h7.repl and match the real chip. */
MEMORY
{
    FLASH   (rx)  : ORIGIN = 0x08000000, LENGTH = 1M     /* program and constants; survives power-off */
    DTCM    (rw)  : ORIGIN = 0x20000000, LENGTH = 128K   /* fastest RAM, tightly coupled to the core */
    AXISRAM (rw)  : ORIGIN = 0x24000000, LENGTH = 512K   /* the largest internal RAM */
}

/* The stack starts at the top of DTCM and grows down. startup.c puts this
 * address in word 0 of the vector table. */
_estack = ORIGIN(DTCM) + LENGTH(DTCM);

SECTIONS
{
    /* The vector table goes first, at the very start of flash, because that is
     * where the chip (and Renode) look for it at reset. KEEP stops the linker
     * discarding it as unused if you later add --gc-sections. */
    .isr_vector :
    {
        KEEP(*(.isr_vector))
    } > FLASH

    /* All code, then all read-only data (string literals, const tables). */
    .text :
    {
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
    } > FLASH

    /* Tables libgcc uses to unwind the stack. C code rarely needs them, but
     * pieces of the C library bring them in, so they need a home. libgcc finds
     * them through the two symbols around them. */
    .ARM.exidx :
    {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } > FLASH

    /* Initialised globals (int counter = 5;). They live in RAM while the
     * program runs, but RAM is empty at power-on, so their starting values are
     * stored in flash and copied over by Reset_Handler.
     *   "> AXISRAM"  where the variables live while running (their addresses)
     *   "AT > FLASH" where their starting values are stored in the image */
    .data :
    {
        . = ALIGN(4);
        _sdata = .;             /* "." means "the current address" */
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > AXISRAM AT > FLASH

    /* Where in flash the starting values of .data were put */
    _sidata = LOADADDR(.data);

    /* Zeroed globals (int zeroed; static float buf[4800];). Nothing to store in
     * flash: Reset_Handler just fills this range with zeros. NOLOAD says the
     * same to the linker. */
    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > AXISRAM

    /* The heap (malloc, calloc) starts after the globals, in the rest of AXI
     * SRAM. newlib's malloc asks for memory starting at the symbol "end".
     * _heap_limit is the end of the region, for a future _sbrk to check. */
    end  = ALIGN(_ebss, 8);
    _end = end;
    _heap_limit = ORIGIN(AXISRAM) + LENGTH(AXISRAM);

    /* Fail the link if globals leave too little room for the heap */
    ASSERT(_heap_limit - end >= MIN_HEAP_SIZE, "not enough AXI SRAM left for the heap")
}
