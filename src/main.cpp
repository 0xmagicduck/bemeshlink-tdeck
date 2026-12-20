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
  Serial.begin(115200);
  for (uint32_t t = millis(); !Serial && millis() - t < 3000;) delay(10);  // let a USB host catch the first lines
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
  if (the_mesh.getNodePrefs()->ble_pin == 0) the_mesh.setBLEPin(BLE_PIN_CODE);
  else the_mesh.setBLEPin(the_mesh.getNodePrefs()->ble_pin);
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

void loop() {
  the_mesh.loop();
  interface_manager.loop();
  sensors.loop();
  rtc_clock.tick();
  board.loop();
  mesh_api::loop();
  net::loop();
  hal::console_loop();
  if (hal::input_activity()) power::screen_wake();
  power::tick();
  ui::loop();
  lv_timer_handler();
  delay(1);
}
