/*
 * aq_topics.h - Hop dong topic MQTT cua AirGuard (aq-monitor)
 *
 * Nguoi phu trach: Nguoi 4 (Le Xuan Huan) - giao thuc truyen tin & giam sat.
 * Nguon: "So do khoi May do chat luong khong khi AI", muc 4.
 *
 * Quy tac:
 *  - Moi dich vu CHI noi chuyen voi nhau qua cac topic duoi day.
 *  - Muon them/doi topic: sua file nay va bao ca nhom.
 *  - Payload la JSON UTF-8; thoi gian ISO 8601 co mui gio +07:00;
 *    don vi co dinh: ug/m3, ppm, do C, %RH; ten truong viet thuong, khong dau.
 */
#ifndef AQ_TOPICS_H
#define AQ_TOPICS_H

/* ---- 7 topic chinh da chot trong so do khoi ------------------------- */
#define AQ_TOPIC_SENSOR_RAW     "aq/sensor/raw"      /* sensor_service, 5 s          */
#define AQ_TOPIC_SENSOR_MINUTE  "aq/sensor/minute"   /* sensor_service, 60 s         */
#define AQ_TOPIC_STATE          "aq/state"           /* display_service, retain      */
#define AQ_TOPIC_FORECAST       "aq/forecast"        /* ai_service, 60 s             */
#define AQ_TOPIC_ANOMALY        "aq/anomaly"         /* ai_service, khi co su kien   */
#define AQ_TOPIC_PROFILE        "aq/config/profile"  /* web_service, retain          */
#define AQ_TOPIC_OTA_STATUS     "aq/ota/status"      /* ota_agent, retain            */

/* ---- Topic bo sung (de xuat cua Nguoi 4, can nhom xac nhan) ---------- */
/* Lenh "Kiem tra cap nhat" tu web gui sang ota_agent. KHONG retain de
 * lenh cu khong bi phat lai moi khi ota_agent khoi dong lai.            */
#define AQ_TOPIC_OTA_CMD        "aq/ota/cmd"
/* Trang thai song/chet cua tung dich vu: "online" khi ket noi,
 * "offline" do broker tu phat qua Last Will khi dich vu mat ket noi.    */
#define AQ_TOPIC_SYS_PREFIX     "aq/sys/"
#define AQ_TOPIC_SYS_WILDCARD   "aq/sys/+"
#define AQ_TOPIC_ALL            "aq/#"

/* ---- QoS / retain thong nhat --------------------------------------- */
/* QoS 0: mat 1 mau 5 s khong anh huong (mau sau se thay the).
 * QoS 1: du lieu dau vao AI, su kien, cau hinh - khong duoc mat.        */
#define AQ_QOS_SENSOR_RAW     0
#define AQ_QOS_SENSOR_MINUTE  1
#define AQ_QOS_STATE          1
#define AQ_QOS_FORECAST       1
#define AQ_QOS_ANOMALY        1
#define AQ_QOS_PROFILE        1
#define AQ_QOS_OTA_STATUS     1
#define AQ_QOS_OTA_CMD        1
#define AQ_QOS_SYS            1

#define AQ_RETAIN_STATE       1
#define AQ_RETAIN_PROFILE     1
#define AQ_RETAIN_OTA_STATUS  1
#define AQ_RETAIN_SYS         1

/* ---- Ket noi broker ------------------------------------------------- */
#define AQ_MQTT_HOST_DEFAULT  "localhost"
#define AQ_MQTT_PORT_DEFAULT  1883
#define AQ_MQTT_KEEPALIVE_S   30

#endif /* AQ_TOPICS_H */
