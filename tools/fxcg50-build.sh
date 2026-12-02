#!/bin/sh
# Build the Casio fx-CG50 Linux port: kernel, initramfs, flat image, DTB
# and a cold-boot flash image for the casio-cg50 emulator.
#
#   CROSS_COMPILE=/opt/sh-sh4aeb--musl--stable-2026.08-1/bin/sh4aeb-linux- \
#   BUSYBOX=/root/busybox-1.37.0/busybox \
#   ./tools/fxcg50-build.sh
#
# The BusyBox binary must be static and built for SH4A without an FPU
# (-m4a-nofpu -mb); the kernel has no FPU context switch for user space.
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

CROSS_COMPILE=${CROSS_COMPILE:-/opt/sh-sh4aeb--musl--stable-2026.08-1/bin/sh4aeb-linux-}
BUSYBOX=${BUSYBOX:-/root/busybox-1.37.0/busybox}
OUT=${OUT:-$ROOT/out}
JOBS=${JOBS:-$(nproc)}

if [ ! -x "$BUSYBOX" ]; then
	echo "error: BusyBox binary not found: $BUSYBOX" >&2
	exit 1
fi
if ! command -v "${CROSS_COMPILE}gcc" >/dev/null 2>&1; then
	echo "error: cross compiler not found: ${CROSS_COMPILE}gcc" >&2
	exit 1
fi

mkdir -p "$OUT"

INITRAMFS_EXTRA=
if [ -n "${FXCG50_EXTRA:-}" ]; then
	for extra in $FXCG50_EXTRA; do
		INITRAMFS_EXTRA="$INITRAMFS_EXTRA --extra $extra"
	done
fi

echo "== initramfs =="
python3 tools/fxcg50-build-initramfs.py \
	--busybox "$BUSYBOX" \
	--output arch/sh/boards/mach-fxcg50/initramfs.cpio \
	$INITRAMFS_EXTRA

echo "== kernel =="
make ARCH=sh CROSS_COMPILE="$CROSS_COMPILE" fxcg50_defconfig
make ARCH=sh CROSS_COMPILE="$CROSS_COMPILE" olddefconfig
make ARCH=sh CROSS_COMPILE="$CROSS_COMPILE" -j"$JOBS"

echo "== flat image and DTB =="
"${CROSS_COMPILE}objcopy" -O binary vmlinux "$OUT/vmlinux.bin"
make ARCH=sh CROSS_COMPILE="$CROSS_COMPILE" dtbs
cp arch/sh/boot/dts/fxcg50.dtb "$OUT/fxcg50.dtb"

echo "== cold-boot flash image =="
python3 tools/fxcg50-boot/build.py \
	--cc "${CROSS_COMPILE}gcc" \
	--vmlinux "$OUT/vmlinux.bin" \
	--dtb "$OUT/fxcg50.dtb" \
	--output "$OUT/fxcg50-flash.bin"

cat <<EOF

Built:
  $OUT/vmlinux.bin         flat kernel (load at physical 0x0c001000)
  $OUT/fxcg50.dtb          device tree (load at physical 0x0c7f0000)
  $OUT/fxcg50-flash.bin    32 MiB cold-boot flash image

Run headless in the emulator:
  CG50_FLASH=$OUT/fxcg50-flash.bin CG50_STATE=$OUT/no-state \\
    go -C emu_go run ./cmd/cg50emu 800000000 4611686018427387904

Run interactively (Linux web UI):
  CG50_KERNEL=$OUT/vmlinux.bin CG50_DTB=$OUT/fxcg50.dtb \\
  CG50_ENTRY=0x8c002000 go -C emu_go run ./cmd/cg50emu 0 0 linuxweb 9000
EOF
