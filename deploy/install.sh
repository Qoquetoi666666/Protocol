#!/usr/bin/env bash
# install.sh - Cai dat AirGuard (aq-monitor) len Raspberry Pi 5 - Nguoi 4
# Dung: sudo ./deploy/install.sh   (chay tu thu muc goc repo)
set -euo pipefail

PREFIX=/opt/aq-monitor
SERVICES="aq-sensor aq-display aq-ai aq-web aq-ota"
REPO="$(cd "$(dirname "$0")/.." && pwd)"

[[ $EUID -eq 0 ]] || { echo "Can chay bang sudo"; exit 1; }

echo "==> 1. Cai goi he thong"
apt-get update
apt-get install -y build-essential mosquitto mosquitto-clients \
    libmosquitto-dev libsqlite3-dev libgpiod-dev libcurl4-openssl-dev libssl-dev

echo "==> 2. Tao user he thong 'aq' (khong dang nhap)"
id aq >/dev/null 2>&1 || useradd --system --no-create-home --shell /usr/sbin/nologin aq
for g in dialout i2c spi gpio; do getent group $g >/dev/null && usermod -aG $g aq; done

echo "==> 3. Build"
make -C "$REPO"

echo "==> 4. Chep file vao $PREFIX"
mkdir -p "$PREFIX"/{build/bin,data,models}
cp -r "$REPO"/build/bin/. "$PREFIX"/build/bin/
mkdir -p "$PREFIX"/web_service
cp -r "$REPO"/web_service/static "$PREFIX"/web_service/
chown -R aq:aq "$PREFIX"/data "$PREFIX"/models

echo "==> 5. Cau hinh Mosquitto (loopback 1883, LAN 1884 co mat khau)"
install -m 644 "$REPO"/deploy/mosquitto.conf /etc/mosquitto/conf.d/airguard.conf
if [[ ! -f /etc/mosquitto/airguard.passwd ]]; then
    echo "   Dat mat khau cho user 'nhom5' (cong LAN 1884):"
    mosquitto_passwd -c /etc/mosquitto/airguard.passwd nhom5
    chown mosquitto:mosquitto /etc/mosquitto/airguard.passwd
    chmod 600 /etc/mosquitto/airguard.passwd
fi
systemctl enable --now mosquitto
systemctl restart mosquitto

echo "==> 6. Cai va bat cac dich vu systemd"
for s in $SERVICES; do
    install -m 644 "$REPO"/deploy/$s.service /etc/systemd/system/$s.service
done
systemctl daemon-reload
for s in $SERVICES; do
    if [[ -x "$PREFIX/build/bin/$s" ]]; then
        systemctl enable --now $s && echo "   $s: bat"
    else
        echo "   $s: chua co binary, bo qua"
    fi
done

IP=$(hostname -I | awk '{print $1}')
echo "==> Xong. Dashboard: http://$IP:8080  |  Log: journalctl -u aq-web -f"
