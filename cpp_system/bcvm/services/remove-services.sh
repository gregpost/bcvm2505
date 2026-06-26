systemctl stop tic.service stable-mac.service static-ip.service yav.service 2>/dev/null
systemctl disable tic.service stable-mac.service static-ip.service yav.service 2>/dev/null

rm -f /etc/systemd/system/tic.service
rm -f /etc/systemd/system/stable-mac.service
rm -f /etc/systemd/system/static-ip.service
rm -f /etc/systemd/system/yav.service
rm -f /root/prepare-and-run.sh
rm -f /root/set-mac.sh /root/set-ip.sh /root/run-app.sh
rm -f /var/lib/generated_mac

systemctl daemon-reload
systemctl reset-failed 2>/dev/null

ip addr flush dev eth0 2>/dev/null

echo "All services and files removed"