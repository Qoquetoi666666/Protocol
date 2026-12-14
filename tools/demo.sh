#!/usr/bin/env bash
# demo.sh - Chay demo khoi truyen tin + giam sat tren mot may (laptop hoac Pi 5)
# Dung: tools/demo.sh [binh_thuong|nau_an|dong_nguoi]
# Mo trinh duyet: http://<ip-may>:8080  (dien thoai cung Wi-Fi)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SCEN="${1:-nau_an}"
BPORT="${BPORT:-1883}"
HPORT="${HPORT:-8080}"
MOSQUITTO="${MOSQUITTO:-mosquitto}"
PIDS=()
trap 'kill "${PIDS[@]}" 2>/dev/null; echo; echo "Da dung demo."' EXIT

mkdir -p "$ROOT/data"
if ! (echo > /dev/tcp/127.0.0.1/$BPORT) 2>/dev/null; then
    echo "==> Khoi dong broker Mosquitto tren cong $BPORT"
    printf 'listener %s 0.0.0.0\nallow_anonymous true\n' "$BPORT" > /tmp/aq-demo-broker.conf
    "$MOSQUITTO" -c /tmp/aq-demo-broker.conf & PIDS+=($!)
    sleep 0.5
fi
echo "==> web_service tren cong $HPORT"
"$ROOT/build/bin/aq-web" -l "http://0.0.0.0:$HPORT" -p "$BPORT" \
    -d "$ROOT/data/airguard.db" -r "$ROOT/web_service/static" & PIDS+=($!)
sleep 1
IP=$(hostname -I 2>/dev/null | awk '{print $1}')
echo "==> Dashboard: http://${IP:-127.0.0.1}:$HPORT   (Ctrl+C de dung)"
echo "==> Kich ban gia lap: $SCEN"
"$ROOT/build/bin/fake_publisher" -p "$BPORT" -s "$SCEN" -t 2000 > /dev/null & PIDS+=($!)
wait
