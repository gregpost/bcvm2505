#!/bin/sh
# deploy.sh — Сборка и заливка UDP утилиты на ARM сервер
set -e                               # Прервать выполнение при любой ошибке | a1b2c3d4

make clean                           # Очистка предыдущей сборки | e5f6g7h8
make                                 # Сборка под ARM | i9j0k1l2

scp udp_tool root@192.168.17.246:/tmp/udp_tool  # Копирование бинарника на сервер | m3n4o5p6

echo "Deploy completed successfully" # Сообщение об успешном завершении | q7r8s9t0