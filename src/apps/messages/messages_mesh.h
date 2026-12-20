// What the messages app needs from MeshCore beyond core/mesh_api.h.
// Device: messages_mesh_device.cpp (MeshApiBridge). Simulator: messages_mesh_sim.cpp.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "core/mesh_api.h"

namespace msgmesh {

void begin();   // once, from the app's boot()

// Channel text sent with our timestamp (reactions hash it) under a per-channel flood scope:
// scope_mode 0 = node default scope, 1 = no scope (whole mesh), 2 = region "#<region>".
// The phone app's scope override is restored afterwards.
bool send_channel(uint8_t idx, const char* text, uint32_t ts, uint8_t scope_mode, const char* region);
// Direct text with a fixed timestamp across attempts. flood = forget the stored path first so the
// message floods (last resort, as the MeshCore apps do). Fills the expected ack and timeout.
bool send_direct(const uint8_t key[32], const char* text, uint32_t ts, uint8_t attempt, bool flood,
                 uint32_t& ack, uint32_t& timeout_ms);
// EV_CHANNEL_MSG carries our receive time; this recovers the sender's timestamp (what MeshCore One
// and MeshCore Open hash to address a message) from the raw frame. fallback when unknown.
uint32_t channel_sender_ts(uint8_t idx, const char* text, uint32_t fallback);
// One of our own texts relayed by a repeater: channel slot or contact key, our timestamp, and the
// repeater that heard us directly (relay_len 0 = unknown). direct = that repeater was the sender.
struct Echo {
  bool dm;
  uint8_t idx;
  uint8_t key[32];
  uint32_t ts;
  uint8_t relay[3], relay_len, hops;
  bool direct;
  float snr;
};
// Feed every event (EV_RX_RAW is what matters); true when it was an echo, filled into out.
bool on_event(const mesh_api::Event& ev, Echo& out);

// Path hash size, a global MeshCore setting (NodePrefs.path_hash_mode + 1): 1, 2 or 3 bytes.
int path_hash_bytes();
void set_path_hash_bytes(int bytes);
// Node default flood scope name ("" = none).
void default_scope(char* out, size_t cap);
// Channel secret for sharing; len 16 or 32. False for an empty slot.
bool channel_secret(uint8_t idx, uint8_t out[32], int& len);
void random_bytes(uint8_t* out, int n);
// Node name as MeshCore puts it in front of channel text ("<name>: ").
void node_name(char* out, size_t cap);

void poll();   // simulator: plays scripted events (BML_SIM_MSGS); device: nothing
}  // namespace msgmesh
