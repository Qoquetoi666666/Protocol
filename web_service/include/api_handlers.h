/*
 * api_handlers.h - REST API + WebSocket cua web_service
 * Tuan thu MISRA C:2012 (xem docs/MISRA_C.md).
 *
 * web_service lam 3 viec:
 *   1. Nghe toan bo aq/# tu Mosquitto, kiem tra JSON, giu ban moi nhat
 *      cua tung topic va day ngay sang trinh duyet qua WebSocket (/ws).
 *   2. Tra loi REST API: du lieu moi nhat, lich su (doc SQLite), su kien
 *      bat thuong, profile, kiem tra cap nhat model.
 *   3. Ghi thay doi profile vao SQLite va publish aq/config/profile (retain).
 *
 * Khong cap phat dong trong ma web_service: moi bo dem la tinh, kich thuoc co dinh.
 */
#ifndef API_HANDLERS_H
#define API_HANDLERS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sqlite3.h>
#include <mosquitto.h>
#include "mongoose.h"
#include "web_validate.h"

/* Bang du lieu 1 phut do sensor_service ghi vao airguard.db. */
#ifndef AQ_DB_TABLE_MINUTE
#define AQ_DB_TABLE_MINUTE "sensor_minute"
#endif

#define AQWEB_MAX_TOPICS   16U
#define AQWEB_MAX_PAYLOAD  4096U         /* payload JSON toi da (byte)       */
#define AQWEB_REPLY_MAX    131072U       /* phan hoi REST lon nhat (history) */

typedef struct {
    char   topic[AQV_TOPIC_MAX];
    char   payload[AQWEB_MAX_PAYLOAD + 1U];
    size_t len;
} aqweb_cache_t;

typedef struct {
    struct mg_mgr    *mgr;
    struct mosquitto *mosq;
    sqlite3          *db;
    bool              broker_ok;
    uint32_t          started_s;
    uint32_t          rx_count;
    uint32_t          drop_count;   /* goi tin sai JSON / qua lon / topic la */
    aqweb_cache_t     cache[AQWEB_MAX_TOPICS];
    uint32_t          cache_len;
} aqweb_t;

/* Mo SQLite (WAL), tao bang rieng cua web neu chua co. 0 = thanh cong. */
int32_t aqweb_init(aqweb_t *app, const char *db_path);
void    aqweb_free(aqweb_t *app);

/* Goi tu callback libmosquitto khi co tin nhan moi. */
void aqweb_on_mqtt(aqweb_t *app, const char *topic, const void *payload, int32_t len);

/* Handler su kien cua mongoose (HTTP + WebSocket). c->fn_data = aqweb_t*. */
void aqweb_http_handler(struct mg_connection *c, int ev, void *ev_data);

/* Thu muc chua index.html / app.js */
void aqweb_set_web_root(const char *root);

/* Ghi log ra stderr (journald thu lai) - khong dung <stdio.h>. */
void aq_log(const char *a, const char *b);

#endif /* API_HANDLERS_H */
