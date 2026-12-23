#include "settings_logic.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>

namespace setlogic {

// European MeshCore presets a T-Deck Plus (868 MHz front end) can use. Receivers decode any coding
// rate (it travels in the LoRa header), but frequency, bandwidth and SF must match the neighbours.
const Preset PRESETS[] = {
  {"Belgique", "MeshCore EU/UK étroit, par défaut", 869.618f, 62.5f, 8, 8},
  {"Europe large", "Ancien réglage EU/UK", 869.525f, 250.f, 11, 5},
  {"Portugal", "Communauté portugaise", 869.618f, 62.5f, 7, 6},
  {"Slovaquie", "Communauté slovaque", 869.618f, 62.5f, 7, 5},
  {"Tchéquie", "Communauté tchèque", 869.432f, 62.5f, 7, 5},
};
const int PRESET_COUNT = sizeof(PRESETS) / sizeof(PRESETS[0]);

int preset_match(float freq, float bw, uint8_t sf, uint8_t cr) {
  for (int i = 0; i < PRESET_COUNT; i++) {
    const Preset& p = PRESETS[i];
    if (fabsf(p.freq - freq) < 0.0005f && fabsf(p.bw - bw) < 0.05f && p.sf == sf && p.cr == cr) return i;
  }
  return -1;
}

const float BWS[] = {7.8f, 10.4f, 15.6f, 20.8f, 31.25f, 41.7f, 62.5f, 125.f, 250.f, 500.f};
const int BW_COUNT = sizeof(BWS) / sizeof(BWS[0]);

int bw_index(float bw) {
  int best = 0;
  for (int i = 1; i < BW_COUNT; i++)
    if (fabsf(BWS[i] - bw) < fabsf(BWS[best] - bw)) best = i;
  return best;
}

RadioError radio_check(float freq, float bw, int sf, int cr, int tx) {
  if (!(freq >= 150.f && freq <= 960.f)) return ERR_FREQ;   // SX1262 range
  if (fabsf(BWS[bw_index(bw)] - bw) > 0.05f) return ERR_BW;
  if (sf < 5 || sf > 12) return ERR_SF;
  if (cr < 5 || cr > 8) return ERR_CR;
  if (tx < TX_MIN || tx > TX_MAX) return ERR_TX;
  return RADIO_OK;
}

const char* radio_error_text(RadioError e) {
  switch (e) {
    case ERR_FREQ: return "Fréquence entre 150 et 960 MHz.";
    case ERR_BW: return "Largeur de bande non prise en charge.";
    case ERR_SF: return "Facteur d’étalement entre 5 et 12.";
    case ERR_CR: return "Taux de codage entre 5 et 8.";
    case ERR_TX: return "Puissance entre 1 et 22 dBm.";
    default: return "";
  }
}

bool in_eu868(float freq) { return freq >= 863.f && freq <= 870.f; }

bool parse_decimal(const char* s, float& out) {
  if (!s) return false;
  while (*s == ' ') s++;
  char buf[24];
  int n = 0, seps = 0, digits = 0;
  for (; *s && *s != ' '; s++) {
    if (n >= (int)sizeof buf - 1) return false;
    if (*s == ',' || *s == '.') { if (++seps > 1) return false; buf[n++] = '.'; }
    else if (*s >= '0' && *s <= '9') { buf[n++] = *s; digits++; }
    else return false;
  }
  while (*s == ' ') s++;
  if (*s || !digits) return false;
  buf[n] = 0;
  out = strtof(buf, nullptr);
  return true;
}

void fmt_decimal(char* out, size_t n, double v, int max_decimals) {
  snprintf(out, n, "%.*f", max_decimals, v);
  char* dot = strchr(out, '.');
  if (!dot) return;
  char* end = out + strlen(out) - 1;
  while (end > dot && *end == '0') *end-- = 0;
  if (end == dot) *end = 0;
  else *dot = ',';
}

int wifi_bars(int rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -67) return 3;
  if (rssi >= -75) return 2;
  return 1;
}

const char* wifi_quality(int rssi) {
  static const char* const q[] = {"faible", "faible", "moyen", "bon", "excellent"};
  return q[wifi_bars(rssi)];
}

bool pin_valid(uint32_t pin) { return pin >= 100000 && pin <= 999999; }

bool parse_pin(const char* s, uint32_t& out) {
  if (!s || strlen(s) != 6) return false;
  for (int i = 0; i < 6; i++) if (s[i] < '0' || s[i] > '9') return false;
  out = (uint32_t)atol(s);
  return pin_valid(out);
}

void fmt_pin(char* out, size_t n, uint32_t pin) { snprintf(out, n, "%03u %03u", (unsigned)(pin / 1000), (unsigned)(pin % 1000)); }

NameError name_check(const char* name) {
  if (!name || !*name) return NAME_EMPTY;
  bool visible = false;
  for (const char* c = name; *c; c++) {
    if (strchr("[]\\:,?*", *c)) return NAME_BAD_CHAR;   // MeshCore AdvertDataParser::isValidName
    if (*c != ' ') visible = true;
  }
  if (!visible) return NAME_EMPTY;
  if (strlen(name) > (size_t)NAME_BYTES) return NAME_TOO_LONG;
  return NAME_OK;
}

const char* name_error_text(NameError e) {
  switch (e) {
    case NAME_EMPTY: return "Le nom ne peut pas être vide.";
    case NAME_TOO_LONG: return "Nom trop long (31 octets maximum).";
    case NAME_BAD_CHAR: return "Caractères interdits : [ ] \\ : , ? *";
    default: return "";
  }
}

const uint16_t TIMEOUTS[] = {15, 30, 60, 120, 300, 600, 0};
const int TIMEOUT_COUNT = sizeof(TIMEOUTS) / sizeof(TIMEOUTS[0]);

int timeout_index(uint16_t s) {
  if (s == 0) return TIMEOUT_COUNT - 1;
  int best = 0;
  for (int i = 1; i < TIMEOUT_COUNT - 1; i++)
    if (abs((int)TIMEOUTS[i] - s) < abs((int)TIMEOUTS[best] - s)) best = i;
  return best;
}

void fmt_timeout(char* out, size_t n, uint16_t s) {
  if (s == 0) snprintf(out, n, "Jamais");
  else if (s < 60) snprintf(out, n, "%u s", (unsigned)s);
  else snprintf(out, n, "%u min", (unsigned)(s / 60));
}

const uint8_t KBD_LEVELS[] = {0, 64, 160, 255};
const char* const KBD_NAMES[] = {"Éteint", "Faible", "Moyen", "Fort"};
const int KBD_COUNT = sizeof(KBD_LEVELS) / sizeof(KBD_LEVELS[0]);

int kbd_index(uint8_t level) {
  int best = 0;
  for (int i = 1; i < KBD_COUNT; i++)
    if (abs(KBD_LEVELS[i] - level) < abs(KBD_LEVELS[best] - level)) best = i;
  return best;
}

void fmt_bytes(char* out, size_t n, uint64_t b) {
  char num[16];
  if (b < 1024) { snprintf(out, n, "%u o", (unsigned)b); return; }
  if (b < 1024 * 1024) { snprintf(out, n, "%u Ko", (unsigned)((b + 512) / 1024)); return; }
  if (b < 1024ULL * 1024 * 1024) { fmt_decimal(num, sizeof num, b / 1048576.0, 1); snprintf(out, n, "%s Mo", num); return; }
  fmt_decimal(num, sizeof num, b / 1073741824.0, 1);
  snprintf(out, n, "%s Go", num);
}

void fmt_duration(char* out, size_t n, uint32_t s) {
  if (s < 60) snprintf(out, n, "%u s", (unsigned)s);
  else if (s < 3600) snprintf(out, n, "%u min", (unsigned)(s / 60));
  else if (s < 86400) snprintf(out, n, "%u h %02u", (unsigned)(s / 3600), (unsigned)(s % 3600 / 60));
  else snprintf(out, n, "%u j %u h", (unsigned)(s / 86400), (unsigned)(s % 86400 / 3600));
}

void fmt_latlon(char* out, size_t n, double lat, double lon) {
  char a[16], b[16];
  fmt_decimal(a, sizeof a, fabs(lat), 4);
  fmt_decimal(b, sizeof b, fabs(lon), 4);
  snprintf(out, n, "%s° %c · %s° %c", a, lat < 0 ? 'S' : 'N', b, lon < 0 ? 'O' : 'E');
}

const char* hdop_quality(float hdop) {
  if (hdop <= 0 || hdop > 5) return "faible";
  if (hdop <= 1) return "excellente";
  if (hdop <= 2) return "bonne";
  return "moyenne";
}

const char* file_label(const char* path) {
  // MeshCore companion files (src/mesh/DataStore.cpp) and the identity store.
  static const struct { const char* prefix; const char* label; } known[] = {
    {"/contacts", "Contacts"}, {"/channels", "Canaux"}, {"/prefs.json", "Préférences du nœud"},
    {"/new_prefs", "Préférences du nœud"}, {"/identity/", "Identité du nœud"}, {"/adv_blobs", "Annonces reçues"},
    {"/bl/", "Annonces reçues"}, {"/msgs/ch", "Messages de canal"}, {"/msgs/dm", "Messages privés"},
  };
  for (auto& k : known)
    if (!strncmp(path, k.prefix, strlen(k.prefix))) return k.label;
  return path;
}

void hex(char* out, const uint8_t* d, int len) {
  static const char H[] = "0123456789abcdef";
  for (int i = 0; i < len; i++) { out[2 * i] = H[d[i] >> 4]; out[2 * i + 1] = H[d[i] & 15]; }
  out[2 * len] = 0;
}

static size_t url_encode(char* out, size_t n, const char* s) {
  static const char H[] = "0123456789ABCDEF";
  size_t k = 0;
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("-_.~", c);
    if (plain) { if (k + 1 >= n) break; out[k++] = c; }
    else { if (k + 3 >= n) break; out[k++] = '%'; out[k++] = H[c >> 4]; out[k++] = H[c & 15]; }
  }
  if (n) out[k < n ? k : n - 1] = 0;
  return k;
}

void contact_uri(char* out, size_t n, const char* name, const uint8_t key[32]) {
  char enc[100], hx[65];
  url_encode(enc, sizeof enc, name);
  hex(hx, key, 32);
  snprintf(out, n, "meshcore://contact/add?name=%s&public_key=%s&type=1", enc, hx);
}

bool normalize_base_url(const char* in, char* out, size_t n) {
  while (*in == ' ') in++;
  const char* host = nullptr;
  if (!strncmp(in, "https://", 8)) host = in + 8;
  else if (!strncmp(in, "http://", 7)) host = in + 7;
  if (!host || !*host || *host == '/' || strchr(in, ' ')) return false;
  size_t len = strlen(in);
  while (len && in[len - 1] == '/') len--;
  if (len >= n) return false;
  memcpy(out, in, len);
  out[len] = 0;
  return true;
}
bool region_normalize(const char* in, char* out, size_t n) {
  if (!in || !out || n < 31) return false;
  while (*in == ' ' || *in == '#') in++;
  size_t len = 0;
  for (; *in; in++) {
    char c = *in;
    if (c == ' ') continue;
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    if (len == 30) return false;
    out[len++] = c;
  }
  out[len] = 0;
  return true;
}

bool is_default_name(const char* name, const uint8_t key[32]) {
  char want[9];
  hex(want, key, 4);
  return strlen(name) == 8 && strcasecmp(name, want) == 0;
}
}  // namespace setlogic
