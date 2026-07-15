#!/bin/bash
TARGET="root@192.168.17.246"
VER=$(grep -oP 'KERNEL_MODULE_VERSION\s+"\K[^"]+' kernel_module.c)
MODULE_PATH="/home/yav/yav_${VER}.ko"

make clean && make all && \
scp yav.ko $TARGET:$MODULE_PATH && \
ssh -t $TARGET "rmmod yav 2>/dev/null; insmod $MODULE_PATH; cat /proc/kmsg & exec sh"