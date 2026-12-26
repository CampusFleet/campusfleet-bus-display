// The door display screens (LVGL 9). A 20 ms LVGL timer reads board::snapshot() and shows one of:
// "Saving the key…", "Clock module not found", "Door display not set up", "Clock not set", or the code screen
// (QR on the left, bus number and a 2-second countdown on the right). The QR is redrawn only when the block changes.
#pragma once

#include "lvgl.h"

namespace ui {

/** Builds the screens on `disp`. Call with the LVGL port lock held. */
void create(lv_display_t *disp);

}  // namespace ui
