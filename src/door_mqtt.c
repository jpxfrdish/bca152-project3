/*
 * door_mqtt.c - living-room only. MQTT remote control of the door servo.
 *
 * Topics (NS = MQTT_TOPIC_NAMESPACE from secrets.h):
 *   subscribe  NS/livingroom/cmd/#        (wildcard, so wrong sub-topics
 *                                          can be detected and reported)
 *   command    NS/livingroom/cmd/door     payload "UNLOCK" or "LOCK"
 *   publishes  NS/livingroom/state/door   "LOCKED" / "UNLOCKED" (retained)
 *              NS/livingroom/state/event  accepted / rejected diagnostics
 *              NS/livingroom/status       "online" / "offline" (LWT)
 *
 * The MQTT callback runs in the esp-mqtt task. It ONLY validates the
 * message and posts a command to the door queue with zero wait - no delays,
 * no servo work. door_task owns the servo and the auto-relock timer.
 */
#include "node_config.h"
#if NODE_HAS_SERVO
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include "app_shared.h"
#include "tasks.h"
#include "secrets.h"
#include "servo.h"
#include "mqtt_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"

static const char *TAG = "door";

#define BASE          MQTT_TOPIC_NAMESPACE "/" NODE_ROOM
#define T_CMD_FILTER  BASE "/cmd/#"
#define T_CMD_DOOR    BASE "/cmd/door"
#define T_STATE_DOOR  BASE "/state/door"
#define T_EVENT       BASE "/state/event"
#define T_STATUS      BASE "/status"

#define MAX_PAYLOAD   32

typedef enum { DOOR_CMD_UNLOCK, DOOR_CMD_LOCK } door_cmd_t;

static QueueHandle_t            s_cmd_queue;
static esp_mqtt_client_handle_t s_mqtt;

static void publish_event(const char *msg)
{
    if (xEventGroupGetBits(g_net_events) & EVT_MQTT_CONNECTED) {
        esp_mqtt_client_publish(s_mqtt, T_EVENT, msg, 0, 0, 0);
    }
}

static void reject(const char *why, const char *topic, int tlen, const char *data, int dlen)
{
    APP_STAT_INC(door_rejected);
    ESP_LOGW(TAG, "IGNORED command: %s (topic=%.*s payload=%.*s)",
             why, tlen, topic, dlen > MAX_PAYLOAD ? MAX_PAYLOAD : dlen, data);
    char m[96];
    snprintf(m, sizeof(m), "REJECTED: %s", why);
    publish_event(m);
}

static void handle_message(esp_mqtt_event_handle_t ev)
{
    /* 1. topic must be exactly the door command topic */
    if (ev->topic_len != (int)strlen(T_CMD_DOOR) ||
        strncmp(ev->topic, T_CMD_DOOR, ev->topic_len) != 0) {
        reject("unexpected topic", ev->topic, ev->topic_len, ev->data, ev->data_len);
        return;
    }
    /* 2. no fragmented / oversized / empty payloads */
    if (ev->total_data_len != ev->data_len || ev->data_len <= 0 || ev->data_len > MAX_PAYLOAD) {
        reject("payload empty, too long or fragmented", ev->topic, ev->topic_len, ev->data, ev->data_len);
        return;
    }
    /* 3. copy, trim whitespace, upper-case */
    char p[MAX_PAYLOAD + 1];
    int n = 0;
    for (int i = 0; i < ev->data_len; i++) {
        char c = ev->data[i];
        if (!isprint((unsigned char)c) && !isspace((unsigned char)c)) {
            reject("non-printable payload", ev->topic, ev->topic_len, ev->data, ev->data_len);
            return;
        }
        if (!isspace((unsigned char)c)) p[n++] = (char)toupper((unsigned char)c);
    }
    p[n] = '\0';

    /* 4. map payload -> command */
    door_cmd_t cmd;
    const char *code = DOOR_SHARED_CODE;
    char expected_unlock[MAX_PAYLOAD + 1];
    if (code[0]) {
        snprintf(expected_unlock, sizeof(expected_unlock), "UNLOCK:%s", code);
        for (char *q = expected_unlock; *q; q++) *q = (char)toupper((unsigned char)*q);
    } else {
        strcpy(expected_unlock, "UNLOCK");
    }

    if (strcmp(p, expected_unlock) == 0) {
        cmd = DOOR_CMD_UNLOCK;
    } else if (strcmp(p, "LOCK") == 0) {
        cmd = DOOR_CMD_LOCK;
    } else if (strncmp(p, "UNLOCK", 6) == 0) {
        reject("wrong or missing door code", ev->topic, ev->topic_len, ev->data, ev->data_len);
        return;
    } else {
        reject("unsupported payload", ev->topic, ev->topic_len, ev->data, ev->data_len);
        return;
    }

    /* 5. hand over to door_task without blocking */
    if (xQueueSend(s_cmd_queue, &cmd, 0) != pdTRUE) {
        reject("command queue full", ev->topic, ev->topic_len, ev->data, ev->data_len);
        return;
    }
    ESP_LOGI(TAG, "ACCEPTED command %s", cmd == DOOR_CMD_UNLOCK ? "UNLOCK" : "LOCK");
}

static void mqtt_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_mqtt_event_handle_t ev = data;
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        xEventGroupSetBits(g_net_events, EVT_MQTT_CONNECTED);
        ESP_LOGI(TAG, "MQTT CONNECTED - subscribing to %s", T_CMD_FILTER);
        esp_mqtt_client_subscribe(s_mqtt, T_CMD_FILTER, 1);   /* (re)subscribe every connect */
        esp_mqtt_client_publish(s_mqtt, T_STATUS, "online", 0, 1, 1);
        break;
    case MQTT_EVENT_DISCONNECTED:
        if (xEventGroupGetBits(g_net_events) & EVT_MQTT_CONNECTED) APP_STAT_INC(mqtt_disconnects);
        xEventGroupClearBits(g_net_events, EVT_MQTT_CONNECTED);
        ESP_LOGW(TAG, "MQTT DISCONNECTED - client will reconnect automatically");
        break;
    case MQTT_EVENT_SUBSCRIBED:
        ESP_LOGI(TAG, "subscribed (msg_id=%d). Ready for commands on %s", ev->msg_id, T_CMD_DOOR);
        break;
    case MQTT_EVENT_DATA:
        handle_message(ev);
        break;
    case MQTT_EVENT_ERROR:
        if (ev->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
            ESP_LOGE(TAG, "broker refused connection (code %d) - check username/password",
                     ev->error_handle->connect_return_code);
        } else {
            ESP_LOGW(TAG, "MQTT transport error (esp_err 0x%x)", ev->error_handle->esp_tls_last_esp_err);
        }
        break;
    default:
        break;
    }
}

static void set_door(bool unlocked)
{
    servo_set_angle(unlocked ? SERVO_UNLOCKED_DEG : SERVO_LOCKED_DEG);
    const char *s = unlocked ? "UNLOCKED" : "LOCKED";
    ESP_LOGI(TAG, "servo -> %d deg (%s)", unlocked ? SERVO_UNLOCKED_DEG : SERVO_LOCKED_DEG, s);
    if (xEventGroupGetBits(g_net_events) & EVT_MQTT_CONNECTED) {
        esp_mqtt_client_publish(s_mqtt, T_STATE_DOOR, s, 0, 1, 1);
    }
}

/* Owns the servo. Waits for a command OR the relock deadline. */
static void door_task(void *arg)
{
    bool       unlocked = false;
    TickType_t relock_at = 0;
    set_door(false);

    for (;;) {
        TickType_t wait = portMAX_DELAY;
        if (unlocked) {
            TickType_t now = xTaskGetTickCount();
            wait = (relock_at > now) ? (relock_at - now) : 0;
        }
        door_cmd_t cmd;
        if (xQueueReceive(s_cmd_queue, &cmd, wait) == pdTRUE) {
            if (cmd == DOOR_CMD_UNLOCK) {
                APP_STAT_INC(door_unlocks);
                relock_at = xTaskGetTickCount() + pdMS_TO_TICKS(DOOR_RELOCK_DELAY_MS);
                if (!unlocked) { unlocked = true; set_door(true); }
                ESP_LOGI(TAG, "auto-relock in %d ms", DOOR_RELOCK_DELAY_MS);
                publish_event("ACCEPTED: UNLOCK");
            } else {
                if (unlocked) { unlocked = false; set_door(false); }
                publish_event("ACCEPTED: LOCK");
            }
        } else if (unlocked) {
            ESP_LOGI(TAG, "relock delay elapsed");
            unlocked = false;
            set_door(false);
        }
    }
}

void door_start(void)
{
    ESP_ERROR_CHECK(servo_init(PIN_SERVO));
    s_cmd_queue = xQueueCreate(4, sizeof(door_cmd_t));

    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = MQTT_BROKER_URI,
        .credentials.client_id = NODE_ID,
        .credentials.username = MQTT_USERNAME[0] ? MQTT_USERNAME : NULL,
        .credentials.authentication.password = MQTT_PASSWORD[0] ? MQTT_PASSWORD : NULL,
        .session.keepalive = 15,
        .session.last_will = { .topic = T_STATUS, .msg = "offline", .qos = 1, .retain = 1 },
        .network.reconnect_timeout_ms = 3000,
        .network.timeout_ms = 5000,
    };
    if (strncmp(MQTT_BROKER_URI, "mqtts://", 8) == 0) {
        cfg.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    }
    s_mqtt = esp_mqtt_client_init(&cfg);
    esp_mqtt_client_register_event(s_mqtt, ESP_EVENT_ANY_ID, mqtt_event, NULL);

    xTaskCreate(door_task, "door", TASK_DOOR_STACK, NULL, TASK_DOOR_PRIO, NULL);

    /* Start MQTT once Wi-Fi is up; esp-mqtt then reconnects by itself. */
    xEventGroupWaitBits(g_net_events, EVT_WIFI_CONNECTED, pdFALSE, pdTRUE, portMAX_DELAY);
    esp_mqtt_client_start(s_mqtt);
    ESP_LOGI(TAG, "MQTT client started: %s  command topic: %s", MQTT_BROKER_URI, T_CMD_DOOR);
}
#endif /* NODE_HAS_SERVO */
