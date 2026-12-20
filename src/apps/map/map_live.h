// Live network: the repeaters this device hears right now. No LVGL.
//
// Every received frame was transmitted to us by one station. A flooded packet names it: the last
// hash of its path is the relay that just repeated it (1 to 3 bytes of that relay's public key). An
// advert that arrives without a relay comes from its author, whose whole key is in the payload.
// Direct-routed packets list the hops still to come, not the transmitter: they are not counted.
#pragma once
#include <stdint.h>

namespace maplive {

struct Heard {
  uint8_t id[4], id_len;   // public key prefix
  float snr;               // of the last frame
  uint16_t count;          // frames since it entered the table; 0 = empty entry
  uint32_t at_ms;          // when the last one arrived
};
constexpr int MAX = 24;
constexpr uint32_t KEEP_MS = 5 * 60 * 1000;   // "right now" = the last five minutes

// The key prefix of the station that transmitted this frame (up to 4 bytes); returns its length,
// 0 when the frame does not say.
int heard_from(const uint8_t* raw, int len, uint8_t id[4]);
void note(const uint8_t* raw, int len, float snr, uint32_t now_ms);   // every received frame
const Heard* table();                 // MAX entries
int count(uint32_t now_ms);           // stations heard within KEEP_MS
uint32_t version();                   // changes with every frame counted
}  // namespace maplive
