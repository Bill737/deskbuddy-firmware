#pragma once
#include <stddef.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"

void   audio_init(void);
/* 讀 samples 個 16 kHz 單聲道取樣，回傳實際讀到的數量 */
size_t audio_read_mono16(int16_t *out, size_t samples, uint32_t timeout_ms);
/* 播放 samples 個 16 kHz 單聲道取樣（會等到送進 DMA）*/
void   audio_write_mono16(const int16_t *in, size_t samples);
