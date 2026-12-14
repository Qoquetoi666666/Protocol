# web_service – Dashboard giám sát AirGuard (Người 4 – Lê Xuân Huấn)

Web server nhúng viết bằng C: nghe toàn bộ `aq/#` trên Mosquitto, đẩy realtime qua WebSocket,
cung cấp REST API đọc lịch sử SQLite, đổi profile và gửi lệnh kiểm tra cập nhật model.

- HTTP/WebSocket: [mongoose](https://github.com/cesanta/mongoose) 7.16 (chép sẵn trong `src/`, giấy phép GPLv2)
- MQTT: libmosquitto · JSON: cJSON 1.7.18 (`common/src/`, MIT) · CSDL: sqlite3
- Giao diện: `static/index.html`, `static/app.js`, Chart.js 4.4.6 chép sẵn trong `static/vendor/` (MIT) – không cần Internet

Hợp đồng topic và payload: [`docs/nguoi4/mqtt_contract.md`](../docs/nguoi4/mqtt_contract.md).

## Build và chạy

```bash
sudo apt install libmosquitto-dev libsqlite3-dev mosquitto mosquitto-clients
make -C web_service                 # -> build/bin/aq-web
./build/bin/aq-web -l http://0.0.0.0:8080 -b localhost -p 1883 \
                   -d data/airguard.db -r web_service/static
```

Mở `http://<ip-của-pi>:8080` trên điện thoại cùng Wi-Fi. Mở thẳng một trang: `#tong-quan`, `#bieu-do`, `#bat-thuong`, `#cai-dat`.

Test không cần phần cứng:

```bash
gcc -O2 -Icommon/include -o build/bin/fake_publisher tools/fake_publisher.c -lmosquitto -lm
./build/bin/fake_publisher -s nau_an        # hoặc binh_thuong, dong_nguoi
```

## REST API

| Lệnh | Đường dẫn | Chức năng |
|---|---|---|
| GET | `/api/latest` | Bản tin mới nhất của mọi topic + trạng thái broker |
| GET | `/api/history?metric=pm25&hours=24` | Lịch sử (metric ∈ pm1, pm25, pm10, co2, temp, rh; hours 1..168; > 24 h gộp 10 phút) |
| GET | `/api/anomalies?limit=50` | Sự kiện bất thường đã lưu |
| POST | `/api/anomalies/feedback` | `{"id":3,"correct":true}` |
| GET/POST | `/api/profile` | `{"profile":"tre_em"}` → publish `aq/config/profile` (retain) |
| POST | `/api/ota/check` | publish `aq/ota/cmd` `{"cmd":"check"}` |
| GET | `/api/health` | uptime, số client WS, số tin MQTT nhận / bị bỏ |
| WS | `/ws` | `{"topic":"aq/...","data":{...}}` – gửi ảnh chụp cache ngay khi mở |

## Thiết kế

Một luồng duy nhất: `mg_mgr_poll(&mgr, 50)` rồi `mosquitto_loop(mosq, 0, 1)` trong cùng vòng `while`,
nên callback MQTT và handler HTTP dùng chung cache/SQLite mà không cần mutex. Mất broker thì tự kết nối lại
(backoff 1 → 30 s). Gói tin không phải JSON object bị bỏ và đếm trong `/api/health`.
Last Will `aq/sys/web_service = offline` (retain) báo cho các dịch vụ khác khi web chết.

## Đã chạy thử (laptop Ubuntu, Mosquitto 2.0.22, dữ liệu giả lập – 14/12/2026)

- Build `-Wall -Wextra` không cảnh báo.
- `fake_publisher` → `/api/latest` đủ topic; gói `not json` bị bỏ (`mqtt_dropped = 1`).
- `/api/history` 24 h trả 1439 điểm, 7 ngày trả 1009 điểm gộp; metric lạ / profile lạ → 400.
- `POST /api/profile` → `mosquitto_sub` nhận bản tin retain; `POST /api/ota/check` → `aq/ota/cmd`.
- `kill -9` tiến trình → broker phát `aq/sys/web_service offline`.

**Chưa làm:** chạy trên Pi 5 thật; nối với sensor_service / display_service / ota_agent thật;
khớp tên bảng phút với Người 2.
