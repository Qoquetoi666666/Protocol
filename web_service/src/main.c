/*
 * web_service/main.c - Web server nhung + cau noi MQTT <-> WebSocket
 * Nguoi 4 (Le Xuan Huan)
 *
 * Mot luong duy nhat, khong can khoa (mutex):
 *     while (!stop) {
 *         mg_mgr_poll(&mgr, 50);        // HTTP / WebSocket, cho toi da 50 ms
 *         mosquitto_loop(mosq, 0, 1);   // MQTT, khong chan
 *     }
 * Callback MQTT va handler HTTP deu chay trong cung vong lap nen dung chung
 * cache/SQLite an toan.
 *
 * Chay: ./aq-web [-l http://0.0.0.0:8080] [-b localhost] [-p 1883]
 *               [-d data/airguard.db] [-r web_service/static]
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "api_handlers.h"
#include "aq_topics.h"

#define SERVICE_NAME "web_service"

static volatile sig_atomic_t s_stop = 0;
static void on_signal(int sig) { (void)sig; s_stop = 1; }

static void on_connect(struct mosquitto *m, void *ud, int rc)
{
    aqweb_t *app = ud;
    if (rc != 0) {
        fprintf(stderr, "[web] broker tu choi ket noi: %s\n", mosquitto_connack_string(rc));
        return;
    }
    app->broker_ok = true;
    /* Nghe toan bo cay aq/# voi QoS 1 (QoS thuc te = min cua 2 phia). */
    mosquitto_subscribe(m, NULL, AQ_TOPIC_ALL, 1);
    mosquitto_publish(m, NULL, AQ_TOPIC_SYS_PREFIX SERVICE_NAME, 6, "online",
                      AQ_QOS_SYS, AQ_RETAIN_SYS);
    fprintf(stderr, "[web] da ket noi broker, subscribe %s\n", AQ_TOPIC_ALL);
}

static void on_disconnect(struct mosquitto *m, void *ud, int rc)
{
    (void)m; (void)rc;
    ((aqweb_t *)ud)->broker_ok = false;
    fprintf(stderr, "[web] mat ket noi broker (rc=%d)\n", rc);
}

static void on_message(struct mosquitto *m, void *ud, const struct mosquitto_message *msg)
{
    (void)m;
    aqweb_on_mqtt((aqweb_t *)ud, msg->topic, msg->payload, msg->payloadlen);
}

int main(int argc, char **argv)
{
    const char *listen = "http://0.0.0.0:8080";
    const char *host = AQ_MQTT_HOST_DEFAULT;
    const char *db = "data/airguard.db";
    const char *root = "web_service/static";
    int port = AQ_MQTT_PORT_DEFAULT, opt;
    time_t next_retry = 0;
    int backoff = 1;
    bool sock_up = false;   /* da mo TCP toi broker (chua chac co CONNACK) */

    while ((opt = getopt(argc, argv, "l:b:p:d:r:h")) != -1) {
        switch (opt) {
        case 'l': listen = optarg; break;
        case 'b': host = optarg; break;
        case 'p': port = atoi(optarg); break;
        case 'd': db = optarg; break;
        case 'r': root = optarg; break;
        default:
            fprintf(stderr, "dung: %s [-l url] [-b host] [-p port] [-d db] [-r static]\n", argv[0]);
            return 2;
        }
    }

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);

    aqweb_t app = {0};
    if (aqweb_init(&app, db) != 0) return 1;
    aqweb_set_web_root(root);

    struct mg_mgr mgr;
    mg_mgr_init(&mgr);
    app.mgr = &mgr;
    if (mg_http_listen(&mgr, listen, aqweb_http_handler, &app) == NULL) {
        fprintf(stderr, "[web] khong mo duoc cong %s\n", listen);
        return 1;
    }

    mosquitto_lib_init();
    app.mosq = mosquitto_new("aq-" SERVICE_NAME, true, &app);
    if (!app.mosq) { fprintf(stderr, "[web] mosquitto_new loi\n"); return 1; }
    /* Last Will: neu web_service chet dot ngot, broker tu bao "offline". */
    mosquitto_will_set(app.mosq, AQ_TOPIC_SYS_PREFIX SERVICE_NAME, 7, "offline",
                       AQ_QOS_SYS, AQ_RETAIN_SYS);
    mosquitto_connect_callback_set(app.mosq, on_connect);
    mosquitto_disconnect_callback_set(app.mosq, on_disconnect);
    mosquitto_message_callback_set(app.mosq, on_message);

    fprintf(stderr, "[web] HTTP %s | broker %s:%d | DB %s\n", listen, host, port, db);

    while (!s_stop) {
        mg_mgr_poll(&mgr, 50);

        if (!sock_up && time(NULL) >= next_retry) {
            /* Ket noi lai voi backoff 1,2,4..30 s: broker khoi dong cham
             * hon web_service van khong lam service chet. */
            int rc = mosquitto_connect(app.mosq, host, port, AQ_MQTT_KEEPALIVE_S);
            if (rc != MOSQ_ERR_SUCCESS) {
                next_retry = time(NULL) + backoff;
                backoff = backoff < 30 ? backoff * 2 : 30;
                continue;
            }
            backoff = 1;
            sock_up = true;
        }
        if (!sock_up) continue;
        int rc = mosquitto_loop(app.mosq, 0, 1);
        if (rc != MOSQ_ERR_SUCCESS && rc != MOSQ_ERR_NO_CONN) {
            app.broker_ok = false;
            sock_up = false;
            next_retry = time(NULL) + 1;
        }
    }

    fprintf(stderr, "[web] dang dung...\n");
    if (app.broker_ok) {
        mosquitto_publish(app.mosq, NULL, AQ_TOPIC_SYS_PREFIX SERVICE_NAME, 7, "offline",
                          AQ_QOS_SYS, AQ_RETAIN_SYS);
        mosquitto_loop(app.mosq, 100, 1);
        mosquitto_disconnect(app.mosq);
    }
    mosquitto_destroy(app.mosq);
    mosquitto_lib_cleanup();
    mg_mgr_free(&mgr);
    aqweb_free(&app);
    return 0;
}
