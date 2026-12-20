// SOURCES: src/apps/radio/radio_core.cpp
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "apps/radio/radio_core.h"

using namespace radio;

static void airtime() {
  // Semtech LoRa calculator reference points (explicit header, CRC on).
  assert(lora_airtime_us(10, 7, 125, 5, 8) == 41216);
  assert(lora_airtime_us(51, 12, 125, 5, 8) == 2465792);   // LDRO on at SF12/125
  // SF8, 62.5 kHz (the Belgian bandwidth) at 4/5, 32-symbol preamble.
  assert(meshcore_preamble(8) == 32 && meshcore_preamble(9) == 16);
  assert(lora_airtime_us(50, 8, 62.5f, 5, 32) == 447488);
  assert(meshcore_airtime_ms(50, 8, 62.5f, 5) == 447);
  // Longer frames and stronger coding cost more.
  assert(lora_airtime_us(100, 8, 62.5f, 5, 32) > lora_airtime_us(50, 8, 62.5f, 5, 32));
  assert(lora_airtime_us(50, 8, 62.5f, 8, 32) > lora_airtime_us(50, 8, 62.5f, 5, 32));
  assert(lora_airtime_us(10, 4, 125, 5, 8) == 0);   // invalid SF
}

static void bands() {
  const SubBand* b = eu_subband(869.618f, 62.5f);
  assert(b && b->duty_pct == 10.0f && !strcmp(b->name, "P"));
  assert(eu_subband(869.525f, 250) && eu_subband(869.525f, 250)->duty_pct == 10.0f);
  assert(eu_subband(869.618f, 125) == nullptr);   // 869.5555-869.6805 spills over 869.65
  assert(eu_subband(868.1f, 125)->duty_pct == 1.0f);
  assert(eu_subband(915.0f, 125) == nullptr);
}

static void frames() {
  // Flood advert, path of 2 one-byte hashes.
  uint8_t f1[] = {0x11, 0x02, 0xA3, 0x5F, 0xDE, 0xAD};
  Frame f;
  assert(decode(f1, sizeof f1, f));
  assert(f.route == ROUTE_FLOOD && f.type == PT_ADVERT && f.version == 0 && !f.transport);
  assert(f.hash_size == 1 && f.hops == 2 && f.path[0] == 0xA3 && f.path[1] == 0x5F);
  assert(f.payload_len == 2 && f.payload[0] == 0xDE);
  assert(!strcmp(type_name(f.type), "Annonce") && !strcmp(route_name(f.route), "Diffusion"));
  // Transport flood (scoped), group text, 2-byte hashes x 1 hop.
  uint8_t f2[] = {0x14, 0x34, 0x12, 0x00, 0x00, 0x41, 0xBE, 0xEF, 0x99};
  assert(decode(f2, sizeof f2, f));
  assert(f.route == ROUTE_T_FLOOD && f.transport && f.codes[0] == 0x1234 && f.codes[1] == 0);
  assert(f.type == PT_GRP_TXT && f.hash_size == 2 && f.hops == 1 && f.payload_len == 1);
  // Direct ack, empty path.
  uint8_t f3[] = {0x0E, 0x00, 1, 2, 3, 4};
  assert(decode(f3, sizeof f3, f) && f.route == ROUTE_DIRECT && f.type == PT_ACK && f.hops == 0 && f.payload_len == 4);
  // Malformed: reserved hash size, truncated path, no payload, too short.
  uint8_t bad1[] = {0x11, 0xC1, 0xAA, 0xBB};
  uint8_t bad2[] = {0x11, 0x05, 0xAA};
  uint8_t bad3[] = {0x11, 0x01, 0xAA};
  uint8_t bad4[] = {0x14, 0x01, 0x02};
  assert(!decode(bad1, sizeof bad1, f));
  assert(!decode(bad2, sizeof bad2, f));
  assert(!decode(bad3, sizeof bad3, f));
  assert(!decode(bad4, sizeof bad4, f));
  assert(!decode(f1, 1, f));
}

static void advert() {
  uint8_t p[100 + 1 + 8 + 12] = {};
  p[32] = 0x10; p[33] = 0x27;   // ts = 10000
  uint8_t* a = p + 100;
  a[0] = 0x02 | 0x10 | 0x80;    // repeater, lat/lon, name
  int32_t lat = 50894900, lon = 4341500;
  memcpy(a + 1, &lat, 4);
  memcpy(a + 5, &lon, 4);
  memcpy(a + 9, "Atomium RPT\0", 12);
  Advert ad;
  assert(decode_advert(p, 100 + 1 + 8 + 11, ad));
  assert(ad.node_type == 2 && ad.has_pos && fabs(ad.lat - 50.8949) < 1e-6 && ad.ts == 10000);
  assert(!strcmp(ad.name, "Atomium RPT"));
  assert(!decode_advert(p, 99, ad));
  a[0] = 0x01 | 0x10;           // claims a position but is cut short
  assert(!decode_advert(p, 104, ad));
}

static void status() {
  uint8_t d[56] = {};
  d[0] = 0xB4; d[1] = 0x0F;          // 4020 mV
  d[4] = 0x8B; d[5] = 0xFF;          // noise -117
  d[6] = 0xA4; d[7] = 0xFF;          // rssi -92
  d[20] = 0x80; d[21] = 0x51; d[22] = 0x01;   // uptime 86400
  d[42] = 0xE6; d[43] = 0xFF;        // snr -26/4 = -6.5
  d[52] = 7;
  RepeaterStatus s;
  assert(decode_status(d, 56, s));
  assert(s.batt_mv == 4020 && s.noise_floor == -117 && s.last_rssi == -92);
  assert(s.uptime_s == 86400 && s.last_snr == -6.5f && s.rx_errors == 7);
  assert(decode_status(d, 48, s) && s.rx_errors == 0);
  assert(!decode_status(d, 40, s));
}

static void history() {
  History h;
  uint32_t t0 = 1000000;
  for (int i = 0; i < 12; i++) h.rx(t0 + i * 5000, -90 - i, 5, 400);   // 12 packets over 60 s
  uint32_t now = t0 + 59000;
  assert(h.packets_last_minute(now) >= 11);
  float r, s;
  int c;
  assert(h.bucket(now, History::BUCKETS - 1, r, s, c) && c == 2 && s == 5);
  assert(!h.bucket(now, 0, r, s, c) && c == 0);
  assert(fabsf(h.rx_busy_pct(now) - 12 * 400 * 100.0f / 600000) < 0.01f);
  // 11 minutes later the old buckets no longer count.
  assert(h.packets_last_minute(now + 660000) == 0 && h.rx_busy_pct(now + 660000) == 0);
  // Tx airtime: the first reading is the baseline, then deltas accumulate per minute.
  h.tx_total(t0, 50000);
  h.tx_total(t0 + 30000, 50000 + 36000);
  h.tx_total(t0 + 90000, 50000 + 72000);
  assert(fabsf(h.tx_duty_pct(t0 + 90000) - 2.0f) < 0.001f);   // 72 s of 3600 s
  assert(h.tx_duty_pct(t0 + 90000 + 3700000) == 0);
  // Early clock: buckets before time zero are empty, not garbage.
  History e;
  assert(!e.bucket(5000, 0, r, s, c) && e.packets_last_minute(5000) == 0);
}

static void format() {
  char b[24];
  assert(!strcmp(fmt_dec(b, sizeof b, 7.25, 1), "7,2") || !strcmp(b, "7,3"));
  assert(!strcmp(fmt_dec(b, sizeof b, -92.0, 0), "-92"));
  assert(!strcmp(fmt_dec(b, sizeof b, -0.01, 1), "0,0"));
  assert(!strcmp(fmt_dec(b, sizeof b, 869.618, 3), "869,618"));
  assert(!strcmp(fmt_int(b, sizeof b, 0), "0"));
  assert(!strcmp(fmt_int(b, sizeof b, 1834), "1 834"));
  assert(!strcmp(fmt_int(b, sizeof b, 1234567), "1 234 567"));
  assert(!strcmp(compass_point(0), "N") && !strcmp(compass_point(72), "E"));
  assert(!strcmp(compass_point(350), "N") && !strcmp(compass_point(270), "O"));
  assert(!strcmp(compass_point(225), "SO"));
}

int main() {
  airtime();
  bands();
  frames();
  advert();
  status();
  history();
  format();
  printf("radio core ok\n");
  return 0;
}
