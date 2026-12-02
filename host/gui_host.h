// Minimal stand-ins for <gui/gui.h> + <input/input.h> so draw.c/game.c build on macOS.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Canvas Canvas;
typedef enum { ColorWhite = 0, ColorBlack = 1, ColorXOR = 2 } Color;
typedef enum { FontPrimary, FontSecondary, FontKeyboard, FontBigNumbers } Font;
typedef enum { AlignLeft, AlignRight, AlignTop, AlignBottom, AlignCenter } Align;
typedef enum { InputKeyUp, InputKeyDown, InputKeyRight, InputKeyLeft, InputKeyOk, InputKeyBack } InputKey;
typedef enum { InputTypePress, InputTypeRelease, InputTypeShort, InputTypeLong, InputTypeRepeat } InputType;

Canvas* canvas_host_alloc(void);
void canvas_host_png(Canvas* c, const char* path);
int canvas_host_px(Canvas* c, int x, int y);

void canvas_clear(Canvas* c);
void canvas_set_color(Canvas* c, Color color);
void canvas_invert_color(Canvas* c);
void canvas_set_font(Canvas* c, Font f);
void canvas_draw_str(Canvas* c, int32_t x, int32_t y, const char* s);
void canvas_draw_str_aligned(Canvas* c, int32_t x, int32_t y, Align h, Align v, const char* s);
uint16_t canvas_string_width(Canvas* c, const char* s);
void canvas_draw_dot(Canvas* c, int32_t x, int32_t y);
void canvas_draw_box(Canvas* c, int32_t x, int32_t y, size_t w, size_t h);
void canvas_draw_rbox(Canvas* c, int32_t x, int32_t y, size_t w, size_t h, size_t r);
void canvas_draw_frame(Canvas* c, int32_t x, int32_t y, size_t w, size_t h);
void canvas_draw_rframe(Canvas* c, int32_t x, int32_t y, size_t w, size_t h, size_t r);
void canvas_draw_line(Canvas* c, int32_t x1, int32_t y1, int32_t x2, int32_t y2);
void canvas_draw_circle(Canvas* c, int32_t x, int32_t y, size_t r);
void canvas_draw_disc(Canvas* c, int32_t x, int32_t y, size_t r);
