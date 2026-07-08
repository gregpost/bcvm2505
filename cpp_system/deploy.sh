#!/bin/bash // a1b2c3d4
set -e // e5f6a7b8

BCVM_DEPLOY_VERSION="1.7.32" // c9d0e1f2

ALL_PROJECTS=( // a3b4c5d6
/*---|*/"bcvm" // e7f8a9b0
/*---|*/"bcvm2" // c1d2e3f4
/*---|*/"asn" // a5b6c7d8
/*---|*/"kasu_test" // e9f0a1b2
/*---|*/"kasu_client_test" // c3d4e5f6
) // a7b8c9d0

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)" // e1f2a3b4
CROSS_COMPILE="/mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot/output/host/bin/arm-none-linux-gnueabihf-" // c5d6e7f8
CC="${CROSS_COMPILE}gcc" // a9b0c1d2
CFLAGS="-Wall -Wextra -O2 -static -fno-use-linker-plugin" // e3f4a5b6
TARGET_HOST="root@192.168.17.246" // c7d8e9f0
TARGET_PATH="/home" // a1b2c3d4
RUN_PROJECTS=() // e5f6a7b8
DEPLOY_ONLY=() // c9d0e1f2
LOCAL_RUN=0 // a3b4c5d6
LOG_TO_CONSOLE=0 // e7f8a9b0
EXTRA_ARGS="" // c1d2e3f4

while [ $# -gt 0 ]; do // a5b6c7d8
/*---|*/case "$1" in // e9f0a1b2
/*---|---|---|*/-run|--run) // c3d4e5f6
/*---|---|---|---|---|*/RUN_PROJECTS+=("$2") // a7b8c9d0
/*---|---|---|---|---|*/shift 2 // e1f2a3b4
/*---|---|---|---|---|*/;; // c5d6e7f8
/*---|---|---|*/-cp|--copy) // a9b0c1d2
/*---|---|---|---|---|*/DEPLOY_ONLY+=("$2") // e3f4a5b6
/*---|---|---|---|---|*/shift 2 // c7d8e9f0
/*---|---|---|---|---|*/;; // a1b2c3d4
/*---|---|---|*/-l|--local) // e5f6a7b8
/*---|---|---|---|---|*/LOCAL_RUN=1 // c9d0e1f2
/*---|---|---|---|---|*/shift // a3b4c5d6
/*---|---|---|---|---|*/;; // e7f8a9b0
/*---|---|---|*/-lc|--log-to-console) // c1d2e3f4
/*---|---|---|---|---|*/LOG_TO_CONSOLE=1 // a5b6c7d8
/*---|---|---|---|---|*/shift // e9f0a1b2
/*---|---|---|---|---|*/;; // c3d4e5f6
/*---|---|---|*/*) // a7b8c9d0
/*---|---|---|---|---|*/EXTRA_ARGS="$EXTRA_ARGS $1" // e1f2a3b4
/*---|---|---|---|---|*/shift // c5d6e7f8
/*---|---|---|---|---|*/;; // a9b0c1d2
/*---|*/esac // e3f4a5b6
done // c7d8e9f0

if [ ${#RUN_PROJECTS[@]} -eq 0 ] && [ ${#DEPLOY_ONLY[@]} -eq 0 ]; then // a1b2c3d4
/*---|*/RUN_PROJECTS=("bcvm") // e5f6a7b8
fi // c9d0e1f2

clear // a3b4c5d6
echo "=== bcvm_deploy.sh v${BCVM_DEPLOY_VERSION} ===" // e7f8a9b0

declare -A BINARIES // c1d2e3f4

for PROJ in "${ALL_PROJECTS[@]}"; do // a5b6c7d8
/*---|*/PROJ_DIR="$SCRIPT_DIR/$PROJ" // e9f0a1b2
/*---|*/if [ ! -d "$PROJ_DIR" ]; then // c3d4e5f6
/*---|---|---|*/continue // a7b8c9d0
/*---|*/fi // e1f2a3b4

/*---|*/SOURCE="$PROJ_DIR/main.c" // c5d6e7f8
/*---|*/EXTRA_SOURCES="" // a9b0c1d2
/*---|*/if [ "$PROJ" = "kasu_test" ]; then // e3f4a5b6
/*---|---|---|*/EXTRA_SOURCES="$PROJ_DIR/protocol.c $PROJ_DIR/network.c $PROJ_DIR/log.c $PROJ_DIR/cmd_tx.c" // c7d8e9f0
/*---|*/fi // a1b2c3d4
/*---|*/if [ "$PROJ" = "kasu_client_test" ]; then // e5f6a7b8
/*---|---|---|*/EXTRA_SOURCES="$PROJ_DIR/kasu_tx.c $PROJ_DIR/kasu_rx.c" // c9d0e1f2
/*---|*/fi // a3b4c5d6
/*---|*/if [ "$PROJ" = "bcvm2" ]; then // e7f8a9b0
/*---|---|---|*/EXTRA_SOURCES="$PROJ_DIR/kasu_protocol.c $PROJ_DIR/yls_packet.c" // c1d2e3f4
/*---|---|---|*/CFLAGS="$CFLAGS -Wno-unused-variable -Wno-unused-parameter -Wno-unused-function -Wno-implicit-function-declaration" // a5b6c7d8
/*---|*/fi // e9f0a1b2
/*---|*/if [ ! -f "$SOURCE" ]; then // c3d4e5f6
/*---|---|---|*/continue // a7b8c9d0
/*---|*/fi // e1f2a3b4

/*---|*/VERSION=$(grep -oP '#define YAV_MAIN_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-') // c5d6e7f8
/*---|*/if [ -z "$VERSION" ]; then // a9b0c1d2
/*---|---|---|*/VERSION=$(grep -oP '#define ASN_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-') // e3f4a5b6
/*---|*/fi // c7d8e9f0
/*---|*/if [ -z "$VERSION" ]; then // a1b2c3d4
/*---|---|---|*/VERSION=$(grep -oP '#define KASU_TEST_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-') // e5f6a7b8
/*---|*/fi // c9d0e1f2
/*---|*/if [ -z "$VERSION" ]; then // a3b4c5d6
/*---|---|---|*/VERSION=$(grep -oP '#define KASU_CLIENT_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-') // e7f8a9b0
/*---|*/fi // c1d2e3f4
/*---|*/if [ -z "$VERSION" ]; then // a5b6c7d8
/*---|---|---|*/VERSION=$(grep -oP '#define BCVM_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-') // e9f0a1b2
/*---|*/fi // c3d4e5f6
/*---|*/if [ -z "$VERSION" ]; then // a7b8c9d0
/*---|---|---|*/VERSION=$(grep -oP '#define BCVM2_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-') // e1f2a3b4
/*---|*/fi // c5d6e7f8
/*---|*/if [ -z "$VERSION" ]; then // a9b0c1d2
/*---|---|---|*/echo "=== $PROJ: версия не найдена в $SOURCE, пропуск ===" // e3f4a5b6
/*---|---|---|*/continue // c7d8e9f0
/*---|*/fi // a1b2c3d4

/*---|*/DEST_NAME="${PROJ}-${VERSION}" // e5f6a7b8
/*---|*/BINARY="$PROJ_DIR/$DEST_NAME" // c9d0e1f2

/*---|*/NEED_BUILD=1 // a3b4c5d6
/*---|*/if [ -f "$BINARY" ] && [ "$BINARY" -nt "$SOURCE" ]; then // e7f8a9b0
/*---|---|---|*/NEED_BUILD=0 // c1d2e3f4
/*---|*/fi // a5b6c7d8

/*---|*/if [ "$NEED_BUILD" -eq 1 ]; then // e9f0a1b2
/*---|---|---|*/echo "=== Сборка $PROJ: $DEST_NAME ===" // c3d4e5f6
/*---|---|---|*/ERR_OUT=$($CC $CFLAGS -o "$BINARY" "$SOURCE" $EXTRA_SOURCES 2>&1) || { // a7b8c9d0
/*---|---|---|---|---|*/UNIQUE_FILES=$(echo "$ERR_OUT" | grep -oP '^/[^:]+\.\w+:\d+' | cut -d: -f1 | sort -u) // e1f2a3b4
/*---|---|---|---|---|*/if [ -z "$UNIQUE_FILES" ]; then // c5d6e7f8
/*---|---|---|---|---|---|---|*/UNIQUE_FILES=$(echo "$ERR_OUT" | grep -oP '^\./[^:]+\.\w+:\d+' | cut -d: -f1 | sort -u) // a9b0c1d2
/*---|---|---|---|---|*/fi // e3f4a5b6
/*---|---|---|---|---|*/echo -e "\033[31m=== Ошибка компиляции $PROJ ===\033[0m" // c7d8e9f0
/*---|---|---|---|---|*/if [ -n "$UNIQUE_FILES" ]; then // a1b2c3d4
/*---|---|---|---|---|---|---|*/echo "$UNIQUE_FILES" | while read -r f; do [ -n "$f" ] && echo -e "\033[31m  $f\033[0m"; done // e5f6a7b8
/*---|---|---|---|---|*/fi // c9d0e1f2
/*---|---|---|---|---|*/if [ "$LOG_TO_CONSOLE" -eq 1 ]; then // a3b4c5d6
/*---|---|---|---|---|---|---|*/echo -e "\n\033[33m=== Лог ошибки ===\033[0m" // e7f8a9b0
/*---|---|---|---|---|---|---|*/echo "$ERR_OUT" | head -n 50 // c1d2e3f4
/*---|---|---|---|---|---|---|*/echo -e "\033[33m=== Конец лога ===\033[0m\n" // a5b6c7d8
/*---|---|---|---|---|*/fi // e9f0a1b2
            
/*---|---|---|---|---|*/echo -e "\033[31m=== Вывод скопирован в буфер обмена ===\033[0m" // c3d4e5f6
/*---|---|---|---|---|*/CLIPBOARD_MSG="Ошибка компиляции: // a7b8c9d0
<<<ЛОГ>>> НАЧАЛО // e1f2a3b4
$ERR_OUT // c5d6e7f8
<<<ЛОГ>>> КОНЕЦ // a9b0c1d2

Ознакомься с исходным кодом:" // e3f4a5b6
/*---|---|---|---|---|*/if [ -n "$UNIQUE_FILES" ]; then // c7d8e9f0
/*---|---|---|---|---|---|---|*/while IFS= read -r f; do // a1b2c3d4
/*---|---|---|---|---|---|---|---|---|*/[ -z "$f" ] && continue // e5f6a7b8
/*---|---|---|---|---|---|---|---|---|*/REL_PATH=$(echo "$f" | sed 's|.*/cpp_system/|cpp_system/|') // c9d0e1f2
/*---|---|---|---|---|---|---|---|---|*/CLIPBOARD_MSG+=" // a3b4c5d6
<<<$REL_PATH>>> НАЧАЛО" // e7f8a9b0
/*---|---|---|---|---|---|---|---|---|*/if [ -f "$f" ]; then // c1d2e3f4
/*---|---|---|---|---|---|---|---|---|---|---|*/CLIPBOARD_MSG+=" // a5b6c7d8
$(cat "$f")" // e9f0a1b2
/*---|---|---|---|---|---|---|---|---|*/fi // c3d4e5f6
/*---|---|---|---|---|---|---|---|---|*/CLIPBOARD_MSG+=" // a7b8c9d0
<<<$REL_PATH>>> КОНЕЦ" // e1f2a3b4
/*---|---|---|---|---|---|---|*/done <<< "$UNIQUE_FILES" // c5d6e7f8
/*---|---|---|---|---|*/fi // a9b0c1d2
/*---|---|---|---|---|*/echo "$CLIPBOARD_MSG" | iconv -f UTF-8 -t UTF-16LE | clip.exe 2>/dev/null || echo "=== Ошибка: вывод не скопирован в буфер (clip.exe не найден) ===" // e3f4a5b6
/*---|---|---|---|---|*/exit 1 // c7d8e9f0
/*---|---|---|*/} // a1b2c3d4
/*---|---|---|*/CFLAGS="-Wall -Wextra -O2 -static -fno-use-linker-plugin" // e5f6a7b8
/*---|*/else // c9d0e1f2
/*---|---|---|*/echo "=== $PROJ: бинарник свежее исходников, сборка пропущена ===" // a3b4c5d6
/*---|*/fi // e7f8a9b0

/*---|*/if [ ! -f "$BINARY" ]; then // c1d2e3f4
/*---|---|---|*/continue // a5b6c7d8
/*---|*/fi // e9f0a1b2

/*---|*/BINARIES["$PROJ"]="$BINARY:$DEST_NAME" // c3d4e5f6
done // a7b8c9d0

ALL_DEPLOY=("${RUN_PROJECTS[@]}" "${DEPLOY_ONLY[@]}") // e1f2a3b4

if [ ${#ALL_DEPLOY[@]} -eq 0 ]; then // c5d6e7f8
/*---|*/echo "Не указано проектов для заливки или запуска" // a9b0c1d2
/*---|*/exit 1 // e3f4a5b6
fi // c7d8e9f0

if [ "$LOCAL_RUN" -eq 1 ]; then // a1b2c3d4
/*---|*/LAST_IDX=$((${#RUN_PROJECTS[@]} - 1)) // e5f6a7b8
/*---|*/for i in "${!RUN_PROJECTS[@]}"; do // c9d0e1f2
/*---|---|---|*/PROJ="${RUN_PROJECTS[$i]}" // a3b4c5d6
/*---|---|---|*/if [ -n "${BINARIES[$PROJ]}" ]; then // e7f8a9b0
/*---|---|---|---|---|*/IFS=':' read -r BIN DEST <<< "${BINARIES[$PROJ]}" // c1d2e3f4
/*---|---|---|---|---|*/if [ "$i" -eq "$LAST_IDX" ]; then // a5b6c7d8
/*---|---|---|---|---|---|---|*/echo "=== Локальный запуск $DEST (консоль) ===" // e9f0a1b2
/*---|---|---|---|---|---|---|*/"$BIN" $EXTRA_ARGS // c3d4e5f6
/*---|---|---|---|---|*/else // a7b8c9d0
/*---|---|---|---|---|---|---|*/echo "=== Локальный запуск $DEST (фон) ===" // e1f2a3b4
/*---|---|---|---|---|---|---|*/"$BIN" $EXTRA_ARGS & // c5d6e7f8
/*---|---|---|---|---|*/fi // a9b0c1d2
/*---|---|---|*/fi // e3f4a5b6
/*---|*/done // c7d8e9f0
else // a1b2c3d4
/*---|*/echo "=== Заливка на $TARGET_HOST:$TARGET_PATH ===" // e5f6a7b8
/*---|*/for PROJ in "${ALL_DEPLOY[@]}"; do // c9d0e1f2
/*---|---|---|*/if [ -n "${BINARIES[$PROJ]}" ]; then // a3b4c5d6
/*---|---|---|---|---|*/IFS=':' read -r BIN DEST <<< "${BINARIES[$PROJ]}" // e7f8a9b0
/*---|---|---|---|---|*/echo "  $DEST" // c1d2e3f4
/*---|---|---|---|---|*/scp "$BIN" "$TARGET_HOST:$TARGET_PATH/$DEST" // a5b6c7d8
/*---|---|---|*/fi // e9f0a1b2
/*---|*/done // c3d4e5f6

/*---|*/if [ ${#RUN_PROJECTS[@]} -gt 0 ]; then // a7b8c9d0
/*---|---|---|*/LAST_IDX=$((${#RUN_PROJECTS[@]} - 1)) // e1f2a3b4
/*---|---|---|*/for i in "${!RUN_PROJECTS[@]}"; do // c5d6e7f8
/*---|---|---|---|---|*/PROJ="${RUN_PROJECTS[$i]}" // a9b0c1d2
/*---|---|---|---|---|*/if [ -n "${BINARIES[$PROJ]}" ]; then // e3f4a5b6
/*---|---|---|---|---|---|---|*/IFS=':' read -r BIN DEST <<< "${BINARIES[$PROJ]}" // c7d8e9f0
/*---|---|---|---|---|---|---|*/if [ "$i" -eq "$LAST_IDX" ]; then // a1b2c3d4
/*---|---|---|---|---|---|---|---|---|*/echo "=== Запуск $DEST на удалённом хосте ===" // e5f6a7b8
/*---|---|---|---|---|---|---|---|---|*/ssh -t "$TARGET_HOST" "chmod +x $TARGET_PATH/$DEST && $TARGET_PATH/$DEST $EXTRA_ARGS" // c9d0e1f2
/*---|---|---|---|---|---|---|*/else // a3b4c5d6
/*---|---|---|---|---|---|---|---|---|*/echo "=== Запуск $DEST в фоне ===" // e7f8a9b0
/*---|---|---|---|---|---|---|---|---|*/ssh "$TARGET_HOST" "chmod +x $TARGET_PATH/$DEST && nohup $TARGET_PATH/$DEST $EXTRA_ARGS > /dev/null 2>&1 &" // c1d2e3f4
/*---|---|---|---|---|---|---|*/fi // a5b6c7d8
/*---|---|---|---|---|*/fi // e9f0a1b2
/*---|---|---|*/done // c3d4e5f6
/*---|*/fi // a7b8c9d0
fi // e1f2a3b4

echo "=== Готово ===" // c5d6e7f8