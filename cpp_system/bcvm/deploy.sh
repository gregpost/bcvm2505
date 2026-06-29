#!/bin/sh
# file: deploy.sh
# Сборка всех утилит и отправка на ARM-устройство

TARGET_IP="192.168.17.246"
TARGET_USER="root"
TARGET_DIR="/home"
PASSWORD="root"

echo "=== Сборка всех утилит ==="
make clean all
if [ $? -ne 0 ]; then
    echo "Ошибка сборки"
    exit 1
fi

echo "=== Отправка на $TARGET_IP ==="
for util in timecode_udp_receiver timecode_tftp_receiver timecode_processor yals_reader; do
    if [ -f "bin/$util" ]; then
        echo "Отправляю bin/$util..."
        sshpass -p "$PASSWORD" scp -o StrictHostKeyChecking=no "bin/$util" "$TARGET_USER@$TARGET_IP:$TARGET_DIR/"
    else
        echo "bin/$util не найден"
    fi
done

echo "=== Готово ==="