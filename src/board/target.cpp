#include <Arduino.h>
#include "target.h"

TDeckBoard board;
SPIClass shared_spi(HSPI);
RADIO_CLASS radio = new Module(P_LORA_NSS, P_LORA_DIO_1, P_LORA_RESET, P_LORA_BUSY, shared_spi);
WRAPPER_CLASS radio_driver(radio, board);

ESP32RTCClock fallback_clock;
AutoDiscoverRTCClock rtc_clock(fallback_clock);
NmeaGpsDriver gps_driver(Serial1);
MicroNMEALocationProvider location(gps_driver, &rtc_clock);
EnvironmentSensorManager sensors(location);

bool radio_init() {
  fallback_clock.begin();
  rtc_clock.begin(Wire);
  return radio.std_init(&shared_spi);
}

mesh::LocalIdentity radio_new_identity() {
  RadioNoiseListener rng(radio);
  return mesh::LocalIdentity(&rng);
}
