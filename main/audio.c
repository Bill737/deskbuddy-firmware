/* I2S 全雙工：INMP441 收音 + MAX98357A 播放，兩者共用 BCLK 與 WS */
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "app.h"
#include "audio.h"

#define MIC_SHIFT 14      /* INMP441 為 24 位元左對齊；右移 14 位等於放大 4 倍後取 16 位元 */
#define FRAMES    256

static const char *TAG = "audio";
static i2s_chan_handle_t tx, rx;

void audio_init(void)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    chan_cfg.auto_clear = true;          /* 沒資料時播靜音，不會有雜音 */
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &tx, &rx));

    i2s_std_config_t std_cfg = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = PIN_I2S_BCLK,
            .ws   = PIN_I2S_WS,
            .dout = PIN_I2S_SPK_DIN,
            .din  = PIN_I2S_MIC_SD,
        },
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(rx, &std_cfg));
    ESP_ERROR_CHECK(i2s_channel_enable(tx));
    ESP_ERROR_CHECK(i2s_channel_enable(rx));
    ESP_LOGI(TAG, "I2S ready, %d Hz", SAMPLE_RATE);
}

size_t audio_read_mono16(int16_t *out, size_t samples, uint32_t timeout_ms)
{
    static int32_t raw[FRAMES * 2];      /* 立體聲，INMP441 的 L/R 接 GND -> 資料在左聲道 */
    size_t done = 0;
    while (done < samples) {
        size_t frames = samples - done > FRAMES ? FRAMES : samples - done;
        size_t bytes = 0;
        if (i2s_channel_read(rx, raw, frames * 8, &bytes, timeout_ms) != ESP_OK) break;
        size_t got = bytes / 8;
        for (size_t i = 0; i < got; i++) {
            int32_t s = raw[2 * i] >> MIC_SHIFT;
            if (s > 32767) s = 32767;
            if (s < -32768) s = -32768;
            out[done + i] = (int16_t)s;
        }
        done += got;
        if (got == 0) break;
    }
    return done;
}

void audio_write_mono16(const int16_t *in, size_t samples)
{
    static int32_t out[FRAMES * 2];
    size_t done = 0;
    while (done < samples) {
        size_t frames = samples - done > FRAMES ? FRAMES : samples - done;
        for (size_t i = 0; i < frames; i++) {
            int32_t s = ((int32_t)in[done + i] * SPK_VOLUME_PCT / 100) << 16;
            out[2 * i] = s;              /* 左右聲道送一樣的資料 */
            out[2 * i + 1] = s;
        }
        size_t written = 0;
        i2s_channel_write(tx, out, frames * 8, &written, portMAX_DELAY);
        done += frames;
    }
}
