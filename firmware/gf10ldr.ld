ENTRY(gf10ldr_entry)

SECTIONS
{
    . = 0x00800000;

    .ldr_hdr : {
        KEEP(*(.ldr_hdr))
    }
    ASSERT(. == 0x00800020, ".ldr_hdr must be exactly 32 bytes at 0x00800000..0x00800020")

    .text.entry : {
        KEEP(*(.text.entry))
    }
    ASSERT(. <= 0x00800100, ".text.entry exceeded 224 bytes before CTRL_VA 0x00800100")

    . = 0x00800100;
    .ctrl : {
        KEEP(*(.ctrl))
    }
    ASSERT(. == 0x00800200, ".ctrl must be exactly 256 bytes at 0x00800100..0x00800200")

    .text : {
        *(.text*)
        *(.rodata*)
    }

    . = ALIGN(4);
    .data : {
        *(.data*)
    }

    . = ALIGN(4);
    __file_end = .;

    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end = .;
    }

    _end = .;
    ASSERT(_end <= 0x0080C000, "GF10LDR image + BSS overflowed into stack at 0x0080C000!")

    /DISCARD/ : {
        *(.ARM.exidx*)
        *(.ARM.attributes)
        *(.comment)
        *(.note*)
    }
}
