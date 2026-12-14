/*
 * fake_publisher.c - Ban JSON gia lap dung hop dong MQTT len Mosquitto
 * Giup cac khoi test song song khi chua co phan cung.
 *
 * Build: gcc -O2 -I../common/include -o fake_publisher fake_publisher.c -lmosquitto -lm
 * Chay : ./fake_publisher [-b host] [-p port] [-s binh_thuong|nau_an|dong_nguoi]
 *        [-n so_chu_ky] [-t chu_ky_ms]
 *
 * Moi chu ky (mac dinh 5 s) publish aq/sensor/raw; moi 12 chu ky publish
 * aq/sensor/minute, aq/forecast, aq/state; kich ban "nau_an" va
 * "dong_nguoi" tao them aq/anomaly de test giao dien canh bao.
 */
#define _GNU_SOURCE
#include <math.h>
#include <mosquitto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "aq_topics.h"

static void now_iso(char *b, size_t n)
{
    time_t t = time(NULL);
    struct tm tm;
    char z[8];
    localtime_r(&t, &tm);
    strftime(b, n, "%Y-%m-%dT%H:%M:%S", &tm);
    strftime(z, sizeof z, "%z", &tm);
    size_t l = strlen(b);
    snprintf(b + l, n - l, "%c%c%c:%c%c", z[0], z[1], z[2], z[3], z[4]);
}

static int pub(struct mosquitto *m, const char *topic, const char *json, int qos, int retain)
{
    int rc = mosquitto_publish(m, NULL, topic, (int)strlen(json), json, qos, retain);
    printf("%-18s %s\n", topic, json);
    return rc;
}

/* Muc theo bang muc 5 (chi dung de gia lap aq/state). */
static int level_pm25(double v)
{
    const double b[] = {9.0, 35.4, 55.4, 125.4, 225.4};
    for (int i = 0; i < 5; i++) if (v <= b[i]) return i + 1;
    return 6;
}
static int level_co2(double v)
{
    const double b[] = {799, 1000, 1500, 2000, 5000};
    for (int i = 0; i < 5; i++) if (v <= b[i]) return i + 1;
    return 6;
}

int main(int argc, char **argv)
{
    const char *host = AQ_MQTT_HOST_DEFAULT, *scen = "binh_thuong";
    int port = AQ_MQTT_PORT_DEFAULT, n = -1, period_ms = 5000, opt;
    setvbuf(stdout, NULL, _IOLBF, 0);   /* in tung dong ngay, ke ca khi qua pipe */
    while ((opt = getopt(argc, argv, "b:p:s:n:t:")) != -1) {
        if (opt == 'b') host = optarg;
        else if (opt == 'p') port = atoi(optarg);
        else if (opt == 's') scen = optarg;
        else if (opt == 'n') n = atoi(optarg);
        else if (opt == 't') period_ms = atoi(optarg);
    }

    mosquitto_lib_init();
    struct mosquitto *m = mosquitto_new("aq-fake-publisher", true, NULL);
    mosquitto_will_set(m, AQ_TOPIC_SYS_PREFIX "fake_publisher", 7, "offline", 1, 1);
    if (mosquitto_connect(m, host, port, AQ_MQTT_KEEPALIVE_S) != MOSQ_ERR_SUCCESS) {
        fprintf(stderr, "khong ket noi duoc %s:%d\n", host, port);
        return 1;
    }
    mosquitto_loop_start(m);
    pub(m, AQ_TOPIC_SYS_PREFIX "fake_publisher", "online", 1, 1);

    srand((unsigned)time(NULL));
    double pm25 = 12, pm10 = 20, co2 = 650, temp = 27.0, rh = 60;
    char ts[40], js[1024];
    int alerted = 0, prev_level = 0;

    for (int k = 0; n < 0 || k < n; k++) {
        double noise = ((rand() % 100) - 50) / 100.0;
        if (!strcmp(scen, "nau_an") && k >= 3) {        /* PM2.5 tang vot, nhiet am tang */
            pm25 = fmin(pm25 * 1.35, 160); pm10 = pm25 * 1.3; temp += 0.15; rh += 0.5;
        } else if (!strcmp(scen, "dong_nguoi") && k >= 3) { /* CO2 tang deu */
            co2 = fmin(co2 + 40, 2200); rh += 0.2;
        }
        now_iso(ts, sizeof ts);
        snprintf(js, sizeof js,
                 "{\"ts\":\"%s\",\"pm1\":%.1f,\"pm25\":%.1f,\"pm10\":%.1f,\"co2\":%.0f,"
                 "\"temp\":%.1f,\"rh\":%.1f,\"flags\":{\"pms_ok\":true,\"scd_ok\":true}}",
                 ts, pm25 * 0.7, pm25 + noise, pm10 + noise, co2 + noise * 10, temp, rh);
        pub(m, AQ_TOPIC_SENSOR_RAW, js, AQ_QOS_SENSOR_RAW, 0);

        /* aq/state: display_service chi publish khi cap do doi (retain). */
        int lv = level_pm25(pm25), lc = level_co2(co2);
        int L = lv > lc ? lv : lc;
        if (L != prev_level) {
            char st[256];
            snprintf(st, sizeof st,
                     "{\"ts\":\"%s\",\"level\":%d,\"worst\":\"%s\",\"alert\":\"%s\"}",
                     ts, L, lv >= lc ? "pm25" : "co2", L >= 3 ? "ALERT" : "NORMAL");
            pub(m, AQ_TOPIC_STATE, st, AQ_QOS_STATE, AQ_RETAIN_STATE);
            prev_level = L;
        }
        if (k % 12 == 0 || n > 0) {
            pub(m, AQ_TOPIC_SENSOR_MINUTE, js, AQ_QOS_SENSOR_MINUTE, 0);
            snprintf(js, sizeof js,
                     "{\"ts\":\"%s\",\"model\":\"forecast-v1.2.0\",\"horizon_min\":[30,60],"
                     "\"pm25\":[%.1f,%.1f],\"co2\":[%.0f,%.0f],\"p_exceed\":{\"pm25\":%.2f,\"co2\":%.2f}}",
                     ts, pm25 * 1.1, pm25 * 1.2, co2 + 60, co2 + 120,
                     fmin(pm25 / 60.0, 0.99), fmin(co2 / 1500.0, 0.99));
            pub(m, AQ_TOPIC_FORECAST, js, AQ_QOS_FORECAST, 0);
        }
        if (!alerted && !strcmp(scen, "nau_an") && pm25 > 40) {
            snprintf(js, sizeof js,
                     "{\"ts\":\"%s\",\"model\":\"anomaly-v1.0.3\",\"score\":0.87,\"is_anomaly\":true,"
                     "\"cause\":\"nau_an\",\"cause_vi\":\"Nấu ăn / chiên rán\",\"confidence\":0.74,"
                     "\"evidence\":[\"pm25 tăng 4x trong 6 phút\",\"temp +1.8°C\",\"rh +7%%\"]}", ts);
            pub(m, AQ_TOPIC_ANOMALY, js, AQ_QOS_ANOMALY, 0);
            alerted = 1;
        }
        if (!alerted && !strcmp(scen, "dong_nguoi") && co2 > 1100) {
            snprintf(js, sizeof js,
                     "{\"ts\":\"%s\",\"model\":\"anomaly-v1.0.3\",\"score\":0.71,\"is_anomaly\":true,"
                     "\"cause\":\"dong_nguoi\",\"cause_vi\":\"Đông người / thiếu thông gió\",\"confidence\":0.66,"
                     "\"evidence\":[\"co2 +40 ppm/chu kỳ\",\"pm25 ổn định\"]}", ts);
            pub(m, AQ_TOPIC_ANOMALY, js, AQ_QOS_ANOMALY, 0);
            alerted = 1;
        }
        usleep((useconds_t)period_ms * 1000);
    }
    pub(m, AQ_TOPIC_SYS_PREFIX "fake_publisher", "offline", 1, 1);
    usleep(200000);
    mosquitto_disconnect(m);
    mosquitto_loop_stop(m, false);
    mosquitto_destroy(m);
    mosquitto_lib_cleanup();
    return 0;
}
