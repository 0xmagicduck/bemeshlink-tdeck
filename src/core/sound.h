// Ringtones, the boot jingle and the night mode.
//
// A melody is a table of notes (start, pitch, ring time, loudness); several may ring together. A small
// synthesiser (plain C++, tests/test_sound.cpp) turns it into samples: each note is a sine with two
// soft harmonics that decays like a struck bar, which is what the T-Deck's small speaker renders best.
// sound_device.cpp sends the samples to the speaker; the simulator stays silent. Settings: volume,
// one tone for private messages and one for channels, the boot jingle, and the night window (from an
// evening time to a morning time) during which the device stays silent or plays quietly.
#pragma once
#include <stdint.h>

namespace sound {

struct Note { uint16_t at_ms; uint8_t midi; uint16_t ring_ms; uint8_t vel; };   // midi 69 = 440 Hz, vel 0-100
struct Melody { const char* name; const Note* notes; uint8_t count; };

constexpr int TONES = 9;        // 0 = "Aucune"
const Melody& tone(int i);
const Melody& jingle();         // played with the boot animation
// Wardrive: how a ping went, heard without looking. One rising note per repeater that heard it (up to 4),
// a single low note when nobody did.
const Melody& ping_tone(int heard);
uint16_t duration_ms(const Melody& m);

// ---- synthesiser ----
constexpr int RATE = 22050;
// Renders mono samples from frame `pos` on; returns how many were written (0 = the melody is over).
int render(const Melody& m, uint32_t pos, int16_t* out, int max_frames, uint8_t volume);

// ---- settings (saved) ----
constexpr int VOLUME_MAX = 10;
uint8_t volume();
void set_volume(uint8_t v);
enum class Kind : uint8_t { Direct, Channel };
int tone_for(Kind k);
void set_tone_for(Kind k, int tone);
bool boot_sound();
void set_boot_sound(bool on);
bool night_on();
void set_night_on(bool on);
int night_from();               // minutes after midnight (evening), default 22:00
int night_to();                 // minutes after midnight (morning), default 07:00
void set_night(int from_min, int to_min);
bool night_quiet();             // true: quiet volume at night; false: silence
void set_night_quiet(bool quiet);

// ---- playing ----
bool in_window(int from_min, int to_min, int now_min);   // the window may cross midnight; from == to: never
bool night_now();               // the night mode applies right now (false while the clock is unknown)
uint8_t volume_now();           // 0 when the night silences the device
void notify(Kind k);            // a message arrived; at most one tone every 3 s
void preview(int tone);         // settings: always audible, at the day volume
void play_jingle();             // if enabled and not silenced
void ping_result(int heard);    // ping_tone at volume_now(): night mode applies
}  // namespace sound

namespace sound_hw {
// Starts playing (replaces what is playing). The melody must stay valid: pass the built-in ones.
void play(const sound::Melody& m, uint8_t volume);
}
