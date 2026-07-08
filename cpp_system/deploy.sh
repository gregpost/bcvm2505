#!/bin/bash
set -e

BCVM_DEPLOY_VERSION="1.7.32"

ALL_PROJECTS=(
    "bcvm"
    "bcvm2"
    "asn"
    "kasu_test"
    "kasu_client_test"
)

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
CROSS_COMPILE="/mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot/output/host/bin/arm-none-linux-gnueabihf-"
CC="${CROSS_COMPILE}gcc"
CFLAGS="-Wall -Wextra -O2 -static -fno-use-linker-plugin"
TARGET_HOST="root@192.168.17.246"
TARGET_PATH="/home"
RUN_PROJECTS=()
DEPLOY_ONLY=()
LOCAL_RUN=0
LOG_TO_CONSOLE=0
EXTRA_ARGS=""

while [ $# -gt 0 ]; do
    case "$1" in
        -run|--run)
            RUN_PROJECTS+=("$2")
            shift 2
            ;;
        -cp|--copy)
            DEPLOY_ONLY+=("$2")
            shift 2
            ;;
        -l|--local)
            LOCAL_RUN=1
            shift
            ;;
        -lc|--log-to-console)
            LOG_TO_CONSOLE=1
            shift
            ;;
        *)
            EXTRA_ARGS="$EXTRA_ARGS $1"
            shift
            ;;
    esac
done

if [ ${#RUN_PROJECTS[@]} -eq 0 ] && [ ${#DEPLOY_ONLY[@]} -eq 0 ]; then
    RUN_PROJECTS=("bcvm")
fi

clear
echo "=== bcvm_deploy.sh v${BCVM_DEPLOY_VERSION} ==="

declare -A BINARIES

for PROJ in "${ALL_PROJECTS[@]}"; do
    PROJ_DIR="$SCRIPT_DIR/$PROJ"
    if [ ! -d "$PROJ_DIR" ]; then
        continue
    fi

    SOURCE="$PROJ_DIR/main.c"
    EXTRA_SOURCES=""
    if [ "$PROJ" = "kasu_test" ]; then
        EXTRA_SOURCES="$PROJ_DIR/protocol.c $PROJ_DIR/network.c $PROJ_DIR/log.c $PROJ_DIR/cmd_tx.c"
    fi
    if [ "$PROJ" = "kasu_client_test" ]; then
        EXTRA_SOURCES="$PROJ_DIR/kasu_tx.c $PROJ_DIR/kasu_rx.c"
    fi
    if [ "$PROJ" = "bcvm2" ]; then
        EXTRA_SOURCES="$PROJ_DIR/kasu_protocol.c $PROJ_DIR/yls_packet.c"
        CFLAGS="$CFLAGS -Wno-unused-variable -Wno-unused-parameter -Wno-unused-function -Wno-implicit-function-declaration"
    fi
    if [ ! -f "$SOURCE" ]; then
        continue
    fi

    VERSION=$(grep -oP '#define YAV_MAIN_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-')
    if [ -z "$VERSION" ]; then
        VERSION=$(grep -oP '#define ASN_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-')
    fi
    if [ -z "$VERSION" ]; then
        VERSION=$(grep -oP '#define KASU_TEST_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-')
    fi
    if [ -z "$VERSION" ]; then
        VERSION=$(grep -oP '#define KASU_CLIENT_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-')
    fi
    if [ -z "$VERSION" ]; then
        VERSION=$(grep -oP '#define BCVM_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-')
    fi
    if [ -z "$VERSION" ]; then
        VERSION=$(grep -oP '#define BCVM2_VERSION "\K[^"]+' "$SOURCE" 2>/dev/null | tr '.' '-')
    fi
    if [ -z "$VERSION" ]; then
        echo "=== $PROJ: версия не найдена в $SOURCE, пропуск ==="
        continue
    fi

    DEST_NAME="${PROJ}-${VERSION}"
    BINARY="$PROJ_DIR/$DEST_NAME"

    NEED_BUILD=1
    if [ -f "$BINARY" ] && [ "$BINARY" -nt "$SOURCE" ]; then
        NEED_BUILD=0
    fi

    if [ "$NEED_BUILD" -eq 1 ]; then
        echo "=== Сборка $PROJ: $DEST_NAME ==="
        ERR_OUT=$($CC $CFLAGS -o "$BINARY" "$SOURCE" $EXTRA_SOURCES 2>&1) || {
            UNIQUE_FILES=$(echo "$ERR_OUT" | grep -oP '^/[^:]+\.\w+:\d+' | cut -d: -f1 | sort -u)
            if [ -z "$UNIQUE_FILES" ]; then
                UNIQUE_FILES=$(echo "$ERR_OUT" | grep -oP '^\./[^:]+\.\w+:\d+' | cut -d: -f1 | sort -u)
            fi
            echo -e "\033[31m=== Ошибка компиляции $PROJ ===\033[0m"
            if [ -n "$UNIQUE_FILES" ]; then
                echo "$UNIQUE_FILES" | while read -r f; do [ -n "$f" ] && echo -e "\033[31m  $f\033[0m"; done
            fi
            if [ "$LOG_TO_CONSOLE" -eq 1 ]; then
                echo -e "\n\033[33m=== Лог ошибки ===\033[0m"
                echo "$ERR_OUT" | head -n 50
                echo -e "\033[33m=== Конец лога ===\033[0m\n"
            fi
            
            echo -e "\033[31m=== Вывод скопирован в буфер обмена ===\033[0m"
            CLIPBOARD_MSG="Ошибка компиляции:
<<<ЛОГ>>> НАЧАЛО
$ERR_OUT
<<<ЛОГ>>> КОНЕЦ

Ознакомься с исходным кодом:"
            if [ -n "$UNIQUE_FILES" ]; then
                while IFS= read -r f; do
                    [ -z "$f" ] && continue
                    REL_PATH=$(echo "$f" | sed 's|.*/cpp_system/|cpp_system/|')
                    CLIPBOARD_MSG+="
<<<$REL_PATH>>> НАЧАЛО"
                    if [ -f "$f" ]; then
                        CLIPBOARD_MSG+="
$(cat "$f")"
                    fi
                    CLIPBOARD_MSG+="
<<<$REL_PATH>>> КОНЕЦ"
                done <<< "$UNIQUE_FILES"
            fi
            echo "$CLIPBOARD_MSG" | iconv -f UTF-8 -t UTF-16LE | clip.exe 2>/dev/null || echo "=== Ошибка: вывод не скопирован в буфер (clip.exe не найден) ==="
            exit 1
        }
        CFLAGS="-Wall -Wextra -O2 -static -fno-use-linker-plugin"
    else
        echo "=== $PROJ: бинарник свежее исходников, сборка пропущена ==="
    fi

    if [ ! -f "$BINARY" ]; then
        continue
    fi

    BINARIES["$PROJ"]="$BINARY:$DEST_NAME"
done

ALL_DEPLOY=("${RUN_PROJECTS[@]}" "${DEPLOY_ONLY[@]}")

if [ ${#ALL_DEPLOY[@]} -eq 0 ]; then
    echo "Не указано проектов для заливки или запуска"
    exit 1
fi

if [ "$LOCAL_RUN" -eq 1 ]; then
    LAST_IDX=$((${#RUN_PROJECTS[@]} - 1))
    for i in "${!RUN_PROJECTS[@]}"; do
        PROJ="${RUN_PROJECTS[$i]}"
        if [ -n "${BINARIES[$PROJ]}" ]; then
            IFS=':' read -r BIN DEST <<< "${BINARIES[$PROJ]}"
            if [ "$i" -eq "$LAST_IDX" ]; then
                echo "=== Локальный запуск $DEST (консоль) ==="
                "$BIN" $EXTRA_ARGS
            else
                echo "=== Локальный запуск $DEST (фон) ==="
                "$BIN" $EXTRA_ARGS &
            fi
        fi
    done
else
    echo "=== Заливка на $TARGET_HOST:$TARGET_PATH ==="
    for PROJ in "${ALL_DEPLOY[@]}"; do
        if [ -n "${BINARIES[$PROJ]}" ]; then
            IFS=':' read -r BIN DEST <<< "${BINARIES[$PROJ]}"
            echo "  $DEST"
            scp "$BIN" "$TARGET_HOST:$TARGET_PATH/$DEST"
        fi
    done

    if [ ${#RUN_PROJECTS[@]} -gt 0 ]; then
        LAST_IDX=$((${#RUN_PROJECTS[@]} - 1))
        for i in "${!RUN_PROJECTS[@]}"; do
            PROJ="${RUN_PROJECTS[$i]}"
            if [ -n "${BINARIES[$PROJ]}" ]; then
                IFS=':' read -r BIN DEST <<< "${BINARIES[$PROJ]}"
                if [ "$i" -eq "$LAST_IDX" ]; then
                    echo "=== Запуск $DEST на удалённом хосте ==="
                    ssh -t "$TARGET_HOST" "chmod +x $TARGET_PATH/$DEST && $TARGET_PATH/$DEST $EXTRA_ARGS"
                else
                    echo "=== Запуск $DEST в фоне ==="
                    ssh "$TARGET_HOST" "chmod +x $TARGET_PATH/$DEST && nohup $TARGET_PATH/$DEST $EXTRA_ARGS > /dev/null 2>&1 &"
                fi
            fi
        done
    fi
fi

echo "=== Готово ==="