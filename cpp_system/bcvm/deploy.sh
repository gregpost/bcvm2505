#!/bin/bash
set -e

BCVM_DEPLOY_VERSION="1.0.0"

PROJECT_DIR="$(cd "$(dirname "$0")" && pwd)"
CROSS_COMPILE="/mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot/output/host/bin/arm-none-linux-gnueabihf-"
CC="${CROSS_COMPILE}gcc"
CFLAGS="-Wall -Wextra -O2 -static -fno-use-linker-plugin"
TARGET_HOST="root@192.168.17.246"
TARGET_PATH="/home"
SOURCE="$PROJECT_DIR/main.c"
VERSION=$(grep -oP '#define YAV_MAIN_VERSION "\K[^"]+' "$SOURCE" | tr '.' '-')
DEST_NAME="yav${VERSION}"
BINARY="$PROJECT_DIR/$DEST_NAME"
EXTRA_ARGS="$@"

echo "=== bcvm_deploy.sh v${BCVM_DEPLOY_VERSION} ==="

NEED_BUILD=1
if [ -f "$BINARY" ] && [ "$BINARY" -nt "$SOURCE" ]; then
    NEED_BUILD=0
fi

if [ "$NEED_BUILD" -eq 1 ]; then
    echo "=== Сборка $DEST_NAME ==="
    $CC $CFLAGS -o "$BINARY" "$SOURCE"
else
    echo "=== Бинарник свежее исходников, сборка пропущена ==="
fi

if [ ! -f "$BINARY" ]; then
    echo "Ошибка: бинарник не собран: $BINARY"
    exit 1
fi

echo "=== Копирование на $TARGET_HOST:$TARGET_PATH/$DEST_NAME ==="
scp "$BINARY" "$TARGET_HOST:$TARGET_PATH/$DEST_NAME"

echo "=== Запуск на удалённом хосте ==="
ssh -t "$TARGET_HOST" "chmod +x $TARGET_PATH/$DEST_NAME && $TARGET_PATH/$DEST_NAME $EXTRA_ARGS"

echo "=== Готово ==="