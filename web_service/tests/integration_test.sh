#!/usr/bin/env bash
# integration_test.sh - Kiem thu tich hop web_service voi broker Mosquitto that
# Dung: web_service/tests/integration_test.sh   (sau khi make + build fake_publisher)
# Bien moi truong tuy chon: MOSQUITTO, MOSQ_PUB, MOSQ_SUB (duong dan binary), LWT=0 de bo test Last Will
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BIN="$ROOT/build/bin"
MOSQUITTO="${MOSQUITTO:-mosquitto}"
MOSQ_PUB="${MOSQ_PUB:-mosquitto_pub}"
MOSQ_SUB="${MOSQ_SUB:-mosquitto_sub}"
BPORT=18830
HPORT=18080
URL="http://127.0.0.1:$HPORT"
WORK="$(mktemp -d)"
PASS=0; FAIL=0

cleanup() { kill "${WEB_PID:-}" "${BRK_PID:-}" 2>/dev/null; wait 2>/dev/null; rm -rf "$WORK"; }
trap cleanup EXIT

check() {   # check "<ten>" <dieu kien da tinh: 0 = dat> "<quan sat>"
    if [[ "$2" -eq 0 ]]; then PASS=$((PASS+1)); printf '  PASS  %-46s %s\n' "$1" "$3"
    else FAIL=$((FAIL+1)); printf '  FAIL  %-46s %s\n' "$1" "$3"; fi
}
jget() { python3 -c "import json,sys;d=json.load(sys.stdin);print(eval(sys.argv[1]))" "$1"; }

echo "== Kiem thu tich hop web_service =="
printf 'listener %s 127.0.0.1\nallow_anonymous true\npersistence false\n' $BPORT > "$WORK/b.conf"
"$MOSQUITTO" -c "$WORK/b.conf" >"$WORK/broker.log" 2>&1 & BRK_PID=$!
sleep 0.5

# Du lieu lich su 7 ngay (gia lap) trong bang ma sensor_service se ghi
python3 - "$WORK/airguard.db" <<'EOF'
import sqlite3, datetime, math, sys
db = sqlite3.connect(sys.argv[1])
db.execute("CREATE TABLE sensor_minute(ts TEXT PRIMARY KEY, pm1 REAL, pm25 REAL, pm10 REAL, co2 REAL, temp REAL, rh REAL)")
now = datetime.datetime.now().replace(second=0, microsecond=0)
rows = []
for i in range(7 * 1440, 0, -1):
    t = now - datetime.timedelta(minutes=i); h = t.hour + t.minute / 60
    pm = 10 + 6 * math.sin(h / 24 * 2 * math.pi)
    rows.append((t.strftime('%Y-%m-%dT%H:%M:00+07:00'), pm * .7, pm, pm * 1.6, 650 + 200 * math.sin(h / 24 * 2 * math.pi), 27, 60))
db.executemany("INSERT INTO sensor_minute VALUES(?,?,?,?,?,?,?)", rows); db.commit()
EOF

"$BIN/aq-web" -l "$URL" -b 127.0.0.1 -p $BPORT -d "$WORK/airguard.db" -r "$ROOT/web_service/static" >"$WORK/web.log" 2>&1 & WEB_PID=$!
sleep 1.5

H=$(curl -s "$URL/api/health")
check "T01 web_service ket noi broker" "$([[ $(echo "$H" | jget 'd["broker"]') == True ]]; echo $?)" "broker=$(echo "$H" | jget 'd["broker"]')"

"$BIN/fake_publisher" -p $BPORT -s nau_an -n 10 -t 150 >"$WORK/fake.log" 2>&1
L=$(curl -s "$URL/api/latest")
NT=$(echo "$L" | jget 'len(d["topics"])')
check "T02 /api/latest du topic tu fake_publisher" "$([[ $NT -ge 6 ]]; echo $?)" "$NT topic trong cache"

C=$(curl -s -o "$WORK/idx.html" -w '%{http_code}' "$URL/")
check "T03 phuc vu giao dien tinh /" "$([[ $C == 200 ]] && grep -q AirGuard "$WORK/idx.html"; echo $?)" "HTTP $C"

D0=$(curl -s "$URL/api/health" | jget 'd["mqtt_dropped"]')
"$MOSQ_PUB" -p $BPORT -t aq/forecast -m 'not json'
"$MOSQ_PUB" -p $BPORT -t aq/forecast -m '[1,2]'
sleep 0.3
D1=$(curl -s "$URL/api/health" | jget 'd["mqtt_dropped"]')
check "T04 bo goi sai hop dong JSON" "$([[ $((D1-D0)) -eq 2 ]]; echo $?)" "mqtt_dropped +$((D1-D0))"

N24=$(curl -s "$URL/api/history?metric=pm25&hours=24" | jget 'len(d["points"])')
check "T05 lich su 24 h theo phut" "$([[ $N24 -ge 1430 && $N24 -le 1441 ]]; echo $?)" "$N24 diem"
N7=$(curl -s "$URL/api/history?metric=co2&hours=168" | jget 'len(d["points"])')
check "T06 lich su 7 ngay gop 10 phut" "$([[ $N7 -ge 1000 && $N7 -le 1010 ]]; echo $?)" "$N7 diem"

C=$(curl -s -o /dev/null -w '%{http_code}' "$URL/api/history?metric=pm25%3BDROP%20TABLE%20x&hours=24")
check "T07 chan chen SQL qua metric" "$([[ $C == 400 ]]; echo $?)" "HTTP $C"
C=$(curl -s -o /dev/null -w '%{http_code}' "$URL/api/history?metric=pm25&hours=99999999999")
check "T08 chan hours ngoai 1..168 / tran so" "$([[ $C == 400 ]]; echo $?)" "HTTP $C"

E=$(curl -s "$URL/api/anomalies" | jget 'd["events"][0]["cause"]')
check "T09 aq/anomaly duoc luu SQLite" "$([[ $E == nau_an ]]; echo $?)" "cause=$E"
ID=$(curl -s "$URL/api/anomalies" | jget 'd["events"][0]["id"]')
C=$(curl -s -o /dev/null -w '%{http_code}' -X POST -d "{\"id\":$ID,\"correct\":true}" "$URL/api/anomalies/feedback")
F=$(curl -s "$URL/api/anomalies" | jget 'd["events"][0]["feedback"]')
check "T10 gan nhan dung/sai cho su kien" "$([[ $C == 200 && $F == True ]]; echo $?)" "HTTP $C, feedback=$F"

C=$(curl -s -o /dev/null -w '%{http_code}' -X POST -d '{"profile":"hacker"}' "$URL/api/profile")
check "T11 tu choi profile la" "$([[ $C == 400 ]]; echo $?)" "HTTP $C"
C=$(curl -s -o /dev/null -w '%{http_code}' -X POST -d '{"profile":"tre_em"}' "$URL/api/profile")
R=$(timeout 3 "$MOSQ_SUB" -p $BPORT -t aq/config/profile -C 1)
check "T12 doi profile -> aq/config/profile retain" "$([[ $C == 200 && $R == *'"profile":"tre_em"'* ]]; echo $?)" "HTTP $C, broker giu: $R"

timeout 4 "$MOSQ_SUB" -p $BPORT -t aq/ota/cmd -C 1 >"$WORK/ota.out" & SP=$!
sleep 0.4
C=$(curl -s -o /dev/null -w '%{http_code}' -X POST -H 'Content-Length: 0' "$URL/api/ota/check")
wait $SP
check "T13 nut kiem tra cap nhat -> aq/ota/cmd" "$([[ $C == 202 ]] && grep -q '"cmd":"check"' "$WORK/ota.out"; echo $?)" "HTTP $C, $(cat "$WORK/ota.out")"
R=$(timeout 1 "$MOSQ_SUB" -p $BPORT -t aq/ota/cmd -C 1)
check "T14 aq/ota/cmd khong bi retain" "$([[ -z $R ]]; echo $?)" "client moi nhan: '${R}'"

# WebSocket: gui snapshot ngay khi mo + day realtime
python3 - "$HPORT" "$BPORT" "$MOSQ_PUB" >"$WORK/ws.out" 2>&1 <<'EOF'
import base64, json, os, socket, subprocess, sys, time
hp, bp, pub = int(sys.argv[1]), sys.argv[2], sys.argv[3]
s = socket.create_connection(("127.0.0.1", hp), timeout=3)
key = base64.b64encode(os.urandom(16)).decode()
s.sendall(f"GET /ws HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
buf = b""
while b"\r\n\r\n" not in buf: buf += s.recv(4096)
buf = buf.split(b"\r\n\r\n", 1)[1]
def frames(deadline):
    global buf
    out = []
    s.settimeout(0.2)
    while time.time() < deadline:
        try: buf += s.recv(65536)
        except socket.timeout: pass
        while len(buf) >= 2:
            n = buf[1] & 127; off = 2
            if n == 126: n = int.from_bytes(buf[2:4], "big"); off = 4
            elif n == 127: n = int.from_bytes(buf[2:10], "big"); off = 10
            if len(buf) < off + n: break
            out.append(json.loads(buf[off:off + n])); buf = buf[off + n:]
    return out
snap = frames(time.time() + 1.0)
t0 = time.time()
subprocess.run([pub, "-p", bp, "-t", "aq/sensor/raw", "-m", '{"ts":"x","pm25":77.7}'])
live = frames(time.time() + 1.0)
hit = [m for m in live if m["topic"] == "aq/sensor/raw" and m["data"].get("pm25") == 77.7]
print(len(snap), len(hit))
EOF
read -r SNAP LIVE < "$WORK/ws.out"
check "T15 WebSocket gui snapshot khi mo" "$([[ ${SNAP:-0} -ge 6 ]]; echo $?)" "${SNAP:-0} ban tin"
check "T16 WebSocket day realtime tin MQTT moi" "$([[ ${LIVE:-0} -eq 1 ]]; echo $?)" "nhan ${LIVE:-0} ban tin pm25=77.7"

if [[ "${LWT:-1}" == 1 ]]; then
    timeout 60 "$MOSQ_SUB" -p $BPORT -t aq/sys/web_service -v >"$WORK/lwt.out" & SP=$!
    sleep 0.5
    T0=$(date +%s); kill -9 $WEB_PID; WEB_PID=
    while ! grep -q offline "$WORK/lwt.out" && [[ $(( $(date +%s) - T0 )) -lt 58 ]]; do sleep 1; done
    DT=$(( $(date +%s) - T0 )); kill $SP 2>/dev/null
    check "T17 kill -9 -> Last Will 'offline'" "$(grep -q 'aq/sys/web_service offline' "$WORK/lwt.out"; echo $?)" "sau ${DT} s"
fi

echo "---- $PASS dat, $FAIL that bai ----"
[[ $FAIL -eq 0 ]]
