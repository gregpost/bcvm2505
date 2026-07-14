#!/bin/sh
# deploy.sh — деплой и запуск gpio_pulse на целевом хосте
# p8q9r0_deploy.sh

TARGET_HOST="192.168.17.246"                 # i1j2k3_deploy.sh — IP целевой платы
TARGET_BIN="gpio_pulse"                      # l4m5n6_deploy.sh — имя бинарника
TARGET_PATH="/tmp/${TARGET_BIN}"             # o7p8q9_deploy.sh — путь на целевой плате

set -e                                       # s1t2u3_deploy.sh — выход при ошибке
make clean                                   # v4w5x6_deploy.sh — очистка перед сборкой
make                                         # y7z8a9_deploy.sh — сборка gpio_pulse
scp ${TARGET_BIN} root@${TARGET_HOST}:${TARGET_PATH}  # b0c1d2_deploy.sh — копирование на цель
echo "deploy done, starting ${TARGET_BIN}..."          # e3f4g5_deploy.sh — подтверждение деплоя
exec ssh -t root@${TARGET_HOST} "${TARGET_PATH}"       # f6g7h8 — запуск ПП, exec заменяет скрипт SSH-сессией