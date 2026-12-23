// Device side of radio_mesh.h: reads counters MeshCore keeps but mesh_api.h does not expose.
#include <Arduino.h>
#include "radio_mesh.h"
#include "core/mesh_bridge.h"

namespace radio {
uint32_t clock_ms() { return millis(); }
uint32_t epoch_now() { return mesh_api::now(); }
uint32_t tx_airtime_total_ms() { return MeshApiBridge::mesh().getTotalAirTime(); }
int noise_floor_dbm() { return radio_driver.getNoiseFloor(); }
int gps_sats_in_view() { return sensors.isGPSDetected() ? (int)location.satellitesCount() : -1; }
bool request_status(const uint8_t key[32], mesh_api::StatusFn fn, void* ctx) {
  return mesh_api::request_status(key, fn, ctx);   // replies arrive on a later loop pass
}
bool send_discovery(const uint8_t* req, int len) { return mesh_api::send_control(req, len); }
void demo_tick() {}
}  // namespace radio
