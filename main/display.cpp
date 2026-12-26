#include "display.hpp"

#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_st7796.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "sdkconfig.h"
#include "ui.hpp"

namespace display {
namespace {

constexpr const char *TAG = "cf_display";
constexpr spi_host_device_t kHost = SPI3_HOST;

// Kconfig bools are defined only when set.
#ifdef CONFIG_CF_LCD_BGR
constexpr bool kBgr = true;
#else
constexpr bool kBgr = false;
#endif
#ifdef CONFIG_CF_LCD_INVERT
constexpr bool kInvert = true;
#else
constexpr bool kInvert = false;
#endif
#ifdef CONFIG_CF_LCD_SWAP_XY
constexpr bool kSwapXY = true;
#else
constexpr bool kSwapXY = false;
#endif
#ifdef CONFIG_CF_LCD_MIRROR_X
constexpr bool kMirrorX = true;
#else
constexpr bool kMirrorX = false;
#endif
#ifdef CONFIG_CF_LCD_MIRROR_Y
constexpr bool kMirrorY = true;
#else
constexpr bool kMirrorY = false;
#endif

// The ST7796 is 320 x 480 natively; "swap X and Y" turns it to 480 x 320.
constexpr int kWidth = kSwapXY ? 480 : 320;
constexpr int kHeight = kSwapXY ? 320 : 480;
// Two DMA draw buffers of 24 lines (480 x 24 x 2 bytes = 23 KB each): LVGL draws one while SPI sends the other.
constexpr int kBufferLines = 24;

bool ok(esp_err_t err, const char *what)
{
    if (err != ESP_OK) ESP_LOGE(TAG, "%s: %s", what, esp_err_to_name(err));
    return err == ESP_OK;
}

}  // namespace

bool start()
{
    spi_bus_config_t bus = {};
    bus.sclk_io_num = CONFIG_CF_PIN_SPI_SCK;
    bus.mosi_io_num = CONFIG_CF_PIN_SPI_MOSI;
    bus.miso_io_num = -1;  // write only (SDO/MISO is left unconnected)
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.max_transfer_sz = kWidth * kBufferLines * 2;
    if (!ok(spi_bus_initialize(kHost, &bus, SPI_DMA_CH_AUTO), "SPI bus")) return false;

    esp_lcd_panel_io_handle_t io = nullptr;
    esp_lcd_panel_io_spi_config_t io_cfg = {};
    io_cfg.cs_gpio_num = CONFIG_CF_PIN_LCD_CS;
    io_cfg.dc_gpio_num = CONFIG_CF_PIN_LCD_DC;
    io_cfg.spi_mode = 0;
    io_cfg.pclk_hz = CONFIG_CF_LCD_SPI_FREQ_HZ;
    io_cfg.trans_queue_depth = 10;
    io_cfg.lcd_cmd_bits = 8;
    io_cfg.lcd_param_bits = 8;
    if (!ok(esp_lcd_new_panel_io_spi(static_cast<esp_lcd_spi_bus_handle_t>(kHost), &io_cfg, &io), "panel IO")) {
        return false;
    }

    esp_lcd_panel_handle_t panel = nullptr;
    esp_lcd_panel_dev_config_t panel_cfg = {};
    panel_cfg.reset_gpio_num = CONFIG_CF_PIN_LCD_RESET;
    panel_cfg.rgb_ele_order = kBgr ? LCD_RGB_ELEMENT_ORDER_BGR : LCD_RGB_ELEMENT_ORDER_RGB;
    panel_cfg.bits_per_pixel = 16;
    if (!ok(esp_lcd_new_panel_st7796(io, &panel_cfg, &panel), "ST7796")) return false;
    if (!ok(esp_lcd_panel_reset(panel), "panel reset") || !ok(esp_lcd_panel_init(panel), "panel init")) return false;
    ok(esp_lcd_panel_invert_color(panel, kInvert), "invert");

    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_priority = 4;
    port_cfg.task_stack = 8192;
    port_cfg.task_affinity = 1;  // the serial and clock tasks run on core 0
    if (!ok(lvgl_port_init(&port_cfg), "LVGL")) return false;

    lvgl_port_display_cfg_t disp_cfg = {};
    disp_cfg.io_handle = io;
    disp_cfg.panel_handle = panel;
    disp_cfg.buffer_size = kWidth * kBufferLines;
    disp_cfg.double_buffer = true;
    disp_cfg.hres = kWidth;
    disp_cfg.vres = kHeight;
    disp_cfg.monochrome = false;
    disp_cfg.color_format = LV_COLOR_FORMAT_RGB565;
    // Applied by esp_lvgl_port through esp_lcd_panel_swap_xy / esp_lcd_panel_mirror.
    disp_cfg.rotation.swap_xy = kSwapXY;
    disp_cfg.rotation.mirror_x = kMirrorX;
    disp_cfg.rotation.mirror_y = kMirrorY;
    disp_cfg.flags.buff_dma = 1;
    disp_cfg.flags.swap_bytes = 1;  // the ST7796 takes RGB565 big-endian over SPI
    lv_display_t *disp = lvgl_port_add_disp(&disp_cfg);
    if (disp == nullptr) {
        ESP_LOGE(TAG, "LVGL display not added");
        return false;
    }

    // Draw the first screen, then switch the panel on, so its random power-on memory is never shown
    // (the backlight is wired to 3V3 and always lit).
    if (!lvgl_port_lock(0)) return false;
    ui::create(disp);
    lv_refr_now(disp);
    lvgl_port_unlock();
    return ok(esp_lcd_panel_disp_on_off(panel, true), "display on");
}

}  // namespace display
