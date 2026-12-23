// SOURCES: src/apps/settings/settings_logic.cpp
#include <assert.h>
#include <string.h>
#include <math.h>
#include "apps/settings/settings_logic.h"

using namespace setlogic;

int main() {
  char b[160];

  // presets
  assert(preset_match(869.618f, 62.5f, 8, 8) == PRESET_DEFAULT);   // MeshCore EU/UK Narrow
  assert(!strcmp(PRESETS[PRESET_DEFAULT].name, "Belgique"));
  assert(preset_match(869.618f, 62.5f, 8, 5) == -1);
  assert(preset_match(869.525f, 250.f, 11, 5) == 1);
  assert(preset_match(869.62f, 62.5f, 8, 5) == -1);
  for (int i = 0; i < PRESET_COUNT; i++) {
    const Preset& p = PRESETS[i];
    assert(radio_check(p.freq, p.bw, p.sf, p.cr, 22) == RADIO_OK);
    assert(in_eu868(p.freq));
    for (int j = 0; j < i; j++)   // no two presets share all four values
      assert(!(PRESETS[j].freq == p.freq && PRESETS[j].bw == p.bw && PRESETS[j].sf == p.sf && PRESETS[j].cr == p.cr));
  }

  // radio validation
  assert(radio_check(100.f, 62.5f, 8, 5, 22) == ERR_FREQ);
  assert(radio_check(869.5f, 60.f, 8, 5, 22) == ERR_BW);
  assert(radio_check(869.5f, 62.5f, 13, 5, 22) == ERR_SF);
  assert(radio_check(869.5f, 62.5f, 8, 9, 22) == ERR_CR);
  assert(radio_check(869.5f, 62.5f, 8, 5, 23) == ERR_TX);
  assert(radio_check(869.5f, 62.5f, 8, 5, 0) == ERR_TX);
  assert(*radio_error_text(ERR_FREQ));
  assert(!in_eu868(915.f));
  assert(bw_index(62.5f) == 6 && bw_index(250.f) == 8 && bw_index(1000.f) == BW_COUNT - 1);

  // decimals
  float f;
  assert(parse_decimal("869,618", f) && fabsf(f - 869.618f) < 1e-4f);
  assert(parse_decimal(" 869.618 ", f) && fabsf(f - 869.618f) < 1e-4f);
  assert(parse_decimal("62", f) && f == 62.f);
  assert(!parse_decimal("", f) && !parse_decimal(",", f) && !parse_decimal("8.6.9", f));
  assert(!parse_decimal("869a", f) && !parse_decimal("86 9", f) && !parse_decimal(nullptr, f));
  fmt_decimal(b, sizeof b, 869.618, 3); assert(!strcmp(b, "869,618"));
  fmt_decimal(b, sizeof b, 62.5, 2); assert(!strcmp(b, "62,5"));
  fmt_decimal(b, sizeof b, 250.0, 2); assert(!strcmp(b, "250"));

  // Wi-Fi
  assert(wifi_bars(-48) == 4 && wifi_bars(-67) == 3 && wifi_bars(-73) == 2 && wifi_bars(-90) == 1);
  assert(!strcmp(wifi_quality(-48), "excellent") && !strcmp(wifi_quality(-81), "faible"));

  // PIN
  uint32_t pin;
  assert(parse_pin("482913", pin) && pin == 482913);
  assert(!parse_pin("012345", pin) && !parse_pin("12345", pin) && !parse_pin("1234567", pin) && !parse_pin("12a456", pin));
  assert(pin_valid(123456) && !pin_valid(0) && !pin_valid(99999));
  fmt_pin(b, sizeof b, 482913); assert(!strcmp(b, "482 913"));
  fmt_pin(b, sizeof b, 100007); assert(!strcmp(b, "100 007"));

  // names
  assert(name_check("Arborisis T-Deck") == NAME_OK);
  assert(name_check("Café Ixelles") == NAME_OK);
  assert(name_check("") == NAME_EMPTY && name_check("   ") == NAME_EMPTY);
  assert(name_check("a:b") == NAME_BAD_CHAR && name_check("x[1]") == NAME_BAD_CHAR);
  assert(name_check("0123456789012345678901234567890") == NAME_OK);    // 31
  assert(name_check("01234567890123456789012345678901") == NAME_TOO_LONG);
  assert(name_check("éééééééééééééééé") == NAME_TOO_LONG);   // 32 bytes

  // timeouts and keyboard light
  assert(TIMEOUTS[timeout_index(60)] == 60 && TIMEOUTS[timeout_index(0)] == 0 && TIMEOUTS[timeout_index(50)] == 60);
  fmt_timeout(b, sizeof b, 0); assert(!strcmp(b, "Jamais"));
  fmt_timeout(b, sizeof b, 30); assert(!strcmp(b, "30 s"));
  fmt_timeout(b, sizeof b, 120); assert(!strcmp(b, "2 min"));
  assert(kbd_index(0) == 0 && kbd_index(255) == KBD_COUNT - 1 && kbd_index(150) == 2);

  // formatting
  fmt_bytes(b, sizeof b, 812); assert(!strcmp(b, "812 o"));
  fmt_bytes(b, sizeof b, 182000); assert(!strcmp(b, "178 Ko"));
  fmt_bytes(b, sizeof b, 1258291); assert(!strcmp(b, "1,2 Mo"));
  fmt_bytes(b, sizeof b, 15900000000ULL); assert(!strcmp(b, "14,8 Go"));   // SD cards pass 4 GB
  fmt_bytes(b, sizeof b, 3 * 1048576); assert(!strcmp(b, "3 Mo"));
  fmt_duration(b, sizeof b, 45); assert(!strcmp(b, "45 s"));
  fmt_duration(b, sizeof b, 754); assert(!strcmp(b, "12 min"));
  fmt_duration(b, sizeof b, 3 * 3600 + 5 * 60); assert(!strcmp(b, "3 h 05"));
  fmt_duration(b, sizeof b, 2 * 86400 + 4 * 3600 + 7); assert(!strcmp(b, "2 j 4 h"));

  fmt_latlon(b, sizeof b, 50.84660, 4.35280); assert(!strcmp(b, "50,8466° N · 4,3528° E"));
  fmt_latlon(b, sizeof b, -33.9, -70.5); assert(!strcmp(b, "33,9° S · 70,5° O"));
  assert(!strcmp(hdop_quality(0.9f), "excellente") && !strcmp(hdop_quality(1.5f), "bonne"));
  assert(!strcmp(hdop_quality(3.f), "moyenne") && !strcmp(hdop_quality(9.f), "faible"));
  assert(!strcmp(file_label("/identity/_main.id"), "Identité du nœud"));
  assert(!strcmp(file_label("/bl/"), "Annonces reçues"));
  assert(!strcmp(file_label("/contacts3"), "Contacts") && !strcmp(file_label("/msgs/dm"), "Messages privés") && !strcmp(file_label("/autre"), "/autre"));

  uint8_t key[32];
  for (int i = 0; i < 32; i++) key[i] = (uint8_t)(0xA0 + i);
  hex(b, key, 2); assert(!strcmp(b, "a0a1"));
  contact_uri(b, sizeof b, "Café & Co", key);
  assert(!strncmp(b, "meshcore://contact/add?name=Caf%C3%A9%20%26%20Co&public_key=a0a1a2", 66));
  assert(!strcmp(b + strlen(b) - 7, "&type=1"));

  // factory name = first 4 bytes of the key in hex, either case
  assert(is_default_name("A0A1A2A3", key) && is_default_name("a0a1a2a3", key));
  assert(!is_default_name("A0A1A2", key) && !is_default_name("Marie Ixelles", key) && !is_default_name("A0A1A2A4", key));

  // API base
  assert(normalize_base_url("https://bemeshlink.app/", b, sizeof b) && !strcmp(b, "https://bemeshlink.app"));
  assert(normalize_base_url("http://10.0.20.10:8081", b, sizeof b) && !strcmp(b, "http://10.0.20.10:8081"));
  assert(!normalize_base_url("bemeshlink.app", b, sizeof b));
  assert(!normalize_base_url("https://", b, sizeof b));
  assert(!normalize_base_url("https://a b", b, sizeof b));

  // default scope region
  assert(region_normalize(" #BE-Bru ", b, sizeof b) && !strcmp(b, "be-bru"));
  assert(region_normalize("", b, sizeof b) && !strcmp(b, ""));
  assert(!region_normalize("bé", b, sizeof b));
  assert(!region_normalize("a234567890123456789012345678901", b, sizeof b));   // 31 > MeshCore's 30
  assert(region_normalize("a23456789012345678901234567890", b, sizeof b));
  return 0;
}
