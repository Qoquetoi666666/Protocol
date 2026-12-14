/*
 * api_handlers.c - REST API, WebSocket va cache MQTT cua web_service
 * MISRA C:2012, deviation xem docs/MISRA_C.md
 */
#include "api_handlers.h"
#include "aq_buf.h"
#include "aq_time.h"
#include "aq_topics.h"
#include "cJSON.h"

#include <unistd.h>

#define JSON_HDR       "Content-Type: application/json\r\nCache-Control: no-store\r\n"
#define WS_EXTRA       96U        /* {"topic":"...","data":} */
#define VAR_LEN        16U
#define CELL_LEN       64U

static const char *s_web_root = "static";

/* Bo dem tinh - web_service chay mot luong nen dung chung an toan. */
static char s_rx[AQWEB_MAX_PAYLOAD + 1U];
static char s_ws[AQWEB_MAX_PAYLOAD + AQV_TOPIC_MAX + WS_EXTRA];
static char s_reply[AQWEB_REPLY_MAX];

void aqweb_set_web_root(const char *root)
{
    if (root != NULL) {
        s_web_root = root;
    }
}

void aq_log(const char *a, const char *b)
{
    char     line[256];
    aq_buf_t buf;
    aq_buf_init(&buf, line, sizeof(line));
    aq_buf_str(&buf, "[web] ");
    aq_buf_str(&buf, a);
    if (b != NULL) {
        aq_buf_str(&buf, b);
    }
    aq_buf_char(&buf, '\n');
    if (write(STDERR_FILENO, line, buf.len) < 0) {
        /* stderr hong: khong con kenh nao de bao loi, bo qua co chu y */
    }
}

/* ------------------------------------------------------------------ */
/* SQLite                                                              */
/* ------------------------------------------------------------------ */
static const char SQL_SCHEMA[] =
    "PRAGMA journal_mode=WAL;"
    "PRAGMA busy_timeout=2000;"
    "CREATE TABLE IF NOT EXISTS web_settings("
    "  key TEXT PRIMARY KEY, value TEXT NOT NULL, updated TEXT NOT NULL);"
    "CREATE TABLE IF NOT EXISTS anomaly_events("
    "  id INTEGER PRIMARY KEY AUTOINCREMENT, ts TEXT NOT NULL, model TEXT,"
    "  score REAL, cause TEXT, cause_vi TEXT, confidence REAL,"
    "  evidence TEXT, feedback INTEGER DEFAULT NULL);"
    "CREATE INDEX IF NOT EXISTS idx_anomaly_ts ON anomaly_events(ts);";

int32_t aqweb_init(aqweb_t *app, const char *db_path)
{
    int32_t rc = -1;
    if ((app != NULL) && (db_path != NULL)) {
        app->started_s = aq_time_mono_s();
        if (sqlite3_open(db_path, &app->db) != SQLITE_OK) {
            aq_log("khong mo duoc DB ", db_path);
        } else if (sqlite3_exec(app->db, SQL_SCHEMA, NULL, NULL, NULL) != SQLITE_OK) {
            aq_log("loi tao schema: ", sqlite3_errmsg(app->db));
        } else {
            rc = 0;
        }
    }
    return rc;
}

void aqweb_free(aqweb_t *app)
{
    if (app != NULL) {
        app->cache_len = 0U;
        if (app->db != NULL) {
            (void)sqlite3_close(app->db);
            app->db = NULL;
        }
    }
}

/* sqlite3_column_text tra ve unsigned char*; doi sang char* (Rule 11.3
 * cho phep doi sang con tro kieu ky tu). NULL -> chuoi rong. */
static const char *col_text(sqlite3_stmt *st, int col)
{
    const unsigned char *t = sqlite3_column_text(st, col);
    const char          *s = "";
    if (t != NULL) {
        s = (const char *)t;
    }
    return s;
}

static const char *json_str(const cJSON *obj, const char *key)
{
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj, key));
    return s;   /* NULL neu khong co / khong phai chuoi -> sqlite ghi NULL */
}

static void db_save_anomaly(const aqweb_t *app, const cJSON *j)
{
    static const char SQL[] =
        "INSERT INTO anomaly_events(ts,model,score,cause,cause_vi,confidence,evidence)"
        " VALUES(?,?,?,?,?,?,?)";
    sqlite3_stmt *st = NULL;
    char          now[AQ_ISO_LEN];
    char          ev_txt[1024];
    const char   *ts = json_str(j, "ts");
    const cJSON  *ev = cJSON_GetObjectItemCaseSensitive(j, "evidence");
    bool          ok;

    ev_txt[0] = '\0';
    if (ev != NULL) {
        if (cJSON_PrintPreallocated((cJSON *)ev, ev_txt, (int)sizeof(ev_txt), 0) == 0) {
            ev_txt[0] = '\0';
        }
    }
    aq_time_iso(now, sizeof(now), 0U, 1U);
    if (ts == NULL) {
        ts = now;
    }
    ok = (sqlite3_prepare_v2(app->db, SQL, -1, &st, NULL) == SQLITE_OK);
    if (ok) { ok = (sqlite3_bind_text(st, 1, ts, -1, NULL) == SQLITE_OK); }
    if (ok) { ok = (sqlite3_bind_text(st, 2, json_str(j, "model"), -1, NULL) == SQLITE_OK); }
    if (ok) { ok = (sqlite3_bind_double(st, 3, cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(j, "score"))) == SQLITE_OK); }
    if (ok) { ok = (sqlite3_bind_text(st, 4, json_str(j, "cause"), -1, NULL) == SQLITE_OK); }
    if (ok) { ok = (sqlite3_bind_text(st, 5, json_str(j, "cause_vi"), -1, NULL) == SQLITE_OK); }
    if (ok) { ok = (sqlite3_bind_double(st, 6, cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(j, "confidence"))) == SQLITE_OK); }
    if (ok) { ok = (sqlite3_bind_text(st, 7, ev_txt, -1, NULL) == SQLITE_OK); }
    if (ok) { ok = (sqlite3_step(st) == SQLITE_DONE); }
    if (!ok) {
        aq_log("khong luu duoc su kien bat thuong", NULL);
    }
    (void)sqlite3_finalize(st);
}

static bool db_set_setting(const aqweb_t *app, const char *key, const char *val)
{
    static const char SQL[] =
        "INSERT INTO web_settings(key,value,updated) VALUES(?,?,?)"
        " ON CONFLICT(key) DO UPDATE SET value=excluded.value, updated=excluded.updated";
    sqlite3_stmt *st = NULL;
    char          now[AQ_ISO_LEN];
    bool          ok;

    aq_time_iso(now, sizeof(now), 0U, 1U);
    ok = (sqlite3_prepare_v2(app->db, SQL, -1, &st, NULL) == SQLITE_OK);
    if (ok) { ok = (sqlite3_bind_text(st, 1, key, -1, NULL) == SQLITE_OK); }
    if (ok) { ok = (sqlite3_bind_text(st, 2, val, -1, NULL) == SQLITE_OK); }
    if (ok) { ok = (sqlite3_bind_text(st, 3, now, -1, NULL) == SQLITE_OK); }
    if (ok) { ok = (sqlite3_step(st) == SQLITE_DONE); }
    (void)sqlite3_finalize(st);
    return ok;
}

static bool db_get_setting(const aqweb_t *app, const char *key, char *out, size_t cap)
{
    sqlite3_stmt *st = NULL;
    bool          ok;
    aq_buf_t      b;

    ok = (sqlite3_prepare_v2(app->db, "SELECT value FROM web_settings WHERE key=?",
                             -1, &st, NULL) == SQLITE_OK);
    if (ok) { ok = (sqlite3_bind_text(st, 1, key, -1, NULL) == SQLITE_OK); }
    if (ok) { ok = (sqlite3_step(st) == SQLITE_ROW); }
    if (ok) {
        aq_buf_init(&b, out, cap);
        aq_buf_str(&b, col_text(st, 0));
        ok = aq_buf_ok(&b);
    }
    (void)sqlite3_finalize(st);
    return ok;
}

/* ------------------------------------------------------------------ */
/* MQTT -> cache -> WebSocket                                          */
/* ------------------------------------------------------------------ */
static void cache_put(aqweb_t *app, const char *topic, const char *json, size_t len)
{
    aqweb_cache_t *slot = NULL;
    aq_buf_t       b;
    uint32_t       i;

    for (i = 0U; (i < app->cache_len) && (slot == NULL); i++) {
        if (aq_streq(app->cache[i].topic, topic)) {
            slot = &app->cache[i];
        }
    }
    if ((slot == NULL) && (app->cache_len < AQWEB_MAX_TOPICS)) {
        slot = &app->cache[app->cache_len];
        app->cache_len++;
        aq_buf_init(&b, slot->topic, sizeof(slot->topic));
        aq_buf_str(&b, topic);
    }
    if (slot != NULL) {
        aq_buf_init(&b, slot->payload, sizeof(slot->payload));
        aq_buf_mem(&b, json, len);
        slot->len = b.len;
    }
}

/* Dong goi {"topic":"...","data":<payload>} vao s_ws. Tra ve do dai, 0 neu loi. */
static size_t wrap_msg(const char *topic, const char *json, size_t len)
{
    aq_buf_t b;
    size_t   n = 0U;
    aq_buf_init(&b, s_ws, sizeof(s_ws));
    aq_buf_str(&b, "{\"topic\":\"");
    aq_buf_str(&b, topic);          /* da kiem tra: khong co '"' va '\\' */
    aq_buf_str(&b, "\",\"data\":");
    aq_buf_mem(&b, json, len);
    aq_buf_char(&b, '}');
    if (aq_buf_ok(&b)) {
        n = b.len;
    }
    return n;
}

static void ws_broadcast(const aqweb_t *app, size_t len)
{
    struct mg_connection *c;
    if ((app->mgr != NULL) && (len > 0U)) {
        for (c = app->mgr->conns; c != NULL; c = c->next) {
            if (c->is_websocket != 0U) {
                (void)mg_ws_send(c, s_ws, len, WEBSOCKET_OP_TEXT);
            }
        }
    }
}

/* Chep payload vao s_rx; aq/sys/+ (chuoi tran) doi sang {"status":"..."}. */
static size_t load_payload(const char *topic, const void *payload, size_t len)
{
    aq_buf_t    b;
    size_t      n = 0U;
    const char *p = (const char *)payload;   /* DEV-05: void* tu libmosquitto */

    aq_buf_init(&b, s_rx, sizeof(s_rx));
    if (aq_starts_with(topic, AQ_TOPIC_SYS_PREFIX)) {
        aq_buf_str(&b, aqv_is_online(p, len) ? "{\"status\":\"online\"}"
                                            : "{\"status\":\"offline\"}");
    } else {
        aq_buf_mem(&b, p, len);
    }
    if (aq_buf_ok(&b)) {
        n = b.len;
    }
    return n;
}

void aqweb_on_mqtt(aqweb_t *app, const char *topic, const void *payload, int32_t len)
{
    cJSON *j = NULL;
    size_t n = 0U;

    if (app != NULL) {
        app->rx_count++;
        if ((payload != NULL) && (len > 0) && ((uint32_t)len <= AQWEB_MAX_PAYLOAD) &&
            aqv_topic_ok(topic)) {
            n = load_payload(topic, payload, (size_t)len);
        }
        if (n > 0U) {
            j = cJSON_ParseWithLength(s_rx, n);
        }
        if ((j == NULL) || (cJSON_IsObject(j) == 0)) {
            app->drop_count++;          /* sai hop dong -> bo, khong day len web */
            aq_log("bo goi sai hop dong tren ", (topic != NULL) ? topic : "?");
        } else {
            if (aq_streq(topic, AQ_TOPIC_ANOMALY)) {
                db_save_anomaly(app, j);
            }
            if (aq_streq(topic, AQ_TOPIC_PROFILE)) {
                const char *p = aqv_profile(json_str(j, "profile"));
                if (p != NULL) {
                    (void)db_set_setting(app, "profile", p);
                }
            }
            cache_put(app, topic, s_rx, n);
            ws_broadcast(app, wrap_msg(topic, s_rx, n));
        }
        cJSON_Delete(j);
    }
}

/* ------------------------------------------------------------------ */
/* REST API                                                            */
/* ------------------------------------------------------------------ */
static void reply_json(struct mg_connection *c, int code, cJSON *obj)
{
    if ((obj != NULL) &&
        (cJSON_PrintPreallocated(obj, s_reply, (int)sizeof(s_reply) - 8, 0) != 0)) {
        mg_http_reply(c, code, JSON_HDR, "%s\n", s_reply);
    } else {
        mg_http_reply(c, 500, JSON_HDR, "{\"error\":\"phan hoi qua lon\"}\n");
    }
    cJSON_Delete(obj);
}

static void reply_err(struct mg_connection *c, int code, const char *msg)
{
    cJSON *o = cJSON_CreateObject();
    (void)cJSON_AddStringToObject(o, "error", msg);
    reply_json(c, code, o);
}

static void api_latest(const aqweb_t *app, struct mg_connection *c)
{
    cJSON   *o = cJSON_CreateObject();
    cJSON   *topics = cJSON_AddObjectToObject(o, "topics");
    cJSON   *v;
    uint32_t i;
    for (i = 0U; i < app->cache_len; i++) {
        v = cJSON_ParseWithLength(app->cache[i].payload, app->cache[i].len);
        if (v != NULL) {
            (void)cJSON_AddItemToObject(topics, app->cache[i].topic, v);
        }
    }
    (void)cJSON_AddBoolToObject(o, "broker", app->broker_ok ? 1 : 0);
    reply_json(c, 200, o);
}

static void api_health(const aqweb_t *app, struct mg_connection *c)
{
    const struct mg_connection *x;
    uint32_t ws = 0U;
    cJSON   *o = cJSON_CreateObject();
    for (x = app->mgr->conns; x != NULL; x = x->next) {
        if (x->is_websocket != 0U) {
            ws++;
        }
    }
    (void)cJSON_AddBoolToObject(o, "broker", app->broker_ok ? 1 : 0);
    (void)cJSON_AddNumberToObject(o, "uptime_s", (double)(aq_time_mono_s() - app->started_s));
    (void)cJSON_AddNumberToObject(o, "ws_clients", (double)ws);
    (void)cJSON_AddNumberToObject(o, "mqtt_rx", (double)app->rx_count);
    (void)cJSON_AddNumberToObject(o, "mqtt_dropped", (double)app->drop_count);
    reply_json(c, 200, o);
}

/* Doc bien query vao out.
 *  - khong co bien (hoac khong co query): giu gia tri mac dinh, tra true
 *  - co bien va doc duoc: ghi vao out, tra true
 *  - co bien nhung rong / qua dai / ma hoa hong: tra false -> 400 */
static bool query_var(const struct mg_http_message *hm, const char *name, char *out, size_t cap)
{
    char     tmp[VAR_LEN];
    aq_buf_t b;
    bool     ok = true;
    int      n = mg_http_get_var(&hm->query, name, tmp, sizeof(tmp));
    if (n > 0) {
        aq_buf_init(&b, out, cap);
        aq_buf_str(&b, tmp);
        ok = aq_buf_ok(&b);
    } else if ((n == -1) || (n == -4)) {
        /* -1: khong co query, -4: khong co bien nay -> dung mac dinh */
    } else {
        ok = false;
    }
    return ok;
}

static void api_history(const aqweb_t *app, struct mg_connection *c, const struct mg_http_message *hm)
{
    char          metric[VAR_LEN] = "pm25";
    char          hbuf[VAR_LEN] = "24";
    char          since[AQ_ISO_LEN];
    char          sql[320];
    const char   *col;
    uint32_t      hours = 0U;
    sqlite3_stmt *st = NULL;
    aq_buf_t      q;

    bool          args_ok = query_var(hm, "metric", metric, sizeof(metric));

    if (!query_var(hm, "hours", hbuf, sizeof(hbuf))) {
        args_ok = false;
    }
    col = aqv_metric(metric);   /* chi nhan ten cot trong danh sach trang */

    if ((!args_ok) || (col == NULL)) {
        reply_err(c, 400, "metric khong hop le");
    } else if (!aqv_parse_u32(hbuf, AQV_HOURS_MIN, AQV_HOURS_MAX, &hours)) {
        reply_err(c, 400, "hours phai trong 1..168");
    } else {
        aq_time_iso(since, sizeof(since), hours * 3600U, 0U);
        /* <= 24 h: tung phut; > 24 h: trung binh 10 phut (cat ts "YYYY-MM-DDTHH:M"). */
        aq_buf_init(&q, sql, sizeof(sql));
        if (hours <= 24U) {
            aq_buf_str(&q, "SELECT substr(ts,1,16), ");
            aq_buf_str(&q, col);
            aq_buf_str(&q, " FROM " AQ_DB_TABLE_MINUTE " WHERE ts >= ? AND ");
            aq_buf_str(&q, col);
            aq_buf_str(&q, " IS NOT NULL ORDER BY ts");
        } else {
            aq_buf_str(&q, "SELECT substr(ts,1,15)||'0', avg(");
            aq_buf_str(&q, col);
            aq_buf_str(&q, ") FROM " AQ_DB_TABLE_MINUTE " WHERE ts >= ? AND ");
            aq_buf_str(&q, col);
            aq_buf_str(&q, " IS NOT NULL GROUP BY substr(ts,1,15) ORDER BY 1");
        }
        if (!aq_buf_ok(&q) ||
            (sqlite3_prepare_v2(app->db, sql, -1, &st, NULL) != SQLITE_OK) ||
            (sqlite3_bind_text(st, 1, since, -1, NULL) != SQLITE_OK)) {
            reply_err(c, 503, "chua co bang du lieu phut (sensor_service)");
        } else {
            cJSON *o = cJSON_CreateObject();
            cJSON *pts;
            (void)cJSON_AddStringToObject(o, "metric", col);
            (void)cJSON_AddNumberToObject(o, "hours", (double)hours);
            pts = cJSON_AddArrayToObject(o, "points");
            while (sqlite3_step(st) == SQLITE_ROW) {
                cJSON *p = cJSON_CreateArray();
                (void)cJSON_AddItemToArray(p, cJSON_CreateString(col_text(st, 0)));
                (void)cJSON_AddItemToArray(p, cJSON_CreateNumber(sqlite3_column_double(st, 1)));
                (void)cJSON_AddItemToArray(pts, p);
            }
            reply_json(c, 200, o);
        }
        (void)sqlite3_finalize(st);
    }
}

static void api_anomalies(const aqweb_t *app, struct mg_connection *c, const struct mg_http_message *hm)
{
    static const char SQL[] =
        "SELECT id,ts,model,score,cause,cause_vi,confidence,evidence,feedback"
        " FROM anomaly_events ORDER BY id DESC LIMIT ?";
    char          lbuf[VAR_LEN] = "50";
    uint32_t      limit = 50U;
    sqlite3_stmt *st = NULL;

    if ((!query_var(hm, "limit", lbuf, sizeof(lbuf))) ||
        (!aqv_parse_u32(lbuf, 1U, AQV_LIMIT_MAX, &limit))) {
        limit = 50U;
    }
    if ((sqlite3_prepare_v2(app->db, SQL, -1, &st, NULL) != SQLITE_OK) ||
        (sqlite3_bind_int(st, 1, (int)limit) != SQLITE_OK)) {
        reply_err(c, 500, "loi DB");
    } else {
        cJSON *o = cJSON_CreateObject();
        cJSON *arr = cJSON_AddArrayToObject(o, "events");
        while (sqlite3_step(st) == SQLITE_ROW) {
            cJSON *e = cJSON_CreateObject();
            cJSON *ev = cJSON_Parse(col_text(st, 7));
            (void)cJSON_AddNumberToObject(e, "id", (double)sqlite3_column_int(st, 0));
            (void)cJSON_AddStringToObject(e, "ts", col_text(st, 1));
            (void)cJSON_AddStringToObject(e, "model", col_text(st, 2));
            (void)cJSON_AddNumberToObject(e, "score", sqlite3_column_double(st, 3));
            (void)cJSON_AddStringToObject(e, "cause", col_text(st, 4));
            (void)cJSON_AddStringToObject(e, "cause_vi", col_text(st, 5));
            (void)cJSON_AddNumberToObject(e, "confidence", sqlite3_column_double(st, 6));
            if (ev == NULL) {
                ev = cJSON_CreateArray();
            }
            (void)cJSON_AddItemToObject(e, "evidence", ev);
            if (sqlite3_column_type(st, 8) == SQLITE_NULL) {
                (void)cJSON_AddNullToObject(e, "feedback");
            } else {
                (void)cJSON_AddBoolToObject(e, "feedback", (sqlite3_column_int(st, 8) != 0) ? 1 : 0);
            }
            (void)cJSON_AddItemToArray(arr, e);
        }
        reply_json(c, 200, o);
    }
    (void)sqlite3_finalize(st);
}

/* POST {"id":3,"correct":true} - nhan "dung/sai" de khoi AI huan luyen lai */
static void api_feedback(const aqweb_t *app, struct mg_connection *c, const struct mg_http_message *hm)
{
    cJSON        *j = cJSON_ParseWithLength(hm->body.buf, hm->body.len);
    const cJSON  *id = cJSON_GetObjectItemCaseSensitive(j, "id");
    const cJSON  *ok = cJSON_GetObjectItemCaseSensitive(j, "correct");
    sqlite3_stmt *st = NULL;
    bool          done = false;

    if ((cJSON_IsNumber(id) == 0) || (cJSON_IsBool(ok) == 0) || (id->valueint < 1)) {
        reply_err(c, 400, "can {\"id\":so,\"correct\":true|false}");
    } else {
        done = (sqlite3_prepare_v2(app->db, "UPDATE anomaly_events SET feedback=? WHERE id=?",
                                   -1, &st, NULL) == SQLITE_OK);
        if (done) { done = (sqlite3_bind_int(st, 1, (cJSON_IsTrue(ok) != 0) ? 1 : 0) == SQLITE_OK); }
        if (done) { done = (sqlite3_bind_int(st, 2, id->valueint) == SQLITE_OK); }
        if (done) { done = (sqlite3_step(st) == SQLITE_DONE); }
        if (done) { done = (sqlite3_changes(app->db) > 0); }
        if (done) {
            cJSON *o = cJSON_CreateObject();
            (void)cJSON_AddBoolToObject(o, "ok", 1);
            reply_json(c, 200, o);
        } else {
            reply_err(c, 404, "khong co su kien");
        }
        (void)sqlite3_finalize(st);
    }
    cJSON_Delete(j);
}

static void api_profile_get(const aqweb_t *app, struct mg_connection *c)
{
    char     cur[32] = "binh_thuong";
    cJSON   *o = cJSON_CreateObject();
    cJSON   *all;
    uint32_t i;
    if (!db_get_setting(app, "profile", cur, sizeof(cur))) {
        aq_buf_t b;
        aq_buf_init(&b, cur, sizeof(cur));
        aq_buf_str(&b, "binh_thuong");
    }
    (void)cJSON_AddStringToObject(o, "profile", cur);
    all = cJSON_AddArrayToObject(o, "allowed");
    for (i = 0U; i < aqv_profile_count(); i++) {
        (void)cJSON_AddItemToArray(all, cJSON_CreateString(aqv_profile_at(i)));
    }
    reply_json(c, 200, o);
}

/* Publish mot chuoi JSON; true neu libmosquitto nhan vao hang doi. */
static bool publish(const aqweb_t *app, const char *topic, const char *msg, int qos, bool retain)
{
    size_t n = aq_strnlen(msg, AQWEB_MAX_PAYLOAD);
    return (mosquitto_publish(app->mosq, NULL, topic, (int)n, msg, qos, retain) == MOSQ_ERR_SUCCESS);
}

/* POST {"profile":"tre_em"} -> publish aq/config/profile (retain) + SQLite */
static void api_profile_set(const aqweb_t *app, struct mg_connection *c, const struct mg_http_message *hm)
{
    cJSON      *j = cJSON_ParseWithLength(hm->body.buf, hm->body.len);
    const char *valid = aqv_profile(json_str(j, "profile"));
    char        now[AQ_ISO_LEN];
    char        msg[192];
    cJSON      *m;

    if (valid == NULL) {
        reply_err(c, 400, "profile khong hop le");
    } else if (!app->broker_ok) {
        reply_err(c, 503, "mat ket noi broker, chua doi profile");
    } else {
        aq_time_iso(now, sizeof(now), 0U, 1U);
        m = cJSON_CreateObject();
        (void)cJSON_AddStringToObject(m, "ts", now);
        (void)cJSON_AddStringToObject(m, "profile", valid);
        (void)cJSON_AddStringToObject(m, "source", "web_service");
        if ((cJSON_PrintPreallocated(m, msg, (int)sizeof(msg), 0) == 0) ||
            !publish(app, AQ_TOPIC_PROFILE, msg, AQ_QOS_PROFILE, AQ_RETAIN_PROFILE != 0)) {
            reply_err(c, 503, "publish that bai");
        } else {
            cJSON *o = cJSON_CreateObject();
            (void)db_set_setting(app, "profile", valid);
            (void)cJSON_AddStringToObject(o, "profile", valid);
            (void)cJSON_AddBoolToObject(o, "published", 1);
            reply_json(c, 200, o);
        }
        cJSON_Delete(m);
    }
    cJSON_Delete(j);
}

/* POST /api/ota/check -> aq/ota/cmd {"cmd":"check"} (QoS 1, KHONG retain) */
static void api_ota_check(const aqweb_t *app, struct mg_connection *c)
{
    char     now[AQ_ISO_LEN];
    char     msg[96];
    aq_buf_t b;

    if (!app->broker_ok) {
        reply_err(c, 503, "mat ket noi broker");
    } else {
        aq_time_iso(now, sizeof(now), 0U, 1U);
        aq_buf_init(&b, msg, sizeof(msg));
        aq_buf_str(&b, "{\"ts\":\"");
        aq_buf_str(&b, now);
        aq_buf_str(&b, "\",\"cmd\":\"check\"}");
        if (!aq_buf_ok(&b) || !publish(app, AQ_TOPIC_OTA_CMD, msg, AQ_QOS_OTA_CMD, false)) {
            reply_err(c, 503, "publish that bai");
        } else {
            cJSON *o = cJSON_CreateObject();
            (void)cJSON_AddBoolToObject(o, "sent", 1);
            reply_json(c, 202, o);
        }
    }
}

/* Gui ngay ban moi nhat cua moi topic cho client vua mo WebSocket. */
static void ws_send_snapshot(const aqweb_t *app, struct mg_connection *c)
{
    uint32_t i;
    size_t   n;
    for (i = 0U; i < app->cache_len; i++) {
        n = wrap_msg(app->cache[i].topic, app->cache[i].payload, app->cache[i].len);
        if (n > 0U) {
            (void)mg_ws_send(c, s_ws, n, WEBSOCKET_OP_TEXT);
        }
    }
}

static bool route(const struct mg_http_message *hm, const char *method, const char *uri)
{
    return (mg_strcmp(hm->method, mg_str(method)) == 0) && mg_match(hm->uri, mg_str(uri), NULL);
}

static void handle_http(aqweb_t *app, struct mg_connection *c, struct mg_http_message *hm)
{
    if (mg_match(hm->uri, mg_str("/ws"), NULL)) {
        mg_ws_upgrade(c, hm, NULL);
    } else if (route(hm, "GET", "/api/latest")) {
        api_latest(app, c);
    } else if (route(hm, "GET", "/api/health")) {
        api_health(app, c);
    } else if (route(hm, "GET", "/api/history")) {
        api_history(app, c, hm);
    } else if (route(hm, "GET", "/api/anomalies")) {
        api_anomalies(app, c, hm);
    } else if (route(hm, "POST", "/api/anomalies/feedback")) {
        api_feedback(app, c, hm);
    } else if (route(hm, "GET", "/api/profile")) {
        api_profile_get(app, c);
    } else if (route(hm, "POST", "/api/profile")) {
        api_profile_set(app, c, hm);
    } else if (route(hm, "POST", "/api/ota/check")) {
        api_ota_check(app, c);
    } else if (mg_match(hm->uri, mg_str("/api/#"), NULL)) {
        reply_err(c, 404, "khong co API nay");
    } else {
        struct mg_http_serve_opts opts = {0};
        opts.root_dir = s_web_root;
        mg_http_serve_dir(c, hm, &opts);
    }
}

void aqweb_http_handler(struct mg_connection *c, int ev, void *ev_data)
{
    aqweb_t *app = (aqweb_t *)c->fn_data;     /* DEV-05: API callback cua mongoose */

    if (ev == MG_EV_HTTP_MSG) {
        handle_http(app, c, (struct mg_http_message *)ev_data);   /* DEV-05 */
    } else if (ev == MG_EV_WS_OPEN) {
        ws_send_snapshot(app, c);
    } else {
        /* MG_EV_WS_MSG va su kien khac: trinh duyet chi nghe, lenh di qua REST */
    }
}
