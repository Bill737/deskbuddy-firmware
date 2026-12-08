/* 1.3 吋 OLED（SH1106，I2C）驅動與表情繪製 */
#include <string.h>
#include "driver/i2c_master.h"
#include "app.h"
#include "display.h"

#define W 128
#define H 64

static i2c_master_dev_handle_t oled;
static uint8_t fb[H / 8][W];

static void oled_cmds(const uint8_t *c, size_t n)
{
    uint8_t buf[8];
    buf[0] = 0x00;                       /* 控制位元組：後面是指令 */
    memcpy(buf + 1, c, n);
    i2c_master_transmit(oled, buf, n + 1, -1);
}

static void oled_flush(void)
{
    static uint8_t line[W + 1];
    line[0] = 0x40;                      /* 控制位元組：後面是顯示資料 */
    for (int p = 0; p < H / 8; p++) {
        uint8_t c[3] = { (uint8_t)(0xB0 + p), 0x02, 0x10 };   /* SH1106 欄位偏移 2 */
        oled_cmds(c, 3);
        memcpy(line + 1, fb[p], W);
        i2c_master_transmit(oled, line, W + 1, -1);
    }
}

void display_init(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = I2C_NUM_0,
        .scl_io_num = PIN_SCL,
        .sda_io_num = PIN_SDA,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus));

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = OLED_ADDR,
        .scl_speed_hz = 400000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dev_cfg, &oled));

    static const uint8_t seq[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
        0xAD, 0x8B, 0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF,
        0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF
    };
    for (size_t i = 0; i < sizeof(seq); i++) oled_cmds(&seq[i], 1);
}

/* ===== 繪圖 ===== */
static void px(int x, int y)
{
    if (x < 0 || x >= W || y < 0 || y >= H) return;
    fb[y >> 3][x] |= (uint8_t)(1 << (y & 7));
}

static void fill_round_rect(int x, int y, int w, int h, int r)
{
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            int dx = -1, dy = -1;
            if (i < r)           dx = r - 1 - i;
            else if (i >= w - r) dx = i - (w - r);
            if (j < r)           dy = r - 1 - j;
            else if (j >= h - r) dy = j - (h - r);
            if (dx >= 0 && dy >= 0 && dx * dx + dy * dy > r * r) continue;
            px(x + i, y + j);
        }
    }
}

/* 圓環的上半或下半：下半 = 微笑，上半 = 嘴巴往下 */
static void arc(int cx, int cy, int r0, int r1, bool lower)
{
    for (int y = cy - r1; y <= cy + r1; y++) {
        for (int x = cx - r1; x <= cx + r1; x++) {
            int dx = x - cx, dy = y - cy, d = dx * dx + dy * dy;
            if (d < r0 * r0 || d > r1 * r1) continue;
            if (lower ? dy < 0 : dy > 0) continue;
            px(x, y);
        }
    }
}

static void eyes(bool open)
{
    if (open) {
        fill_round_rect(28, 10, 20, 26, 6);
        fill_round_rect(80, 10, 20, 26, 6);
    } else {
        fill_round_rect(28, 22, 20, 4, 2);
        fill_round_rect(80, 22, 20, 4, 2);
    }
}

void display_show(face_t f, int mouth_h)
{
    memset(fb, 0, sizeof(fb));
    switch (f) {
    case FACE_OPEN:   eyes(true); break;
    case FACE_BLINK:  eyes(false); break;
    case FACE_DETECT: eyes(false); arc(64, 60, 12, 14, false); break;
    case FACE_NORMAL: eyes(true);  fill_round_rect(54, 50, 20, 4, 2); break;
    case FACE_HAPPY:  eyes(true);  arc(64, 38, 12, 14, true); break;
    case FACE_SAD:    eyes(true);  arc(64, 60, 12, 14, false); break;
    case FACE_TALK: {
        int h = mouth_h < 3 ? 3 : (mouth_h > 16 ? 16 : mouth_h);
        eyes(true);
        fill_round_rect(50, 52 - h / 2, 28, h, h / 2 < 6 ? h / 2 : 6);
        break;
    }
    }
    oled_flush();
}
