# web_service – Dashboard giám sát AirGuard

Web server nhúng viết bằng C: nghe toàn bộ `aq/#` trên Mosquitto, đẩy realtime qua WebSocket,
cung cấp REST API đọc lịch sử SQLite, đổi profile và gửi lệnh kiểm tra cập nhật model.

- HTTP/WebSocket: [mongoose](https://github.com/cesanta/mongoose) 7.16 (chép sẵn trong `src/`, giấy phép GPLv2)
- MQTT: libmosquitto · JSON: cJSON 1.7.18 (`common/src/`, MIT) · CSDL: sqlite3
- Giao diện: `static/index.html`, `static/app.js`, Chart.js 4.4.6 chép sẵn trong `static/vendor/` (MIT) – không cần Internet

Hợp đồng topic và payload: [`docs/mqtt_contract.md`](../docs/mqtt_contract.md).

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

## MISRA C:2012

Mã của `web_service` (5 file: `main.c`, `api_handlers.c`, `web_validate.c`, `aq_buf.c`, `aq_time.c`) tuân thủ MISRA C:2012,
kiểm tra bằng cppcheck 2.19 + misra addon. Quy ước và danh sách ngoại lệ DEV-01…DEV-06: [`docs/MISRA_C.md`](../docs/MISRA_C.md).

```bash
make -C web_service misra      # = tools/misra_check.sh
```

## Kiểm thử

```bash
make -C web_service test              # unit test, build với ASan + UBSan
web_service/tests/integration_test.sh # Mosquitto thật + aq-web + fake_publisher
python3 tools/seed_history.py data/airguard.db   # nạp 7 ngày lịch sử GIẢ LẬP cho tab Biểu đồ
tools/demo.sh nau_an                  # demo: broker + aq-web + fake_publisher, in mã QR dashboard
python3 web_service/tests/latency_ws.py <mosquitto_pub> <cổng_broker> <cổng_http>   # đo độ trễ cảnh báo
```

`demo.sh` in mã QR của địa chỉ dashboard (cần `sudo apt install qrencode`) và lưu `data/dashboard_qr.png`;
người xem phải ở cùng mạng Wi-Fi/LAN.

**Giao thức dự phòng:** khi WebSocket mất kết nối, dashboard tự nối lại (1 → 15 s) và trong lúc chờ hỏi
`GET /api/latest` mỗi 3 s (hiện “HTTP dự phòng”); nối lại được WebSocket thì dừng hỏi.

## Kết quả đã chạy (laptop Ubuntu, Mosquitto 2.0.22, dữ liệu giả lập – 14/12/2026)

| Hạng mục | Kết quả |
|---|---|
| Build `-Wall -Wextra -Wconversion -Wshadow -Wpedantic -Werror` | Không cảnh báo |
| `make misra` | 0 vi phạm ngoài DEV-01…DEV-06 |
| `make test` (ASan + UBSan) | 21/21 hàm kiểm thử đạt (73 phép kiểm tra) |
| `tests/integration_test.sh` | 17/17 tình huống đạt (T01–T17) |
| `tests/latency_ws.py` (30 lần `aq/state` → WebSocket) | 30/30 tới nơi; trung vị 50,6 ms, p95 51,1 ms |

Integration test phát hiện một lỗi thật (T07): tham số `metric` dài hơn bộ đệm bị bỏ qua và dùng giá trị mặc định (HTTP 200).
Đã sửa `query_var()` để trả 400. `kill -9` tiến trình → broker phát Last Will `offline` ngay (T17).
