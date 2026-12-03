/* FalconBoot-only native x86_64 ELF. Flat binary is loaded at 32 MiB.
 * All allocated sections including zero-filled BSS must fit the reservation. */
ENTRY(long_start)
OUTPUT_FORMAT(elf64-x86-64)
SECTIONS
{
    . = DEFINED(falcon_load_base) ? falcon_load_base : 32M;
    __falcon_kernel_base = .;
    .text ALIGN(4K) : { *(.text .text.*) }
    .rodata ALIGN(4K) : { *(.rodata .rodata.*) }
    .data ALIGN(4K) : { *(.data .data.*) }
    .bss ALIGN(4K) : { *(COMMON) *(.bss .bss.*) }
    __falcon_kernel_end = .;
    ASSERT(__falcon_kernel_end - __falcon_kernel_base <= 112M, "Kernel exceeds FalconBoot 112 MiB reservation")
    /DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame .eh_frame.*) }
}
