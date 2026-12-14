/*
 * web_validate.h - Kiem tra du lieu dau vao cua web_service (MISRA C:2012)
 * Ham thuan logic, khong phu thuoc mang/CSDL
 * -> kiem thu don vi duoc tren laptop (tests/test_web_validate.c).
 */
#ifndef WEB_VALIDATE_H
#define WEB_VALIDATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AQV_TOPIC_MAX     64U   /* do dai toi da cua ten topic, tinh ca '\0' */
#define AQV_HOURS_MIN     1U
#define AQV_HOURS_MAX     168U  /* 7 ngay */
#define AQV_LIMIT_MAX     500U

/* Doi chuoi thap phan sang so; chi chap nhan chu so, gia tri trong [min,max].
 * Thay cho atoi (Rule 21.7). Tra ve false neu sai -> *out khong doi. */
bool aqv_parse_u32(const char *s, uint32_t min, uint32_t max, uint32_t *out);

/* Ten cot hop le trong danh sach trang (pm1, pm25, pm10, co2, temp, rh).
 * Tra ve con tro toi hang chuoi trong bang trang, hoac NULL. */
const char *aqv_metric(const char *name);

/* Profile hop le (binh_thuong, tre_em, nguoi_cao_tuoi, hen_suyen, phong_hoc). */
const char *aqv_profile(const char *name);
uint32_t    aqv_profile_count(void);
const char *aqv_profile_at(uint32_t idx);

/* Topic nhan tu broker: bat dau "aq/", ngan hon AQV_TOPIC_MAX,
 * khong chua '+' '#' '"' '\\' hay ky tu dieu khien (an toan khi ghep vao JSON). */
bool aqv_topic_ok(const char *topic);

/* Payload "online"/"offline" cua aq/sys/+ -> true neu la "online". */
bool aqv_is_online(const char *payload, size_t len);

#endif /* WEB_VALIDATE_H */
