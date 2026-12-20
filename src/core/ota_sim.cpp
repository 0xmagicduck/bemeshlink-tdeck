// Simulator stand-in for firmware updates: a download that advances with the simulated clock.
// BML_OTA_SIM picks a scenario for screenshots: uptodate, offline, battery, badsig, net (drops at 45 %),
// hash (corrupt image), confirming (first minute after an update), rolledback.
#include "ota.h"
#include "net.h"
#include "sys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace ota {

static const char* scenario() {
  const char* s = getenv("BML_OTA_SIM");
  return s ? s : "";
}
static bool is(const char* s) { return strcmp(scenario(), s) == 0; }

static Phase g_phase = Phase::Idle;
static Error g_error = Error::None;
static uint32_t g_size, g_started;
static bool g_confirmed, g_outcome_taken;
static const uint32_t BYTES_PER_MS = 160;   // ~160 KB/s, what a T-Deck gets on home Wi-Fi

void begin() {
  if (is("offline")) net::set_enabled(false);
}

bool verify(const void*, size_t, const uint8_t*) { return !is("badsig"); }

bool start(const char*, uint32_t size, const uint8_t*, const char*) {
  if (g_phase == Phase::Downloading || g_phase == Phase::Verifying) return false;
  g_size = size;
  g_started = sys::millis();
  g_error = Error::None;
  g_phase = Phase::Downloading;
  return true;
}

Progress progress() {
  uint32_t done = 0;
  if (g_phase == Phase::Downloading || g_phase == Phase::Verifying) {
    uint64_t d = (uint64_t)(sys::millis() - g_started) * BYTES_PER_MS;
    done = d > g_size ? g_size : (uint32_t)d;
    if (is("net") && done > g_size * 45ull / 100) { g_phase = Phase::Failed; g_error = Error::Network; }
    else if (done == g_size) {
      uint64_t verify_until = (uint64_t)g_size / BYTES_PER_MS + 800;
      if (sys::millis() - g_started < verify_until) g_phase = Phase::Verifying;
      else if (is("hash")) { g_phase = Phase::Failed; g_error = Error::Hash; }
      else g_phase = Phase::Ready;
    }
  }
  if (g_phase == Phase::Ready) done = g_size;
  return Progress{g_phase, g_error, g_error == Error::Http ? 404 : 200, done, g_size};
}

void cancel() {
  if (g_phase != Phase::Downloading) return;
  g_phase = Phase::Failed;
  g_error = Error::Cancelled;
}
void clear() { if (g_phase == Phase::Failed) g_phase = Phase::Idle; }
void restart() { printf("sim: reboot into the new firmware\n"); }

bool power_ok(uint8_t min_pct, uint8_t* pct) {
  uint8_t p = is("battery") ? 18 : 68;
  if (pct) *pct = p;
  return p >= min_pct;
}

const char* running_version() { return is("uptodate") || is("confirming") ? "0.2.0" : sys::version(); }

Outcome take_outcome(char* version, size_t len) {
  if (g_outcome_taken || !is("rolledback")) return Outcome::None;
  g_outcome_taken = true;
  snprintf(version, len, "0.2.0");
  return Outcome::RolledBack;
}

bool unconfirmed() { return is("confirming") && !g_confirmed; }
void confirm() { g_confirmed = true; }
}  // namespace ota
