/*
 * web_service/main.c - Web server nhung + cau noi MQTT <-> WebSocket
 * MISRA C:2012 - deviation xem docs/MISRA_C.md
 *
 * Mot luong duy nhat, khong can mutex:
 *     while (!stop) {
 *         mg_mgr_poll(&mgr, 50);        // HTTP / WebSocket, cho toi da 50 ms
 *         mosquitto_loop(mosq, 0, 1);   // MQTT, khong chan
 *     }
 *
 * Chay: aq-web [-l http://0.0.0.0:8080] [-b localhost] [-p 1883]
 *              [-d data/airguard.db] [-r web_service/static]
 */
#include <signal.h>   /* DEV-03: nhan SIGTERM tu systemd */
#include <unistd.h>

#include "api_handlers.h"
#include "aq_time.h"
#include "aq_topics.h"

#define SERVICE_TOPIC   AQ_TOPIC_SYS_PREFIX "web_service"
#define POLL_MS         50
#define BACKOFF_MAX_S   30U

typedef struct {
    const char *listen;
    const char *host;
    const char *db;
    const char *root;
    uint32_t    port;
} web_cfg_t;

static volatile sig_atomic_t s_stop = 0;
static aqweb_t               s_app;      /* ~66 KB cache: de tinh, khong tren stack */
static struct mg_mgr         s_mgr;

static void on_signal(int sig)
{
    (void)sig;
    s_stop = 1;
}

static void on_connect(struct mosquitto *m, void *ud, int rc)
{
    aqweb_t *app = (aqweb_t *)ud;            /* DEV-05: user data cua libmosquitto */
    if (rc != 0) {
        aq_log("broker tu choi ket noi", NULL);
    } else {
        app->broker_ok = true;
        /* Nghe toan bo cay aq/# voi QoS 1 */
        if (mosquitto_subscribe(m, NULL, AQ_TOPIC_ALL, 1) != MOSQ_ERR_SUCCESS) {
            aq_log("subscribe that bai", NULL);
        }
        if (mosquitto_publish(m, NULL, SERVICE_TOPIC, 6, "online",
                              AQ_QOS_SYS, AQ_RETAIN_SYS != 0) != MOSQ_ERR_SUCCESS) {
            aq_log("khong bao duoc online", NULL);
        }
        aq_log("da ket noi broker, subscribe " AQ_TOPIC_ALL, NULL);
    }
}

static void on_disconnect(struct mosquitto *m, void *ud, int rc)
{
    aqweb_t *app = (aqweb_t *)ud;            /* DEV-05 */
    (void)m;
    (void)rc;
    app->broker_ok = false;
    aq_log("mat ket noi broker", NULL);
}

static void on_message(struct mosquitto *m, void *ud, const struct mosquitto_message *msg)
{
    (void)m;
    aqweb_on_mqtt((aqweb_t *)ud, msg->topic, msg->payload, (int32_t)msg->payloadlen);  /* DEV-05 */
}

/* Doc tham so dong lenh. false neu sai cu phap. */
static bool parse_args(int argc, char *argv[], web_cfg_t *cfg)
{
    bool ok = true;
    int  opt = getopt(argc, argv, "l:b:p:d:r:");
    while ((opt != -1) && ok) {
        switch (opt) {
        case 'l':
            cfg->listen = optarg;
            break;
        case 'b':
            cfg->host = optarg;
            break;
        case 'p':
            ok = aqv_parse_u32(optarg, 1U, 65535U, &cfg->port);
            break;
        case 'd':
            cfg->db = optarg;
            break;
        case 'r':
            cfg->root = optarg;
            break;
        default:
            ok = false;
            break;
        }
        if (ok) {
            opt = getopt(argc, argv, "l:b:p:d:r:");
        }
    }
    return ok;
}

static void install_signals(void)
{
    struct sigaction sa = {0};
    struct sigaction ign = {0};
    sa.sa_handler = &on_signal;
    ign.sa_handler = SIG_IGN;
    (void)sigemptyset(&sa.sa_mask);
    (void)sigemptyset(&ign.sa_mask);
    (void)sigaction(SIGINT, &sa, NULL);
    (void)sigaction(SIGTERM, &sa, NULL);
    (void)sigaction(SIGPIPE, &ign, NULL);
}

static bool mqtt_setup(aqweb_t *app)
{
    bool ok = false;
    app->mosq = mosquitto_new("aq-web_service", true, app);
    if (app->mosq != NULL) {
        /* Last Will: web_service chet dot ngot -> broker tu bao "offline" (retain) */
        ok = (mosquitto_will_set(app->mosq, SERVICE_TOPIC, 7, "offline",
                                 AQ_QOS_SYS, AQ_RETAIN_SYS != 0) == MOSQ_ERR_SUCCESS);
        mosquitto_connect_callback_set(app->mosq, &on_connect);
        mosquitto_disconnect_callback_set(app->mosq, &on_disconnect);
        mosquitto_message_callback_set(app->mosq, &on_message);
    }
    return ok;
}

/* Vong lap chinh. Ket noi lai broker theo backoff 1, 2, 4 ... 30 s. */
static void run_loop(aqweb_t *app, const web_cfg_t *cfg)
{
    bool     sock_up = false;
    uint32_t next_retry = 0U;
    uint32_t backoff = 1U;
    int      rc;

    while (s_stop == 0) {
        mg_mgr_poll(&s_mgr, POLL_MS);
        if ((!sock_up) && (aq_time_mono_s() >= next_retry)) {
            rc = mosquitto_connect(app->mosq, cfg->host, (int)cfg->port, AQ_MQTT_KEEPALIVE_S);
            if (rc == MOSQ_ERR_SUCCESS) {
                sock_up = true;
                backoff = 1U;
            } else {
                next_retry = aq_time_mono_s() + backoff;
                backoff = (backoff < BACKOFF_MAX_S) ? (backoff * 2U) : BACKOFF_MAX_S;
            }
        }
        if (sock_up) {
            rc = mosquitto_loop(app->mosq, 0, 1);
            if ((rc != MOSQ_ERR_SUCCESS) && (rc != MOSQ_ERR_NO_CONN)) {
                app->broker_ok = false;
                sock_up = false;
                next_retry = aq_time_mono_s() + 1U;
            }
        }
    }
}

static void shutdown_mqtt(aqweb_t *app)
{
    if (app->broker_ok) {
        (void)mosquitto_publish(app->mosq, NULL, SERVICE_TOPIC, 7, "offline",
                                AQ_QOS_SYS, AQ_RETAIN_SYS != 0);
        (void)mosquitto_loop(app->mosq, 100, 1);
        (void)mosquitto_disconnect(app->mosq);
    }
    mosquitto_destroy(app->mosq);
    app->mosq = NULL;
}

int main(int argc, char *argv[])
{
    int       status = 1;
    web_cfg_t cfg = {
        "http://0.0.0.0:8080", AQ_MQTT_HOST_DEFAULT, "data/airguard.db",
        "web_service/static", AQ_MQTT_PORT_DEFAULT
    };

    if (!parse_args(argc, argv, &cfg)) {
        aq_log("dung: aq-web [-l url] [-b host] [-p port] [-d db] [-r static]", NULL);
    } else if (aqweb_init(&s_app, cfg.db) != 0) {
        aq_log("khoi tao that bai", NULL);
    } else {
        install_signals();
        aqweb_set_web_root(cfg.root);
        mg_mgr_init(&s_mgr);
        s_app.mgr = &s_mgr;
        if (mg_http_listen(&s_mgr, cfg.listen, &aqweb_http_handler, &s_app) == NULL) {
            aq_log("khong mo duoc cong ", cfg.listen);
        } else if ((mosquitto_lib_init() != MOSQ_ERR_SUCCESS) || !mqtt_setup(&s_app)) {
            aq_log("khoi tao libmosquitto that bai", NULL);
        } else {
            aq_log("HTTP ", cfg.listen);
            run_loop(&s_app, &cfg);
            aq_log("dang dung...", NULL);
            shutdown_mqtt(&s_app);
            status = 0;
        }
        (void)mosquitto_lib_cleanup();
        mg_mgr_free(&s_mgr);
        aqweb_free(&s_app);
    }
    return status;
}
