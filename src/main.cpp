// BeMeshLink firmware for the LilyGo T-Deck Plus: MeshCore companion node + on-device UI.
#include <Arduino.h>
#include <SPIFFS.h>
#include <Wire.h>
#include <new>
#include <lvgl.h>
#include <helpers/MultiSerialInterface.h>
#include <helpers/esp32/SerialBLEInterface.h>
#include <helpers/SimpleMeshTables.h>
#include "MyMesh.h"
#include "hal/hal.h"
#include "ui/ui.h"
#include "core/storage.h"
#include "core/net.h"
#include "core/power.h"
#include "core/mesh_api.h"
#include "core/settings.h"
#include "core/mesh_bridge.h"
#include "core/sys_logic.h"

namespace mesh_api { void attach(); }

MultiSerialInterface interface_manager;
SerialBLEInterface bluetooth_interface;
DataStore store(SPIFFS, rtc_clock);
StdRNG fast_rng;
SimpleMeshTables tables;
// 350 contacts and 40 channels make the mesh object ~120 KB: in PSRAM, Bluetooth keeps the internal RAM
// it needs (without it the BLE server waits forever for a stack that never started).
static MyMesh& make_mesh() {
  void* p = heap_caps_malloc(sizeof(MyMesh), MALLOC_CAP_SPIRAM);
  if (!p) p = malloc(sizeof(MyMesh));
  return *new (p) MyMesh(radio_driver, fast_rng, rtc_clock, tables, store);
}
MyMesh& the_mesh = make_mesh();

static void fatal(const char* what) {
  Serial.printf("FATAL: %s\n", what);
  for (;;) delay(1000);
}

// One line per boot stage: when the device stops answering, the last line names the culprit.
#define STAGE(name) Serial.printf("boot %5lu ms: %s (internal heap %u, largest %u)\n", millis(), name, \
    heap_caps_get_free_size(MALLOC_CAP_INTERNAL), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL))

void setup() {
  // Internal RAM is what Wi-Fi, Bluetooth and the drivers must have; everything else fits in the 8 MB of
  // PSRAM. By default only blocks above 4 KB go there, which leaves ~30 KB internal once the UI is up.
  heap_caps_malloc_extmem_enable(128);
  Serial.begin(115200);
  for (uint32_t t = millis(); !Serial && millis() - t < 800;) delay(10);  // let a USB host catch the first lines
  Serial.printf("boot: reset reason %d\n", (int)esp_reset_reason());   // 6 task watchdog, 4 crash, 9 brownout, 8 deep sleep
  board.begin();          // powers the peripherals and starts I2C on PIN_BOARD_SDA/SCL
  delay(200);             // keyboard MCU boots after the power rail

  STAGE("radio");
  if (!radio_init()) fatal("radio");
  fast_rng.begin(radio_driver.getRngSeed());
  STAGE("display");
  hal::display_begin();   // after radio_init: the panel borrows the radio's SPI bus

  STAGE("storage (formats on first boot)");
  SPIFFS.begin(true);
  STAGE("sd card");
  storage::begin();   // FAT card on the shared SPI bus; apps call begin() again to catch a late card
  store.begin();
  STAGE("mesh");
  the_mesh.begin();
  NodePrefs* prefs = the_mesh.getNodePrefs();
  if (syslogic::needs_new_pin(prefs->ble_pin, BLE_PIN_CODE, settings::get_int("pin_drawn", 0))) {
    prefs->ble_pin = fast_rng.nextInt(100000, 1000000);   // shown in Réglages > Bluetooth
    the_mesh.savePrefs();
  }
  settings::set_int("pin_drawn", 1);
  the_mesh.setBLEPin(prefs->ble_pin);
  const char* ble_name = the_mesh.getNodePrefs()->ble_name[0] ? the_mesh.getNodePrefs()->ble_name
                                                              : the_mesh.getNodePrefs()->node_name;
  STAGE("ble");
  bluetooth_interface.begin(the_mesh.getNodePrefs()->ble_name[0] ? "" : BLE_NAME_PREFIX, (char*)ble_name,
                            the_mesh.getBLEPin());
  STAGE("ble started");
  interface_manager.addInterface(InterfaceType::Bluetooth, &bluetooth_interface);
  the_mesh.startInterface(interface_manager);
  STAGE("sensors");
  sensors.begin();
  the_mesh.applyGpsPrefs();
  mesh_api::attach();
  power::at_off([] { MeshApiBridge::flush_contacts(); });
  mesh_reboot_tap = power::flush;   // apps register their own saves with power::at_off

  STAGE("net");
  net::begin();
  hal::input_begin();
  STAGE("ui");
  ui::begin();
  lv_timer_handler();
  hal::backlight(power::brightness());
  board.onBootComplete();
  Serial.printf("BeMeshLink %s (%s) ready\n", BML_VERSION, BML_GIT_REV);
}

// Console "perf": where a main-loop pass spends its time (microseconds summed since the last call).
uint32_t g_perf_us[12], g_perf_loops, g_perf_max_us;
#define T(i, call) { uint32_t t0 = micros(); call; g_perf_us[i] += micros() - t0; }

void loop() {
  uint32_t start = micros();
  T(0, the_mesh.loop());
  T(1, interface_manager.loop());
  T(2, sensors.loop());
  rtc_clock.tick();
  board.loop();
  T(3, mesh_api::loop());
  T(4, net::loop());
  hal::console_loop();
  if (hal::input_activity()) power::screen_wake();
  T(5, power::tick());
  static bool was_on = true;
  if (power::screen_on() != was_on) { was_on = !was_on; hal::input_idle(!was_on); }
  T(6, ui::loop());
  T(7, lv_timer_handler());
  uint32_t d = micros() - start;
  if (d > g_perf_max_us) g_perf_max_us = d;
  g_perf_loops++;
  delay(power::screen_on() ? 1 : 5);   // screen off: nothing to animate, the core idles between passes
}
