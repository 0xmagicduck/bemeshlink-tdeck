// What the wardrive needs from the radio and the GPS beyond mesh_api.h.
// Device: wardrive_mesh_device.cpp (MeshCore through core/mesh_bridge.h). Simulator: wardrive_mesh_sim.cpp
// (a scripted drive through Brussels with repeaters that answer).
#pragma once
#include <stdint.h>
#include "core/gps.h"

namespace wd_mesh {
constexpr const char* CHANNEL = "#brumesh-wardrive";   // the channel bemeshlink.app's own client pings on
// Sends text on CHANNEL as a flood, without using a channel slot. Copies the encrypted payload (the part a
// repeater relays unchanged) so echoes can be recognised. Returns its length, 0 if nothing was sent.
int send_ping(const char* text, uint8_t* payload, int max);
// Zero-hop node discovery request (wd::disc_request); answers arrive as mesh_api EV_CONTROL events.
bool send_discovery(const uint8_t* req, int len);
uint32_t random32();
gps::Fix fix();
void poll();   // every loop pass: the simulator plays its scheduled echoes here
}  // namespace wd_mesh
