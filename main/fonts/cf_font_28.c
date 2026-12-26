/*******************************************************************************
 * Size: 28 px
 * Bpp: 4
 * Opts: --font managed_components/lvgl__lvgl/examples/xml_project/fonts/Montserrat-Medium.ttf -r 0xB7,0x2026,0x2192 --size 28 --bpp 4 --format lvgl --no-compress --no-prefilter --lv-include lvgl.h --lv-font-name cf_font_28 --lv-fallback lv_font_montserrat_28 -o main/fonts/cf_font_28.c
 ******************************************************************************/

#ifdef LV_LVGL_H_INCLUDE_SIMPLE
#include "lvgl.h"
#else
#include "lvgl.h"
#endif

#ifndef CF_FONT_28
#define CF_FONT_28 1
#endif

#if CF_FONT_28

/*-----------------
 *    BITMAPS
 *----------------*/

/*Store the image of the glyphs*/
static LV_ATTRIBUTE_LARGE_CONST const uint8_t glyph_bitmap[] = {
    /* U+00B7 "·" */
    0x5, 0xca, 0x11, 0xff, 0xf7, 0x1f, 0xff, 0x80,
    0x7f, 0xd1,

    /* U+2026 "…" */
    0x1b, 0xc4, 0x0, 0x6, 0xd9, 0x0, 0x1, 0xbc,
    0x40, 0x9f, 0xff, 0x0, 0x1f, 0xff, 0x60, 0x9,
    0xff, 0xe0, 0xaf, 0xff, 0x0, 0x2f, 0xff, 0x70,
    0xa, 0xff, 0xf0, 0x2d, 0xf6, 0x0, 0x8, 0xfc,
    0x10, 0x2, 0xdf, 0x60,

    /* U+2192 "→" */
    0x0, 0x0, 0x0, 0x9, 0xa4, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x8, 0xfe, 0x10, 0x0, 0x0, 0x0,
    0x0, 0x0, 0xdf, 0xa0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x3f, 0xf5, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x9, 0xfe, 0x10, 0x1e, 0xee, 0xee, 0xee, 0xee,
    0xff, 0xb0, 0x2f, 0xff, 0xff, 0xff, 0xff, 0xff,
    0xd0, 0x2, 0x22, 0x22, 0x22, 0x28, 0xff, 0x30,
    0x0, 0x0, 0x0, 0x0, 0x1f, 0xf8, 0x0, 0x0,
    0x0, 0x0, 0x0, 0xbf, 0xd0, 0x0, 0x0, 0x0,
    0x0, 0x5, 0xff, 0x30, 0x0, 0x0, 0x0, 0x0,
    0xd, 0xe7, 0x0, 0x0
};


/*---------------------
 *  GLYPH DESCRIPTION
 *--------------------*/

static const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {
    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0} /* id = 0 reserved */,
    {.bitmap_index = 0, .adv_w = 120, .box_w = 5, .box_h = 4, .ofs_x = 1, .ofs_y = 6},
    {.bitmap_index = 10, .adv_w = 310, .box_w = 18, .box_h = 4, .ofs_x = 1, .ofs_y = 0},
    {.bitmap_index = 46, .adv_w = 269, .box_w = 14, .box_h = 12, .ofs_x = 1, .ofs_y = 2}
};

/*---------------------
 *  CHARACTER MAPPING
 *--------------------*/

static const uint16_t unicode_list_0[] = {
    0x0, 0x1f6f, 0x20db
};

/*Collect the unicode lists and glyph_id offsets*/
static const lv_font_fmt_txt_cmap_t cmaps[] =
{
    {
        .range_start = 183, .range_length = 8412, .glyph_id_start = 1,
        .unicode_list = unicode_list_0, .glyph_id_ofs_list = NULL, .list_length = 3, .type = LV_FONT_FMT_TXT_CMAP_SPARSE_TINY
    }
};



/*--------------------
 *  ALL CUSTOM DATA
 *--------------------*/

#if LVGL_VERSION_MAJOR == 8
/*Store all the custom data of the font*/
static  lv_font_fmt_txt_glyph_cache_t cache;
#endif

#if LVGL_VERSION_MAJOR >= 8
static const lv_font_fmt_txt_dsc_t font_dsc = {
#else
static lv_font_fmt_txt_dsc_t font_dsc = {
#endif
    .glyph_bitmap = glyph_bitmap,
    .glyph_dsc = glyph_dsc,
    .cmaps = cmaps,
    .kern_dsc = NULL,
    .kern_scale = 0,
    .cmap_num = 1,
    .bpp = 4,
    .kern_classes = 0,
    .bitmap_format = 0,
#if LVGL_VERSION_MAJOR == 8
    .cache = &cache
#endif
};

extern const lv_font_t lv_font_montserrat_28;


/*-----------------
 *  PUBLIC FONT
 *----------------*/

/*Initialize a public general font descriptor*/
#if LVGL_VERSION_MAJOR >= 8
const lv_font_t cf_font_28 = {
#else
lv_font_t cf_font_28 = {
#endif
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,    /*Function pointer to get glyph's data*/
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,    /*Function pointer to get glyph's bitmap*/
    .line_height = 30,          /*The maximum line height required by the font*/
    .base_line = 5,             /*Baseline measured from the bottom of the line*/
#if !(LVGL_VERSION_MAJOR == 6 && LVGL_VERSION_MINOR == 0)
    .subpx = LV_FONT_SUBPX_NONE,
#endif
#if LV_VERSION_CHECK(7, 4, 0) || LVGL_VERSION_MAJOR >= 8
    .underline_position = -3,
    .underline_thickness = 1,
#endif
    .dsc = &font_dsc,          /*The custom font data. Will be accessed by `get_glyph_bitmap/dsc` */
#if LV_VERSION_CHECK(8, 2, 0) || LVGL_VERSION_MAJOR >= 9
    .fallback = &lv_font_montserrat_28,
#endif
    .user_data = NULL,
};



#endif /*#if CF_FONT_28*/

