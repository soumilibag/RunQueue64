ENTRY(start)
PHDRS {
    code PT_LOAD FLAGS(5);
    ro PT_LOAD FLAGS(4);
    data PT_LOAD FLAGS(6);
}
SECTIONS {
    . = 0xffffffff80000000;
    .text : { *(.text*) } :code
    . = ALIGN(4096);
    .rodata : { *(.rodata*) } :ro
    . = ALIGN(4096);
    .requests : { KEEP(*(.begin)) KEEP(*(.requests)) KEEP(*(.end)) } :data
    .data : { *(.data*) } :data
    .bss : { *(.bss*) *(COMMON) } :data
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment*) }
}
