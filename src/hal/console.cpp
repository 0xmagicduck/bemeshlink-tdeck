// Developer console on USB serial: drive the UI and grab screenshots from a laptop (tools/tdeck.py).
#include <Arduino.h>
#include <lvgl.h>
#include "hal.h"
#include "ui/ui.h"
#include "core/sys.h"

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
  else if (!strcmp(cmd, "reboot")) ESP.restart();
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
