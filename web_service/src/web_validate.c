/*
 * web_validate.c - Kiem tra du lieu dau vao (MISRA C:2012)
 */
#include "web_validate.h"
#include "aq_buf.h"

#define N_METRICS  6U
#define N_PROFILES 5U

static const char *const PROFILES[N_PROFILES] = {
    "binh_thuong", "tre_em", "nguoi_cao_tuoi", "hen_suyen", "phong_hoc"
};

bool aqv_parse_u32(const char *s, uint32_t min, uint32_t max, uint32_t *out)
{
    bool     ok = false;
    uint32_t v = 0U;

    if ((s != NULL) && (out != NULL) && (s[0] != '\0')) {
        size_t i = 0U;
        ok = true;
        while ((s[i] != '\0') && ok) {
            if ((s[i] < '0') || (s[i] > '9')) {
                ok = false;
            } else {
                uint32_t d = (uint32_t)s[i] - (uint32_t)'0';
                if (v > ((UINT32_MAX - d) / 10U)) {
                    ok = false;              /* tran so 32 bit */
                } else {
                    v = (v * 10U) + d;
                }
            }
            i++;
        }
        if (ok && ((v < min) || (v > max))) {
            ok = false;
        }
        if (ok) {
            *out = v;
        }
    }
    return ok;
}

static const char *lookup(const char *const table[], uint32_t n, const char *name)
{
    const char *hit = NULL;
    if (name != NULL) {
        for (uint32_t i = 0U; (i < n) && (hit == NULL); i++) {
            if (aq_streq(name, table[i])) {
                hit = table[i];
            }
        }
    }
    return hit;
}

const char *aqv_metric(const char *name)
{
    static const char *const METRICS[N_METRICS] = {
        "pm1", "pm25", "pm10", "co2", "temp", "rh"
    };
    return lookup(METRICS, N_METRICS, name);
}

const char *aqv_profile(const char *name)
{
    return lookup(PROFILES, N_PROFILES, name);
}

uint32_t aqv_profile_count(void)
{
    return N_PROFILES;
}

const char *aqv_profile_at(uint32_t idx)
{
    const char *p = NULL;
    if (idx < N_PROFILES) {
        p = PROFILES[idx];
    }
    return p;
}

bool aqv_topic_ok(const char *topic)
{
    bool ok = false;
    if (topic != NULL) {
        size_t n = aq_strnlen(topic, AQV_TOPIC_MAX);
        ok = (n < AQV_TOPIC_MAX) && (n > 3U) && aq_starts_with(topic, "aq/");
        for (size_t i = 0U; (i < n) && ok; i++) {
            if ((topic[i] == '+') || (topic[i] == '#') || (topic[i] == '"') ||
                (topic[i] == '\\') || ((uint8_t)topic[i] < 0x20U)) {
                ok = false;
            }
        }
    }
    return ok;
}

bool aqv_is_online(const char *payload, size_t len)
{
    static const char ONLINE[] = "online";
    bool ok = false;
    if ((payload != NULL) && (len == (sizeof(ONLINE) - 1U))) {
        ok = true;
        for (size_t i = 0U; (i < len) && ok; i++) {
            if (payload[i] != ONLINE[i]) {
                ok = false;
            }
        }
    }
    return ok;
}
