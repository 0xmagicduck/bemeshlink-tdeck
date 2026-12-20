// Speaker: MAX98357A on I2S (BCK 7, WS 5, DOUT 6). A small task renders the melody block by block;
// the clocks stop when it ends, which puts the amplifier back in standby.
#include <Arduino.h>
#include <driver/i2s.h>
#include "sound.h"

namespace sound_hw {

struct Req { const sound::Melody* m; uint8_t volume; };
static QueueHandle_t g_q;

static void task(void*) {
  i2s_config_t cfg = {};
  cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate = sound::RATE;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 6;
  cfg.dma_buf_len = 256;
  cfg.tx_desc_auto_clear = true;
  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = 7;
  pins.ws_io_num = 5;
  pins.data_out_num = 6;
  pins.data_in_num = I2S_PIN_NO_CHANGE;
  if (i2s_driver_install(I2S_NUM_0, &cfg, 0, nullptr) != ESP_OK || i2s_set_pin(I2S_NUM_0, &pins) != ESP_OK) {
    Serial.println("sound: I2S unavailable");
    vTaskDelete(nullptr);
  }
  i2s_stop(I2S_NUM_0);
  static int16_t mono[256], stereo[512];
  Req r;
  for (;;) {
    if (xQueueReceive(g_q, &r, portMAX_DELAY) != pdTRUE) continue;
    i2s_start(I2S_NUM_0);
    uint32_t pos = 0;
    int n;
    size_t wrote;
    while ((n = sound::render(*r.m, pos, mono, 256, r.volume)) > 0) {
      for (int i = 0; i < n; i++) stereo[2 * i] = stereo[2 * i + 1] = mono[i];
      i2s_write(I2S_NUM_0, stereo, n * 4, &wrote, portMAX_DELAY);
      pos += n;
      if (xQueueReceive(g_q, &r, 0) == pdTRUE) pos = 0;   // a newer request replaces this one
    }
    memset(stereo, 0, sizeof stereo);   // flush the tail through the DMA buffers before the clocks stop
    for (int i = 0; i < 7; i++) i2s_write(I2S_NUM_0, stereo, sizeof stereo, &wrote, portMAX_DELAY);
    i2s_stop(I2S_NUM_0);
  }
}

void play(const sound::Melody& m, uint8_t volume) {
  if (!m.count || !volume) return;
  if (!g_q) {
    g_q = xQueueCreate(2, sizeof(Req));
    xTaskCreatePinnedToCore(task, "sound", 4096, nullptr, 2, nullptr, 0);
  }
  Req r{&m, volume};
  xQueueSend(g_q, &r, 0);
}
}  // namespace sound_hw
