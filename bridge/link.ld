OUTPUT_FORMAT("elf64-littleaarch64")
OUTPUT_ARCH(aarch64)
ENTRY(_start)

PHDRS {
    code PT_LOAD FLAGS(5);
    rodata PT_LOAD FLAGS(4);
    data PT_LOAD FLAGS(6);
    dynamic PT_DYNAMIC;
}

SECTIONS {
    . = 0x0;
    .text : {
        *(.text.crt0)
        *(.text .text.*)
        *(.plt .plt.*)
    } :code
    . = ALIGN(0x1000);
    .rodata : {
        *(.rodata .rodata.*)
    } :rodata
    .hash : { *(.hash) } :rodata
    .dynsym : { *(.dynsym) } :rodata
    .dynstr : { *(.dynstr) } :rodata
    .rela.dyn : { *(.rela.dyn) } :rodata
    .rela.plt : { *(.rela.plt) } :rodata
    . = ALIGN(0x1000);
    .init_array : {
        KEEP(*(.init_array))
    } :data
    .dynamic : {
        _DYNAMIC = .;
        *(.dynamic)
    } :data :dynamic
    .got : { *(.got .got.plt) } :data
    .data : { *(.data .data.*) } :data
    . = ALIGN(0x1000);
    HIDDEN(__bss_start = .);
    .bss : {
        *(.bss .bss.* COMMON)
    } :data
    . = ALIGN(0x1000);
    HIDDEN(__bss_end = .);
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
