// ST7789 320x240 panel. It shares SPI pins 40/41/38 with the SX1262, so we drive it through the
// same SPIClass as the radio (target.cpp) and every transfer happens on the main loop task.
#include <Arduino.h>
#include <SPI.h>
#include <lvgl.h>
#include "hal.h"
#include "target.h"

extern uint32_t g_perf_us[12];   // main.cpp, console "perf"

namespace hal {

static constexpr int W = 320, H = 240;
static constexpr uint32_t SPI_HZ = 40000000;
static constexpr int BUF_LINES = 40;
static const SPISettings kSpi(SPI_HZ, MSBFIRST, SPI_MODE0);

static void cmd(uint8_t c, const uint8_t* data = nullptr, size_t n = 0) {
  shared_spi.beginTransaction(kSpi);
  digitalWrite(PIN_TFT_CS, LOW);
  digitalWrite(PIN_TFT_DC, LOW);
  shared_spi.write(c);
  if (n) {
    digitalWrite(PIN_TFT_DC, HIGH);
    shared_spi.writeBytes(data, n);
  }
  digitalWrite(PIN_TFT_CS, HIGH);
  shared_spi.endTransaction();
}

static void set_window(int x1, int y1, int x2, int y2) {
  uint8_t ca[4] = {(uint8_t)(x1 >> 8), (uint8_t)x1, (uint8_t)(x2 >> 8), (uint8_t)x2};
  uint8_t ra[4] = {(uint8_t)(y1 >> 8), (uint8_t)y1, (uint8_t)(y2 >> 8), (uint8_t)y2};
  cmd(0x2A, ca, 4);
  cmd(0x2B, ra, 4);
}

// Copy of the panel in PSRAM for console screenshots. It exists from the first screenshot on: every
// flush pays a copy for it, which no one needs away from a developer's desk.
static uint16_t* g_shadow;
const uint16_t* framebuffer() {
  if (!g_shadow && (g_shadow = (uint16_t*)heap_caps_calloc(W * H, 2, MALLOC_CAP_SPIRAM))) {
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    lv_obj_invalidate(lv_layer_sys());
    lv_refr_now(nullptr);
  }
  return g_shadow;
}

static void flush_cb(lv_display_t* disp, const lv_area_t* a, uint8_t* px) {
  int w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
  uint32_t t0 = micros();
  if (g_shadow)
    for (int y = 0; y < h; y++) memcpy(&g_shadow[(a->y1 + y) * W + a->x1], px + y * w * 2, w * 2);
  set_window(a->x1, a->y1, a->x2, a->y2);
  shared_spi.beginTransaction(kSpi);
  digitalWrite(PIN_TFT_CS, LOW);
  digitalWrite(PIN_TFT_DC, LOW);
  shared_spi.write(0x2C);
  digitalWrite(PIN_TFT_DC, HIGH);
  shared_spi.writePixels(px, w * h * 2);   // swaps to the panel's big-endian RGB565
  digitalWrite(PIN_TFT_CS, HIGH);
  shared_spi.endTransaction();
  g_perf_us[8] += micros() - t0;
  lv_display_flush_ready(disp);
}

static uint8_t g_level = 0;

void backlight(uint8_t value) {
  // The backlight driver counts pulses on its enable pin: 16 steps, each pulse dims one step.
  const uint8_t steps = 16;
  if (value > steps) value = steps;
  if (value == 0) {
    digitalWrite(PIN_TFT_BL, LOW);
    delay(3);
    g_level = 0;
    return;
  }
  if (g_level == 0) {
    digitalWrite(PIN_TFT_BL, HIGH);
    g_level = steps;
    delayMicroseconds(30);
  }
  int from = steps - g_level, to = steps - value;
  int num = (steps + to - from) % steps;
  for (int i = 0; i < num; i++) {
    digitalWrite(PIN_TFT_BL, LOW);
    digitalWrite(PIN_TFT_BL, HIGH);
  }
  g_level = value;
}

void display_begin() {
  pinMode(PIN_TFT_CS, OUTPUT);
  digitalWrite(PIN_TFT_CS, HIGH);
  pinMode(PIN_TFT_DC, OUTPUT);
  pinMode(PIN_TFT_BL, OUTPUT);
  pinMode(39, OUTPUT);           // SD card chip select: keep it off the bus
  digitalWrite(39, HIGH);

  cmd(0x01); delay(120);         // software reset
  cmd(0x11); delay(120);         // sleep out
  const uint8_t colmod = 0x55;   // 16 bit/pixel
  cmd(0x3A, &colmod, 1);
  // Voltages and gamma from LVGL's ST7789 driver (the TFT_eSPI values LilyGo's examples use),
  // rather than whatever the panel's reset defaults happen to be.
  static const uint8_t gctrl = 0x44, vcoms = 0x24, vrhs = 0x13, gamma_curve = 0x01;
  static const uint8_t pwctrl1[] = {0xA4, 0xA1}, ramctrl[] = {0x00, 0xC0};
  static const uint8_t pvgam[] = {0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x32, 0x44, 0x42, 0x06, 0x0E, 0x12, 0x14, 0x17};
  static const uint8_t nvgam[] = {0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x31, 0x54, 0x47, 0x0E, 0x1C, 0x17, 0x1B, 0x1E};
  cmd(0xB7, &gctrl, 1);
  cmd(0xBB, &vcoms, 1);
  cmd(0xC3, &vrhs, 1);
  cmd(0xD0, pwctrl1, 2);
  cmd(0xB0, ramctrl, 2);
  cmd(0xE0, pvgam, sizeof pvgam);
  cmd(0xE1, nvgam, sizeof nvgam);
  cmd(0x26, &gamma_curve, 1);
  const uint8_t madctl = 0x60;   // MX|MV: landscape, connector on the left as on the T-Deck
  cmd(0x36, &madctl, 1);
  cmd(0x21);                     // inversion on (IPS panel)
  cmd(0x13);                     // normal display
  // Clear to black before the backlight comes on.
  set_window(0, 0, W - 1, H - 1);
  static uint16_t black[W];
  memset(black, 0, sizeof black);
  shared_spi.beginTransaction(kSpi);
  digitalWrite(PIN_TFT_CS, LOW);
  digitalWrite(PIN_TFT_DC, LOW);
  shared_spi.write(0x2C);
  digitalWrite(PIN_TFT_DC, HIGH);
  for (int y = 0; y < H; y++) shared_spi.writeBytes((uint8_t*)black, sizeof black);
  digitalWrite(PIN_TFT_CS, HIGH);
  shared_spi.endTransaction();
  cmd(0x29);                     // display on

  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return millis(); });
  lv_display_t* d = lv_display_create(W, H);
  lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
  // One buffer for the whole screen, in PSRAM: a redraw is rendered in one pass instead of six 40-line
  // strips (each strip runs every draw callback again), and 51 KB of internal RAM stay free for Wi-Fi
  // and Bluetooth. The flush is blocking and SPI copies through its FIFO, so neither a second buffer
  // nor DMA-capable memory is needed.
  size_t bytes = W * H * 2;
  void* b1 = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
  if (!b1) { bytes = W * BUF_LINES * 2; b1 = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL); }
  lv_display_set_buffers(d, b1, nullptr, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(d, flush_cb);
}
}  // namespace hal
