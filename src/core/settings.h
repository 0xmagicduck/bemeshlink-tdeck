// Small persisted key/value store (NVS on the device, memory in the simulator). Keys <= 15 chars.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace settings {
int32_t get_int(const char* key, int32_t def);
void set_int(const char* key, int32_t value);
// Copies into out (always terminated); returns false and writes def when missing.
bool get_str(const char* key, char* out, size_t len, const char* def = "");
void set_str(const char* key, const char* value);
void erase(const char* key);
void factory_reset();   // wipes settings, contacts and messages, then reboots
}  // namespace settings
