/*
 * WiFi + WebSocket 用戶端
 *
 * 通訊協定（自訂，簡單版）：
 *   ESP32 -> 伺服器   二進位：PCM 16 位元、16 kHz、單聲道的錄音
 *                     文字 "END"：這句話說完了
 *   伺服器 -> ESP32   文字 "E:happy" / "E:sad" / "E:normal"：回答的情緒
 *                     二進位：回覆語音（同樣的 PCM 格式）
 *                     文字 "DONE"：回覆送完了
 */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_websocket_client.h"
#include "esp_crt_bundle.h"
#include "app.h"
#include "net.h"

#define RX_BUF_BYTES (48 * 1024)

static const char *TAG = "net";
static esp_websocket_client_handle_t ws;
static StreamBufferHandle_t rx_buf;
static volatile bool reply_done;
static bool ws_started;

static void ws_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_websocket_event_data_t *d = (esp_websocket_event_data_t *)data;
    switch (id) {
    case WEBSOCKET_EVENT_CONNECTED:
        ESP_LOGI(TAG, "伺服器已連線");
        break;
    case WEBSOCKET_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "伺服器斷線，會自動重連");
        break;
    case WEBSOCKET_EVENT_DATA:
        if (d->op_code == 0x2) {                       /* 二進位：語音 */
            xStreamBufferSend(rx_buf, d->data_ptr, d->data_len, pdMS_TO_TICKS(2000));
        } else if (d->op_code == 0x1) {                /* 文字：控制訊息 */
            const char *p = d->data_ptr;
            int n = d->data_len;
            if (n == 4 && !memcmp(p, "DONE", 4)) {
                reply_done = true;
            } else if (n > 2 && !memcmp(p, "E:", 2)) {
                if (n == 7 && !memcmp(p + 2, "happy", 5))      g_emotion = EMO_HAPPY;
                else if (n == 5 && !memcmp(p + 2, "sad", 3))   g_emotion = EMO_SAD;
                else                                           g_emotion = EMO_NORMAL;
            }
        }
        break;
    default:
        break;
    }
}

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi 斷線，重連中");
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ESP_LOGI(TAG, "WiFi 已連線");
        if (!ws_started) {
            ws_started = true;
            esp_websocket_client_start(ws);
        }
    }
}

void net_init(void)
{
    rx_buf = xStreamBufferCreate(RX_BUF_BYTES, 1);

    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wcfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL));

    wifi_config_t sta = { 0 };
    strncpy((char *)sta.sta.ssid, WIFI_SSID, sizeof(sta.sta.ssid) - 1);
    strncpy((char *)sta.sta.password, WIFI_PASS, sizeof(sta.sta.password) - 1);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));

    esp_websocket_client_config_t cfg = {
        .uri = SERVER_URI,                               /* wss:// 會自動走 TLS */
        .crt_bundle_attach = esp_crt_bundle_attach,      /* 用內建的根憑證驗證 Render 的憑證 */
        .headers = "Authorization: Bearer " DEVICE_TOKEN "\r\n",
        .buffer_size = 4096,
        .reconnect_timeout_ms = 3000,                    /* Render 休眠時，重連會順便把它叫醒 */
        .network_timeout_ms = 15000,
        .ping_interval_sec = 20,
    };
    ws = esp_websocket_client_init(&cfg);
    esp_websocket_register_events(ws, WEBSOCKET_EVENT_ANY, ws_event, NULL);

    ESP_ERROR_CHECK(esp_wifi_start());
}

bool net_connected(void) { return ws && esp_websocket_client_is_connected(ws); }

void net_send_audio(const int16_t *pcm, size_t samples)
{
    if (net_connected())
        esp_websocket_client_send_bin(ws, (const char *)pcm, samples * 2, pdMS_TO_TICKS(1000));
}

void net_send_end(void)
{
    if (net_connected())
        esp_websocket_client_send_text(ws, "END", 3, pdMS_TO_TICKS(1000));
}

void net_reset_reply(void)
{
    reply_done = false;
    g_emotion = EMO_NORMAL;
}

bool net_reply_done(void) { return reply_done; }

size_t net_recv_audio(int16_t *out, size_t max_samples, uint32_t timeout_ms)
{
    static bool has_carry;               /* 網路封包可能切在取樣中間，多出的 1 byte 留到下次 */
    static uint8_t carry;
    uint8_t *dst = (uint8_t *)out;
    size_t off = 0;
    if (has_carry) { dst[0] = carry; off = 1; has_carry = false; }
    size_t got = xStreamBufferReceive(rx_buf, dst + off, max_samples * 2 - off, pdMS_TO_TICKS(timeout_ms));
    size_t total = off + got;
    if (total & 1) { carry = dst[total - 1]; has_carry = true; total--; }
    return total / 2;
}
