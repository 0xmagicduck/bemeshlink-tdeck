// Firmware manifest (docs/RELEASES.md): parsing, the exact bytes the release key signs, version codes
// and the few formatters the update screens need. Plain C++, no LVGL or Arduino: tests/test_update_*.cpp.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string>

namespace otam {

constexpr const char* DEVICE = "tdeck-plus";
constexpr int FORMAT = 1;
constexpr size_t NOTES_MAX = 2000;     // bytes of UTF-8, release.py enforces the same
constexpr uint8_t MIN_BATTERY = 30;    // floor, whatever the manifest says

struct Manifest {
  std::string device, channel, version, url, notes, git, date;
  uint64_t build = 0;
  uint32_t size = 0;
  uint8_t min_battery = MIN_BATTERY;
  uint8_t sha256[32] = {};
  uint8_t sig[64] = {};
};

enum class Err { Ok, Json, Missing, Format, Device, Channel, Build };

// Parses a manifest and checks its fields against this device and the channel asked for.
// The signature is not checked here: verify sig over signed_message(m) with the release key.
Err parse(const char* json, size_t len, const char* channel, Manifest& out);

// Exact bytes covered by the Ed25519 signature (tools/release/release.py builds the same).
std::string signed_message(const Manifest& m);

// "1.2.3" -> 100200399, "1.2.3-beta.4" -> 100200304: a release sorts after its pre-releases.
// 0 when malformed. Components < 1000, pre-release number 1..98.
uint64_t version_code(const char* v);

// url relative to the manifest's folder, or absolute. "" unless the result is http(s).
std::string resolve_url(const char* manifest_url, const char* url);

// "1,3 Mo", "820 Ko" (French units, decimal comma).
std::string fmt_size(uint32_t bytes);
// "à l'instant", "il y a 5 min", "il y a 3 h", "il y a 2 j".
std::string fmt_ago(uint32_t seconds);
// Time left from bytes done/total after elapsed_ms: "environ 12 s", "environ 3 min"; "" until it means something.
std::string fmt_eta(uint32_t done, uint32_t total, uint32_t elapsed_ms);
// "2026-12-18T09:30:00Z" -> "18 déc."; "" when malformed.
std::string fmt_date(const std::string& iso);
}  // namespace otam
