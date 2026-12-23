// Firmware updates on the ESP32-S3: a download task that streams into the inactive OTA slot (Update.h),
// SHA-256 of the received bytes, Ed25519 manifest check, and the boot guard.
//
// The guard runs in initVariant(), which the Arduino core calls after NVS is up and before setup(): a
// firmware that crashes anywhere in setup still has its boots counted. The ESP-IDF bootloader's own
// rollback is not used: Arduino marks every new image valid at start (verifyRollbackLater() is false),
// and the IDF scheme would go back after a single unconfirmed reset, a power cut included.
#include <Arduino.h>
#include <HTTPClient.h>
#include <SHA256.h>
#include <Update.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <ed_25519.h>
#include <driver/gpio.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include "net.h"
#include "ota.h"
#include "ota_pubkey.h"
#include "power.h"
#include "root_cas.h"
#include "settings.h"
#include "sys.h"

namespace ota {

// NVS keys (settings namespace "bml"), <= 15 chars.
static const char* K_PEND = "ota_pend";    // 1 while the new image has not confirmed itself
static const char* K_BOOTS = "ota_boots";
static const char* K_EXP = "ota_exp";      // slot label of the update
static const char* K_PREV = "ota_prev";    // slot label to go back to
static const char* K_VER = "ota_ver";      // version of the update
static const char* K_RES = "ota_res";      // Outcome to announce once

static const uint32_t STALL_MS = 20000;   // no byte for this long: the transfer failed

struct Job { char url[256]; char version[25]; uint32_t size; uint8_t sha[32]; };
static Job g_job;
static volatile Phase g_phase = Phase::Idle;
static volatile Error g_error = Error::None;
static volatile int g_http;
static volatile uint32_t g_done, g_total;
static volatile bool g_cancel;

void begin() {}

bool verify(const void* msg, size_t len, const uint8_t sig[64]) {
  return ed25519_verify(sig, (const unsigned char*)msg, len, OTA_PUBKEY) == 1;
}

// Receives the image into the update slot; returns None once every byte is written and hashed. The body
// is read here rather than by HTTPClient::writeToStream(), which waits forever on a silent connection and
// cannot be cancelled.
static Error receive(HTTPClient& http, uint8_t digest[32]) {
  int code = http.GET();
  g_http = code;
  if (code <= 0) return Error::Network;
  if (code != 200) return Error::Http;
  // The server serves static files, so a length is always there; not the signed one = not the file.
  if (http.getSize() < 0 || (uint32_t)http.getSize() != g_job.size) return Error::Http;
  if (!Update.begin(g_job.size, U_FLASH)) return Update.getError() == UPDATE_ERROR_SIZE ? Error::TooBig : Error::Flash;
  constexpr size_t CHUNK = 4096;
  uint8_t* buf = (uint8_t*)malloc(CHUNK);
  if (!buf) return Error::Flash;
  WiFiClient* in = http.getStreamPtr();   // null when the connection already dropped
  if (!in) { free(buf); return Error::Network; }
  SHA256 sha;
  Error e = Error::None;
  for (uint32_t last = millis(); g_done < g_job.size && e == Error::None;) {
    if (g_cancel) { e = Error::Cancelled; break; }
    int n = in->available();
    if (n > 0) n = in->read(buf, min((size_t)(g_job.size - g_done), CHUNK));
    if (n > 0) {
      sha.update(buf, n);
      if (Update.write(buf, n) != (size_t)n) e = Error::Flash;
      g_done += n;
      last = millis();
    } else if (!http.connected() || millis() - last > STALL_MS) {
      e = Error::Network;
    } else {
      delay(5);
    }
  }
  free(buf);
  if (e == Error::None) sha.finalize(digest, 32);
  return e;
}

static Error run() {
  if (WiFi.status() != WL_CONNECTED) return Error::Offline;
  // Never leave the boot pointing at a slot we are about to overwrite (an earlier, unrebooted update).
  const esp_partition_t* running = esp_ota_get_running_partition();
  if (esp_ota_get_boot_partition() != running) esp_ota_set_boot_partition(running);
  settings::set_int(K_PEND, 0);
  const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
  if (!target) return Error::Flash;
  if (g_job.size > target->size) return Error::TooBig;

  WiFiClientSecure tls;
  tls.setCACert(ROOT_CAS);
  WiFiClient plain;
  HTTPClient http;
  http.setTimeout(STALL_MS);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setUserAgent("BeMeshLink-TDeck/" BML_VERSION);
  bool https = strncmp(g_job.url, "https://", 8) == 0;
  uint8_t digest[32];
  Error e = (https ? http.begin(tls, g_job.url) : http.begin(plain, g_job.url)) ? receive(http, digest) : Error::Http;
  http.end();
  if (e != Error::None) { Update.abort(); return e; }

  g_phase = Phase::Verifying;
  if (memcmp(digest, g_job.sha, 32) != 0) { Update.abort(); return Error::Hash; }
  // Arm the guard before switching: if power fails right after, the new image still boots guarded.
  settings::set_int(K_BOOTS, 0);
  settings::set_str(K_EXP, target->label);
  settings::set_str(K_PREV, running->label);
  settings::set_str(K_VER, g_job.version);
  settings::set_int(K_RES, (int)Outcome::None);
  settings::set_int(K_PEND, 1);
  if (!Update.end()) {   // checks the image and makes it the boot slot
    settings::set_int(K_PEND, 0);
    return Error::Image;
  }
  return Error::None;
}

static void job() {
  Error e = run();
  g_error = e;
  g_phase = e == Error::None ? Phase::Ready : Phase::Failed;
}

bool start(const char* url, uint32_t size, const uint8_t sha256[32], const char* version) {
  if (g_phase == Phase::Downloading || g_phase == Phase::Verifying) return false;
  snprintf(g_job.url, sizeof g_job.url, "%s", url);
  snprintf(g_job.version, sizeof g_job.version, "%s", version);
  g_job.size = size;
  memcpy(g_job.sha, sha256, 32);
  g_done = 0;
  g_total = size;
  g_http = 0;
  g_cancel = false;
  g_error = Error::None;
  g_phase = Phase::Downloading;
  // On the network worker: its 12 KB stack is already there (a new task would need as much internal
  // RAM in one block, which a fragmented heap may not have), and it handles the task watchdog.
  if (!net::run(job)) {
    g_error = Error::Busy;
    g_phase = Phase::Failed;
    return false;
  }
  return true;
}

Progress progress() { return Progress{g_phase, g_error, g_http, g_done, g_total}; }
void cancel() { g_cancel = true; }
void clear() { if (g_phase == Phase::Failed) g_phase = Phase::Idle; }
void restart() { power::reboot(); }

bool power_ok(uint8_t min_pct, uint8_t* pct) {
  uint8_t p = power::battery_percent();
  if (pct) *pct = p;
  return p >= min_pct || power::on_usb();
}

const char* running_version() { return sys::version(); }

Outcome take_outcome(char* version, size_t len) {
  Outcome o = (Outcome)settings::get_int(K_RES, 0);
  if (o == Outcome::None) return o;
  settings::get_str(K_VER, version, len);
  settings::set_int(K_RES, 0);
  return o;
}

bool unconfirmed() { return settings::get_int(K_PEND, 0) != 0; }

void confirm() {
  if (!unconfirmed()) return;
  settings::set_int(K_PEND, 0);
  settings::set_int(K_RES, (int)Outcome::Installed);
}
}  // namespace ota

// Arduino core hook (weak in esp32-hal-misc.c): after nvs_flash_init, before setup().
extern "C" void initVariant() {
  using namespace ota;
  guard::State s{};
  s.pending = settings::get_int(K_PEND, 0) != 0;
  if (!s.pending) return;
  s.boots = (uint8_t)settings::get_int(K_BOOTS, 0);
  settings::get_str(K_EXP, s.expected, sizeof s.expected);
  settings::get_str(K_PREV, s.previous, sizeof s.previous);
  const esp_partition_t* running = esp_ota_get_running_partition();
  switch (guard::on_boot(s, running->label)) {
    case guard::Action::None:
      break;
    case guard::Action::Count:
      settings::set_int(K_BOOTS, s.boots);
      break;
    case guard::Action::Abandon:
      settings::set_int(K_PEND, 0);
      if (strcmp(running->label, s.previous) == 0) settings::set_int(K_RES, (int)Outcome::RolledBack);
      break;
    case guard::Action::Rollback: {
      settings::set_int(K_PEND, 0);
      const esp_partition_t* prev = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, s.previous);
      if (prev && esp_ota_set_boot_partition(prev) == ESP_OK) {
        settings::set_int(K_RES, (int)Outcome::RolledBack);
        // Woken from power off, the peripheral rail is still held low and setup() has not released it;
        // an older image never does, and would run with a dead screen and radio.
        gpio_deep_sleep_hold_dis();
        gpio_hold_dis((gpio_num_t)PIN_PERF_POWERON);
        esp_restart();
      }
      break;   // the previous image is gone or invalid: this one is all there is
    }
  }
}
