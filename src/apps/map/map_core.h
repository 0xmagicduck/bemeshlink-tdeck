// Map logic with no LVGL and no Arduino, so host tests cover it (tests/test_map_*.cpp):
// Web Mercator maths, the SD bundle format, a resumable QOI decoder, and the parsers for the
// wardrive trail, the bemeshlink.app node list and the map pack manifest.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace mapcore {

// ---- Web Mercator, 256 px tiles; "world pixels" at zoom z run from 0 to 256 * 2^z ----
constexpr int TILE = 256;
constexpr int MIN_Z = 6, MAX_Z = 17;
double lon_to_x(double lon, int z);
double lat_to_y(double lat, int z);
double x_to_lon(double x, int z);
double y_to_lat(double y, int z);
double meters_per_pixel(double lat, int z);
double distance_m(double lat1, double lon1, double lat2, double lon2);
// A round length (1, 2 or 5 x 10^n m) at most max_px long: writes "200 m" / "1 km", returns its pixels.
int scale_bar(double lat, int z, int max_px, char* label, size_t n);

// ---- bundles: 4 x 4 tiles per file, /maps/<style>/<z>/<bx>/<by>.bmt (server: scripts/device_tiles) ----
constexpr int BUNDLE_SHIFT = 2, BUNDLE_SIDE = 1 << BUNDLE_SHIFT;
constexpr int BUNDLE_HEADER = 16 + 8 * BUNDLE_SIDE * BUNDLE_SIDE;
constexpr const char* STYLE = "chirp-dark";
inline int bundle_slot(uint32_t x, uint32_t y) {
  return (int)((y & (BUNDLE_SIDE - 1)) * BUNDLE_SIDE + (x & (BUNDLE_SIDE - 1)));
}
// "/maps/chirp-dark/16/8390/5496.bmt" for bundle (bx, by)
void bundle_path(char* out, size_t n, int z, uint32_t bx, uint32_t by);
// Checks the 16-byte head ("BMT1", z, geometry, bx, by).
bool bundle_head_ok(const uint8_t* head, int z, uint32_t bx, uint32_t by);
// Tile i's (offset, length) from the full header; false when the entry points outside file_size.
bool bundle_entry(const uint8_t* header, int i, uint32_t file_size, uint32_t& off, uint32_t& len);
// Whole bundle sanity check (head + every entry inside the file): what a download must pass.
bool bundle_valid(const uint8_t* data, size_t len, int z, uint32_t bx, uint32_t by);
// A QOI image ends with 7 zero bytes and a 1: a body cut short (zero-filled) fails this.
bool qoi_complete(const uint8_t* data, size_t len);

struct Range { uint32_t bx0, bx1, by0, by1; };   // inclusive
Range bundles_in(double west, double south, double east, double north, int z);
inline uint32_t range_count(const Range& r) { return (r.bx1 - r.bx0 + 1) * (r.by1 - r.by0 + 1); }

// ---- QOI (RGB or RGBA) straight to RGB565, in slices so one tile never blocks the loop ----
struct Qoi {
  const uint8_t* data;
  uint32_t len, pos;
  uint32_t w, h, done;   // pixels written so far
  uint32_t run;
  uint8_t r, g, b, a;
  uint32_t index[64];    // packed RGBA
};
enum class QoiStatus { More, Done, Error };
bool qoi_begin(Qoi& q, const uint8_t* data, uint32_t len);
// Writes up to max_pixels more pixels into out (w * h RGB565, row major).
QoiStatus qoi_decode(Qoi& q, uint16_t* out, uint32_t max_pixels);

// ---- wardrive trail: "ts,lat,lon,heard_count,best_snr[,more columns]" lines (header line optional) ----
constexpr int8_t NO_SNR = -128;         // best_snr left empty: nobody's signal was measured
constexpr double TRAIL_JOIN_M = 2000;   // farther apart, or
constexpr uint32_t TRAIL_JOIN_S = 600;  // longer apart: two outings, no line between them
struct TrailPoint {
  float lat, lon;
  uint16_t heard;
  int8_t snr;       // dB, rounded; NO_SNR when unknown
  uint8_t joined;   // same outing as the previous point: the map draws a line to it
  uint32_t ts;
};
// Keeps the last max points of the file. A last line without its newline is still being written and
// is skipped. Returns how many were stored.
int parse_trail(const char* csv, size_t len, TrailPoint* out, int max);
// The same, after the n points already in out (a session only appends rows): returns the new count
// and sets *used to the bytes read up to the last complete line, where the next call starts.
int trail_append(TrailPoint* out, int n, int max, const char* csv, size_t len, size_t* used);
// 0 = nobody heard the ping, 1-3 = heard, weak to strong (unknown SNR counts as 2).
int trail_level(const TrailPoint& t);
// Highest zoom (at most maxz, at least MIN_Z) at which a span of w x h world pixels at zoom 22 fits
// in vw x vh screen pixels.
int fit_zoom(uint32_t w22, uint32_t h22, int vw, int vh, int maxz);

// ---- bemeshlink.app /api/v1/nodes ----
enum NodeStatus : uint8_t { NS_UP, NS_UNCERTAIN, NS_DOWN, NS_IDLE };
struct Node {
  float lat, lon;
  uint8_t status;   // NodeStatus
  uint8_t room;     // room server rather than a repeater
  char name[24];
  uint8_t key[32];  // public key: its first 4 bytes match mesh contacts, all of it opens the sheet
};
// Appends the page's nodes with a position to out (up to max); returns how many it added.
// next_offset is -1 on the last page.
int parse_nodes(const char* json, size_t len, Node* out, int max, int& next_offset);

// ---- pack manifest (/tiles/device/manifest.json) ----
struct ZoomSize { uint32_t bundles; uint32_t kbytes; };
struct Region {
  char id[16];
  char name[24];
  float west, south, east, north;
  uint8_t minz, maxz;
  ZoomSize zoom[MAX_Z + 1];   // by zoom; 0 bundles = not in the manifest
};
int parse_manifest(const char* json, size_t len, Region* out, int max);
}  // namespace mapcore
