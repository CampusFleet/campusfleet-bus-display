#include "ui.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>

#include "board.hpp"
#include "cf_core/cf_code.h"
#include "cf_core/cf_msg.h"
#include "device.hpp"
#include "sdkconfig.h"
#include "timekeeper.hpp"
#include "trusted_keys.hpp"

// Montserrat 16/20/28 plus the glyphs "·", "…" and "→" (main/fonts/generate.sh).
LV_FONT_DECLARE(cf_font_16)
LV_FONT_DECLARE(cf_font_20)
LV_FONT_DECLARE(cf_font_28)

#define CF_ARROW "\xE2\x86\x92"    /* → */
#define CF_ELLIPSIS "\xE2\x80\xA6" /* … */
#define CF_MIDDOT "\xC2\xB7"       /* · */

namespace ui {
namespace {

constexpr uint32_t kTickMs = 20;
constexpr int32_t kQrSize = 300;  // landscape; includes LVGL's quiet zone, and the screen around it is white too
constexpr int32_t kBarMax = 1000;

enum class Screen { None, Saving, ClockMissing, NotSetUp, ClockNotSet, Ready };

struct Ui {
    lv_obj_t *message;
    lv_obj_t *title;
    lv_obj_t *body;
    lv_obj_t *footer;
    lv_obj_t *ready;
    lv_obj_t *qr;
    lv_obj_t *bus_number;
    lv_obj_t *bar;
    Screen screen;
    uint64_t block;  // block of the code on screen (UINT64_MAX: none yet)
    uint32_t bus_id;
    uint32_t key_version;
    char bus_text[CF_MAX_BUS_NUMBER_LEN + 1];
    char device_line[96];
    char clock_hint[96];
} s;

lv_color_t ink()
{
    return lv_color_hex(0x111111);
}

lv_color_t muted()
{
    return lv_color_hex(0x555555);
}

lv_color_t accent()
{
    return lv_color_hex(0x1D4ED8);
}

lv_obj_t *plain(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    return o;
}

lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color, int32_t width)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, width);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    return l;
}

void create_message_page(lv_obj_t *scr, int32_t w, int32_t h)
{
    const int32_t text_w = w - 56;
    s.message = plain(scr);
    lv_obj_set_size(s.message, w, h);

    lv_obj_t *center = plain(s.message);
    lv_obj_set_size(center, text_w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(center, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(center, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(center, 18, 0);
    lv_obj_align(center, LV_ALIGN_CENTER, 0, -12);
    s.title = label(center, &cf_font_28, ink(), text_w);
    s.body = label(center, &cf_font_20, ink(), text_w);

    s.footer = label(s.message, &cf_font_16, muted(), text_w);
    lv_label_set_text_static(s.footer, s.device_line);
    lv_obj_align(s.footer, LV_ALIGN_BOTTOM_MID, 0, -16);
}

void create_ready_page(lv_obj_t *scr, int32_t w, int32_t h)
{
    // Landscape (default): QR left, text right. Portrait (swap X/Y off): QR on top, a little smaller, under a
    // free row for the DEV BUILD badge so the badge never covers the code.
    const bool landscape = w > h;
    const int32_t qr_size = landscape ? kQrSize : kQrSize - 20;
    const int32_t info_w = landscape ? 160 : qr_size;
    s.ready = plain(scr);
    lv_obj_set_size(s.ready, w, h);
    lv_obj_set_flex_flow(s.ready, landscape ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s.ready, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    if (!landscape) lv_obj_set_style_pad_top(s.ready, 30, 0);

    s.qr = lv_qrcode_create(s.ready);
    lv_qrcode_set_size(s.qr, qr_size);
    lv_qrcode_set_dark_color(s.qr, lv_color_black());
    lv_qrcode_set_light_color(s.qr, lv_color_white());
    lv_qrcode_set_quiet_zone(s.qr, true);

    lv_obj_t *info = plain(s.ready);
    lv_obj_set_size(info, info_w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(info, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(info, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(info, 10, 0);

    lv_label_set_text_static(label(info, &cf_font_20, muted(), info_w), "Bus");
    s.bus_number = label(info, &lv_font_montserrat_48, ink(), info_w);
    lv_obj_t *scan = label(info, &cf_font_20, ink(), info_w);
    lv_label_set_text_static(scan, landscape ? "Scan to\ncheck in" : "Scan to check in");
    lv_obj_set_style_pad_top(scan, 6, 0);

    s.bar = lv_bar_create(info);
    lv_obj_set_size(s.bar, info_w - 24, 10);
    lv_bar_set_range(s.bar, 0, kBarMax);
    lv_obj_set_style_bg_color(s.bar, lv_color_hex(0xE2E4E8), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s.bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s.bar, accent(), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s.bar, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(s.bar, 5, LV_PART_MAIN);
    lv_obj_set_style_radius(s.bar, 5, LV_PART_INDICATOR);

    lv_obj_t *brand = label(info, &cf_font_16, muted(), info_w);
    lv_label_set_text_static(brand, "CampusFleet");
    lv_obj_set_style_pad_top(brand, 10, 0);
}

void create_dev_badge()
{
    lv_obj_t *badge = lv_label_create(lv_layer_top());
    lv_label_set_text_static(badge, "DEV BUILD");
    lv_obj_set_style_text_font(badge, &cf_font_16, 0);
    lv_obj_set_style_text_color(badge, lv_color_white(), 0);
    lv_obj_set_style_bg_color(badge, lv_color_hex(0xC62828), 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(badge, 8, 0);
    lv_obj_set_style_pad_ver(badge, 3, 0);
    lv_obj_set_style_radius(badge, 4, 0);
    lv_obj_align(badge, LV_ALIGN_TOP_RIGHT, -6, 6);
}

void set_message(const char *title, const char *body, bool footer)
{
    lv_label_set_text_static(s.title, title);
    lv_obj_set_hidden(s.body, body == nullptr);
    if (body != nullptr) lv_label_set_text_static(s.body, body);
    lv_obj_set_hidden(s.footer, !footer);
}

void show(Screen screen)
{
    const bool ready = screen == Screen::Ready;
    lv_obj_set_hidden(s.ready, !ready);
    lv_obj_set_hidden(s.message, ready);
    switch (screen) {
    case Screen::Saving:
        set_message("Saving the key" CF_ELLIPSIS, nullptr, false);
        break;
    case Screen::ClockMissing:
        set_message("Clock module not found", s.clock_hint, true);
        break;
    case Screen::NotSetUp:
        set_message("Door display not set up", "Set it up in CampusFleet:\nEngineer " CF_ARROW " Bus door displays", true);
        break;
    case Screen::ClockNotSet:
        set_message("Clock not set", "Set this display up again in CampusFleet", true);
        break;
    default:
        break;
    }
}

/* Bus numbers are up to 15 characters: the big font for short ones, smaller (and wrapped) for long ones. */
void set_bus_number(const char *text)
{
    const size_t n = std::strlen(text);
    const lv_font_t *font = n <= 4 ? &lv_font_montserrat_48 : n <= 7 ? &cf_font_28 : &cf_font_20;
    lv_obj_set_style_text_font(s.bus_number, font, 0);
    lv_label_set_text(s.bus_number, text);
    std::memcpy(s.bus_text, text, n + 1);
}

void tick(lv_timer_t *)
{
    const board::Snapshot b = board::snapshot();
    Screen want = Screen::Ready;
    if (b.saving) {
        want = Screen::Saving;
    } else if (!b.clock_found) {
        want = Screen::ClockMissing;
    } else if (!b.set_up) {
        want = Screen::NotSetUp;
    } else if (!b.clock_valid) {
        want = Screen::ClockNotSet;
    }
    if (want != s.screen) {
        show(want);
        s.screen = want;
        s.block = UINT64_MAX;
    }
    if (want != Screen::Ready) return;

    if (b.bus_id != s.bus_id || b.key_version != s.key_version || std::strcmp(b.bus_number, s.bus_text) != 0) {
        set_bus_number(b.bus_number);
        s.bus_id = b.bus_id;
        s.key_version = b.key_version;
        s.block = UINT64_MAX;  // new key: redraw the code now
    }

    const int64_t now_signed = timekeeper::now_ms();
    const uint64_t now = now_signed > 0 ? static_cast<uint64_t>(now_signed) : 0;
    const uint64_t step_ms = 1000u * static_cast<uint64_t>(b.step_seconds != 0 ? b.step_seconds : CF_STEP_SECONDS);
    const uint64_t block = now / step_ms;
    if (block != s.block) {
        char code[CF_CODE_MAX_LEN + 1];
        if (board::code_at(now, code, sizeof code, nullptr)) {
            lv_qrcode_update(s.qr, code, static_cast<uint32_t>(std::strlen(code)));
            s.block = block;
        }
    }
    const uint64_t left = step_ms - now % step_ms;
    lv_bar_set_value(s.bar, static_cast<int32_t>(left * kBarMax / step_ms), LV_ANIM_OFF);
}

}  // namespace

void create(lv_display_t *disp)
{
    std::snprintf(s.device_line, sizeof s.device_line, "Device %s " CF_MIDDOT " Firmware %s", device::mac_text(),
                  device::firmware_version());
    std::snprintf(s.clock_hint, sizeof s.clock_hint, "Check SDA " CF_ARROW " GPIO %d and SCL " CF_ARROW " GPIO %d",
                  CONFIG_CF_PIN_I2C_SDA, CONFIG_CF_PIN_I2C_SCL);
    s.screen = Screen::None;
    s.block = UINT64_MAX;

    const int32_t w = lv_display_get_horizontal_resolution(disp);
    const int32_t h = lv_display_get_vertical_resolution(disp);
    lv_obj_t *scr = lv_display_get_screen_active(disp);
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_style_bg_color(scr, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    create_message_page(scr, w, h);
    create_ready_page(scr, w, h);
    if (trusted_keys::dev_build()) create_dev_badge();

    tick(nullptr);  // the right screen from the first frame
    lv_timer_create(tick, kTickMs, nullptr);
}

}  // namespace ui
