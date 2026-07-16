#!/bin/bash
# Сборка ARM-бинарника монолита и заливка на плату (ЭЛВИС 1892, стенд).
# Унаследован от bcvm2505/cpp_system/deploy.sh, урезан до одного проекта.
#   ./deploy.sh          — собрать, залить и запустить на плате
#   ./deploy.sh -cp      — только собрать и залить
set -e
cd "$(dirname "$0")"

TARGET_HOST="root@192.168.17.246"
TARGET_PATH="/home"

./build.sh arm
VERSION=$(grep -oP '#define BCVM_VERSION "\K[^"]+' main.c | tr '.' '-')
BIN="bcvm${VERSION}"

echo "=== Заливка $BIN на $TARGET_HOST:$TARGET_PATH ==="
scp "$BIN" "$TARGET_HOST:$TARGET_PATH/$BIN"

if [ "$1" != "-cp" ]; then
    echo "=== Запуск $BIN на плате ==="
    ssh -t "$TARGET_HOST" "chmod +x $TARGET_PATH/$BIN && cd $TARGET_PATH && ./$BIN -s -cd"
fi
echo "=== Готово ==="
