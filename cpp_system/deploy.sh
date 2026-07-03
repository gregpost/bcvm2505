#!/bin/bash
set -e

BCVM_DEPLOY_VERSION="1.1.0"

PROJECTS=(
    "bcvm"
    "asn"
)

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
CROSS_COMPILE="/mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot/output/host/bin/arm-none-linux-gnueabihf-"
CC="${CROSS_COMPILE}gcc"
CFLAGS="-Wall -Wextra -O2 -static -fno-use-linker-plugin"
TARGET_HOST="root@192.168.17.246"
TARGET_PATH="/home"
EXTRA_ARGS="$@"

echo "=== bcvm_deploy.sh v${BCVM_DEPLOY_VERSION} ==="

for PROJ in "${PROJECTS[@]}"; do
    PROJ_DIR="$SCRIPT_DIR/$PROJ"
    if [ ! -d "$PROJ_DIR" ]; then
        echo "Пропуск $PROJ: папка не найдена"
        continue
    fi

    SOURCE="$PROJ_DIR/main.c"
    if [ ! -f "$SOURCE" ]; then
        echo "Пропуск $PROJ: main.c не найден"
        continue
    fi

    VERSION=$(grep -oP '#define YAV_MAIN_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-')
    if [ -z "$VERSION" ]; then
        VERSION=$(grep -oP '#define PROGRAM_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-')
    fi
    if [ -z "$VERSION" ]; then
        echo "Пропуск $PROJ: версия не найдена"
        continue
    fi

    DEST_NAME="${PROJ}${VERSION}"
    BINARY="$PROJ_DIR/$DEST_NAME"

    NEED_BUILD=1
    if [ -f "$BINARY" ] && [ "$BINARY" -nt "$SOURCE" ]; then
        NEED_BUILD=0
    fi

    if [ "$NEED_BUILD" -eq 1 ]; then
        echo "=== Сборка $PROJ: $DEST_NAME ==="
        $CC $CFLAGS -o "$BINARY" "$SOURCE"
    else
        echo "=== $PROJ: бинарник свежее исходников, сборка пропущена ==="
    fi

    if [ ! -f "$BINARY" ]; then
        echo "Ошибка: бинарник $PROJ не собран: $BINARY"
        continue
    fi

    echo "=== Копирование $DEST_NAME на $TARGET_HOST:$TARGET_PATH ==="
    scp "$BINARY" "$TARGET_HOST:$TARGET_PATH/$DEST_NAME"
done

echo "=== Готово ==="