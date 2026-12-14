/*
 * test_validate.c - Kiem thu don vi: aq_buf, web_validate, aq_time
 */
#include <stdint.h>
#include "aq_test.h"
#include "aq_buf.h"
#include "aq_time.h"
#include "web_validate.h"

TEST(buf_append_and_terminate)
{
    char m[16];
    aq_buf_t b;
    aq_buf_init(&b, m, sizeof(m));
    aq_buf_str(&b, "pm25=");
    aq_buf_u32(&b, 35U, 1U);
    CHECK_STR(m, "pm25=35");
    CHECK(b.len == 7U);
    CHECK(aq_buf_ok(&b));
}

TEST(buf_truncates_without_overflow)
{
    char m[8];
    aq_buf_t b;
    memset(m, 'X', sizeof(m));
    aq_buf_init(&b, m, sizeof(m));
    aq_buf_str(&b, "0123456789ABCDEF");
    CHECK(b.len == 7U);              /* 7 ky tu + '\0' = 8 byte, khong ghi tran */
    CHECK(m[7] == '\0');
    CHECK(!aq_buf_ok(&b));           /* co overflow duoc bat */
}

TEST(buf_zero_capacity_is_safe)
{
    aq_buf_t b;
    aq_buf_init(&b, NULL, 0U);
    aq_buf_str(&b, "abc");
    CHECK(!aq_buf_ok(&b));
    aq_buf_str(NULL, "abc");         /* khong crash */
}

TEST(buf_numbers)
{
    char m[32];
    aq_buf_t b;
    aq_buf_init(&b, m, sizeof(m));
    aq_buf_u32(&b, 7U, 2U);
    aq_buf_char(&b, ' ');
    aq_buf_u32(&b, 4294967295U, 1U);
    aq_buf_char(&b, ' ');
    aq_buf_i32(&b, INT32_MIN);
    CHECK_STR(m, "07 4294967295 -2147483648");
}

TEST(string_helpers)
{
    CHECK(aq_streq("aq/state", "aq/state"));
    CHECK(!aq_streq("aq/state", "aq/stat"));
    CHECK(!aq_streq(NULL, "x"));
    CHECK(aq_starts_with("aq/sys/web_service", "aq/sys/"));
    CHECK(!aq_starts_with("aq/sy", "aq/sys/"));
    CHECK(aq_strnlen("abcdef", 4U) == 4U);
}

TEST(parse_u32_valid_and_range)
{
    uint32_t v = 0U;
    CHECK(aqv_parse_u32("24", 1U, 168U, &v) && (v == 24U));
    CHECK(aqv_parse_u32("168", 1U, 168U, &v) && (v == 168U));
    CHECK(!aqv_parse_u32("169", 1U, 168U, &v));
    CHECK(!aqv_parse_u32("0", 1U, 168U, &v));
    CHECK(v == 168U);                /* that bai thi khong doi gia tri */
}

TEST(parse_u32_rejects_garbage)
{
    uint32_t v = 5U;
    CHECK(!aqv_parse_u32("", 0U, 100U, &v));
    CHECK(!aqv_parse_u32("-1", 0U, 100U, &v));
    CHECK(!aqv_parse_u32("12a", 0U, 100U, &v));
    CHECK(!aqv_parse_u32(" 12", 0U, 100U, &v));
    CHECK(!aqv_parse_u32("4294967296", 0U, UINT32_MAX, &v));   /* tran 32 bit */
    CHECK(aqv_parse_u32("4294967295", 0U, UINT32_MAX, &v) && (v == UINT32_MAX));
    CHECK(!aqv_parse_u32(NULL, 0U, 100U, &v));
}

TEST(metric_whitelist_blocks_sql_injection)
{
    CHECK_STR(aqv_metric("pm25"), "pm25");
    CHECK_STR(aqv_metric("co2"), "co2");
    CHECK(aqv_metric("pm25;DROP TABLE sensor_minute") == NULL);
    CHECK(aqv_metric("PM25") == NULL);
    CHECK(aqv_metric("") == NULL);
    CHECK(aqv_metric(NULL) == NULL);
}

TEST(profile_whitelist)
{
    CHECK_STR(aqv_profile("tre_em"), "tre_em");
    CHECK(aqv_profile("hacker") == NULL);
    CHECK(aqv_profile_count() == 5U);
    CHECK_STR(aqv_profile_at(0U), "binh_thuong");
    CHECK(aqv_profile_at(5U) == NULL);
}

TEST(topic_validation)
{
    char longt[80];
    CHECK(aqv_topic_ok("aq/sensor/raw"));
    CHECK(aqv_topic_ok("aq/sys/web_service"));
    CHECK(!aqv_topic_ok("aq/#"));
    CHECK(!aqv_topic_ok("aq/+/x"));
    CHECK(!aqv_topic_ok("other/topic"));
    CHECK(!aqv_topic_ok("aq/"));
    CHECK(!aqv_topic_ok("aq/x\"y"));      /* pha JSON gui WebSocket */
    CHECK(!aqv_topic_ok("aq/x\\y"));
    CHECK(!aqv_topic_ok("aq/x\ny"));
    memset(longt, 'a', sizeof(longt));
    memcpy(longt, "aq/", 3U);
    longt[79] = '\0';
    CHECK(!aqv_topic_ok(longt));
    CHECK(!aqv_topic_ok(NULL));
}

TEST(online_payload)
{
    CHECK(aqv_is_online("online", 6U));
    CHECK(!aqv_is_online("offline", 7U));
    CHECK(!aqv_is_online("onlinex", 7U));
    CHECK(!aqv_is_online("onlin", 5U));
}

TEST(iso_time_format)
{
    char t[AQ_ISO_LEN];
    char z[AQ_ISO_LEN];
    aq_time_iso(t, sizeof(t), 0U, 1U);
    aq_time_iso(z, sizeof(z), 3600U, 0U);
    CHECK(strlen(t) == 25U);           /* 2026-12-14T20:42:51+07:00 */
    CHECK((t[4] == '-') && (t[10] == 'T') && (t[19] == '+' || t[19] == '-') && (t[22] == ':'));
    CHECK(strlen(z) == 19U);           /* khong mui gio */
    CHECK(strncmp(z, t, 19U) < 0);     /* 1 gio truoc < bay gio (so sanh chuoi) */
}

int main(void)
{
    printf("== test_validate ==\n");
    RUN(buf_append_and_terminate);
    RUN(buf_truncates_without_overflow);
    RUN(buf_zero_capacity_is_safe);
    RUN(buf_numbers);
    RUN(string_helpers);
    RUN(parse_u32_valid_and_range);
    RUN(parse_u32_rejects_garbage);
    RUN(metric_whitelist_blocks_sql_injection);
    RUN(profile_whitelist);
    RUN(topic_validation);
    RUN(online_payload);
    RUN(iso_time_format);
    return TEST_SUMMARY();
}
