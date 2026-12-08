#pragma once
#include <stdint.h>
#include <stdbool.h>

/* ================= 腳位 ================= */
#define PIN_SDA          8     /* 1.3 吋 OLED */
#define PIN_SCL          9
#define PIN_SENSOR_L     2     /* Flying Fish 左 */
#define PIN_SENSOR_R     41    /* Flying Fish 右 */
#define PIN_I2S_BCLK     47    /* 麥克風與功放共用 */
#define PIN_I2S_WS       48    /* 麥克風與功放共用 */
#define PIN_I2S_MIC_SD   1     /* INMP441 SD  -> ESP32 */
#define PIN_I2S_SPK_DIN  43    /* ESP32 -> MAX98357A DIN */

/* ================= 網路（改成你自己的）================= */
#define WIFI_SSID    "YOUR_WIFI_NAME"
#define WIFI_PASS    "YOUR_WIFI_PASSWORD"
#define SERVER_URI   "wss://deskbuddy-server-qazh.onrender.com"   /* Render WebSocket backend */
#define DEVICE_TOKEN "change-me-to-a-long-random-string"      /* 要和 Render 上的 DEVICE_TOKEN 一樣 */

/* ================= 偵測與說話參數 ================= */
#define OLED_ADDR        0x3C
#define SENSOR_ACTIVE    0        /* Flying Fish 偵測到物體時輸出 LOW；邏輯反了改成 1 */
#define HOLD_MS          1500     /* 物體離開後多久才算沒人 */

#define SAMPLE_RATE      16000
#define CHUNK            320      /* 一次處理 320 個取樣 = 20 ms */
#define CHUNK_MS         20
#define PREROLL          15       /* 開始說話前保留 300 ms，避免吃掉第一個字 */
#define VOICE_THRESH     300      /* 說話門檻（平均絕對值），依序列埠數值調整 */
#define LOUD_LEVEL       4000     /* 超過算很大聲 -> 睜眼笑 */
#define LEVEL_MAX        6000     /* 嘴巴張到最大的音量 */
#define END_SILENCE_MS   800      /* 靜音多久算一句話說完 */
#define MAX_UTTERANCE_MS 10000    /* 一句話最長 10 秒 */
#define REPLY_TIMEOUT_MS 20000    /* 等伺服器回覆的上限 */
#define AFTER_HOLD_MS    2000     /* 說完後維持情緒表情的時間 */
#define SPK_VOLUME_PCT   60       /* 喇叭音量 0～100 */

/* ================= 共用狀態 ================= */
typedef enum {
    S_IDLE,       /* 沒人：睜眼、隨機眨眼 */
    S_PRESENT,    /* 有人、安靜：閉眼嘴往下 */
    S_LISTENING,  /* 有人在說話：嘴巴隨音量開合，錄音上傳中 */
    S_WAITING,    /* 說完了，等伺服器回覆 */
    S_SPEAKING,   /* 播放回覆，嘴巴隨播放音量開合 */
    S_AFTER       /* 說完後短暫維持情緒表情 */
} state_t;

typedef enum { EMO_NORMAL, EMO_HAPPY, EMO_SAD } emotion_t;

extern volatile state_t   g_state;
extern volatile emotion_t g_emotion;
extern volatile int       g_mouth_h;
extern volatile int64_t   g_loud_until;
extern volatile int64_t   g_after_until;

int64_t now_ms(void);
