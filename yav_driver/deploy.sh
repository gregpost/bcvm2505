#!/bin/bash
TARGET="root@192.168.17.246"
VER=$(grep -oP 'KERNEL_MODULE_VERSION\s+"\K[^"]+' kernel_module.c)
MODULE_PATH="/home/yav/yav_${VER}.ko"
DEBUG_LOG=0  // по умолчанию логирование выключено

# Парсинг аргументов: --debug-log включает DEBUG_LOG=1
for arg in "$@"; do
    if [ "$arg" = "--debug-log" ]; then
        DEBUG_LOG=1
    fi
done

if [ "$DEBUG_LOG" -eq 1 ]; then
    echo "[deploy] Building with DEBUG_LOG enabled"
    make clean && make all DEBUG_LOG=1 && \
    scp yav.ko $TARGET:$MODULE_PATH && \
    ssh -t $TARGET "rmmod yav 2>/dev/null; insmod $MODULE_PATH; cat /proc/kmsg"
else
    echo "[deploy] Building without debug logging"
    make clean && make all && \
    scp yav.ko $TARGET:$MODULE_PATH && \
    ssh -t $TARGET "rmmod yav 2>/dev/null; insmod $MODULE_PATH; cat /proc/kmsg"
fi