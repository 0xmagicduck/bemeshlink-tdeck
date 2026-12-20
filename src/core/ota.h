// Firmware updates (docs/RELEASES.md): streams a signed release into the inactive OTA slot on its own
// task, and guards the first boots of a new image so a firmware that cannot start goes back to the
// previous one. Device: ota_device.cpp; simulator: ota_sim.cpp. The manifest and its signed message are
// handled by apps/update/ota_manifest.h.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace ota {

enum class Phase : uint8_t { Idle, Downloading, Verifying, Ready, Failed };
enum class Error : uint8_t { None, Offline, Busy, Http, Network, TooBig, Flash, Hash, Image, Cancelled };
struct Progress { Phase phase; Error error; int http; uint32_t done, total; };

void begin();   // from the update app's boot(); the guard itself runs before setup() on the device

// Ed25519 check against the release key (ota_pubkey.h).
bool verify(const void* msg, size_t len, const uint8_t sig[64]);

// Streams url into the inactive slot. size and sha256 must come from a manifest verify() accepted:
// the slot becomes the boot slot only when the received image has exactly that SHA-256.
bool start(const char* url, uint32_t size, const uint8_t sha256[32], const char* version);
Progress progress();   // poll from the UI task
void cancel();         // stops at the next chunk; the running firmware is untouched
void clear();          // Failed -> Idle
void restart();        // Ready: reboot into the new firmware

// Battery at least min_pct, or USB power. pct gets the reading.
bool power_ok(uint8_t min_pct, uint8_t* pct);
const char* running_version();

// ---- boot guard ----
enum class Outcome : uint8_t { None, Installed, RolledBack };
// Reported once: Installed when an update confirmed itself, RolledBack when it could not start and
// the previous firmware came back. version gets the update's version.
Outcome take_outcome(char* version, size_t len);
bool unconfirmed();   // the running firmware is an update that has not confirmed itself yet
void confirm();       // mesh + UI ran long enough: keep this firmware

namespace guard {
constexpr uint8_t MAX_FAILED_BOOTS = 3;
constexpr uint32_t CONFIRM_AFTER_MS = 60000;

struct State {
  bool pending;          // an update was switched to and has not confirmed itself
  uint8_t boots;         // boots of the new image so far
  char expected[17];     // partition label holding the update
  char previous[17];     // partition label to go back to
};

enum class Action : uint8_t { None, Count, Rollback, Abandon };

// Called once per boot, as early as possible. running = label of the partition that booted.
// Count: boots was incremented, save it. Rollback: boot `previous` now. Abandon: the update is not
// the one running (the bootloader or a USB flash chose another slot), forget it.
inline Action on_boot(State& s, const char* running) {
  if (!s.pending) return Action::None;
  if (strcmp(running, s.expected) != 0) { s.pending = false; return Action::Abandon; }
  if (s.boots >= MAX_FAILED_BOOTS) { s.pending = false; return Action::Rollback; }
  s.boots++;
  return Action::Count;
}
}  // namespace guard
}  // namespace ota
