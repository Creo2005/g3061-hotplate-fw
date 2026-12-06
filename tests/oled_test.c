/* Production framebuffer drawing with hardware calls forbidden.
 * Host tests do not validate SDCC code-memory pointers or physical pixels. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef NDEBUG
#error These tests require assertions
#endif

#define BOARD_H
#define __BIT _Bool
#define __code
static uint8_t reset_pin;
#define OLED_RES reset_pin
#define OLED_RES_PIN 8
#define GPIO_Mode_Output_PP 1
#define GPIO_P2_SetMode(pins, mode) assert(0)
/* oled.c needs only SYS_Delay from the HAL; keep target SFR headers out. */
#define ___FW_SYS_H___
#define __xdata
void SYS_Delay(uint16_t t) {
    (void)t;
    assert(0);
}

/* Unrelated legacy line drawing has no-effect for-loop initializers. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-value"
#include "../src/oled.c"
#pragma GCC diagnostic pop
#include "../src/ui_font.h"

void i2c_init(void) {
    assert(0);
}
void i2c_start(void) {
    assert(0);
}
void i2c_stop(void) {
    assert(0);
}
void i2c_write_byte(uint8_t dat) {
    (void)dat;
    assert(0);
}
void i2c_clock_ack(void) {
    assert(0);
}

static unsigned buffer_pixel(unsigned x, unsigned y) {
    return oled_buffer[(y / 8) * OLED_WIDTH + x] >> (y % 8) & 1;
}

/* Independent per-pixel oracle over the whole 128x32 frame: pixels inside the
 * clipped rectangle come from the page-major source, all others keep the fill. */
static void check_bitmap(uint8_t x0, uint8_t y0, uint8_t w, uint8_t h, const uint8_t *bmp) {
    unsigned inverted, x, y, expected;
    for (inverted = 0; inverted < 2; ++inverted) {
        memset(oled_buffer, 0xa5, sizeof oled_buffer);
        if (inverted)
            OLED_DrawBMP_2_Inverted(x0, y0, w, h, bmp);
        else
            OLED_DrawBMP_2(x0, y0, w, h, bmp);
        for (y = 0; y < OLED_HEIGHT; ++y)
            for (x = 0; x < OLED_WIDTH; ++x) {
                expected = 0xa5 >> (y % 8) & 1;
                if (x >= x0 && x < (unsigned)x0 + w && y >= y0 && y < (unsigned)y0 + h) {
                    unsigned r = y - y0, c = x - x0;
                    expected = bmp[(r / 8) * w + c] >> (r % 8) & 1;
                    if (inverted)
                        expected ^= 1;
                }
                assert(buffer_pixel(x, y) == expected);
            }
    }
}

static void test_macro_arguments(void) {
    const uint8_t bytes[] = {0x36, 0x81};
    unsigned inverted, offset;
    for (inverted = 0; inverted < 2; ++inverted) {
        uint8_t x = 17, y = 16, w = 1, h = 8;
        const uint8_t *bmp = bytes;
        memset(oled_buffer, 0xa5, sizeof oled_buffer);
        if (inverted)
            OLED_DrawBMP_2_Inverted(x++, y++, w++, h++, bmp++);
        else
            OLED_DrawBMP_2(x++, y++, w++, h++, bmp++);
        assert(x == 18 && y == 17 && w == 2 && h == 9 && bmp == bytes + 1);
        for (offset = 0; offset < sizeof oled_buffer; ++offset)
            assert(oled_buffer[offset] ==
                   (offset == 2 * 128 + 17 ? (inverted ? 0xc9 : 0x36) : 0xa5));
    }
}

/* Independent per-pixel oracle for filled and cleared rectangles. */
static void check_fill(uint8_t x0, uint8_t y0, uint8_t w, uint8_t h) {
    unsigned color, x, y, expected;
    for (color = 0; color < 2; ++color) {
        memset(oled_buffer, 0xa5, sizeof oled_buffer);
        OLED_FillRect(x0, y0, w, h, color);
        for (y = 0; y < OLED_HEIGHT; ++y)
            for (x = 0; x < OLED_WIDTH; ++x) {
                expected = 0xa5 >> (y % 8) & 1;
                if (x >= x0 && x < (unsigned)x0 + w && y >= y0 && y < (unsigned)y0 + h)
                    expected = color;
                assert(buffer_pixel(x, y) == expected);
            }
    }
}

static void test_fill_rect(void) {
    unsigned y, h;
    for (y = 0; y < OLED_HEIGHT; ++y)
        for (h = 1; h <= OLED_HEIGHT; h += 3)
            check_fill(5, y, 40, h); // Every start row, single and multi-page spans.
    check_fill(0, 0, 128, 32);
    check_fill(120, 28, 20, 20); // Clipped at right and bottom.
    check_fill(3, 3, 0, 5);      // Zero width.
    check_fill(3, 3, 5, 0);      // Zero height.
    check_fill(128, 0, 4, 4);    // Off screen.
}

int main(void) {
    uint8_t bytes[512];
    unsigned n;
    for (n = 0; n < sizeof bytes; ++n)
        bytes[n] = (uint8_t)(n * 37 + 11);
    check_bitmap(17, 0, 64, 32, bytes); // Four aligned pages, nonzero x.
    check_bitmap(0, 0, 128, 32, bytes); // Whole frame.
    check_bitmap(64, 8, 64, 32, bytes); // Clipped at right and bottom edges.
    check_bitmap(5, 3, 0, 16, bytes);   // Zero width draws nothing.
    check_bitmap(5, 3, 16, 0, bytes);   // Zero height draws nothing.
    for (n = 1; n < 8; ++n)
        check_bitmap(9, n, 20, 15, bytes); // Unaligned y and partial final page.
    check_bitmap(127, 31, 4, 4, bytes);    // Single surviving pixel.
    check_bitmap(128, 0, 4, 4, bytes);     // Fully off screen.
    for (n = 0; n < sizeof ui_text_font / sizeof ui_text_font[0]; ++n) {
        check_bitmap(0, 0, UI_TEXT_W, UI_TEXT_H, ui_text_font[n]);
        check_bitmap(122, 22, UI_TEXT_W, UI_TEXT_H, ui_text_font[n]); // Bottom-right row.
        check_bitmap(7, 11, UI_TEXT_W, UI_TEXT_H, ui_text_font[n]);   // Unaligned middle row.
    }
    for (n = 0; n < sizeof ui_small_font / sizeof ui_small_font[0]; ++n) {
        check_bitmap(0, 24, UI_SMALL_W, UI_SMALL_H, ui_small_font[n]);
        check_bitmap(125, 3, UI_SMALL_W, UI_SMALL_H, ui_small_font[n]); // Clipped at right.
    }
    check_bitmap(0, 2, UI_ICON_THERMO_W, UI_ICON_THERMO_H, ui_icon_thermo);
    check_bitmap(2, 14, UI_ICON_PROBE_W, UI_ICON_PROBE_H, ui_icon_probe);
    check_bitmap(3, 1, UI_ICON_WARNING_W, UI_ICON_WARNING_H, ui_icon_warning);
    check_bitmap(64, 11, UI_ICON_FLAME_W, UI_ICON_FLAME_H, ui_icon_flame);
    for (n = 0; n < 10; ++n) {
        check_bitmap(30, 0, UI_BIG_W, UI_BIG_H, ui_big_digits[n]);
        check_bitmap(120, 20, UI_BIG_W, UI_BIG_H, ui_big_digits[n]); // Clipped both ways.
    }
    test_fill_rect();
    test_macro_arguments();
    puts("OLED tests passed: bitmaps, UI glyphs, filled rectangles");
    return 0;
}
