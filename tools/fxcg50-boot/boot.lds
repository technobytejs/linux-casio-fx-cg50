OUTPUT_ARCH(sh)
ENTRY(_start)
SECTIONS {
	. = 0x80000000;
	.text : { *(.text*) *(.rodata*) }
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
