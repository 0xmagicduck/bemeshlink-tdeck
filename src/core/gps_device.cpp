#include <Arduino.h>
#include <math.h>
#include "gps.h"
#include "mesh_bridge.h"

namespace gps {

bool present() { return sensors.isGPSDetected(); }
bool enabled() { return MeshApiBridge::prefs().gps_enabled; }

void set_enabled(bool on) {
  MeshApiBridge::prefs().gps_enabled = on;
  MeshApiBridge::save_prefs();
  sensors.setSettingValue("gps", on ? "1" : "0");
}

// Speed and course come from consecutive fixes: the NMEA parser keeps them private.
Fix fix() {
  static Fix prev{};
  static uint32_t prev_ms;
  Fix f{};
  if (!present() || !enabled() || !location.hasValidFix()) return f;
  f.valid = true;
  f.lat = location.getLatitude() / 1e6;
  f.lon = location.getLongitude() / 1e6;
  f.alt_m = location.getAltitude() / 1000.0f;
  f.sats = location.satellitesCount();
  f.epoch = location.getTimestamp();
  uint32_t now = millis();
  if (prev.valid && now - prev_ms >= 2000) {
    double dlat = (f.lat - prev.lat) * M_PI / 180, dlon = (f.lon - prev.lon) * M_PI / 180;
    double y = dlon * cos((f.lat + prev.lat) * M_PI / 360);
    double dist_m = sqrt(dlat * dlat + y * y) * 6371000.0;
    f.speed_kmh = dist_m / ((now - prev_ms) / 1000.0) * 3.6;
    f.course_deg = fmod(atan2(y, dlat) * 180 / M_PI + 360, 360);
    prev = f;
    prev_ms = now;
  } else if (!prev.valid) {
    prev = f;
    prev_ms = now;
  } else {
    f.speed_kmh = prev.speed_kmh;
    f.course_deg = prev.course_deg;
  }
  return f;
}
}  // namespace gps
