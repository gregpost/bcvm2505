#!/bin/bash
# deploy - build, copy kernel module, reload and ssh to target device

TARGET="root@192.168.17.246"
MODULE_PATH="/home/yav.ko"

make clean && make all && \
scp yav.ko $TARGET:$MODULE_PATH && \
ssh -t $TARGET "rmmod yav 2>/dev/null; insmod $MODULE_PATH; echo '--- /proc/kmsg ---'; cat /proc/kmsg"