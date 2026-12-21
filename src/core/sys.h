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
// Persistent files (SPIFFS on device, sim/out/fs in the simulator). path starts with '/'.
bool file_read(const char* path, void* buf, uint32_t max, uint32_t& len);
bool file_read_at(const char* path, uint32_t offset, void* buf, uint32_t max, uint32_t& len);
bool file_write(const char* path, const void* buf, uint32_t len);   // atomic replace
bool file_append(const char* path, const void* buf, uint32_t len);
bool file_remove(const char* path);
uint32_t file_size(const char* path);
}  // namespace sys
