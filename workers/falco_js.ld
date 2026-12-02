ENTRY(falco_js_entry)
OUTPUT_FORMAT(elf64-x86-64)
SECTIONS {
 . = 0x22000000;
 .text : { KEEP(*(.text.entry)) *(.text .text.*) }
 .rodata : { *(.rodata .rodata.*) }
 ASSERT(falco_js_entry == 0x22000000, "wrong JavaScript worker entry")
 ASSERT(. <= 0x22300000, "JavaScript worker exceeds RX region")
 . = 0x22300000;
 .data : { *(.data .data.*) *(.data.rel.ro .data.rel.ro.*) *(.got .got.*) *(.sdata .sdata.*) }
 .bss : { *(.bss .bss.*) *(COMMON) *(.sbss .sbss.*) }
 ASSERT(. <= 0x224ff000, "JavaScript worker exceeds private data")
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
