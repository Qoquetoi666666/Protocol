#!/usr/bin/env python3
"""seed_history.py - Nap 7 ngay du lieu phut GIA LAP vao bang sensor_minute
de tab "Bieu do" co lich su khi demo (khi chua co sensor_service that).
Dung: python3 tools/seed_history.py [data/airguard.db]"""
import datetime, math, sqlite3, sys

path = sys.argv[1] if len(sys.argv) > 1 else "data/airguard.db"
db = sqlite3.connect(path)
db.execute("CREATE TABLE IF NOT EXISTS sensor_minute(ts TEXT PRIMARY KEY, pm1 REAL, pm25 REAL,"
           " pm10 REAL, co2 REAL, temp REAL, rh REAL)")
now = datetime.datetime.now().astimezone().replace(second=0, microsecond=0)
rows = []
for i in range(7 * 1440, 0, -1):
    t = now - datetime.timedelta(minutes=i)
    h = t.hour + t.minute / 60
    pm = 10 + 6 * math.sin(h / 24 * 2 * math.pi)
    rows.append((t.isoformat(), pm * .7, pm, pm * 1.6, 650 + 200 * math.sin(h / 24 * 2 * math.pi), 27, 60))
db.executemany("INSERT OR REPLACE INTO sensor_minute VALUES(?,?,?,?,?,?,?)", rows)
db.commit()
print(f"Da nap {len(rows)} diem vao {path} (sensor_minute, du lieu gia lap)")
