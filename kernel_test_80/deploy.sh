#!/bin/sh
# build_deploy.sh — сборка, деплой и запуск user_sender на целевом хосте
# p8q9r0_build_deploy.sh

set -e                                       # s1t2u3_build_deploy.sh — выход при ошибке
make clean                                   # v4w5x6_build_deploy.sh — очистка перед сборкой
make                                         # y7z8a9_build_deploy.sh — сборка user_sender
scp user_sender root@192.168.17.246:/home/    # b0c1d2_build_deploy.sh — копирование на цель
echo "deploy done, starting user_sender..."  # e3f4g5_build_deploy.sh — подтверждение деплоя
exec ssh -t root@192.168.17.246 "/home/user_sender" # f6g7h8 — запуск ПП, exec заменяет скрипт SSH-сессией