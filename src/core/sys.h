#pragma once
#include <stdint.h>

#ifndef BML_VERSION
#define BML_VERSION "0.0.0"
#endif
#ifndef BML_GIT_REV
#define BML_GIT_REV "dev"
#endif

namespace sys {
uint32_t millis();
uint32_t free_heap();
uint32_t free_psram();
const char* version();     // BML_VERSION
const char* git_rev();

// Field diagnostics: why it restarted, how close memory came to running out, and the last crash the
// coredump partition holds (it stays until the next one, possibly from an older firmware: crash_elf).
struct Diag {
  int reset_reason;            // esp_reset_reason_t; syslogic::reset_text() says it in French
  uint32_t uptime_s;
  uint32_t heap_free, heap_min, psram_free, psram_min;   // internal heap and PSRAM, bytes
  bool crash;                  // the fields below are meaningful
  char crash_task[16];
  uint32_t crash_pc, crash_bt[16];
  uint8_t crash_depth;
  char crash_elf[17];          // start of the crashed firmware's ELF SHA-256
};
Diag diag();
// Persistent files (SPIFFS on device, sim/out/fs in the simulator). path starts with '/'.
bool file_read(const char* path, void* buf, uint32_t max, uint32_t& len);
bool file_read_at(const char* path, uint32_t offset, void* buf, uint32_t max, uint32_t& len);
bool file_write(const char* path, const void* buf, uint32_t len);   // atomic replace
bool file_append(const char* path, const void* buf, uint32_t len);
bool file_remove(const char* path);
uint32_t file_size(const char* path);
}  // namespace sys
