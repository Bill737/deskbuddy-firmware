#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void   net_init(void);                      /* 連 WiFi，再連 WebSocket 伺服器 */
bool   net_connected(void);
void   net_send_audio(const int16_t *pcm, size_t samples);
void   net_send_end(void);                  /* 一句話說完 */
void   net_reset_reply(void);               /* 開始新一輪前清掉舊回覆 */
bool   net_reply_done(void);                /* 伺服器已送完回覆 */
size_t net_recv_audio(int16_t *out, size_t max_samples, uint32_t timeout_ms);
