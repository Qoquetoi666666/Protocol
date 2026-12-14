/*
 * api_handlers.c - REST API, WebSocket va cache MQTT cua web_service
 * Nguoi 4 (Le Xuan Huan) - giao thuc truyen tin & giao dien giam sat
 */
#include "api_handlers.h"
#include "aq_topics.h"
#include "cJSON.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *s_web_root = "static";

/* Profile hop le (muc 7 so do khoi). Chuoi khoa on dinh, khong dau. */
static const char *const PROFILES[] = {
    "binh_thuong", "tre_em", "nguoi_cao_tuoi", "hen_suyen", "phong_hoc",
};
#define N_PROFILES (sizeof(PROFILES) / sizeof(PROFILES[0]))

/* Cot duoc phep truy van lich su -> tranh SQL injection qua ten cot. */
static const char *const METRICS[] = {"pm1", "pm25", "pm10", "co2", "temp", "rh"};
#define N_METRICS (sizeof(METRICS) / sizeof(METRICS[0]))

void aqweb_set_web_root(const char *root) { s_web_root = root; }

void aqweb_now_iso(char *buf, size_t n)
{
    time_t t = time(NULL);
    struct tm tm;
    char z[8];
    localtime_r(&t, &tm);
    strftime(buf, n, "%Y-%m-%dT%H:%M:%S", &tm);
    strftime(z, sizeof z, "%z", &tm); /* +0700 -> +07:00 */
    size_t l = strlen(buf);
    if (l + 7 < n && strlen(z) == 5)
        snprintf(buf + l, n - l, "%c%c%c:%c%c", z[0], z[1], z[2], z[3], z[4]);
}

static void iso_hours_ago(int hours, char *buf, size_t n)
{
    time_t t = time(NULL) - (time_t)hours * 3600;
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(buf, n, "%Y-%m-%dT%H:%M:%S", &tm);
}

/* ------------------------------------------------------------------ */
/* SQLite                                                              */
/* ------------------------------------------------------------------ */
static const char *SQL_SCHEMA =
    "PRAGMA journal_mode=WAL;"
    "PRAGMA busy_timeout=2000;"
    /* Bang rieng cua web_service */
    "CREATE TABLE IF NOT EXISTS web_settings("
    "  key TEXT PRIMARY KEY, value TEXT NOT NULL, updated TEXT NOT NULL);"
    "CREATE TABLE IF NOT EXISTS anomaly_events("
    "  id INTEGER PRIMARY KEY AUTOINCREMENT, ts TEXT NOT NULL, model TEXT,"
    "  score REAL, cause TEXT, cause_vi TEXT, confidence REAL,"
    "  evidence TEXT, feedback INTEGER DEFAULT NULL);"
    "CREATE INDEX IF NOT EXISTS idx_anomaly_ts ON anomaly_events(ts);";

int aqweb_init(aqweb_t *app, const char *db_path)
{
    char *err = NULL;
    app->started = time(NULL);
    if (sqlite3_open(db_path, &app->db) != SQLITE_OK) {
        fprintf(stderr, "[web] khong mo duoc DB %s: %s\n", db_path,
                sqlite3_errmsg(app->db));
        return -1;
    }
    if (sqlite3_exec(app->db, SQL_SCHEMA, NULL, NULL, &err) != SQLITE_OK) {
        fprintf(stderr, "[web] loi tao schema: %s\n", err);
        sqlite3_free(err);
        return -1;
    }
    return 0;
}

void aqweb_free(aqweb_t *app)
{
    for (size_t i = 0; i < app->cache_len; i++) free(app->cache[i].payload);
    app->cache_len = 0;
    if (app->db) sqlite3_close(app->db);
    app->db = NULL;
}

static void db_save_anomaly(aqweb_t *app, const cJSON *j)
{
    static const char *sql =
        "INSERT INTO anomaly_events(ts,model,score,cause,cause_vi,confidence,evidence)"
        " VALUES(?,?,?,?,?,?,?)";
    sqlite3_stmt *st;
    const cJSON *ev = cJSON_GetObjectItemCaseSensitive(j, "evidence");
    char *ev_txt = ev ? cJSON_PrintUnformatted(ev) : NULL;
    char now[40];
    const cJSON *ts = cJSON_GetObjectItemCaseSensitive(j, "ts");

    aqweb_now_iso(now, sizeof now);
    if (sqlite3_prepare_v2(app->db, sql, -1, &st, NULL) != SQLITE_OK) {
        free(ev_txt);
        return;
    }
    sqlite3_bind_text(st, 1, cJSON_IsString(ts) ? ts->valuestring : now, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, "model")), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(st, 3, cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(j, "score")));
    sqlite3_bind_text(st, 4, cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, "cause")), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 5, cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, "cause_vi")), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(st, 6, cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(j, "confidence")));
    sqlite3_bind_text(st, 7, ev_txt, -1, SQLITE_TRANSIENT);
    sqlite3_step(st);
    sqlite3_finalize(st);
    free(ev_txt);
}

static int db_set_setting(aqweb_t *app, const char *key, const char *val)
{
    sqlite3_stmt *st;
    char now[40];
    int rc;
    aqweb_now_iso(now, sizeof now);
    if (sqlite3_prepare_v2(app->db,
            "INSERT INTO web_settings(key,value,updated) VALUES(?,?,?)"
            " ON CONFLICT(key) DO UPDATE SET value=excluded.value, updated=excluded.updated",
            -1, &st, NULL) != SQLITE_OK)
        return -1;
    sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 2, val, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 3, now, -1, SQLITE_STATIC);
    rc = sqlite3_step(st) == SQLITE_DONE ? 0 : -1;
    sqlite3_finalize(st);
    return rc;
}

static int db_get_setting(aqweb_t *app, const char *key, char *out, size_t n)
{
    sqlite3_stmt *st;
    int rc = -1;
    if (sqlite3_prepare_v2(app->db, "SELECT value FROM web_settings WHERE key=?",
                           -1, &st, NULL) != SQLITE_OK)
        return -1;
    sqlite3_bind_text(st, 1, key, -1, SQLITE_STATIC);
    if (sqlite3_step(st) == SQLITE_ROW) {
        snprintf(out, n, "%s", (const char *)sqlite3_column_text(st, 0));
        rc = 0;
    }
    sqlite3_finalize(st);
    return rc;
}

/* ------------------------------------------------------------------ */
/* MQTT -> cache -> WebSocket                                          */
/* ------------------------------------------------------------------ */
static void cache_put(aqweb_t *app, const char *topic, const char *json)
{
    aqweb_cache_t *slot = NULL;
    for (size_t i = 0; i < app->cache_len; i++)
        if (strcmp(app->cache[i].topic, topic) == 0) slot = &app->cache[i];
    if (!slot) {
        if (app->cache_len >= AQWEB_MAX_TOPICS) return;
        slot = &app->cache[app->cache_len++];
        snprintf(slot->topic, sizeof slot->topic, "%s", topic);
        slot->payload = NULL;
    }
    free(slot->payload);
    slot->payload = strdup(json);
    slot->rx_time = time(NULL);
}

static void ws_broadcast(aqweb_t *app, const char *msg, size_t len)
{
    if (!app->mgr) return;
    for (struct mg_connection *c = app->mgr->conns; c != NULL; c = c->next)
        if (c->is_websocket) mg_ws_send(c, msg, len, WEBSOCKET_OP_TEXT);
}

/* Dong goi {"topic":"...","data":<payload>} gui cho trinh duyet. */
static char *wrap_msg(const char *topic, const char *json)
{
    size_t n = strlen(topic) + strlen(json) + 32;
    char *buf = malloc(n);
    if (buf) snprintf(buf, n, "{\"topic\":\"%s\",\"data\":%s}", topic, json);
    return buf;
}

void aqweb_on_mqtt(aqweb_t *app, const char *topic, const void *payload, int len)
{
    char *txt;
    cJSON *j;

    app->rx_count++;
    if (len <= 0 || len > AQWEB_MAX_PAYLOAD) { app->drop_count++; return; }
    if (strlen(topic) >= sizeof(app->cache[0].topic)) { app->drop_count++; return; }

    txt = malloc((size_t)len + 1);
    if (!txt) return;
    memcpy(txt, payload, (size_t)len);
    txt[len] = '\0';

    /* aq/sys/<svc> la chuoi tran "online"/"offline" -> doi sang JSON. */
    if (strncmp(topic, AQ_TOPIC_SYS_PREFIX, strlen(AQ_TOPIC_SYS_PREFIX)) == 0) {
        char tmp[96];
        snprintf(tmp, sizeof tmp, "{\"status\":\"%s\"}",
                 strcmp(txt, "online") == 0 ? "online" : "offline");
        free(txt);
        txt = strdup(tmp);
        if (!txt) return;
    }

    j = cJSON_Parse(txt);
    if (!cJSON_IsObject(j)) {   /* sai hop dong -> bo, khong day len web */
        app->drop_count++;
        fprintf(stderr, "[web] bo goi sai JSON tren %s\n", topic);
        cJSON_Delete(j);
        free(txt);
        return;
    }
    if (strcmp(topic, AQ_TOPIC_ANOMALY) == 0) db_save_anomaly(app, j);
    if (strcmp(topic, AQ_TOPIC_PROFILE) == 0) {
        const char *p = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, "profile"));
        if (p) db_set_setting(app, "profile", p);
    }
    cJSON_Delete(j);

    cache_put(app, topic, txt);
    char *msg = wrap_msg(topic, txt);
    if (msg) {
        ws_broadcast(app, msg, strlen(msg));
        free(msg);
    }
    free(txt);
}

/* ------------------------------------------------------------------ */
/* REST API                                                            */
/* ------------------------------------------------------------------ */
#define JSON_HDR "Content-Type: application/json\r\nCache-Control: no-store\r\n"

static void reply_json(struct mg_connection *c, int code, cJSON *obj)
{
    char *s = cJSON_PrintUnformatted(obj);
    mg_http_reply(c, code, JSON_HDR, "%s\n", s ? s : "{}");
    free(s);
    cJSON_Delete(obj);
}

static void reply_err(struct mg_connection *c, int code, const char *msg)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "error", msg);
    reply_json(c, code, o);
}

static void api_latest(aqweb_t *app, struct mg_connection *c)
{
    cJSON *o = cJSON_CreateObject();
    cJSON *topics = cJSON_AddObjectToObject(o, "topics");
    for (size_t i = 0; i < app->cache_len; i++) {
        cJSON *v = cJSON_Parse(app->cache[i].payload);
        if (v) cJSON_AddItemToObject(topics, app->cache[i].topic, v);
    }
    cJSON_AddBoolToObject(o, "broker", app->broker_ok);
    reply_json(c, 200, o);
}

static void api_health(aqweb_t *app, struct mg_connection *c)
{
    int ws = 0;
    for (struct mg_connection *x = app->mgr->conns; x; x = x->next) ws += x->is_websocket;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "broker", app->broker_ok);
    cJSON_AddNumberToObject(o, "uptime_s", (double)(time(NULL) - app->started));
    cJSON_AddNumberToObject(o, "ws_clients", ws);
    cJSON_AddNumberToObject(o, "mqtt_rx", (double)app->rx_count);
    cJSON_AddNumberToObject(o, "mqtt_dropped", (double)app->drop_count);
    reply_json(c, 200, o);
}

static void api_history(aqweb_t *app, struct mg_connection *c, struct mg_http_message *hm)
{
    char metric[16] = "pm25", hbuf[8] = "24", since[32], sql[320];
    const char *col = NULL;
    sqlite3_stmt *st;
    int hours;

    mg_http_get_var(&hm->query, "metric", metric, sizeof metric);
    mg_http_get_var(&hm->query, "hours", hbuf, sizeof hbuf);
    for (size_t i = 0; i < N_METRICS; i++)
        if (strcmp(metric, METRICS[i]) == 0) col = METRICS[i];
    hours = atoi(hbuf);
    if (!col) { reply_err(c, 400, "metric khong hop le"); return; }
    if (hours < 1 || hours > 168) { reply_err(c, 400, "hours phai trong 1..168"); return; }

    iso_hours_ago(hours, since, sizeof since);
    /* <= 24 h: tra tung phut; > 24 h: gop trung binh 10 phut (cat ts den
     * chu so phut hang chuc: "YYYY-MM-DDTHH:M") de bieu do 7 ngay nhe. */
    if (hours <= 24)
        snprintf(sql, sizeof sql,
                 "SELECT substr(ts,1,16), %s FROM " AQ_DB_TABLE_MINUTE
                 " WHERE ts >= ? AND %s IS NOT NULL ORDER BY ts", col, col);
    else
        snprintf(sql, sizeof sql,
                 "SELECT substr(ts,1,15)||'0', avg(%s) FROM " AQ_DB_TABLE_MINUTE
                 " WHERE ts >= ? AND %s IS NOT NULL GROUP BY substr(ts,1,15) ORDER BY 1",
                 col, col);

    if (sqlite3_prepare_v2(app->db, sql, -1, &st, NULL) != SQLITE_OK) {
        reply_err(c, 503, "chua co bang du lieu phut (sensor_service)");
        return;
    }
    sqlite3_bind_text(st, 1, since, -1, SQLITE_STATIC);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "metric", col);
    cJSON_AddNumberToObject(o, "hours", hours);
    cJSON *pts = cJSON_AddArrayToObject(o, "points");
    while (sqlite3_step(st) == SQLITE_ROW) {
        cJSON *p = cJSON_CreateArray();
        cJSON_AddItemToArray(p, cJSON_CreateString((const char *)sqlite3_column_text(st, 0)));
        cJSON_AddItemToArray(p, cJSON_CreateNumber(sqlite3_column_double(st, 1)));
        cJSON_AddItemToArray(pts, p);
    }
    sqlite3_finalize(st);
    reply_json(c, 200, o);
}

static void api_anomalies(aqweb_t *app, struct mg_connection *c, struct mg_http_message *hm)
{
    char lbuf[8] = "50";
    sqlite3_stmt *st;
    int limit;
    mg_http_get_var(&hm->query, "limit", lbuf, sizeof lbuf);
    limit = atoi(lbuf);
    if (limit < 1 || limit > 500) limit = 50;
    if (sqlite3_prepare_v2(app->db,
            "SELECT id,ts,model,score,cause,cause_vi,confidence,evidence,feedback"
            " FROM anomaly_events ORDER BY id DESC LIMIT ?", -1, &st, NULL) != SQLITE_OK) {
        reply_err(c, 500, "loi DB");
        return;
    }
    sqlite3_bind_int(st, 1, limit);
    cJSON *arr = cJSON_CreateArray();
    while (sqlite3_step(st) == SQLITE_ROW) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "id", sqlite3_column_int(st, 0));
        cJSON_AddStringToObject(e, "ts", (const char *)sqlite3_column_text(st, 1));
        cJSON_AddStringToObject(e, "model", sqlite3_column_text(st, 2) ? (const char *)sqlite3_column_text(st, 2) : "");
        cJSON_AddNumberToObject(e, "score", sqlite3_column_double(st, 3));
        cJSON_AddStringToObject(e, "cause", sqlite3_column_text(st, 4) ? (const char *)sqlite3_column_text(st, 4) : "");
        cJSON_AddStringToObject(e, "cause_vi", sqlite3_column_text(st, 5) ? (const char *)sqlite3_column_text(st, 5) : "");
        cJSON_AddNumberToObject(e, "confidence", sqlite3_column_double(st, 6));
        cJSON *ev = sqlite3_column_text(st, 7) ? cJSON_Parse((const char *)sqlite3_column_text(st, 7)) : NULL;
        cJSON_AddItemToObject(e, "evidence", ev ? ev : cJSON_CreateArray());
        if (sqlite3_column_type(st, 8) == SQLITE_NULL) cJSON_AddNullToObject(e, "feedback");
        else cJSON_AddBoolToObject(e, "feedback", sqlite3_column_int(st, 8));
        cJSON_AddItemToArray(arr, e);
    }
    sqlite3_finalize(st);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddItemToObject(o, "events", arr);
    reply_json(c, 200, o);
}

/* POST {"id":3,"correct":true} - nhan "dung/sai" de Nguoi 3 train lai */
static void api_feedback(aqweb_t *app, struct mg_connection *c, struct mg_http_message *hm)
{
    cJSON *j = cJSON_ParseWithLength(hm->body.buf, hm->body.len);
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(j, "id");
    const cJSON *ok = cJSON_GetObjectItemCaseSensitive(j, "correct");
    sqlite3_stmt *st;
    if (!cJSON_IsNumber(id) || !cJSON_IsBool(ok)) {
        cJSON_Delete(j);
        reply_err(c, 400, "can {\"id\":so,\"correct\":true|false}");
        return;
    }
    sqlite3_prepare_v2(app->db, "UPDATE anomaly_events SET feedback=? WHERE id=?", -1, &st, NULL);
    sqlite3_bind_int(st, 1, cJSON_IsTrue(ok));
    sqlite3_bind_int(st, 2, id->valueint);
    sqlite3_step(st);
    int changed = sqlite3_changes(app->db);
    sqlite3_finalize(st);
    cJSON_Delete(j);
    if (!changed) { reply_err(c, 404, "khong co su kien"); return; }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", 1);
    reply_json(c, 200, o);
}

static void api_profile_get(aqweb_t *app, struct mg_connection *c)
{
    char cur[32] = "binh_thuong";
    db_get_setting(app, "profile", cur, sizeof cur);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "profile", cur);
    cJSON *all = cJSON_AddArrayToObject(o, "allowed");
    for (size_t i = 0; i < N_PROFILES; i++) cJSON_AddItemToArray(all, cJSON_CreateString(PROFILES[i]));
    reply_json(c, 200, o);
}

/* POST {"profile":"tre_em"} -> SQLite + publish aq/config/profile (retain) */
static void api_profile_set(aqweb_t *app, struct mg_connection *c, struct mg_http_message *hm)
{
    cJSON *j = cJSON_ParseWithLength(hm->body.buf, hm->body.len);
    const char *p = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, "profile"));
    const char *valid = NULL;
    char now[40];
    for (size_t i = 0; p && i < N_PROFILES; i++)
        if (strcmp(p, PROFILES[i]) == 0) valid = PROFILES[i];
    cJSON_Delete(j);
    if (!valid) { reply_err(c, 400, "profile khong hop le"); return; }
    if (!app->broker_ok) { reply_err(c, 503, "mat ket noi broker, chua doi profile"); return; }

    aqweb_now_iso(now, sizeof now);
    cJSON *msg = cJSON_CreateObject();
    cJSON_AddStringToObject(msg, "ts", now);
    cJSON_AddStringToObject(msg, "profile", valid);
    cJSON_AddStringToObject(msg, "source", "web_service");
    char *s = cJSON_PrintUnformatted(msg);
    cJSON_Delete(msg);
    int rc = mosquitto_publish(app->mosq, NULL, AQ_TOPIC_PROFILE, (int)strlen(s), s,
                               AQ_QOS_PROFILE, AQ_RETAIN_PROFILE);
    free(s);
    if (rc != MOSQ_ERR_SUCCESS) { reply_err(c, 503, "publish that bai"); return; }
    db_set_setting(app, "profile", valid);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "profile", valid);
    cJSON_AddBoolToObject(o, "published", 1);
    reply_json(c, 200, o);
}

/* POST /api/ota/check -> aq/ota/cmd {"cmd":"check"} (QoS 1, khong retain) */
static void api_ota_check(aqweb_t *app, struct mg_connection *c)
{
    char now[40], body[96];
    if (!app->broker_ok) { reply_err(c, 503, "mat ket noi broker"); return; }
    aqweb_now_iso(now, sizeof now);
    snprintf(body, sizeof body, "{\"ts\":\"%s\",\"cmd\":\"check\"}", now);
    if (mosquitto_publish(app->mosq, NULL, AQ_TOPIC_OTA_CMD, (int)strlen(body), body,
                          AQ_QOS_OTA_CMD, false) != MOSQ_ERR_SUCCESS) {
        reply_err(c, 503, "publish that bai");
        return;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "sent", 1);
    reply_json(c, 202, o);
}

/* Gui ngay ban moi nhat cua moi topic cho client vua mo WebSocket. */
static void ws_send_snapshot(aqweb_t *app, struct mg_connection *c)
{
    for (size_t i = 0; i < app->cache_len; i++) {
        char *m = wrap_msg(app->cache[i].topic, app->cache[i].payload);
        if (m) { mg_ws_send(c, m, strlen(m), WEBSOCKET_OP_TEXT); free(m); }
    }
}

static bool is(struct mg_http_message *hm, const char *method, const char *uri)
{
    return mg_strcmp(hm->method, mg_str(method)) == 0 && mg_match(hm->uri, mg_str(uri), NULL);
}

void aqweb_http_handler(struct mg_connection *c, int ev, void *ev_data)
{
    aqweb_t *app = (aqweb_t *)c->fn_data;

    if (ev == MG_EV_HTTP_MSG) {
        struct mg_http_message *hm = (struct mg_http_message *)ev_data;
        if (mg_match(hm->uri, mg_str("/ws"), NULL)) {
            mg_ws_upgrade(c, hm, NULL);
        } else if (is(hm, "GET", "/api/latest")) {
            api_latest(app, c);
        } else if (is(hm, "GET", "/api/health")) {
            api_health(app, c);
        } else if (is(hm, "GET", "/api/history")) {
            api_history(app, c, hm);
        } else if (is(hm, "GET", "/api/anomalies")) {
            api_anomalies(app, c, hm);
        } else if (is(hm, "POST", "/api/anomalies/feedback")) {
            api_feedback(app, c, hm);
        } else if (is(hm, "GET", "/api/profile")) {
            api_profile_get(app, c);
        } else if (is(hm, "POST", "/api/profile")) {
            api_profile_set(app, c, hm);
        } else if (is(hm, "POST", "/api/ota/check")) {
            api_ota_check(app, c);
        } else if (mg_match(hm->uri, mg_str("/api/#"), NULL)) {
            reply_err(c, 404, "khong co API nay");
        } else {
            struct mg_http_serve_opts opts = {.root_dir = s_web_root};
            mg_http_serve_dir(c, hm, &opts);
        }
    } else if (ev == MG_EV_WS_OPEN) {
        ws_send_snapshot(app, c);
    } else if (ev == MG_EV_WS_MSG) {
        /* Trinh duyet chi nghe; lenh di qua REST de co kiem tra. */
    }
}
