// 3.5" ST7796 SPI screen (480 x 320 landscape) through esp_lcd on SPI3, drawn with LVGL 9 (esp_lvgl_port).
#pragma once

namespace display {

/** Starts the panel, LVGL and the screens. False when the panel could not be started. */
bool start();

}  // namespace display
