// Shown instead of the whole UI when the internal storage of a device that had data will not mount
// (main.cpp): nothing is erased unless the user holds the trackball.
#pragma once
#include <lvgl.h>

namespace ui {
lv_obj_t* recovery_screen();   // usable before ui::begin(); returns the hold-to-erase progress bar (0-100)
}
