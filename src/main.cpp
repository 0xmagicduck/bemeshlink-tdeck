// BeMeshLink firmware for the LilyGo T-Deck Plus: MeshCore companion node + on-device UI.
#include <Arduino.h>
#include <SPIFFS.h>
#include <Wire.h>
#include <new>
#include <esp_task_wdt.h>
#include <lvgl.h>
#include <helpers/MultiSerialInterface.h>
#include <helpers/esp32/SerialBLEInterface.h>
#include <helpers/SimpleMeshTables.h>
#include "MyMesh.h"
#include "hal/hal.h"
#include "ui/ui.h"
#include "ui/recovery.h"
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

// Rebooting (rather than hanging) lets the OTA guard count the failed boot and roll the update back.
static void fatal(const char* what) {
  Serial.printf("FATAL: %s\n", what);
  delay(5000);
  esp_restart();
}

static constexpr int LOOP_WDT_S = 30;

// NVS tells a fresh device from one whose storage broke. "fs_ok" is set by this check; the other keys
// cover devices updated from a firmware that did not set it.
static bool had_data() {
  if (settings::get_int("fs_ok", 0) || settings::get_int("bright", 0) || settings::get_int("bat_drain", 0) ||
      settings::get_int("ota_last", 0))
    return true;
  char v[2];
  return settings::get_str("wifi_ssid", v, sizeof v);
}

// Never format a device that had data without being asked: hold the trackball 5 s, or power cycle.
static void storage_recovery() {
  lv_obj_t* bar = ui::recovery_screen();
  hal::backlight(12);
  uint32_t shown = millis(), held = 0;
  bool released = false;   // a press still down from waking the device (or in a bag) must not erase
  for (;;) {
    if (digitalRead(PIN_USER_BTN) != LOW) held = 0, released = true;
    else if (!held && released) held = millis() | 1;
    uint32_t ms = held ? millis() - held : 0;
    lv_bar_set_value(bar, ms >= 5000 ? 100 : ms / 50, LV_ANIM_OFF);
    lv_timer_handler();
    if (ms >= 5000) break;
    if (!held && millis() - shown > 5 * 60 * 1000UL) power::shutdown();   // left alone: spare the battery
    delay(20);
  }
  SPIFFS.format();
  esp_restart();
}

// One line per boot stage: when the device stops answering, the last line names the culprit.
#define STAGE(name) feedLoopWDT(), Serial.printf("boot %5lu ms: %s (internal heap %u, largest %u)\n", millis(), name, \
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
  if (!SPIFFS.begin(false)) {
    if (had_data()) storage_recovery();
    else if (!SPIFFS.begin(true)) fatal("storage");
  }
  settings::set_int("fs_ok", 1);
  // From here a hang (SPI, I2C, a loop bug, BLE start) reboots instead of freezing until someone pulls
  // the power. The Arduino loop task feeds it on every pass; formatting suspends it.
  esp_task_wdt_init(LOOP_WDT_S, true);
  enableLoopWDT();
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
  hal::backlight(min(power::brightness(), power::brightness_cap()));   // a soft reboot at night stays dim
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
