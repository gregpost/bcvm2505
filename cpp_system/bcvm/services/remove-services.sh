systemctl stop ensure-ip.service 2>/dev/null
systemctl disable ensure-ip.service 2>/dev/null

rm -f /etc/systemd/system/ensure-ip.service
rm -f /root/prepare-and-run.sh
rm -f /var/lib/generated_mac

systemctl daemon-reload
systemctl reset-failed 2>/dev/null

# Остановка всех утилит
killall timecode_udp_receiver 2>/dev/null
killall timecode_tftp_receiver 2>/dev/null
killall timecode_processor 2>/dev/null
killall yals_reader 2>/dev/null

ip addr flush dev eth0 2>/dev/null

echo "All services and files removed"