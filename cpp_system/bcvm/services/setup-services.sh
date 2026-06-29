IFACE="eth0"
IP_ADDR="192.168.17.246/24"
GATEWAY_IP="192.168.17.230"

# Скрипт для настройки сети и запуска приложения
cat > /root/prepare-and-run.sh << "EOF"
#!/bin/sh
IFACE="eth0"
IP_ADDR="192.168.17.246/24"
BIN_DIR="/home"

echo "$(date): Запуск prepare-and-run.sh"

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

sleep 2
echo "$(date): Устанавливаю IP: $IP_ADDR"
ip addr flush dev "$IFACE" 2>/dev/null
ip addr add "$IP_ADDR" dev "$IFACE"
ip link set "$IFACE" up

sleep 1
CURRENT_IP=$(ip addr show dev "$IFACE" | grep -o 'inet [0-9.]*' | cut -d' ' -f2)
if [ "$CURRENT_IP" != "192.168.17.246" ]; then
    echo "$(date): IP не установился, пробую снова..."
    ip addr flush dev "$IFACE" 2>/dev/null
    ip addr add "$IP_ADDR" dev "$IFACE"
fi

# Фоновая задача: мониторинг линка и восстановление IP
(
    while true; do
        CARRIER=$(cat /sys/class/net/$IFACE/carrier 2>/dev/null)
        if [ "$CARRIER" = "1" ]; then
            CURRENT_IP=$(ip addr show dev "$IFACE" | grep -o 'inet [0-9.]*' | cut -d' ' -f2)
            if [ "$CURRENT_IP" != "192.168.17.246" ]; then
                echo "$(date): Линк поднялся, восстанавливаю IP"
                ip addr flush dev "$IFACE" 2>/dev/null
                ip addr add "$IP_ADDR" dev "$IFACE"
                ip link set "$IFACE" up
            fi
        fi
        sleep 2
    done
) &

# Запуск утилит с перезапуском при падении
for util in timecode_udp_receiver timecode_tftp_receiver timecode_processor yals_reader; do
    if [ -x "$BIN_DIR/$util" ]; then
        echo "$(date): Запускаю $util"
        $BIN_DIR/$util &
    else
        echo "$(date): $BIN_DIR/$util не найден или не исполняемый"
    fi
done

# Мониторинг и перезапуск упавших утилит
while true; do
    for util in timecode_udp_receiver timecode_tftp_receiver timecode_processor yals_reader; do
        if ! pidof "$util" > /dev/null; then
            echo "$(date): $util упал, перезапускаю"
            if [ -x "$BIN_DIR/$util" ]; then
                $BIN_DIR/$util &
            fi
        fi
    done
    sleep 5
done
EOF

chmod +x /root/prepare-and-run.sh

cat > /etc/systemd/system/ensure-ip.service << "EOF"
[Unit]
Description=Ensure static IP, MAC and yav utilities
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

systemctl stop udhcpc@eth0 2>/dev/null
systemctl disable udhcpc@eth0 2>/dev/null
systemctl mask udhcpc@eth0 2>/dev/null

systemctl stop NetworkManager 2>/dev/null
systemctl disable NetworkManager 2>/dev/null
systemctl mask NetworkManager 2>/dev/null

ip addr flush dev eth0 2>/dev/null
ip addr add 192.168.17.246/24 dev eth0
ip link set eth0 up

systemctl enable ensure-ip.service
systemctl restart ensure-ip.service

echo "========================================="
echo "Сервис ensure-ip успешно установлен и запущен"
echo "========================================="

sleep 2
systemctl status ensure-ip.service --no-pager
echo "========================================="
echo "Последние строки лога (journal):"
journalctl -u ensure-ip.service -n 10 --no-pager