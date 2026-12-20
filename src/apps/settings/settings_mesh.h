// Réglages: what the app needs beyond core/*.h (MeshCore prefs, BLE interface, SPIFFS).
// Device: settings_mesh_device.cpp (through MeshApiBridge); simulator: settings_mesh_sim.cpp.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace sethw {
// Bluetooth link to the MeshCore phone app. The on/off choice is kept in settings "ble_on".
bool ble_enabled();
void ble_set_enabled(bool on);
void ble_apply_saved();                 // once at boot
uint32_t ble_pin();                     // PIN in use since boot
uint32_t ble_pin_saved();               // PIN for the next boot
void ble_set_pin(uint32_t pin);         // saved now, used after a restart
void ble_name(char* out, size_t n);     // name the phone sees
uint32_t random_u32();                  // hardware RNG (new PINs)

// Advert and contact policy (NodePrefs).
bool share_location();                  // advert_loc_policy
void set_share_location(bool on);
bool auto_add();                        // add every heard node to contacts
void set_auto_add(bool on);
// Multi-acks (NodePrefs.multi_acks): direct messages we receive are acknowledged twice.
bool multi_acks();
void set_multi_acks(bool on);

// Default flood scope (MeshCore region): channels set to "Réglage du nœud" use it. "" = whole network.
void default_scope(char* out, size_t n);
void set_default_scope(const char* region);   // already normalised (setlogic::region_normalize)

const char* meshcore_version();
uint32_t uptime_s();
uint32_t heap_total();
uint32_t psram_total();

struct FileInfo { char name[32]; uint32_t size; };
bool fs_usage(uint32_t& used, uint32_t& total);
int fs_files(FileInfo* out, int max);   // largest first
}  // namespace sethw
