// Board objects MeshCore's companion code expects (adapted from MeshCore's lilygo_tdeck variant, MIT).
#pragma once

#define RADIOLIB_STATIC_ONLY 1
#include <RadioLib.h>
#include <SPI.h>
#include <helpers/radiolib/RadioLibWrappers.h>
#include <helpers/radiolib/CustomSX1262Wrapper.h>
#include <helpers/AutoDiscoverRTCClock.h>
#include <helpers/SensorManager.h>
#include <helpers/sensors/EnvironmentSensorManager.h>
#include <helpers/sensors/MicroNMEALocationProvider.h>
#include "TDeckBoard.h"

extern TDeckBoard board;
extern WRAPPER_CLASS radio_driver;
extern AutoDiscoverRTCClock rtc_clock;
extern EnvironmentSensorManager sensors;
extern MicroNMEALocationProvider location;
// The display sits on the radio's SPI bus; hal/display.cpp borrows this object.
extern SPIClass shared_spi;

bool radio_init();
mesh::LocalIdentity radio_new_identity();
