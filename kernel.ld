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
    .rodata : { *(.rodata*) . = ALIGN(8); names_begin = .; *(.names) names_end = .; } :ro
    . = ALIGN(4096);
    .requests : { KEEP(*(.begin)) KEEP(*(.requests)) KEEP(*(.end)) } :data
    .data : { *(.data*) } :data
    /* start() has no C++ runtime to invoke global constructors. */
    .init_array : { KEEP(*(.init_array* .ctors*)) } :data
    ASSERT(SIZEOF(.init_array) == 0, "Kernel globals must use static initialization")
    .bss : { *(.bss*) *(COMMON) } :data
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment*) }
}
