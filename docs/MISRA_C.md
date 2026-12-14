# Quy ước MISRA C:2012 cho dự án aq-monitor

Toàn bộ mã C chạy trên thiết bị (các dịch vụ trong `*_service/`, `ota_agent/`, `common/`) viết theo
**MISRA C:2012** và được kiểm tra bằng cùng một công cụ, cùng một cấu hình.

## 1. Phạm vi

| Thuộc phạm vi | Ngoài phạm vi (ghi rõ lý do) |
|---|---|
| `common/include`, `common/src` (trừ `cJSON.*`) | Thư viện bên thứ ba: `cJSON`, `mongoose` – xem DEV-01 |
| `sensor_service/`, `display_service/`, `ai_service/`, `web_service/`, `ota_agent/` | `tests/` – mã kiểm thử chạy trên laptop |
| | `tools/` – công cụ giả lập/xuất dữ liệu chạy trên laptop |
| | `training/` – Python, chạy trên laptop |

## 2. Cách kiểm tra

```bash
sudo apt install cppcheck            # cppcheck 2.x có sẵn addon misra
tools/misra_check.sh                 # quét mọi dịch vụ
make -C web_service misra            # quét riêng một dịch vụ
```

Điều kiện merge: `tools/misra_check.sh` báo **0 vi phạm ngoài danh sách ngoại lệ**.
Muốn thêm ngoại lệ: thêm dòng vào `tools/misra_suppressions.txt` **và** mục DEV tương ứng ở bảng 4.

Kèm theo: build với `-Wall -Wextra -Wconversion -Wshadow -Wpedantic -Werror`; unit test chạy với
AddressSanitizer + UndefinedBehaviorSanitizer (`make -C web_service test`).

## 3. Quy tắc viết code thống nhất

| Quy tắc | Rule MISRA | Cách làm trong dự án |
|---|---|---|
| Kiểu có kích thước cố định | Dir 4.6 | `uint32_t`, `int32_t`, `size_t`; không dùng `int` trần cho dữ liệu |
| Không cấp phát động | 21.3 | Bộ đệm tĩnh kích thước cố định (`AQWEB_MAX_PAYLOAD`…) |
| Không dùng `<stdio.h>` | 21.6 | Ghép chuỗi bằng `aq_buf_*`; log bằng `write(STDERR_FILENO, …)` |
| Không dùng `atoi`/`atof` | 21.7 | `aqv_parse_u32()` kiểm tra từng chữ số, tràn số, khoảng giá trị |
| Một điểm thoát mỗi hàm | 15.5 | Biến `ok`/`rc` + một `return` cuối hàm |
| Luôn có ngoặc `{}` | 15.6 | Kể cả `if` một dòng |
| Có nhánh `else` cuối | 15.7 | `else if` luôn kết thúc bằng `else {}` (có chú thích) |
| Điều kiện phải là bool | 14.4 | `if (p != NULL)`, `if (n > 0U)`, không `if (p)` |
| Dùng giá trị trả về | 17.7 | Kiểm tra, hoặc ép `(void)` khi cố ý bỏ qua |
| Hằng không dấu có hậu tố `U` | 7.2 | `0U`, `3600U` |
| Ngoặc rõ thứ tự phép toán | 12.1 | `((a < b) && (c != 0U))` |
| Không đổi kiểu ngầm giữa nhóm kiểu | 10.x | Ép kiểu tường minh trên biến đơn, không trên biểu thức |

## 4. Sổ ngoại lệ (deviation)

| Mã | Rule | Phạm vi | Lý do | Biện pháp giảm rủi ro |
|---|---|---|---|---|
| DEV-01 | Toàn bộ | `cJSON.c/.h`, `mongoose.c/.h`, header `mosquitto.h`, `sqlite3.h` | Thư viện bên thứ ba, không sửa mã nguồn | Ghim phiên bản (cJSON 1.7.18, mongoose 7.16); chỉ gọi qua API công khai; kiểm tra mọi giá trị trả về |
| DEV-02 | 21.3 | Bên trong DEV-01 | cJSON, libmosquitto, sqlite3 tự cấp phát bộ nhớ | Mã của nhóm không gọi `malloc/free`; mọi đối tượng cJSON được `cJSON_Delete` trong cùng hàm; test chạy ASan |
| DEV-03 | 21.5 | `web_service/src/main.c` | Phải nhận `SIGTERM` từ systemd để dừng gọn (gửi "offline") | Handler chỉ gán cờ `volatile sig_atomic_t` |
| DEV-04 | 21.10 | `web_service/src/aq_time.c` | Timestamp ISO 8601 `+07:00` là một phần hợp đồng dữ liệu | `<time.h>` chỉ xuất hiện ở một file; dùng `localtime_r` (an toàn luồng), `CLOCK_MONOTONIC` cho đo khoảng |
| DEV-05 | 11.5 (Advisory) | Callback của mongoose/libmosquitto | API C của thư viện truyền dữ liệu qua `void *` | Ép kiểu ngay tại đầu callback, đúng một kiểu đã đăng ký |
| DEV-06 | 8.7, 2.5 (Advisory) | `web_validate.c`, `aq_buf.c`, `aq_time.c` và header | Tách module thuần logic để kiểm thử đơn vị; hàm/macro được dùng ở file khác và ở `tests/` | Mỗi module có header riêng, có unit test |

## 5. Kết quả hiện tại (`web_service`)

| Hạng mục | Kết quả |
|---|---|
| `tools/misra_check.sh` (cppcheck 2.19, 5 file) | 0 vi phạm ngoài DEV-01…DEV-06 |
| Build `-Wall -Wextra -Wconversion -Wshadow -Wpedantic -Werror` | Không cảnh báo |
| `make test` (ASan + UBSan) | 21/21 hàm kiểm thử đạt (73 phép kiểm tra) |
| `tests/integration_test.sh` (Mosquitto 2.0.22) | 17/17 tình huống đạt |
