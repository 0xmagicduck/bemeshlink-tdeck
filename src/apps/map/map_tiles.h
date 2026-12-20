// Tile cache and loader for the map view, plus the background pack downloads. No LVGL here: the view
// turns slot pixels into images. Everything runs on the main loop in small steps (SD and display
// share the SPI bus), so pump() and dl_loop() each spend a few milliseconds per pass at most.
#pragma once
#include <stdint.h>
#include <string>

namespace maptiles {

constexpr int SLOTS = 12;   // 12 x 128 KB of PSRAM while the map is open

enum class State : uint8_t { Empty, Queued, Fetching, Loading, Ready, Missing };

bool begin();   // allocates the cache; false when memory is short
void end();     // frees it; safe to call twice

// Visible-set protocol: frame_begin(); want() each visible tile; frame_end() queues the misses.
// want() returns the slot holding (z, x, y), or -1 if none could be reserved.
void frame_begin();
int want(int z, uint32_t x, uint32_t y);
void frame_end();
State state(int slot);
bool approx(int slot);                 // upscaled from a lower zoom
const uint16_t* pixels(int slot);      // 256 x 256 RGB565 when Ready

void set_online(bool allowed);         // fetch missing bundles from bemeshlink.app
bool pump(uint32_t budget_ms);         // true when a tile became ready (redraw)
bool busy();                           // loading or fetching something visible
bool fetching();                       // waiting on the network
bool fetch_failed();                   // the last online fetch failed (offline, server error)

// ---- SD writes split across passes (shared by on-demand fetches and pack downloads) ----
struct Writer {
  std::string body;
  uint32_t pos = 0;
  char path[64] = "";
  void* file = nullptr;
  const char* tmp = ".part";   // suffix while writing; two writers on one bundle must differ
  bool active() const { return path[0] != 0; }
};
void writer_start(Writer& w, const char* path, const std::string& body);
// Writes up to 16 KB; returns 1 when done (renamed into place), 0 to continue, -1 on error.
int writer_step(Writer& w);
void writer_abort(Writer& w);

// ---- region downloads, run from bg_loop even when the map is closed ----
constexpr int SERVER_MAX_Z = 16;   // the server renders packs up to this zoom
struct Job {
  char id[16];
  char name[24];
  float west, south, east, north;
  uint8_t zmin, zmax;
};
struct Progress {
  bool active;      // a job exists (running or paused)
  bool paused;      // by the user
  bool waiting;     // for Wi-Fi or after an error
  bool finished;    // the last job ran to its end
  char id[16];
  char name[24];
  uint32_t done, total, missing;   // bundles: processed, in the job, not on the server
  uint64_t bytes;                  // written this run
};
void dl_boot();                  // restores a job saved before a reboot (it resumes unless paused)
void dl_start(const Job& job);   // replaces any job; bundles already on the card are skipped
void dl_pause(bool paused);
void dl_cancel();
void dl_loop();
Progress dl_progress();
void on_progress(const Progress& p);   // the app's hook (status bar, open screen); called on changes
// Deletes a job's bundles, a few per call; returns true when finished.
bool dl_remove_step(const Job& job, uint32_t& cursor);
uint32_t job_bundles(const Job& job);
}  // namespace maptiles
