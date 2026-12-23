// Réglages: pure logic (presets, validation, French formatting). No LVGL, no Arduino: host-tested
// in tests/test_settings_logic.cpp.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace setlogic {

// ---- radio ----
struct Preset {
  const char* name;   // short French label
  const char* hint;   // who uses it
  float freq, bw;     // MHz, kHz
  uint8_t sf, cr;
};
extern const Preset PRESETS[];
extern const int PRESET_COUNT;
constexpr int PRESET_DEFAULT = 0;   // Belgique
// Index of the preset matching these parameters, -1 for custom values.
int preset_match(float freq, float bw, uint8_t sf, uint8_t cr);

// LoRa bandwidths the SX1262 supports, ascending (kHz).
extern const float BWS[];
extern const int BW_COUNT;
int bw_index(float bw);   // nearest entry

constexpr int TX_MIN = 1, TX_MAX = 22;   // dBm; the T-Deck's SX1262 tops out at 22
enum RadioError { RADIO_OK, ERR_FREQ, ERR_BW, ERR_SF, ERR_CR, ERR_TX };
RadioError radio_check(float freq, float bw, int sf, int cr, int tx);
const char* radio_error_text(RadioError e);   // French, one line
bool in_eu868(float freq);                    // inside the 863-870 MHz SRD band

// "869,618" or "869.618" -> 869.618. Rejects empty strings, junk and more than one separator.
bool parse_decimal(const char* s, float& out);
// French decimal: comma, trailing zeros trimmed ("62,5", "869,618", "250").
void fmt_decimal(char* out, size_t n, double v, int max_decimals);

// ---- Wi-Fi ----
int wifi_bars(int rssi);              // 0-4
const char* wifi_quality(int rssi);   // "excellent", "bon", "moyen", "faible"

// ---- Bluetooth ----
bool pin_valid(uint32_t pin);                      // six digits, first not zero
bool parse_pin(const char* s, uint32_t& out);      // exactly six digits
void fmt_pin(char* out, size_t n, uint32_t pin);   // "482 913"

// ---- node ----
enum NameError { NAME_OK, NAME_EMPTY, NAME_TOO_LONG, NAME_BAD_CHAR };
constexpr int NAME_BYTES = 31;   // bytes (NodePrefs.node_name[32])
NameError name_check(const char* name);
// MeshCore region name for the default scope: drops a leading '#' and spaces, lowercases; a-z 0-9 - _ only,
// at most 30 bytes. "" (whole network) is valid. False when the name cannot be used.
bool region_normalize(const char* in, char* out, size_t n);
const char* name_error_text(NameError e);
// The name the firmware gives a new node: the first 4 bytes of its key in hex.
bool is_default_name(const char* name, const uint8_t key[32]);

// ---- display ----
extern const uint16_t TIMEOUTS[];   // seconds, 0 = never
extern const int TIMEOUT_COUNT;
int timeout_index(uint16_t s);      // nearest entry
void fmt_timeout(char* out, size_t n, uint16_t s);   // "30 s", "1 min", "Jamais"
extern const uint8_t KBD_LEVELS[];  // keyboard backlight PWM
extern const char* const KBD_NAMES[];
extern const int KBD_COUNT;
int kbd_index(uint8_t level);

// ---- misc formatting ----
void fmt_bytes(char* out, size_t n, uint64_t bytes);      // "812 o", "178 Ko", "1,2 Mo", "14,8 Go"
void fmt_duration(char* out, size_t n, uint32_t s);       // "45 s", "12 min", "3 h 05", "2 j 4 h"
void fmt_latlon(char* out, size_t n, double lat, double lon);   // "50,8466° N · 4,3528° E"
const char* hdop_quality(float hdop);                          // "excellente", "bonne", "moyenne", "faible"
// Friendly name for a known SPIFFS file ("/contacts3" -> "Contacts"), else the path itself.
const char* file_label(const char* path);
void hex(char* out, const uint8_t* data, int len);        // lowercase, out holds 2*len+1
// meshcore://contact/add?name=...&public_key=...&type=1 (what the MeshCore apps scan).
void contact_uri(char* out, size_t n, const char* name, const uint8_t key[32]);
// Strips trailing slashes and checks the scheme; false if not http(s)://host...
bool normalize_base_url(const char* in, char* out, size_t n);
}  // namespace setlogic
