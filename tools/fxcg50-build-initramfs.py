#!/usr/bin/env python3
"""Build the fx-CG50 Linux initramfs (newc cpio).

The archive is deliberately self-contained: BusyBox, a tiny /init script, the
device nodes the kernel opens before devtmpfs exists, and the mount points.
It is consumed directly by CONFIG_INITRAMFS_SOURCE, so no external cpio or
gen_init_cpio is needed.
"""
import argparse
import os
import stat
import struct

CHAR = stat.S_IFCHR
DIR = stat.S_IFDIR
REG = stat.S_IFREG
LNK = stat.S_IFLNK


class Cpio:
    def __init__(self):
        self.out = bytearray()
        self.ino = 1

    def _entry(self, name, mode, data=b"", major=0, minor=0, nlink=1):
        ino = self.ino
        self.ino += 1
        encoded = name.encode() + b"\0"
        values = [ino, mode, 0, 0, nlink, 0, len(data), 0, 0,
                  major, minor, len(encoded), 0]
        hdr = b"070701" + b"".join(f"{v:08x}".encode() for v in values)
        self.out += hdr + encoded
        self.out += bytes((-len(self.out)) % 4)
        self.out += data
        self.out += bytes((-len(data)) % 4)

    def dir(self, name, mode=0o755):
        self._entry(name, DIR | mode, nlink=2)

    def file(self, name, data, mode=0o644):
        self._entry(name, REG | mode, data)

    def chardev(self, name, major, minor, mode=0o600):
        self._entry(name, CHAR | mode, major=major, minor=minor, nlink=1)

    def symlink(self, name, target):
        self._entry(name, LNK | 0o777, target.encode())

    def finish(self, path):
        self._entry("TRAILER!!!", 0, nlink=1)
        self.out += bytes((-len(self.out)) % 512)
        with open(path, "wb") as f:
            f.write(self.out)


INIT = r"""#!/bin/busybox sh
# fx-CG50 Linux init: mount the pseudo filesystems, install applet links,
# and hand the console to an interactive shell.
/bin/busybox --install /bin
mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t tmpfs tmpfs /tmp
export PATH=/bin:/sbin:/usr/bin:/usr/sbin
export TERM=linux
export HOME=/
echo
echo "  Linux on the Casio fx-CG50"
echo "  --------------------------"
echo "  kernel: $(uname -r)"
echo "  cpu:    $(uname -m)"
echo "  init:   BusyBox $(busybox | head -n 1)"
echo
mkdir -p /dev/input
[ -e /dev/fb0 ] || mknod /dev/fb0 c 29 0
[ -e /dev/input/event0 ] || mknod /dev/input/event0 c 13 64
if [ -x /bin/imgui-demo ]; then
	echo "starting imgui-demo"
	/bin/imgui-demo >/tmp/imgui.log 2>&1
	echo "imgui-demo exited"
fi
exec setsid /bin/sh -c 'exec /bin/sh </dev/tty1 >/dev/tty1 2>&1'
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--busybox", required=True)
    ap.add_argument("--output", required=True)
    ap.add_argument("--extra", action="append", default=[],
                    help="NAME=PATH: add a file to the image (repeatable)")
    args = ap.parse_args()

    bb = open(args.busybox, "rb").read()
    cpio = Cpio()

    for d in ("dev", "proc", "sys", "tmp", "bin", "sbin", "etc", "root", "mnt"):
        cpio.dir(d)

    # The kernel opens /dev/console before devtmpfs is mounted.  tty1 is the
    # fbcon VT the shell runs on; the rest are conveniences.
    cpio.chardev("dev/console", 5, 1, 0o600)
    cpio.chardev("dev/tty0", 4, 0, 0o600)
    cpio.chardev("dev/tty1", 4, 1, 0o600)
    cpio.chardev("dev/tty", 5, 0, 0o666)
    cpio.chardev("dev/null", 1, 3, 0o666)
    cpio.chardev("dev/zero", 1, 5, 0o666)
    cpio.chardev("dev/kmsg", 1, 11, 0o600)
    cpio.chardev("dev/random", 1, 8, 0o666)
    cpio.chardev("dev/urandom", 1, 9, 0o666)

    cpio.file("bin/busybox", bb, 0o755)
    cpio.file("init", INIT.encode(), 0o755)
    # A minimal fallback set; busybox --install hardlinks the rest at boot.
    for name in ("sh", "mount", "umount", "ls", "cat", "echo", "dmesg",
                 "uname", "free", "date", "mkdir", "ps", "sleep", "head"):
        cpio.symlink("bin/" + name, "busybox")

    for spec in args.extra:
        name, path = spec.split("=", 1)
        with open(path, "rb") as f:
            cpio.file(name.lstrip("/"), f.read(), 0o755)

    cpio.finish(args.output)
    print(f"wrote {args.output} ({len(cpio.out)} bytes, busybox {len(bb)} bytes)")


if __name__ == "__main__":
    main()
