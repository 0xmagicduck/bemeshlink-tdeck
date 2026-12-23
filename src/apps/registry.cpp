#include "ui/app.h"

extern App app_messages;
extern App app_nodes;
extern App app_wardrive;
extern App app_map;
extern App app_network;
extern App app_merle;
extern App app_radio;
extern App app_update;
extern App app_settings;
extern App app_gallery;   // hidden: design kit review
extern App app_welcome;   // hidden: first-boot assistant

// Launcher order.
App* const APPS[] = {
  &app_messages,
  &app_nodes,
  &app_wardrive,
  &app_map,
  &app_network,
  &app_merle,
  &app_radio,
  &app_update,
  &app_settings,
  &app_gallery,
  &app_welcome,
};
const int APP_COUNT = sizeof(APPS) / sizeof(APPS[0]);
