/*
 * aq_time.h - Thoi gian cho web_service.
 * Day la noi DUY NHAT dung <time.h>:
 * MISRA C:2012 Rule 21.10 - deviation DEV-04 (xem docs/MISRA_C.md).
 */
#ifndef AQ_TIME_H
#define AQ_TIME_H

#include <stddef.h>
#include <stdint.h>

#define AQ_ISO_LEN 32U   /* "2026-12-14T20:42:51+07:00" + '\0' = 26 */

/* Giay tinh tu moc bat ky, tang deu (CLOCK_MONOTONIC). */
uint32_t aq_time_mono_s(void);

/* Thoi diem hien tai (hoac lui lai 'ago_s' giay) dang ISO 8601.
 * with_zone = 1: co mui gio "+07:00"; 0: chi "YYYY-MM-DDTHH:MM:SS"
 * (dung de so sanh chuoi voi cot ts trong SQLite). */
void aq_time_iso(char *out, size_t cap, uint32_t ago_s, uint32_t with_zone);

#endif /* AQ_TIME_H */
