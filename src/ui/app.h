// An app is a screen in the launcher plus optional background work.
#pragma once
#include <lvgl.h>

struct App {
  const char* id;          // stable, lowercase: "messages"
  const char* name;        // launcher label (French by default, see ui/i18n.h)
  const char* icon;        // LV_SYMBOL_* or a glyph from ui::font_icons
  uint32_t accent;         // 0xRRGGBB tile accent, 0 = theme default
  void (*create)(lv_obj_t* root);   // build the screen inside root (below the status bar)
  void (*destroy)();                // optional: root is deleted right after
  bool (*on_back)();                // optional: return true when handled (e.g. close a sub-view)
  void (*boot)();                   // optional: once at startup, after the mesh is up
  void (*bg_loop)();                // optional: every main-loop pass, even when not on screen
  bool hidden;                      // not shown in the launcher (e.g. lock screen)
};

// apps/registry.cpp
extern App* const APPS[];
extern const int APP_COUNT;
