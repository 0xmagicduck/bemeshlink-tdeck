#include "sound.h"
#include "settings.h"
#include "mesh_api.h"
#include "sys.h"
#include <math.h>
#include <time.h>

namespace sound {

// Pitches stay between 500 Hz and 2 kHz, where the small speaker is loud and clean.
static const Note N_CHIRP[] = {{0, 76, 260, 80}, {70, 79, 260, 85}, {140, 83, 300, 90}, {210, 88, 700, 100}};
static const Note N_CARILLON[] = {{0, 79, 500, 90}, {140, 84, 500, 90}, {280, 88, 600, 95}, {460, 91, 900, 100}};
static const Note N_GOUTTE[] = {{0, 88, 350, 100}, {55, 95, 500, 45}};
static const Note N_DUO[] = {{0, 81, 300, 95}, {130, 86, 650, 100}};
static const Note N_ECHO[] = {{0, 84, 320, 100}, {190, 84, 320, 55}, {380, 84, 420, 28}};
static const Note N_HARPE[] = {{0, 96, 400, 70}, {60, 91, 400, 80}, {120, 88, 450, 85}, {180, 84, 500, 90}, {240, 79, 900, 100}};
static const Note N_SIGNAL[] = {{0, 83, 230, 100}, {260, 83, 420, 100}};
static const Note N_AURORE[] = {{0, 74, 1100, 80}, {200, 81, 1000, 85}, {400, 90, 1100, 90}};
// The brand: the Chirp mark is a rising sweep, so the jingle climbs an E major chord and lets it ring.
static const Note N_JINGLE[] = {{0, 76, 420, 70},   {110, 83, 420, 80}, {220, 88, 480, 90},  {330, 92, 520, 95},
                                {560, 76, 1500, 70}, {560, 83, 1500, 75}, {560, 88, 1600, 85}, {560, 92, 1600, 80},
                                {720, 95, 1300, 55}, {860, 100, 1100, 35}};
// Wardrive ping results: a G major arpeggio climbs one step per repeater, so more notes and a higher top
// mean a better spot; nobody is a lone low C, long enough to tell apart from one repeater's short G.
static const Note N_PING0[] = {{0, 72, 520, 100}};
static const Note N_PING1[] = {{0, 79, 260, 90}};
static const Note N_PING2[] = {{0, 79, 220, 80}, {90, 83, 300, 90}};
static const Note N_PING3[] = {{0, 79, 200, 70}, {90, 83, 220, 80}, {180, 86, 320, 90}};
static const Note N_PING4[] = {{0, 79, 180, 60}, {90, 83, 200, 70}, {180, 86, 220, 80}, {270, 91, 420, 90}};
#define M(name, n) {name, n, (uint8_t)(sizeof n / sizeof n[0])}
static const Melody TONE[TONES] = {{"Aucune", nullptr, 0}, M("Chirp", N_CHIRP), M("Carillon", N_CARILLON),
                                   M("Goutte", N_GOUTTE),  M("Duo", N_DUO),     M("Écho", N_ECHO),
                                   M("Harpe", N_HARPE),    M("Signal", N_SIGNAL), M("Aurore", N_AURORE)};
static const Melody JINGLE = M("Démarrage", N_JINGLE);

static const Melody PING[] = {M("Personne", N_PING0), M("1 relais", N_PING1), M("2 relais", N_PING2),
                               M("3 relais", N_PING3), M("4 relais", N_PING4)};
const Melody& ping_tone(int heard) { return PING[heard < 0 ? 0 : heard > 4 ? 4 : heard]; }

const Melody& tone(int i) { return TONE[i < 0 || i >= TONES ? 0 : i]; }
const Melody& jingle() { return JINGLE; }

uint16_t duration_ms(const Melody& m) {
  uint32_t end = 0;
  for (int i = 0; i < m.count; i++)
    if ((uint32_t)m.notes[i].at_ms + m.notes[i].ring_ms > end) end = m.notes[i].at_ms + m.notes[i].ring_ms;
  return (uint16_t)end;
}

// ---- synthesiser ----
static int16_t g_sin[1024];
static uint16_t g_decay[257];   // exp(-5 x), x in 0..1, Q16
static bool g_tables;

int render(const Melody& m, uint32_t pos, int16_t* out, int max_frames, uint8_t volume) {
  if (!g_tables) {
    g_tables = true;
    for (int i = 0; i < 1024; i++) g_sin[i] = (int16_t)lrintf(sinf(i * 6.2831853f / 1024) * 32767);
    for (int i = 0; i <= 256; i++) g_decay[i] = (uint16_t)lrintf(expf(-5.0f * i / 256) * 65535);
  }
  uint32_t total = (uint32_t)duration_ms(m) * RATE / 1000;
  if (pos >= total) return 0;
  int n = total - pos < (uint32_t)max_frames ? (int)(total - pos) : max_frames;
  int32_t gain = (int32_t)volume * volume * 256 / (VOLUME_MAX * VOLUME_MAX);   // Q8, square law
  for (int f = 0; f < n; f++) out[f] = 0;
  for (int k = 0; k < m.count; k++) {
    const Note& nt = m.notes[k];
    uint32_t start = (uint32_t)nt.at_ms * RATE / 1000, len = (uint32_t)nt.ring_ms * RATE / 1000;
    if (!len || pos + n <= start || pos >= start + len) continue;
    uint32_t inc = (uint32_t)(440.0f * powf(2.0f, (nt.midi - 69) / 12.0f) * (4294967296.0f / RATE));
    int32_t vel = nt.vel * gain / 100;   // Q8
    for (int f = 0; f < n; f++) {
      uint32_t p = pos + f;
      if (p < start || p >= start + len) continue;
      uint32_t t = p - start, ph = t * inc;   // wraps like the phase does
      // fundamental, octave and twelfth: the upper two give the bell its colour
      int32_t s = g_sin[ph >> 22] + (g_sin[(ph * 2) >> 22] * 3 >> 3) + (g_sin[(ph * 3) >> 22] >> 3);
      uint32_t x = (uint32_t)((uint64_t)t * 65536 / len);   // Q16 position in the note
      uint32_t i = x >> 8, fr = x & 255;
      int32_t env = (g_decay[i] * (256 - fr) + g_decay[i + 1] * fr) >> 8;   // Q16
      if (t < 66) env = env * (int32_t)t / 66;   // 3 ms attack: no click
      int32_t v = out[f] + (int32_t)(((int64_t)s * env >> 16) * vel >> 10);   // one note at full velocity = a quarter of full scale
      out[f] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
  }
  return n;
}

// ---- settings ----
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
uint8_t volume() { return (uint8_t)clampi(settings::get_int("snd_vol", 6), 0, VOLUME_MAX); }
void set_volume(uint8_t v) { settings::set_int("snd_vol", clampi(v, 0, VOLUME_MAX)); }
int tone_for(Kind k) { return clampi(settings::get_int(k == Kind::Direct ? "snd_dm" : "snd_ch", k == Kind::Direct ? 1 : 3), 0, TONES - 1); }
void set_tone_for(Kind k, int t) { settings::set_int(k == Kind::Direct ? "snd_dm" : "snd_ch", clampi(t, 0, TONES - 1)); }
bool boot_sound() { return settings::get_int("snd_boot", 1) != 0; }
void set_boot_sound(bool on) { settings::set_int("snd_boot", on); }
bool night_on() { return settings::get_int("night_on", 0) != 0; }
void set_night_on(bool on) { settings::set_int("night_on", on); }
int night_from() { return clampi(settings::get_int("night_from", 22 * 60), 0, 1439); }
int night_to() { return clampi(settings::get_int("night_to", 7 * 60), 0, 1439); }
void set_night(int from, int to) {
  settings::set_int("night_from", ((from % 1440) + 1440) % 1440);
  settings::set_int("night_to", ((to % 1440) + 1440) % 1440);
}
bool night_quiet() { return settings::get_int("night_quiet", 0) != 0; }
void set_night_quiet(bool q) { settings::set_int("night_quiet", q); }

// ---- playing ----
bool in_window(int from, int to, int now) {
  if (from == to) return false;
  return from < to ? now >= from && now < to : now >= from || now < to;
}

bool night_now() {
  if (!night_on()) return false;
  uint32_t now = mesh_api::now();
  if (now < 1700000000) return false;   // clock not set yet
  time_t t = now;
  struct tm tm;
  localtime_r(&t, &tm);
  return in_window(night_from(), night_to(), tm.tm_hour * 60 + tm.tm_min);
}

uint8_t volume_now() {
  uint8_t v = volume();
  if (!night_now()) return v;
  return night_quiet() ? (v > 2 ? 2 : v) : 0;
}

void notify(Kind k) {
  static uint32_t last;
  uint32_t now = sys::millis();
  uint8_t v = volume_now();
  int t = tone_for(k);
  if (!v || !t || (last && now - last < 3000)) return;
  last = now;
  sound_hw::play(tone(t), v);
}

void preview(int t) {
  uint8_t v = volume();
  if (t > 0 && t < TONES) sound_hw::play(tone(t), v ? v : 1);
}

void ping_result(int heard) {
  uint8_t v = volume_now();
  if (v) sound_hw::play(ping_tone(heard), v);
}

void play_jingle() {
  uint8_t v = volume_now();
  if (boot_sound() && v) sound_hw::play(JINGLE, v);
}
}  // namespace sound
