# Protocol – Giao thức truyền tin và giám sát cho AirGuard-E9

Phần **thiết kế giao thức truyền tin và giao diện giám sát** của đồ án *AirGuard-E9: sản phẩm quản trị chất lượng
không khí chủ động và cảnh báo sớm ô nhiễm bụi mịn* (Raspberry Pi 5), học phần Thiết kế nhúng và giao tiếp nhúng – HUST.

Tác giả: Lê Xuân Huấn. Mã nguồn này cũng có trong repo chung của nhóm:
[zhong1212/aq_monitor](https://github.com/zhong1212/aq_monitor) (nhánh `nguoi4/truyen-tin-giam-sat`).

## Nội dung

- **Kết nối mạng:** Mosquitto chỉ mở `127.0.0.1:1883` cho các dịch vụ trên Pi; cổng `1884` cho LAN có mật khẩu;
  dashboard HTTP/WebSocket ở cổng `8080`. Dữ liệu đo không rời mạng LAN.
- **Giao thức MQTT:** 9 topic, QoS 0/1, retain, payload JSON, Last Will `aq/sys/<dịch vụ>`.
  Hợp đồng dữ liệu: [`docs/mqtt_contract.md`](docs/mqtt_contract.md), header C dùng chung
  [`common/include/aq_topics.h`](common/include/aq_topics.h).
- **Cảnh báo thời gian thực:** `web_service` (C: mongoose + libmosquitto + cJSON + SQLite) nghe `aq/#` và đẩy
  ngay sang trình duyệt qua WebSocket.
- **Giao thức dự phòng:** mất WebSocket thì dashboard tự nối lại (1 → 15 s) và trong lúc chờ hỏi
  `GET /api/latest` mỗi 3 s; web mất broker thì thử lại 1 → 30 s; dịch vụ chết thì broker phát Last Will `offline`.
- **Giao diện giám sát:** Tổng quan, Biểu đồ (24 h / 7 ngày + dự báo), Lịch sử bất thường (gắn nhãn đúng/sai), Cài đặt.
- **MISRA C:2012:** toàn bộ mã C của `web_service`, kiểm tra bằng cppcheck + addon misra
  ([`docs/MISRA_C.md`](docs/MISRA_C.md)).

## Cấu trúc

```text
common/include/aq_topics.h   hợp đồng topic, QoS, retain
web_service/                 server C: src/, include/, static/ (dashboard), tests/
tools/                       demo.sh, fake_publisher.c, seed_history.py, misra_check.sh
deploy/                      mosquitto.conf, các file systemd, install.sh
docs/                        hợp đồng MQTT, MISRA, slide (PPTX + PDF), video demo
```

## Build, kiểm thử, demo

```bash
sudo apt install build-essential mosquitto mosquitto-clients libmosquitto-dev libsqlite3-dev cppcheck qrencode
make -C web_service                       # build/bin/aq-web
make -C web_service test                  # unit test (ASan + UBSan)
make -C web_service misra                 # kiểm tra MISRA C:2012
web_service/tests/integration_test.sh     # tích hợp với Mosquitto thật

gcc -O2 -Icommon/include -o build/bin/fake_publisher tools/fake_publisher.c -lmosquitto -lm
python3 tools/seed_history.py data/airguard.db   # lịch sử GIẢ LẬP cho tab Biểu đồ
tools/demo.sh nau_an                      # demo + mã QR dashboard (người xem cùng Wi-Fi)
```

## Kết quả đã chạy (laptop Ubuntu, Mosquitto 2.0.22, dữ liệu cảm biến giả lập – 14/12/2026)

| Hạng mục | Kết quả |
|---|---|
| Build `-Wall -Wextra -Wconversion -Wshadow -Wpedantic -Werror` | Không cảnh báo |
| `make misra` | 0 vi phạm ngoài ngoại lệ DEV-01…DEV-06 |
| `make test` (ASan + UBSan) | 21/21 hàm, 73/73 phép kiểm tra đạt |
| `tests/integration_test.sh` | 17/17 tình huống đạt |
| `tests/latency_ws.py` (`aq/state` → WebSocket, 30 lần) | 30/30; trung vị 50,6 ms, p95 51,1 ms |

Slide: [`docs/slides/`](docs/slides/) · Video demo: [`docs/demo/demo_dashboard.mp4`](docs/demo/demo_dashboard.mp4)

## Thư viện bên thứ ba

| Thư viện | Vị trí | Giấy phép |
|---|---|---|
| mongoose 7.16 | `web_service/src/mongoose.*` | GPLv2 |
| cJSON 1.7.18 | `common/src/cJSON.*` | MIT |
| Chart.js 4.4.6 | `web_service/static/vendor/` | MIT |
