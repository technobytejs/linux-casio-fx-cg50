=========================
Casio fx-CG50 Linux port
=========================

The Casio fx-CG50 (Prizm) is a graphing calculator built around the Renesas
SH7305, an SH-4A big-endian core in the SH4AL-DSP family.  It has no FPU.
This port runs Linux directly on that hardware: the kernel takes over the
LCD, key-scan unit, timers, interrupt controller and RTC, and runs a
BusyBox user space from an initramfs.

The port is developed and tested against the ``casio-cg50`` emulator, which
models the real SH7305 memory map and peripherals (the emulator is also the
test device for the calculator OS and gint add-ins).  It has not yet been
run on a physical calculator.

Hardware
========

======================== ===================================================
Component                Details
======================== ===================================================
CPU                      Renesas SH7305, SH-4A, big-endian, no FPU,
                         117.96 MHz Iphi / 29.4912 MHz Pphi
RAM                      8 MiB SDRAM at physical 0x0c000000
Flash                    32 MiB NOR at physical 0
Display                  R61524, 396x224 RGB565, bus area 5 (0xb4000000)
Keyboard                 SH7305 key-scan unit at 0xa44b0000, 8x12 matrix
Timers                   SH TMU at 0xa4490000 (three channels)
Interrupt controller     SH7305 INTC at 0xa4080000
RTC                      SH7305 RTC at 0xa413fec0
Clock generator          CPG at 0xa4150000
======================== ===================================================

The display's register-select line is PFC 0xa405013c bit 4; the backlight
enable is PFC 0xa405012e bit 5.  The panel is programmed with entry mode
0x00a0 (ORG=1, vertical increment, horizontal decrement), the same
orientation the Casio OS uses.

Kernel layout and boot ABI
==========================

The kernel is a normal SuperH kernel with::

    CONFIG_MEMORY_START=0x0c000000
    CONFIG_MEMORY_SIZE=0x00800000
    CONFIG_PAGE_OFFSET=0x80000000

so it is linked at P1: ``_text`` is 0x8c001000, the zero page is at
0x8c001000 and ``_stext`` (the entry point) is 0x8c002000.

The boot ABI is the standard SH one:

* the flat kernel image is loaded at physical 0x0c001000;
* the device tree blob is placed at a 4-byte aligned physical address
  (this port uses 0x0c7f0000);
* the CPU starts at 0x8c002000 with the MMU off, ``r4`` = the physical
  address of the DTB, and a valid stack.

The kernel is built with an external DTB (no ``CONFIG_BUILTIN_DTB``): the
SH platform code passes the DTB through ``sh_fdt_init()`` before the MMU
and the console are enabled.  The board machine vector reserves the FDT
with ``early_init_fdt_reserve_self()``.

Drivers
=======

``arch/sh/boards/mach-fxcg50/`` contains:

``setup.c``
    Machine vector, platform devices (framebuffer, key-scan, RTC), and the
    RTC start bit.

``fxcg50-lcd.c``
    R61524 register protocol and rectangle blitter.  Shared by the early
    console and the framebuffer.

``lcd-console.c``
    Polled 8x16 VGA console on the panel.  It is called from
    ``head_32.S`` after BSS is cleared, so boot progress is visible before
    the MMU, the framebuffer or the VT layer exist.  It is disabled when
    fbcon takes over.

``fb.c``
    A 396x224 RGB565 framebuffer in RAM.  The generic ``sys_*`` drawing
    helpers write the shadow buffer; a workqueue pushes dirty rows to the
    R61524.  fbcon uses the VGA 8x16 font (49 columns x 14 rows).

``keysc.c``
    SH7305 key-scan input driver.  It enables the unit in normal scan mode,
    takes the detect/scan interrupt (INTEVT 0xbe0), decodes the six matrix
    words and emits Linux input events.  SHIFT is a normal modifier; ALPHA
    is a one-shot layer (SHIFT+ALPHA locks it), so the red letter legends
    type letters on a host keyboard and on the calculator matrix.

The SH7305 CPU support in ``arch/sh/kernel/cpu/sh4a/setup-sh7305.c`` also
registers the TMU, the key-scan vector and the RTC vector with the
interrupt controller.  ``arch/sh/include/cpu-sh4/cpu/rtc.h`` selects the
2-byte SH7305 RTC register spacing.

Userspace
=========

The initramfs is built by ``tools/fxcg50-build-initramfs.py``.  It contains
a static BusyBox, ``/init``, the device nodes the kernel needs before
devtmpfs is mounted, and the mount points.  ``/init`` mounts proc, sysfs and
tmpfs, installs BusyBox hard links, and starts an interactive shell on
``/dev/tty1``.

BusyBox must be compiled for SH4A **without an FPU** (``-m4a-nofpu -mb``).
The SH7305 has no FPU and this kernel does not save FPU state for user
processes; a floating-point-using binary will fault.

Building
========

A big-endian SH4A cross compiler is required (for example the Bootlin
``sh4aeb`` toolchain).  Build BusyBox statically with ``-m4a-nofpu``, then::

    CROSS_COMPILE=/path/to/sh4aeb-linux- \
    BUSYBOX=/path/to/busybox \
    ./tools/fxcg50-build.sh

This produces, in ``out/``:

* ``vmlinux.bin`` - the flat kernel image;
* ``fxcg50.dtb`` - the device tree;
* ``fxcg50-flash.bin`` - a 32 MiB cold-boot flash image for the emulator.

The flash image contains a 232-byte boot stub at offset 0, the kernel at
offset 0x100000 and the DTB at 0x800000.  The stub initialises the CPG and
bus timings, copies the kernel and DTB to DRAM and enters the kernel.  It
is the standalone-boot counterpart of a calculator add-in loader.

Running in the emulator
=======================

The cold-boot flash image is booted through the emulator's normal reset
path (no special Linux mode)::

    CG50_FLASH=out/fxcg50-flash.bin CG50_STATE=out/no-state \
        go -C emu_go run ./cmd/cg50emu 800000000 4611686018427387904

The large timer period keeps the emulator's synthetic Casio-OS timer off
while leaving the TMU, RTC and key-scan device ticks running.  A PNG of
the panel is written when ``CG50_OUT`` is set.

For an interactive shell with a browser front end::

    CG50_KERNEL=out/vmlinux.bin CG50_DTB=out/fxcg50.dtb \
    CG50_ENTRY=0x8c002000 \
        go -C emu_go run ./cmd/cg50emu 0 0 linuxweb 9000

Open ``http://127.0.0.1:9000``.  Letters are sent as ALPHA + the letter
key; the calculator matrix is the same one the real hardware uses.

Running on a real calculator
============================

The cold-boot flash image is for the emulator's reset vector.  A physical
calculator boots Casio's own boot loader from flash, so the supported path
there is an add-in that loads the kernel from storage:

1. run from the Casio OS as a ``.g3a`` add-in;
2. stop the OS timers, DMA and interrupt sources, mask the INTC and switch
   to a private P1 stack;
3. copy ``vmlinux.bin`` to physical 0x0c001000 and the DTB to 0x0c7f0000
   (from flash or from memory the add-in can read without touching the
   destination);
4. jump to 0x8c002000 with ``r4`` = the DTB physical address.

The CPG values used by the cold-boot stub are the ones the Casio boot code
programs, so an add-in that runs after the OS can either leave the CPG
alone or program the same values.  The kernel flushes and takes over the
MMU itself; the add-in only has to leave the CPU in a sane state and stop
the old interrupt sources.

A g3a loader has not been built or tested yet; it needs the fxSDK/gint
toolchain and a real calculator (or a full OS flash dump in the emulator)
to validate the handoff.

Status and limitations
======================

Working (verified in the emulator):

* cold reset -> boot stub -> Linux 7.2.0-fxcg50+;
* early R61524 console, then fbcon on the same panel;
* TMU clocksource and 100 Hz clock events, interrupt controller;
* RTC calendar and ``RTC_HCTOSYS``;
* key-scan input and an interactive BusyBox shell on tty1;
* 8 MiB of RAM, proc/sysfs/tmpfs/devtmpfs.

Not implemented yet:

* a real-calculator add-in loader;
* USB, mass storage, the NOR flash file system, networking;
* suspend/resume, CPU frequency scaling, power management.

``CONFIG_SH_FPU_EMU`` is enabled, so a floating-point-using SH binary can
run on real hardware through the kernel's FPU emulation.  The emulator's
CPU model skips the F--- opcodes instead of trapping them, so that path is
not exercised there; user space should still be built with ``-m4a-nofpu``.
