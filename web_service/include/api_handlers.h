/*
 * api_handlers.h - REST API + WebSocket cua web_service (Nguoi 4)
 *
 * web_service lam 3 viec:
 *   1. Nghe toan bo aq/# tu Mosquitto, kiem tra JSON, giu ban moi nhat
 *      cua tung topic va day ngay sang trinh duyet qua WebSocket (/ws).
 *   2. Tra loi REST API: du lieu moi nhat, lich su (doc SQLite), su kien
 *      bat thuong, profile, kiem tra cap nhat model.
 *   3. Ghi cac thay doi cau hinh (profile) vao SQLite va publish lai len
 *      aq/config/profile (retain) de display/ai tu cap nhat.
 */
#ifndef API_HANDLERS_H
#define API_HANDLERS_H

#include <stdbool.h>
#include <stddef.h>
#include <time.h>
#include <sqlite3.h>
#include <mosquitto.h>
#include "mongoose.h"

/* Bang du lieu 1 phut do sensor_service (Nguoi 2) ghi vao airguard.db.
 * Ten bang/cot phai khop db_storage.c cua Nguoi 2. */
#ifndef AQ_DB_TABLE_MINUTE
#define AQ_DB_TABLE_MINUTE "sensor_minute"
#endif

#define AQWEB_MAX_TOPICS     16
#define AQWEB_MAX_PAYLOAD    4096

typedef struct {
    char   topic[64];
    char  *payload;   /* JSON da kiem tra hop le, cap phat dong */
    time_t rx_time;
} aqweb_cache_t;

typedef struct {
    struct mg_mgr     *mgr;
    struct mosquitto  *mosq;
    sqlite3           *db;
    bool               broker_ok;
    time_t             started;
    unsigned long      rx_count;
    unsigned long      drop_count;   /* goi tin sai JSON / qua lon */
    aqweb_cache_t      cache[AQWEB_MAX_TOPICS];
    size_t             cache_len;
} aqweb_t;

/* Khoi tao: mo SQLite (WAL), tao bang rieng cua web neu chua co. */
int  aqweb_init(aqweb_t *app, const char *db_path);
void aqweb_free(aqweb_t *app);

/* Goi tu callback libmosquitto khi co tin nhan moi. */
void aqweb_on_mqtt(aqweb_t *app, const char *topic,
                   const void *payload, int len);

/* Handler su kien cua mongoose (HTTP + WebSocket). fn_data = aqweb_t*. */
void aqweb_http_handler(struct mg_connection *c, int ev, void *ev_data);

/* Thu muc chua index.html / app.js */
void aqweb_set_web_root(const char *root);

/* Thoi gian hien tai dang ISO 8601 +07:00 (theo TZ cua may). */
void aqweb_now_iso(char *buf, size_t n);

#endif /* API_HANDLERS_H */
