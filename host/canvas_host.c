// Host Canvas backed by the firmware's real u8g2 + fonts, so host PNGs match the device pixel for pixel.
#include "gui_host.h"
#include <u8g2.h>
#include <stdio.h>
#include <stdlib.h>

struct Canvas {
    u8g2_t fb;
};

static const u8x8_display_info_t info = {
    .chip_enable_level = 0, .chip_disable_level = 1, .post_chip_enable_wait_ns = 150,
    .pre_chip_disable_wait_ns = 50, .reset_pulse_width_ms = 1, .post_reset_wait_ms = 1,
    .sda_setup_time_ns = 50, .sck_pulse_width_ns = 120, .sck_clock_hz = 4000000UL,
    .spi_mode = 0, .i2c_bus_clock_100kHz = 4, .data_setup_time_ns = 40, .write_pulse_width_ns = 150,
    .tile_width = 16, .tile_height = 8, .default_x_offset = 0, .flipmode_x_offset = 0,
    .pixel_width = 128, .pixel_height = 64};

static uint8_t disp_cb(u8x8_t* u8x8, uint8_t msg, uint8_t a, void* p) {
    (void)a, (void)p;
    if(msg == U8X8_MSG_DISPLAY_SETUP_MEMORY) u8x8_d_helper_display_setup_memory(u8x8, &info);
    return 1;
}

static uint8_t buf[1024];

Canvas* canvas_host_alloc(void) {
    Canvas* c = calloc(1, sizeof(Canvas));
    u8g2_SetupDisplay(&c->fb, disp_cb, u8x8_cad_empty, u8x8_byte_empty, u8x8_dummy_cb);
    u8g2_SetupBuffer(&c->fb, buf, 8, u8g2_ll_hvline_vertical_top_lsb, U8G2_R0);
    u8g2_InitDisplay(&c->fb);
    u8g2_SetFontMode(&c->fb, 1);
    u8g2_SetDrawColor(&c->fb, 1);
    return c;
}

int canvas_host_px(Canvas* c, int x, int y) {
    (void)c;
    return buf[(y / 8) * 128 + x] >> (y % 8) & 1;
}

void canvas_host_png(Canvas* c, const char* path) {
    // PGM -> caller converts; keep host deps zero.
    FILE* f = fopen(path, "wb");
    if(!f) return;
    const int s = 4;
    fprintf(f, "P6\n%d %d\n255\n", 128 * s, 64 * s);
    for(int y = 0; y < 64 * s; y++)
        for(int x = 0; x < 128 * s; x++) {
            int on = canvas_host_px(c, x / s, y / s);
            unsigned char rgb[3] = {on ? 0 : 255, on ? 0 : 140, 0};
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

void canvas_clear(Canvas* c) {
    u8g2_ClearBuffer(&c->fb);
    u8g2_SetDrawColor(&c->fb, 1);
}
void canvas_set_color(Canvas* c, Color color) {
    u8g2_SetDrawColor(&c->fb, color);
}
void canvas_invert_color(Canvas* c) {
    c->fb.draw_color = !c->fb.draw_color;
}
void canvas_set_font(Canvas* c, Font f) {
    u8g2_SetFontMode(&c->fb, 1);
    const uint8_t* fonts[] = {
        u8g2_font_helvB08_tr, u8g2_font_haxrcorp4089_tr, u8g2_font_profont11_mr,
        u8g2_font_profont22_tn};
    u8g2_SetFont(&c->fb, fonts[f]);
}
void canvas_draw_str(Canvas* c, int32_t x, int32_t y, const char* s) {
    u8g2_DrawUTF8(&c->fb, x, y, s);
}
void canvas_draw_str_aligned(Canvas* c, int32_t x, int32_t y, Align h, Align v, const char* s) {
    if(h == AlignRight) x -= u8g2_GetUTF8Width(&c->fb, s);
    if(h == AlignCenter) x -= u8g2_GetUTF8Width(&c->fb, s) / 2;
    if(v == AlignTop) y += u8g2_GetAscent(&c->fb);
    if(v == AlignCenter) y += u8g2_GetAscent(&c->fb) / 2;
    u8g2_DrawUTF8(&c->fb, x, y, s);
}
uint16_t canvas_string_width(Canvas* c, const char* s) {
    return u8g2_GetUTF8Width(&c->fb, s);
}
void canvas_draw_dot(Canvas* c, int32_t x, int32_t y) {
    u8g2_DrawPixel(&c->fb, x, y);
}
void canvas_draw_box(Canvas* c, int32_t x, int32_t y, size_t w, size_t h) {
    u8g2_DrawBox(&c->fb, x, y, w, h);
}
void canvas_draw_rbox(Canvas* c, int32_t x, int32_t y, size_t w, size_t h, size_t r) {
    u8g2_DrawRBox(&c->fb, x, y, w, h, r);
}
void canvas_draw_frame(Canvas* c, int32_t x, int32_t y, size_t w, size_t h) {
    u8g2_DrawFrame(&c->fb, x, y, w, h);
}
void canvas_draw_rframe(Canvas* c, int32_t x, int32_t y, size_t w, size_t h, size_t r) {
    u8g2_DrawRFrame(&c->fb, x, y, w, h, r);
}
void canvas_draw_line(Canvas* c, int32_t x1, int32_t y1, int32_t x2, int32_t y2) {
    u8g2_DrawLine(&c->fb, x1, y1, x2, y2);
}
void canvas_draw_circle(Canvas* c, int32_t x, int32_t y, size_t r) {
    u8g2_DrawCircle(&c->fb, x, y, r, U8G2_DRAW_ALL);
}
void canvas_draw_disc(Canvas* c, int32_t x, int32_t y, size_t r) {
    u8g2_DrawDisc(&c->fb, x, y, r, U8G2_DRAW_ALL);
}

// u8g2_kerning.c is not vendored in the firmware tree; the Flipper never uses kerning tables.
uint8_t u8g2_GetKerning(u8g2_t* u8g2, u8g2_kerning_t* kerning, uint16_t e1, uint16_t e2) {
    (void)u8g2, (void)kerning, (void)e1, (void)e2;
    return 0;
}
uint8_t u8g2_GetKerningByTable(u8g2_t* u8g2, const uint16_t* kt, uint16_t e1, uint16_t e2) {
    (void)u8g2, (void)kt, (void)e1, (void)e2;
    return 0;
}
