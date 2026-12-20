// BeMeshLink firmware for the LilyGo T-Deck Plus: MeshCore companion node + on-device UI.
#include <Arduino.h>
#include <SPIFFS.h>
#include <Wire.h>
#include <lvgl.h>
#include <helpers/MultiSerialInterface.h>
#include <helpers/esp32/SerialBLEInterface.h>
#include <helpers/SimpleMeshTables.h>
#include "MyMesh.h"
#include "hal/hal.h"
#include "ui/ui.h"
#include "core/net.h"
#include "core/power.h"
#include "core/mesh_api.h"

namespace mesh_api { void attach(); }

MultiSerialInterface interface_manager;
SerialBLEInterface bluetooth_interface;
DataStore store(SPIFFS, rtc_clock);
StdRNG fast_rng;
SimpleMeshTables tables;
MyMesh the_mesh(radio_driver, fast_rng, rtc_clock, tables, store);

static void fatal(const char* what) {
  Serial.printf("FATAL: %s\n", what);
  for (;;) delay(1000);
}

void setup() {
  Serial.begin(115200);
  board.begin();          // powers the peripherals (keyboard, radio, display)
  Wire.begin(18, 8);
  delay(200);             // keyboard MCU boots after the power rail

  if (!radio_init()) fatal("radio");
  fast_rng.begin(radio_driver.getRngSeed());
  hal::display_begin();   // after radio_init: the panel borrows the radio's SPI bus

  SPIFFS.begin(true);
  store.begin();
  the_mesh.begin();
  if (the_mesh.getNodePrefs()->ble_pin == 0) the_mesh.setBLEPin(BLE_PIN_CODE);
  else the_mesh.setBLEPin(the_mesh.getNodePrefs()->ble_pin);
  const char* ble_name = the_mesh.getNodePrefs()->ble_name[0] ? the_mesh.getNodePrefs()->ble_name
                                                              : the_mesh.getNodePrefs()->node_name;
  bluetooth_interface.begin(the_mesh.getNodePrefs()->ble_name[0] ? "" : BLE_NAME_PREFIX, (char*)ble_name,
                            the_mesh.getBLEPin());
  interface_manager.addInterface(InterfaceType::Bluetooth, &bluetooth_interface);
  the_mesh.startInterface(interface_manager);
  sensors.begin();
  the_mesh.applyGpsPrefs();
  mesh_api::attach();

  net::begin();
  hal::input_begin();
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
