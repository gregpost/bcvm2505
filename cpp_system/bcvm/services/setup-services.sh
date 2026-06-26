IFACE="eth0"
IP_ADDR="192.168.17.246/24"
GATEWAY_IP="192.168.17.230"
BIN_PATH="/home/yav_client"
BIN_ARGS="-cc /home/commands.ini -st log2.txt"

# Скрипт для настройки сети и запуска приложения
cat > /root/prepare-and-run.sh << "EOF"
#!/bin/sh
IFACE="eth0"
IP_ADDR="192.168.17.246/24"

# Логируем в консоль (через echo, systemd перенаправит в journal)
echo "$(date): Запуск prepare-and-run.sh"

# 1. Генерация и установка MAC-адреса
MAC_FILE="/var/lib/generated_mac"
[ -f "$MAC_FILE" ] || {
    ID=$(cat /sys/class/block/mmcblk0/device/cid 2>/dev/null || cat /etc/machine-id 2>/dev/null || cat /proc/sys/kernel/random/boot_id)
    echo -n "$ID" | sha256sum | sed 's/^\(..\)\(..\)\(..\)\(..\)\(..\)\(..\).*$/\1:\2:\3:\4:\5:\6/' > "$MAC_FILE"
}

MAC=$(cat "$MAC_FILE")
echo "$(date): Устанавливаю MAC: $MAC"
ip link set "$IFACE" down 2>/dev/null
ip link set "$IFACE" address "$MAC"
ip link set "$IFACE" up

# 2. Установка статического IP
sleep 2
echo "$(date): Устанавливаю IP: $IP_ADDR"
ip addr flush dev "$IFACE" 2>/dev/null
ip addr add "$IP_ADDR" dev "$IFACE"
ip link set "$IFACE" up

# Проверка установки IP
sleep 1
CURRENT_IP=$(ip addr show dev "$IFACE" | grep -o 'inet [0-9.]*' | cut -d' ' -f2)
if [ "$CURRENT_IP" != "192.168.17.246" ]; then
    echo "$(date): IP не установился, пробую снова..."
    ip addr flush dev "$IFACE" 2>/dev/null
    ip addr add "$IP_ADDR" dev "$IFACE"
fi

# Держим скрипт активным
while true; do sleep 3600; done
EOF

chmod +x /root/prepare-and-run.sh

# Создаём сервис ensure-ip
cat > /etc/systemd/system/ensure-ip.service << "EOF"
[Unit]
Description=Ensure static IP and MAC are set
After=network.target

[Service]
Type=simple
ExecStart=/root/prepare-and-run.sh
Restart=always
RestartSec=5
StandardOutput=journal
StandardError=journal

[Install]
WantedBy=multi-user.target
EOF

systemctl daemon-reload

# Отключаем DHCP
systemctl stop udhcpc@eth0 2>/dev/null
systemctl disable udhcpc@eth0 2>/dev/null
systemctl mask udhcpc@eth0 2>/dev/null

# Отключаем NetworkManager если есть
systemctl stop NetworkManager 2>/dev/null
systemctl disable NetworkManager 2>/dev/null
systemctl mask NetworkManager 2>/dev/null

# Принудительно устанавливаем IP сейчас
ip addr flush dev eth0 2>/dev/null
ip addr add 192.168.17.246/24 dev eth0
ip link set eth0 up

# Включаем и запускаем сервис
systemctl enable ensure-ip.service
systemctl restart ensure-ip.service

echo "========================================="
echo "Сервис ensure-ip успешно установлен и запущен"
echo "========================================="

# Проверка статуса
sleep 2
systemctl status ensure-ip.service --no-pager
echo "========================================="
echo "Последние строки лога (journal):"
journalctl -u ensure-ip.service -n 10 --no-pager