# Hợp đồng truyền tin MQTT – AirGuard (aq-monitor)

Người phụ trách: **Người 4 – Lê Xuân Huấn** (giao thức truyền tin & giao diện giám sát).
Nguồn gốc: *Sơ đồ khối máy đo chất lượng không khí tích hợp AI*, mục 4 và 7. Bản trong mã: `common/include/aq_topics.h`.

## 1. Broker

| Mục | Giá trị |
|---|---|
| Broker | Mosquitto 2.x trên Raspberry Pi 5 |
| Cổng nội bộ (các dịch vụ trên Pi) | `127.0.0.1:1883`, không mật khẩu |
| Cổng LAN (máy của nhóm để debug) | `0.0.0.0:1884`, bắt buộc mật khẩu (`/etc/mosquitto/airguard.passwd`) |
| Phạm vi | Chỉ trong mạng LAN (đã chốt: không Tailscale, không cloud) |
| Persistence | Bật, để giữ tin retain qua lần khởi động lại |

## 2. Bảng topic

| Topic | Bên gửi | Tần suất | QoS | Retain | Ghi chú |
|---|---|---|---|---|---|
| `aq/sensor/raw` | sensor_service | 5 s | 0 | không | mất một mẫu không sao |
| `aq/sensor/minute` | sensor_service | 60 s | 1 | không | đầu vào AI |
| `aq/state` | display_service | khi đổi | 1 | **có** | cấp độ chung, trạng thái cảnh báo |
| `aq/forecast` | ai_service | 60 s | 1 | không | |
| `aq/anomaly` | ai_service | khi có | 1 | không | web_service lưu vào SQLite |
| `aq/config/profile` | web_service | khi đổi | 1 | **có** | các dịch vụ khác chỉ đọc |
| `aq/ota/status` | ota_agent | khi đổi | 1 | **có** | |
| `aq/ota/cmd` ★ | web_service | khi bấm | 1 | **không** | lệnh "Kiểm tra cập nhật" |
| `aq/sys/<dịch_vụ>` ★ | mọi dịch vụ | khi đổi | 1 | **có** | `online` / `offline` (Last Will) |

★ = đề xuất bổ sung của Người 4, **cần cả nhóm xác nhận**. 7 topic còn lại giữ nguyên theo sơ đồ khối.

## 3. Payload

Quy ước chung: JSON UTF-8; thời gian ISO 8601 có múi giờ `+07:00`; đơn vị cố định (µg/m³, ppm, °C, %RH);
tên trường viết thường, không dấu. `cause` là khóa ổn định, `cause_vi` chỉ để hiển thị.

```json
// aq/sensor/raw, aq/sensor/minute
{"ts":"2026-12-14T13:15:00+07:00","pm1":8.2,"pm25":14.6,"pm10":21.0,
 "co2":912,"temp":27.4,"rh":63.1,"flags":{"pms_ok":true,"scd_ok":true}}

// aq/forecast
{"ts":"...","model":"forecast-v1.2.0","horizon_min":[30,60],
 "pm25":[18.9,24.3],"co2":[1040,1180],"p_exceed":{"pm25":0.41,"co2":0.72}}

// aq/anomaly
{"ts":"...","model":"anomaly-v1.0.3","score":0.87,"is_anomaly":true,
 "cause":"nau_an","cause_vi":"Nấu ăn / chiên rán","confidence":0.74,
 "evidence":["pm25 tăng 4x trong 6 phút","temp +1.8°C","rh +7%"]}

// aq/config/profile (retain) – profile ∈ binh_thuong | tre_em | nguoi_cao_tuoi | hen_suyen | phong_hoc
{"ts":"...","profile":"tre_em","source":"web_service"}

// aq/ota/cmd (KHÔNG retain)
{"ts":"...","cmd":"check"}
```

**Cần Người 1 xác nhận** – mẫu `aq/state` mà dashboard đang đọc (sơ đồ khối chưa ghi mẫu):

```json
{"ts":"...","level":3,"level_name":"Kém (nhóm nhạy cảm)","worst":"pm25","alert":"ALERT"}
```
`level` 1..6 theo bảng mục 5; `alert` ∈ `NORMAL | PENDING | ALERT | MUTED | COOLDOWN`.

**Cần Người 3 xác nhận** – mẫu `aq/ota/status`: dashboard hiển thị trường `version` (hoặc `model`) và `result`.

`aq/sys/<dịch_vụ>`: chuỗi trần `online` / `offline`, không phải JSON. Mỗi dịch vụ:

```c
mosquitto_will_set(mosq, "aq/sys/<ten>", 7, "offline", 1, true);   /* trước connect */
mosquitto_publish(mosq, NULL, "aq/sys/<ten>", 6, "online", 1, true); /* sau CONNACK  */
```

## 4. SQLite (`data/airguard.db`)

- `web_service` **đọc** bảng phút của sensor_service: mặc định tên `sensor_minute(ts, pm1, pm25, pm10, co2, temp, rh)`,
  `ts` dạng ISO như payload. Nếu `db_storage.c` của Người 2 dùng tên khác, build với
  `make EXTRA_CFLAGS=-DAQ_DB_TABLE_MINUTE=\"ten_bang\"` hoặc thống nhất lại tên. **Cần Người 2 xác nhận.**
- `web_service` **ghi** hai bảng riêng: `web_settings(key, value, updated)` và
  `anomaly_events(id, ts, model, score, cause, cause_vi, confidence, evidence, feedback)`.
  Cột `feedback` (1 đúng / 0 sai / NULL chưa gắn) là nhãn để Người 3 train lại.
