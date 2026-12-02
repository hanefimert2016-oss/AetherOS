ENTRY(falco_image_entry)
OUTPUT_FORMAT(elf64-x86-64)
SECTIONS {
 . = 0x22000000;
 .text : { KEEP(*(.text.entry)) *(.text .text.*) }
 .rodata : { *(.rodata .rodata.*) }
 ASSERT(falco_image_entry == 0x22000000, "wrong image worker entry")
 ASSERT(. <= 0x22100000, "image worker exceeds RX region")
 . = 0x22100000;
 .data : { *(.data .data.*) *(.data.rel.ro .data.rel.ro.*) }
 .bss : { *(.bss .bss.*) *(COMMON) }
 ASSERT(. <= 0x22500000, "image worker exceeds private data region")
 /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
