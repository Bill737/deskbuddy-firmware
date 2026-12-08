/*
 * 桌寶 DeskBuddy —— 階段 1～3：表情與感測、音訊、雲端對話（ESP-IDF 5.2+，C 語言）
 *
 * 流程：
 *   沒人            -> 睜眼，隨機眨眼
 *   有人、安靜      -> 閉眼、嘴巴往下
 *   有人在說話      -> 嘴巴隨音量開合，錄音即時上傳；很大聲 -> 睜眼笑
 *   說完            -> 等伺服器回覆（睜眼、一字嘴）
 *   播放回覆        -> 嘴巴隨播放音量開合
 *   回覆結束        -> 依伺服器給的情緒顯示 2 秒（開心 / 難過 / 正常），再回到有人或沒人
 */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "esp_log.h"
#include "app.h"
#include "display.h"
#include "audio.h"
#include "net.h"

static const char *TAG = "deskbuddy";

volatile state_t   g_state = S_IDLE;
volatile emotion_t g_emotion = EMO_NORMAL;
volatile int       g_mouth_h = 3;
volatile int64_t   g_loud_until = 0;
volatile int64_t   g_after_until = 0;

int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static uint32_t rand_range(uint32_t lo, uint32_t hi) { return lo + esp_random() % (hi - lo + 1); }

static int mean_abs(const int16_t *p, int n)
{
    int64_t s = 0;
    for (int i = 0; i < n; i++) s += p[i] < 0 ? -p[i] : p[i];
    return (int)(s / n);
}

/* 音量 -> 嘴巴高度（3～16）*/
static int level_to_h(int level, int lo, int hi)
{
    if (level <= lo) return 3;
    int h = 3 + (level - lo) * 13 / (hi - lo);
    return h > 16 ? 16 : h;
}

/* ================= 收音與判斷說話 ================= */
static void audio_task(void *arg)
{
    static int16_t chunk[CHUNK];
    static int16_t preroll[PREROLL][CHUNK];
    int pr_idx = 0, pr_count = 0, voiced = 0, silence_ms = 0, total_ms = 0;
    int64_t wait_since = 0, last_log = 0;

    while (true) {
        if (audio_read_mono16(chunk, CHUNK, 100) < CHUNK) continue;
        int level = mean_abs(chunk, CHUNK);
        int64_t t = now_ms();
        state_t st = g_state;

        if (st == S_PRESENT) {
            /* 持續把最近 300 ms 存起來，確認開始說話時一併送出 */
            memcpy(preroll[pr_idx], chunk, sizeof(chunk));
            pr_idx = (pr_idx + 1) % PREROLL;
            if (pr_count < PREROLL) pr_count++;

            voiced = level > VOICE_THRESH ? voiced + 1 : 0;
            if (t - last_log > 500) {            /* 看這個數字來調 VOICE_THRESH */
                last_log = t;
                ESP_LOGI(TAG, "音量=%d", level);
            }
            if (voiced >= 2 && net_connected()) {
                net_reset_reply();
                int start = (pr_idx - pr_count + PREROLL) % PREROLL;
                for (int i = 0; i < pr_count; i++)
                    net_send_audio(preroll[(start + i) % PREROLL], CHUNK);
                total_ms = pr_count * CHUNK_MS;
                silence_ms = 0;
                pr_count = 0;
                voiced = 0;
                g_state = S_LISTENING;
                ESP_LOGI(TAG, "開始說話，上傳中");
            }
        } else if (st == S_LISTENING) {
            net_send_audio(chunk, CHUNK);
            total_ms += CHUNK_MS;
            silence_ms = level > VOICE_THRESH ? 0 : silence_ms + CHUNK_MS;
            g_mouth_h = (g_mouth_h * 2 + level_to_h(level, VOICE_THRESH, LEVEL_MAX)) / 3;
            if (level > LOUD_LEVEL) g_loud_until = t + 1000;
            if (silence_ms >= END_SILENCE_MS || total_ms >= MAX_UTTERANCE_MS) {
                net_send_end();
                wait_since = t;
                g_state = S_WAITING;
                ESP_LOGI(TAG, "說完（%d ms），等回覆", total_ms);
            }
        } else if (st == S_WAITING) {
            if (t - wait_since > REPLY_TIMEOUT_MS) {
                ESP_LOGW(TAG, "等回覆逾時");
                g_state = S_PRESENT;
            }
        } else {
            pr_count = 0;                        /* 播放中與沒人時，不收音 */
            voiced = 0;
        }
    }
}

/* ================= 播放回覆 ================= */
static void play_task(void *arg)
{
    static int16_t buf[CHUNK];

    while (true) {
        state_t st = g_state;
        if (st != S_WAITING && st != S_SPEAKING) {
            net_recv_audio(buf, CHUNK, 20);      /* 不在等回覆時，收到的資料直接丟掉 */
            continue;
        }
        size_t n = net_recv_audio(buf, CHUNK, 50);
        if (n > 0) {
            g_state = S_SPEAKING;
            g_mouth_h = (g_mouth_h * 2 + level_to_h(mean_abs(buf, n), 0, 8000)) / 3;
            audio_write_mono16(buf, n);
        } else if (net_reply_done()) {
            if (st == S_SPEAKING) {
                g_mouth_h = 3;
                g_after_until = now_ms() + AFTER_HOLD_MS;
                g_state = S_AFTER;
            } else {
                g_state = S_PRESENT;             /* 伺服器沒有要說的話 */
            }
        }
    }
}

/* ================= 感測器 ================= */
static void sensors_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << PIN_SENSOR_L) | (1ULL << PIN_SENSOR_R),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,        /* 沒接線時固定讀到 HIGH（沒人）*/
    };
    gpio_config(&io);
}

/* ================= 主程式：感測器與臉 ================= */
void app_main(void)
{
    display_init();
    sensors_init();
    audio_init();
    net_init();

    xTaskCreate(audio_task, "audio", 6144, NULL, 5, NULL);
    xTaskCreate(play_task, "play", 4096, NULL, 5, NULL);

    int cur = -1, cur_h = -1;
    int64_t last_l = -100000, last_r = -100000;
    int64_t next_blink = now_ms() + rand_range(2000, 5000);
    bool blinking = false, was_present = false;

    ESP_LOGI(TAG, "start");
    while (true) {
        int64_t t = now_ms();

        /* --- 感測器：左右各一，離開後保持 HOLD_MS --- */
        if (gpio_get_level(PIN_SENSOR_L) == SENSOR_ACTIVE) last_l = t;
        if (gpio_get_level(PIN_SENSOR_R) == SENSOR_ACTIVE) last_r = t;
        bool seen_l = (t - last_l) < HOLD_MS;
        bool seen_r = (t - last_r) < HOLD_MS;
        bool present = seen_l || seen_r;
        if (present != was_present) {
            was_present = present;
            if (present) {
                ESP_LOGI(TAG, "有人（%s）", seen_l && seen_r ? "正前方" : (seen_l ? "左邊" : "右邊"));
            } else {
                ESP_LOGI(TAG, "沒人");
            }
        }

        /* --- 狀態切換（對話中的狀態由 audio_task / play_task 管）--- */
        state_t st = g_state;
        if (present && st == S_IDLE)        g_state = S_PRESENT;
        else if (!present && st == S_PRESENT) g_state = S_IDLE;
        else if (st == S_AFTER && t >= g_after_until) g_state = present ? S_PRESENT : S_IDLE;
        st = g_state;

        /* --- 依狀態決定臉 --- */
        face_t want = FACE_OPEN;
        int h = 0;
        if (st != S_IDLE) blinking = false;
        switch (st) {
        case S_IDLE:
            if (t >= next_blink) {
                blinking = !blinking;
                next_blink = t + (blinking ? 150 : rand_range(2000, 5000));
            }
            want = blinking ? FACE_BLINK : FACE_OPEN;
            break;
        case S_PRESENT:
            want = FACE_DETECT;
            break;
        case S_LISTENING:
            if (t < g_loud_until) { want = FACE_HAPPY; }
            else { want = FACE_TALK; h = g_mouth_h; }
            break;
        case S_WAITING:
            want = FACE_NORMAL;
            break;
        case S_SPEAKING:
            want = FACE_TALK; h = g_mouth_h;
            break;
        case S_AFTER:
            want = g_emotion == EMO_HAPPY ? FACE_HAPPY : (g_emotion == EMO_SAD ? FACE_SAD : FACE_NORMAL);
            break;
        }
        if ((int)want != cur || (want == FACE_TALK && h != cur_h)) {
            display_show(want, h);
            cur = (int)want;
            cur_h = h;
        }

        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
