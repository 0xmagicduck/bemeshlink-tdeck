// Host tests for the sound module: the night window, and a synthesiser that produces audible,
// unclipped samples that fade out. Writes sim/out/*.wav so a human can listen.
// SOURCES: src/core/sound.cpp
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <map>
#include <string>
#include <sys/stat.h>
#include <vector>
#include "core/sound.h"
#include "core/settings.h"
#include "core/mesh_api.h"
#include "core/sys.h"

static std::map<std::string, int32_t> g_set;
namespace settings {
int32_t get_int(const char* k, int32_t d) { return g_set.count(k) ? g_set[k] : d; }
void set_int(const char* k, int32_t v) { g_set[k] = v; }
}
static uint32_t g_now, g_ms;
namespace mesh_api { uint32_t now() { return g_now; } }
namespace sys { uint32_t millis() { return g_ms; } }
static int g_played;
static uint8_t g_played_vol;
namespace sound_hw { void play(const sound::Melody&, uint8_t v) { g_played++; g_played_vol = v; } }

static const std::string OUT = std::string(__FILE__).substr(0, std::string(__FILE__).rfind('/')) + "/../sim/out";

static void wav(const char* path, const std::vector<int16_t>& s) {
  FILE* f = fopen(path, "wb");
  if (!f) return;
  uint32_t n = s.size() * 2, rate = sound::RATE, v;
  uint16_t h;
  fwrite("RIFF", 1, 4, f); v = 36 + n; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
  v = 16; fwrite(&v, 4, 1, f); h = 1; fwrite(&h, 2, 1, f); fwrite(&h, 2, 1, f); fwrite(&rate, 4, 1, f);
  v = rate * 2; fwrite(&v, 4, 1, f); h = 2; fwrite(&h, 2, 1, f); h = 16; fwrite(&h, 2, 1, f);
  fwrite("data", 1, 4, f); fwrite(&n, 4, 1, f); fwrite(s.data(), 2, s.size(), f);
  fclose(f);
}

int main() {
  using namespace sound;
  // night window: across midnight, same day, empty
  assert(in_window(22 * 60, 7 * 60, 23 * 60) && in_window(22 * 60, 7 * 60, 3 * 60) && !in_window(22 * 60, 7 * 60, 12 * 60));
  assert(in_window(22 * 60, 7 * 60, 22 * 60) && !in_window(22 * 60, 7 * 60, 7 * 60));
  assert(in_window(13 * 60, 14 * 60, 13 * 60 + 30) && !in_window(13 * 60, 14 * 60, 15 * 60) && !in_window(600, 600, 600));

  // every melody: audible, never clipped at full volume, silent at its end
  mkdir(OUT.c_str(), 0755);
  for (int i = 1; i <= TONES + 5; i++) {
    const Melody& m = i == TONES ? jingle() : i > TONES ? ping_tone(i - TONES - 1) : tone(i);
    std::vector<int16_t> all;
    int16_t buf[256];
    int n, peak = 0;
    while ((n = render(m, all.size(), buf, 256, VOLUME_MAX)) > 0) all.insert(all.end(), buf, buf + n);
    assert(all.size() == (size_t)duration_ms(m) * RATE / 1000);
    for (int16_t s : all) if (abs(s) > peak) peak = abs(s);
    assert(peak > 6000 && peak < 32767);
    for (size_t k = all.size() - 50; k < all.size(); k++) assert(abs(all[k]) < 400);
    assert(abs(all[0]) < 400);
    char path[160];
    snprintf(path, sizeof path, "%s/sound-%d.wav", OUT.c_str(), i);
    wav(path, all);
  }
  assert(tone(0).count == 0 && tone(99).count == 0);
  // ping results: one note per repeater up to 4, rising; nobody = one note below them all
  assert(ping_tone(0).count == 1 && ping_tone(3).count == 3 && ping_tone(9).count == 4 && ping_tone(-1).count == 1);
  for (int k = 1; k < 4; k++) assert(ping_tone(4).notes[k].midi > ping_tone(4).notes[k - 1].midi);
  assert(ping_tone(0).notes[0].midi < ping_tone(1).notes[0].midi);

  // notify: the chosen tone, one every 3 s, silent by night unless "quiet"
  setenv("TZ", "UTC", 1);
  g_now = 1797768000;   // 2026-12-20 12:00 UTC
  g_ms = 10000;
  notify(Kind::Direct);
  assert(g_played == 1 && g_played_vol == 6);
  g_ms += 1000; notify(Kind::Direct); assert(g_played == 1);
  g_ms += 5000; set_tone_for(Kind::Channel, 0); notify(Kind::Channel); assert(g_played == 1);
  set_night_on(true);
  assert(!night_now());
  g_now += 11 * 3600;   // 23:00
  assert(night_now() && volume_now() == 0);
  g_ms += 5000; notify(Kind::Direct); assert(g_played == 1);
  set_night_quiet(true);
  notify(Kind::Direct); assert(g_played == 2 && g_played_vol == 2);
  ping_result(2); assert(g_played == 3 && g_played_vol == 2);   // quiet night: the ping tone too
  set_night_quiet(false);
  ping_result(2); assert(g_played == 3);                          // silent night: nothing
  g_now = 0; assert(!night_now());   // clock unknown: never silenced
  printf("sound ok\n");
  return 0;
}
