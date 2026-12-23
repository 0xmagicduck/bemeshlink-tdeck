// Developer console on USB serial: drive the UI and grab screenshots from a laptop (tools/tdeck.py).
#include <Arduino.h>
#include <lvgl.h>
#include "hal.h"
#include "ui/ui.h"
#include "core/sys.h"
#include "core/power.h"
#include "core/sys_logic.h"
#include "core/sound.h"

extern uint32_t g_perf_us[12], g_perf_loops, g_perf_max_us;

namespace hal {

static char line[96];
static uint8_t len;

static void dump_shot() {
  static const char* b64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const uint8_t* p = (const uint8_t*)framebuffer();
  if (!p) { Serial.println("@@ERR no framebuffer"); return; }
  const size_t n = 320 * 240 * 2;
  Serial.printf("\n@@SHOT 320 240 %u\n", (unsigned)n);
  char out[77];
  int o = 0;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
    out[o++] = b64[(v >> 18) & 63];
    out[o++] = b64[(v >> 12) & 63];
    out[o++] = i + 1 < n ? b64[(v >> 6) & 63] : '=';
    out[o++] = i + 2 < n ? b64[v & 63] : '=';
    if (o >= 76) { out[o] = 0; Serial.println(out); o = 0; }
  }
  if (o) { out[o] = 0; Serial.println(out); }
  Serial.println("@@END");
}

static uint32_t key_code(const char* s) {
  if (!strcmp(s, "enter")) return LV_KEY_ENTER;
  if (!strcmp(s, "esc") || !strcmp(s, "back")) return LV_KEY_ESC;
  if (!strcmp(s, "next") || !strcmp(s, "down")) return LV_KEY_NEXT;
  if (!strcmp(s, "prev") || !strcmp(s, "up")) return LV_KEY_PREV;
  if (!strcmp(s, "left")) return LV_KEY_LEFT;
  if (!strcmp(s, "right")) return LV_KEY_RIGHT;
  if (!strcmp(s, "bs")) return LV_KEY_BACKSPACE;
  return (uint8_t)s[0];
}

static void run(char* cmd) {
  char* arg = strchr(cmd, ' ');
  if (arg) *arg++ = 0;
  if (!strcmp(cmd, "shot")) dump_shot();
  else if (!strcmp(cmd, "key") && arg) inject_key(key_code(arg));
  else if (!strcmp(cmd, "type") && arg) for (char* c = arg; *c; c++) inject_key((uint8_t)*c);
  else if (!strcmp(cmd, "tap") && arg) { int x, y; if (sscanf(arg, "%d %d", &x, &y) == 2) inject_touch(x, y); }
  else if (!strcmp(cmd, "open") && arg) ui::open(arg);
  else if (!strcmp(cmd, "home")) ui::home();
  else if (!strcmp(cmd, "info"))
    Serial.printf("@@INFO version=%s rev=%s heap=%u psram=%u app=%s\n", sys::version(), sys::git_rev(),
                  sys::free_heap(), sys::free_psram(), ui::current() ? ui::current()->id : "home");
  else if (!strcmp(cmd, "power")) {
    if (arg && !strncmp(arg, "fake ", 5)) power::debug_fake_mv(atoi(arg + 5));
    Serial.printf("@@ADC raw=%d cal_mv=%u\n", analogRead(4), (unsigned)analogReadMilliVolts(4) * 2);
    Serial.printf("@@POWER mv=%u pct=%u charging=%d usb=%d min=%d eco=%d screen=%d cpu=%u reset=%d up=%lu\n",
                  power::battery_mv(), power::battery_percent(), power::charging(), power::on_usb(),
                  power::minutes_left(), power::eco(), power::screen_on(), (unsigned)getCpuFrequencyMhz(),
                  (int)esp_reset_reason(), millis() / 1000);
  }
  else if (!strcmp(cmd, "diag")) {
    sys::Diag d = sys::diag();
    Serial.printf("@@DIAG reset=%d (%s) up=%u heap=%u heap_min=%u psram=%u psram_min=%u\n", d.reset_reason,
                  syslogic::reset_text(d.reset_reason), d.uptime_s, d.heap_free, d.heap_min, d.psram_free, d.psram_min);
    if (d.crash) {
      Serial.printf("@@CRASH task=%s pc=0x%08x elf=%s bt=", d.crash_task, d.crash_pc, d.crash_elf);
      for (int i = 0; i < d.crash_depth; i++) Serial.printf(" 0x%08x", d.crash_bt[i]);
      Serial.println();
    }
  }
  else if (!strcmp(cmd, "sound") && arg) sound_hw::play(atoi(arg) ? sound::tone(atoi(arg)) : sound::jingle(), sound::volume());
  else if (!strcmp(cmd, "perf")) {
    static uint32_t at;
    uint32_t ms = millis() - at;
    at = millis();
    Serial.printf("@@PERF ms=%lu loops=%lu max_us=%lu mesh=%lu iface=%lu sensors=%lu api=%lu net=%lu power=%lu ui=%lu lvgl=%lu flush=%lu heap_int=%u largest=%u\n",
                  ms, g_perf_loops, g_perf_max_us, g_perf_us[0], g_perf_us[1], g_perf_us[2], g_perf_us[3], g_perf_us[4],
                  g_perf_us[5], g_perf_us[6], g_perf_us[7], g_perf_us[8], (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    memset(g_perf_us, 0, sizeof g_perf_us);
    g_perf_loops = g_perf_max_us = 0;
  }
  else if (!strcmp(cmd, "reboot")) power::reboot();
  else { Serial.printf("@@ERR unknown '%s'\n", cmd); return; }
  Serial.println("@@OK");
}

void console_loop() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') { line[len] = 0; if (len) run(line); len = 0; }
    else if (len < sizeof line - 1) line[len++] = c;
  }
}
}  // namespace hal
