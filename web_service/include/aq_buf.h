/*
 * aq_buf.h - Bo dem chuoi co gioi han, thay cho snprintf/strcat.
 * MISRA C:2012 - khong dung <stdio.h> (Rule 21.6),
 * khong cap phat dong (Rule 21.3). Bo dem luon ket thuc bang '\0'.
 * Khi het cho: cat bot, dat co overflow = true (khong ghi tran).
 */
#ifndef AQ_BUF_H
#define AQ_BUF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char   *data;      /* vung nho do nguoi goi cap (tinh hoac tren stack) */
    size_t  cap;       /* tong kich thuoc, tinh ca '\0'                    */
    size_t  len;       /* so ky tu da ghi, khong tinh '\0'                 */
    bool    overflow;  /* true neu co lan ghi bi cat                       */
} aq_buf_t;

void aq_buf_init(aq_buf_t *b, char *mem, size_t cap);
void aq_buf_char(aq_buf_t *b, char ch);
void aq_buf_mem(aq_buf_t *b, const char *src, size_t n);
void aq_buf_str(aq_buf_t *b, const char *s);
/* So nguyen khong dau, bu so 0 ben trai cho du 'width' chu so. */
void aq_buf_u32(aq_buf_t *b, uint32_t v, uint32_t width);
void aq_buf_i32(aq_buf_t *b, int32_t v);
bool aq_buf_ok(const aq_buf_t *b);

/* strlen co gioi han: tra ve <= max. */
size_t aq_strnlen(const char *s, size_t max);
/* So sanh hai chuoi ket thuc '\0'. true neu bang nhau. */
bool aq_streq(const char *a, const char *b);
/* true neu s bat dau bang prefix. */
bool aq_starts_with(const char *s, const char *prefix);

#endif /* AQ_BUF_H */
