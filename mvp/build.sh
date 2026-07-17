#!/bin/bash
# Сборка монолита БЦВМ (MVP).
#   ./build.sh          — нативная x86-сборка (для теста в Ubuntu/WSL)
#   ./build.sh arm      — кросс-сборка под плату ЭЛВИС 1892 (статическая)
# Кросс-компилятор можно переопределить переменной CROSS_COMPILE.
set -e
cd "$(dirname "$0")"

SOURCES="main.c timecode.c timecode_data.c time_utils.c log_utils.c io_interface.c tftp.c kasu_handler.c kasu_protocol.c yls_packet.c streebog.c hmac_streebog.c yanp.c yals.c control.c"
CFLAGS="-Wall -Wextra -O2 -Wunused-variable -Wunused-function"
VERSION=$(grep -oP '#define BCVM_VERSION "\K[^"]+' main.c | tr '.' '-')

if [ "$1" = "arm" ]; then
    CROSS_COMPILE="${CROSS_COMPILE:-/mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot/output/host/bin/arm-none-linux-gnueabihf-}"
    CC="${CROSS_COMPILE}gcc"
    CFLAGS="$CFLAGS -static -fno-use-linker-plugin"
    OUT="bcvm${VERSION}"
else
    CC="${CC:-gcc}"
    OUT="bcvm_x86"
fi

echo "=== Сборка $OUT ($CC) ==="
$CC -std=gnu11 $CFLAGS -o "$OUT" $SOURCES
echo "OK: $OUT"
