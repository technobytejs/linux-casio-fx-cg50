#!/usr/bin/env python3
"""Build a cold-boot flash image for the fx-CG50 Linux port.

Layout (32 MiB NOR):
  0x000000  boot stub (P1 0x80000000)
  0x100000  vmlinux flat binary
  0x800000  fxcg50.dtb

The stub copies the kernel to physical 0x0c001000, the DTB to 0x0c7f0000,
and jumps to the kernel entry with r4 = DTB physical address.
"""
import argparse
import os
import struct
import subprocess

FLASH_SIZE = 32 * 1024 * 1024
KERNEL_OFF = 0x00100000
DTB_OFF = 0x00800000


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cc", required=True)
    ap.add_argument("--vmlinux", required=True, help="flat vmlinux.bin")
    ap.add_argument("--dtb", required=True)
    ap.add_argument("--output", required=True)
    ap.add_argument("--entry", default="0x8c002000")
    args = ap.parse_args()

    here = os.path.dirname(os.path.abspath(__file__))
    kernel = open(args.vmlinux, "rb").read()
    dtb = open(args.dtb, "rb").read()

    if KERNEL_OFF + len(kernel) > DTB_OFF:
        raise SystemExit("kernel overlaps the DTB slot")
    if DTB_OFF + len(dtb) > FLASH_SIZE:
        raise SystemExit("DTB does not fit")

    tmp = os.path.join(here, "build")
    os.makedirs(tmp, exist_ok=True)
    elf = os.path.join(tmp, "boot.elf")
    obj = os.path.join(tmp, "boot.o")
    start = os.path.join(tmp, "start.o")
    words = (len(kernel) + 3) // 4
    dwords = (len(dtb) + 3) // 4

    cc = args.cc
    subprocess.run([cc, "-mb", "-m4a-nofpu", "-Os", "-ffreestanding",
                    "-fno-builtin", "-fno-stack-protector", "-fno-pic",
                    "-fno-pie", "-fno-asynchronous-unwind-tables",
                    "-c", os.path.join(here, "start.S"), "-o", start],
                   check=True)
    subprocess.run([cc, "-mb", "-m4a-nofpu", "-Os", "-ffreestanding",
                    "-fno-builtin", "-fno-stack-protector", "-fno-pic",
                    "-fno-pie", "-fno-asynchronous-unwind-tables",
                    f"-DKERNEL_WORDS={words}u", f"-DTB_WORDS={dwords}u",
                    "-c", os.path.join(here, "boot.c"), "-o", obj],
                   check=True)
    ld = subprocess.check_output([cc, "-print-prog-name=ld"], text=True).strip()
    subprocess.run([ld, "-EB", "--build-id=none", "-s",
                    "-T", os.path.join(here, "boot.lds"),
                    "-o", elf, start, obj], check=True)
    binpath = os.path.join(tmp, "boot.bin")
    subprocess.run([cc, "-print-prog-name=objcopy"], text=True, check=True,
                   stdout=subprocess.DEVNULL)
    objcopy = subprocess.check_output([cc, "-print-prog-name=objcopy"],
                                      text=True).strip()
    subprocess.run([objcopy, "-O", "binary", elf, binpath], check=True)
    stub = open(binpath, "rb").read()
    if len(stub) > KERNEL_OFF:
        raise SystemExit("boot stub too large")

    flash = bytearray(b"\xff" * FLASH_SIZE)
    flash[0:len(stub)] = stub
    flash[KERNEL_OFF:KERNEL_OFF + len(kernel)] = kernel
    flash[DTB_OFF:DTB_OFF + len(dtb)] = dtb
    with open(args.output, "wb") as f:
        f.write(flash)
    print(f"stub {len(stub)} B, kernel {len(kernel)} B @0x{KERNEL_OFF:x}, "
          f"DTB {len(dtb)} B @0x{DTB_OFF:x}, flash {len(flash)} B")
    print(f"entry {args.entry}")


if __name__ == "__main__":
    main()
