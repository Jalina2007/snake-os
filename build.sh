#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$ROOT_DIR/build"
BOOT_BIN="$BUILD_DIR/boot.bin"
KERNEL_ELF="$BUILD_DIR/kernel.elf"
KERNEL_BIN="$BUILD_DIR/kernel.bin"
IMAGE_BIN="$BUILD_DIR/snake.img"
MAX_KERNEL_BYTES=$((64 * 512))

mkdir -p "$BUILD_DIR"

echo "[1/5] Assembling boot sector"
gcc -m32 -c "$ROOT_DIR/boot.s" -o "$BUILD_DIR/boot.o"
ld -m elf_i386 -Ttext 0x7C00 --oformat binary "$BUILD_DIR/boot.o" -o "$BOOT_BIN"

BOOT_SIZE="$(wc -c < "$BOOT_BIN")"
if [[ "$BOOT_SIZE" -ne 512 ]]; then
    echo "boot sector is $BOOT_SIZE bytes, expected 512" >&2
    exit 1
fi

echo "[2/5] Compiling freestanding kernel objects"
COMMON_FLAGS=(
    -m32
    -std=c11
    -O2
    -Wall
    -Wextra
    -pedantic
    -ffreestanding
    -fno-builtin
    -fno-pie
    -fno-stack-protector
    -nostdlib
    -nostdinc
)

gcc "${COMMON_FLAGS[@]}" -c "$ROOT_DIR/snake.c" -o "$BUILD_DIR/snake.o"
gcc -m32 -c "$ROOT_DIR/entry.s" -o "$BUILD_DIR/entry.o"
gcc -m32 -c "$ROOT_DIR/interrupts.s" -o "$BUILD_DIR/interrupts.o"

echo "[3/5] Linking kernel"
ld -m elf_i386 -T "$ROOT_DIR/linker.ld" \
    "$BUILD_DIR/entry.o" \
    "$BUILD_DIR/interrupts.o" \
    "$BUILD_DIR/snake.o" \
    -o "$KERNEL_ELF"
objcopy -O binary "$KERNEL_ELF" "$KERNEL_BIN"

KERNEL_SIZE="$(wc -c < "$KERNEL_BIN")"
if [[ "$KERNEL_SIZE" -gt "$MAX_KERNEL_BYTES" ]]; then
    echo "kernel is $KERNEL_SIZE bytes, exceeds ${MAX_KERNEL_BYTES}-byte bootloader limit" >&2
    exit 1
fi

echo "[4/5] Creating floppy image"
dd if=/dev/zero of="$IMAGE_BIN" bs=512 count=2880 status=none
dd if="$BOOT_BIN" of="$IMAGE_BIN" conv=notrunc status=none
dd if="$KERNEL_BIN" of="$IMAGE_BIN" bs=512 seek=1 conv=notrunc status=none

echo "[5/5] Build complete"
echo "image:  $IMAGE_BIN"
echo "kernel: $KERNEL_ELF"
