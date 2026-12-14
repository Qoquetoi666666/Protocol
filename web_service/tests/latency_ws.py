#!/usr/bin/env python3
"""latency_ws.py - Do do tre canh bao: publish aq/state (QoS 1) -> nhan khung WebSocket tu aq-web.
Dung: python3 latency_ws.py <duong_dan_mosquitto_pub> <cong_broker> <cong_http>
Thoi gian tinh tu luc goi mosquitto_pub (gom ca thoi gian khoi dong tien trinh) toi khi nhan khung WS."""
import base64, json, os, socket, subprocess, sys, time, statistics
pub, bp, hp = sys.argv[1], sys.argv[2], int(sys.argv[3])
s = socket.create_connection(("127.0.0.1", hp), timeout=3)
key = base64.b64encode(os.urandom(16)).decode()
s.sendall(f"GET /ws HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n".encode())
buf = b""
while b"\r\n\r\n" not in buf: buf += s.recv(4096)
buf = buf.split(b"\r\n\r\n", 1)[1]
s.settimeout(0.05)
def frames(deadline):
    global buf; out = []
    while time.time() < deadline:
        try: buf += s.recv(65536)
        except socket.timeout: pass
        while len(buf) >= 2:
            n = buf[1] & 127; off = 2
            if n == 126: n = int.from_bytes(buf[2:4], "big"); off = 4
            elif n == 127: n = int.from_bytes(buf[2:10], "big"); off = 10
            if len(buf) < off + n: break
            out.append((time.time(), json.loads(buf[off:off + n]))); buf = buf[off + n:]
        if out and out[-1][1]["topic"] == "aq/state" and out[-1][1]["data"].get("seq") == cur: return out
    return out
frames(time.time() + 1.0)
lat = []
for cur in range(30):
    t0 = time.time()
    subprocess.run([pub, "-h", "127.0.0.1", "-p", bp, "-q", "1", "-r", "-t", "aq/state",
                    "-m", json.dumps({"ts": "x", "level": 5, "alert": "ALERT", "seq": cur})])
    got = [t for t, m in frames(time.time() + 2.0) if m["topic"] == "aq/state" and m["data"].get("seq") == cur]
    if got: lat.append((got[0] - t0) * 1000)
    time.sleep(0.2)
lat.sort()
print(f"n={len(lat)}/30 median={statistics.median(lat):.1f}ms p95={lat[int(0.95*len(lat))-1]:.1f}ms max={lat[-1]:.1f}ms")
