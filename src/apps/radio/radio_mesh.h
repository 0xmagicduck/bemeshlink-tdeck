// What the radio app needs beyond mesh_api.h. Device: radio_mesh_device.cpp (MeshCore internals);
// simulator: radio_mesh_sim.cpp (sample traffic so the screens can be designed with live data).
#pragma once
#include <stdint.h>
#include "core/mesh_api.h"

namespace radio {
uint32_t clock_ms();               // monotonic ms for the history (device: millis)
uint32_t epoch_now();              // wall clock for frame times (device: mesh_api::now)
uint32_t tx_airtime_total_ms();    // cumulative transmit airtime since boot
int noise_floor_dbm();             // 0 until the radio has calibrated it
int gps_sats_in_view();            // satellites seen while searching, -1 unknown
// mesh_api::request_status, but the reply is never delivered before this returns.
bool request_status(const uint8_t pub_key[32], mesh_api::StatusFn fn, void* ctx);
// mesh_api::send_control (zero-hop), answered in the simulator.
bool send_discovery(const uint8_t* req, int len);
float tx_duty_pct();               // our transmit airtime over the last hour (radio.cpp)
// mesh_api::send_control (zero-hop), answered in the simulator.
bool send_discovery(const uint8_t* req, int len);
float tx_duty_pct();               // our transmit airtime over the last hour (radio.cpp)
void demo_tick();                  // simulator: plays sample traffic; device: nothing
}  // namespace radio
