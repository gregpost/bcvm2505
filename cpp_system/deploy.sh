#!/bin/bash
set -e

BCVM_DEPLOY_VERSION="1.5.0"

ALL_PROJECTS=(
    "bcvm"
    "asn"
)

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
CROSS_COMPILE="/mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot/output/host/bin/arm-none-linux-gnueabihf-"
CC="${CROSS_COMPILE}gcc"
CFLAGS="-Wall -Wextra -O2 -static -fno-use-linker-plugin"
TARGET_HOST="root@192.168.17.246"
TARGET_PATH="/home"
RUN_PROJECT="bcvm"
DEPLOY_PROJECTS=()
LOCAL_RUN=0
EXTRA_ARGS=""

while [ $# -gt 0 ]; do
    case "$1" in
        -p|--project)
            RUN_PROJECT="$2"
            shift 2
            ;;
        -d|--deploy)
            DEPLOY_PROJECTS+=("$2")
            shift 2
            ;;
        -l|--local)
            LOCAL_RUN=1
            shift
            ;;
        *)
            EXTRA_ARGS="$EXTRA_ARGS $1"
            shift
            ;;
    esac
done

if [ ${#DEPLOY_PROJECTS[@]} -eq 0 ]; then
    DEPLOY_PROJECTS=("$RUN_PROJECT")
fi

echo "=== bcvm_deploy.sh v${BCVM_DEPLOY_VERSION} ==="

declare -A BINARIES

for PROJ in "${ALL_PROJECTS[@]}"; do
    PROJ_DIR="$SCRIPT_DIR/$PROJ"
    if [ ! -d "$PROJ_DIR" ]; then
        continue
    fi

    SOURCE="$PROJ_DIR/main.c"
    if [ ! -f "$SOURCE" ]; then
        continue
    fi

    VERSION=$(grep -oP '#define YAV_MAIN_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-')
    if [ -z "$VERSION" ]; then
        VERSION=$(grep -oP '#define ASN_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-')
    fi
    if [ -z "$VERSION" ]; then
        VERSION=$(grep -oP '#define PROGRAM_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-')
    fi
    if [ -z "$VERSION" ]; then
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
        continue
    fi

    BINARIES["$PROJ"]="$BINARY:$DEST_NAME"
done

if [ "$LOCAL_RUN" -eq 1 ]; then
    for PROJ in "${DEPLOY_PROJECTS[@]}"; do
        if [ "$PROJ" = "$RUN_PROJECT" ] && [ -n "${BINARIES[$PROJ]}" ]; then
            IFS=':' read -r BIN DEST <<< "${BINARIES[$PROJ]}"
            echo "=== Локальный запуск $DEST ==="
            "$BIN" $EXTRA_ARGS
        fi
    done
else
    echo "=== Заливка на $TARGET_HOST:$TARGET_PATH ==="
    for PROJ in "${DEPLOY_PROJECTS[@]}"; do
        if [ -n "${BINARIES[$PROJ]}" ]; then
            IFS=':' read -r BIN DEST <<< "${BINARIES[$PROJ]}"
            echo "  $DEST"
            scp "$BIN" "$TARGET_HOST:$TARGET_PATH/$DEST"
        fi
    done

    for PROJ in "${DEPLOY_PROJECTS[@]}"; do
        if [ "$PROJ" = "$RUN_PROJECT" ] && [ -n "${BINARIES[$PROJ]}" ]; then
            IFS=':' read -r BIN DEST <<< "${BINARIES[$PROJ]}"
            echo "=== Запуск $DEST на удалённом хосте ==="
            ssh -t "$TARGET_HOST" "chmod +x $TARGET_PATH/$DEST && $TARGET_PATH/$DEST $EXTRA_ARGS"
        fi
    done
fi

echo "=== Готово ==="