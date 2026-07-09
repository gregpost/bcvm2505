#!/bin/sh
# deploy.sh — Сборка и заливка UDP утилиты на ARM сервер
set -e                               # Прервать выполнение при любой ошибке

make clean                           # Очистка предыдущей сборки
make                                 # Сборка под ARM

scp udp_tool root@192.168.17.246:/tmp/udp_tool  # Копирование бинарника на сервер

echo "Deploy completed successfully" # Сообщение об успешном завершении