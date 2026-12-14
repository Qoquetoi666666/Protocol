/*
 * test_mqtt_core.c - Kiem thu loi xu ly tin MQTT cua web_service
 * (aqweb_on_mqtt) voi SQLite trong bo nho, khong can broker/mang.
 */
#include <stdint.h>
#include "aq_test.h"
#include "api_handlers.h"
#include "aq_topics.h"

static aqweb_t app;

static void feed(const char *topic, const char *payload)
{
    aqweb_on_mqtt(&app, topic, payload, (int32_t)strlen(payload));
}

static const char *cached(const char *topic)
{
    const char *p = NULL;
    for (uint32_t i = 0U; i < app.cache_len; i++) {
        if (strcmp(app.cache[i].topic, topic) == 0) {
            p = app.cache[i].payload;
        }
    }
    return p;
}

static int count_rows(const char *sql)
{
    sqlite3_stmt *st = NULL;
    int n = -1;
    if ((sqlite3_prepare_v2(app.db, sql, -1, &st, NULL) == SQLITE_OK) &&
        (sqlite3_step(st) == SQLITE_ROW)) {
        n = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    return n;
}

TEST(init_creates_schema)
{
    CHECK(aqweb_init(&app, ":memory:") == 0);
    CHECK(count_rows("SELECT count(*) FROM anomaly_events") == 0);
    CHECK(count_rows("SELECT count(*) FROM web_settings") == 0);
}

TEST(valid_json_is_cached)
{
    feed(AQ_TOPIC_SENSOR_RAW, "{\"ts\":\"2026-12-14T13:15:00+07:00\",\"pm25\":14.6}");
    CHECK(app.rx_count == 1U);
    CHECK(app.drop_count == 0U);
    CHECK_STR(cached(AQ_TOPIC_SENSOR_RAW), "{\"ts\":\"2026-12-14T13:15:00+07:00\",\"pm25\":14.6}");
}

TEST(newer_message_replaces_cache)
{
    feed(AQ_TOPIC_SENSOR_RAW, "{\"pm25\":20.0}");
    CHECK_STR(cached(AQ_TOPIC_SENSOR_RAW), "{\"pm25\":20.0}");
    CHECK(app.cache_len == 1U);
}

TEST(invalid_json_is_dropped)
{
    uint32_t drop = app.drop_count;
    feed(AQ_TOPIC_FORECAST, "not json");
    feed(AQ_TOPIC_FORECAST, "[1,2,3]");          /* JSON nhung khong phai object */
    feed(AQ_TOPIC_FORECAST, "{\"pm25\":");       /* bi cat cut */
    CHECK(app.drop_count == drop + 3U);
    CHECK(cached(AQ_TOPIC_FORECAST) == NULL);
}

TEST(oversize_and_bad_topic_dropped)
{
    static char big[AQWEB_MAX_PAYLOAD + 64U];
    uint32_t drop = app.drop_count;
    memset(big, ' ', sizeof(big) - 1U);
    big[0] = '{';
    big[sizeof(big) - 2U] = '}';
    big[sizeof(big) - 1U] = '\0';
    feed(AQ_TOPIC_STATE, big);
    feed("aq/x\"y", "{\"a\":1}");
    feed("khac/topic", "{\"a\":1}");
    aqweb_on_mqtt(&app, AQ_TOPIC_STATE, NULL, 5);
    CHECK(app.drop_count == drop + 4U);
}

TEST(sys_topic_becomes_status_json)
{
    feed("aq/sys/ai_service", "online");
    CHECK_STR(cached("aq/sys/ai_service"), "{\"status\":\"online\"}");
    feed("aq/sys/ai_service", "offline");
    CHECK_STR(cached("aq/sys/ai_service"), "{\"status\":\"offline\"}");
}

TEST(anomaly_is_stored_in_sqlite)
{
    feed(AQ_TOPIC_ANOMALY,
         "{\"ts\":\"2026-12-14T19:05:00+07:00\",\"model\":\"anomaly-v1.0.3\",\"score\":0.87,"
         "\"is_anomaly\":true,\"cause\":\"nau_an\",\"cause_vi\":\"Nau an\",\"confidence\":0.74,"
         "\"evidence\":[\"pm25 tang 4x\"]}");
    CHECK(count_rows("SELECT count(*) FROM anomaly_events WHERE cause='nau_an' AND "
                     "evidence='[\"pm25 tang 4x\"]' AND feedback IS NULL") == 1);
}

TEST(profile_from_broker_saved_only_if_valid)
{
    feed(AQ_TOPIC_PROFILE, "{\"profile\":\"hacker\"}");
    CHECK(count_rows("SELECT count(*) FROM web_settings WHERE key='profile'") == 0);
    feed(AQ_TOPIC_PROFILE, "{\"profile\":\"hen_suyen\"}");
    CHECK(count_rows("SELECT count(*) FROM web_settings WHERE key='profile' AND value='hen_suyen'") == 1);
}

TEST(cache_is_bounded)
{
    char t[32];
    for (uint32_t i = 0U; i < 40U; i++) {
        (void)snprintf(t, sizeof(t), "aq/test/%u", i);
        feed(t, "{\"x\":1}");
    }
    CHECK(app.cache_len == AQWEB_MAX_TOPICS);   /* khong vuot mang tinh */
}

int main(void)
{
    printf("== test_mqtt_core ==\n");
    RUN(init_creates_schema);
    RUN(valid_json_is_cached);
    RUN(newer_message_replaces_cache);
    RUN(invalid_json_is_dropped);
    RUN(oversize_and_bad_topic_dropped);
    RUN(sys_topic_becomes_status_json);
    RUN(anomaly_is_stored_in_sqlite);
    RUN(profile_from_broker_saved_only_if_valid);
    RUN(cache_is_bounded);
    aqweb_free(&app);
    return TEST_SUMMARY();
}
