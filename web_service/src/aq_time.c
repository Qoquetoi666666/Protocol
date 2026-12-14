/*
 * aq_time.c - Thoi gian ISO 8601 (MISRA C:2012, deviation DEV-04 cho Rule 21.10)
 */
#include "aq_time.h"
#include "aq_buf.h"

#include <time.h>   /* DEV-04: timestamp la mot phan cua hop dong du lieu */

uint32_t aq_time_mono_s(void)
{
    struct timespec ts = {0};
    uint32_t        s = 0U;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        s = (uint32_t)ts.tv_sec;
    }
    return s;
}

void aq_time_iso(char *out, size_t cap, uint32_t ago_s, uint32_t with_zone)
{
    aq_buf_t  b;
    struct tm tm = {0};
    time_t    now = time(NULL) - (time_t)ago_s;

    aq_buf_init(&b, out, cap);
    if (localtime_r(&now, &tm) != NULL) {
        aq_buf_u32(&b, (uint32_t)tm.tm_year + 1900U, 4U);
        aq_buf_char(&b, '-');
        aq_buf_u32(&b, (uint32_t)tm.tm_mon + 1U, 2U);
        aq_buf_char(&b, '-');
        aq_buf_u32(&b, (uint32_t)tm.tm_mday, 2U);
        aq_buf_char(&b, 'T');
        aq_buf_u32(&b, (uint32_t)tm.tm_hour, 2U);
        aq_buf_char(&b, ':');
        aq_buf_u32(&b, (uint32_t)tm.tm_min, 2U);
        aq_buf_char(&b, ':');
        aq_buf_u32(&b, (uint32_t)tm.tm_sec, 2U);
        if (with_zone != 0U) {
            long     off = tm.tm_gmtoff;     /* giay lech UTC, vd +25200 */
            uint32_t mag;
            if (off < 0L) {
                aq_buf_char(&b, '-');
                mag = (uint32_t)(-off);
            } else {
                aq_buf_char(&b, '+');
                mag = (uint32_t)off;
            }
            aq_buf_u32(&b, mag / 3600U, 2U);
            aq_buf_char(&b, ':');
            aq_buf_u32(&b, (mag % 3600U) / 60U, 2U);
        }
    }
}
