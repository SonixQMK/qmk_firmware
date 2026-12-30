// Copyright 2026 Umut Çağan DEMİRER (@c8dhjp4tyv-bit)
// SPDX-License-Identifier: GPL-2.0-or-later
#include "display.h"
#include "quantum.h"
#include "ch582.h"
#include "gif.h"
#include "qp.h"
#include "qp_comms.h"
#include "qp_internal.h"
#include "qp_st7735.h"
#include "font_big.qff.h"
#include "font_small.qff.h"

#define WIDTH 160
#define HEIGHT 96

#define BLACK 0, 0, 0
#define WHITE 0, 0, 255
#define GREY 0, 0, 90
#define GREEN 85, 255, 220

static painter_device_t      lcd;
static painter_font_handle_t small, big;

/* Replaces the default sequence of the driver with the one of the stock firmware. */
bool qp_st7735_init(painter_device_t device, painter_rotation_t rotation) {
    static const uint8_t sequence[] = {
        // command, delay, count, data
        0x11, 150, 0,                                                             // sleep out
        0xB1, 0, 3, 5, 60, 60,                                                    // frame rate
        0xB2, 0, 3, 5, 60, 60,                                                    //
        0xB3, 0, 6, 5, 60, 60, 5, 60, 60,                                         //
        0xB4, 0, 1, 3,                                                            // inversion
        0xC0, 0, 3, 44, 12, 132,                                                  // power
        0xC1, 0, 1, 9,                                                            //
        0xC2, 0, 2, 13, 0,                                                        //
        0xC3, 0, 2, 141, 42,                                                      //
        0xC4, 0, 2, 141, 238,                                                     //
        0xC5, 0, 1, 10,                                                           // VCOM
        0xE0, 0, 16, 12, 31, 15, 22, 43, 37, 29, 32, 30, 29, 39, 51, 0, 4, 0, 16, // gamma
        0xE1, 0, 16, 14, 26, 13, 21, 46, 41, 36, 42, 43, 42, 49, 63, 0, 9, 4, 16, //
        0x35, 0, 1, 0,                                                            // tearing line
        0x3A, 0, 1, 5,                                                            // RGB565
        0x36, 0, 1, 0xA8,                                                         // landscape
        0x29, 0, 0,                                                               // on
    };
    return qp_comms_bulk_command_sequence(device, sequence, sizeof(sequence));
}

static void send_command(uint8_t command) {
    uint8_t sequence[] = {command, 0, 0};

    if (qp_comms_start(lcd)) {
        qp_comms_bulk_command_sequence(lcd, sequence, sizeof(sequence));
        qp_comms_stop(lcd);
    }
}

static void backlight(bool on) {
    gpio_write_pin(LCD_BACKLIGHT_PIN, on);
}

/*
 * Quantum Painter starts the bus every millisecond to flush each valid panel, although this one has nothing to flush.
 * That would break the transfer of GIF pictures, so the panel is only valid while it is used here.
 */
static void use_panel(bool on) {
    ((painter_driver_t *)lcd)->validate_ok = on;
}

static void draw_background(void) {
    qp_rect(lcd, 0, 0, WIDTH - 1, HEIGHT - 1, BLACK, true);
    qp_rect(lcd, 106, 37, 150, 58, GREY, false); // battery symbol
    qp_rect(lcd, 107, 38, 149, 57, GREY, false);
    qp_rect(lcd, 151, 43, 154, 52, GREY, true);
}

void display_init(void) {
    gpio_set_pin_output(LCD_BACKLIGHT_PIN);
    backlight(false);

    SN_PFPA->SPI = 0xF5BF; // SPI0: panel, SPI1: picture flash

    lcd   = qp_st7735_make_spi_device(HEIGHT, WIDTH, LCD_CS_PIN, LCD_DC_PIN, LCD_RST_PIN, 2, 0);
    small = qp_load_font_mem(font_small);
    big   = qp_load_font_mem(font_big);
    if (!qp_init(lcd, QP_ROTATION_270)) {
        lcd = NULL;
        return;
    }
    qp_set_viewport_offsets(lcd, 1, 18);
    gif_init();
    draw_background();
    use_panel(false);
}

/*
 * Every pixel sent delays the key scan, so a text is drawn one letter per call. Texts of one field have the same
 * number of letters, so that they cover the old one; the edges move by a few pixels and are cleared.
 */
static struct {
    painter_font_handle_t font;
    uint8_t               x, y, hue, sat, val;
    bool                  inverted;
    char                  text[10];
    uint8_t               next;
} field;

static void start_field(painter_font_handle_t font, uint8_t x, uint8_t y, const char *text, uint8_t hue, uint8_t sat, uint8_t val) {
    field.font     = font;
    field.x        = x;
    field.y        = y;
    field.hue      = hue;
    field.sat      = sat;
    field.val      = val;
    field.inverted = false;
    field.next     = 0;
    strlcpy(field.text, text, sizeof(field.text));
}

static void clear_edge(uint8_t x) {
    qp_rect(lcd, x, field.y, x + 3, field.y + field.font->line_height - 1, BLACK, true);
}

static bool draw_letter(void) {
    char letter[2] = {field.text[field.next]};

    if (!letter[0]) {
        return false;
    }
    if (!field.next++) {
        clear_edge(field.x - 4);
    }
    if (field.inverted) {
        field.x += qp_drawtext_recolor(lcd, field.x, field.y, field.font, letter, BLACK, field.hue, field.sat, field.val);
    } else {
        field.x += qp_drawtext_recolor(lcd, field.x, field.y, field.font, letter, field.hue, field.sat, field.val, BLACK);
    }
    if (!field.text[field.next]) {
        clear_edge(field.x);
    }
    return true;
}

static void draw_mode(uint8_t mode) {
    char name[] = "BT 1";

    name[3] = '1' + mode - CH582_BT1;
    start_field(small, 6, 5, mode == CH582_USB ? "USB " : mode == CH582_24G ? "2.4G" : name, WHITE);
}

static void draw_link(uint8_t link) {
    static const struct {
        const char *text;
        uint8_t     hue;
    } links[] = {{"         ", 0}, {"Searching", 35}, {"  Pairing", 150}, {"Connected", 85}};

    start_field(small, 154 - qp_textwidth(small, links[link].text), 5, links[link].text, links[link].hue, 255, 255);
}

static bool battery_low(const display_state_t *now) {
    return now->battery <= 15 && !now->charging && !now->charged;
}

static void draw_percent(const display_state_t *now) {
    char text[] = "--% ", *c = text;

    if (now->battery <= 100) {
        if (now->battery == 100) {
            *c++ = '1';
        }
        if (now->battery >= 10) {
            *c++ = '0' + now->battery / 10 % 10;
        }
        *c++ = '0' + now->battery % 10;
        *c++ = '%';
        while (c < text + 4) {
            *c++ = ' ';
        }
    }
    start_field(big, 6, 28, text, 0, battery_low(now) ? 255 : 0, 255);
}

static void draw_gauge(const display_state_t *now) {
    uint8_t end = 110 + (now->battery <= 100 ? now->battery * 36 / 100 : 0);

    if (now->charging || now->charged) {
        qp_rect(lcd, 110, 41, end, 54, GREEN, true);
    } else {
        qp_rect(lcd, 110, 41, end, 54, 0, battery_low(now) ? 255 : 0, 255, true);
    }
    if (end < 146) {
        qp_rect(lcd, end + 1, 41, 146, 54, BLACK, true);
    }
}

static void update(const display_state_t *now, bool on) {
    static display_state_t shown;
    static bool            started, playing, gauge_due;
    static enum { DARK, WAKING, LIT } light;
    static uint32_t woken_at;

    if (gif_task(lcd, playing && light == LIT)) {
        return;
    }

    bool play = now->gif && gif_available();
    if (!started || play != playing) {
        if (playing) {
            draw_background();
        }
        started = true;
        playing = play;
        memset(&shown, 0xFF, sizeof(shown)); // no real state looks like this: draws everything
        shown.battery = 0xFE;
    }

    /* one part per call at most, so that the keys keep being scanned in between */
    if (!playing) {
        if (draw_letter()) {
            return;
        }
        if (now->mode != shown.mode) {
            shown.mode = now->mode;
            draw_mode(now->mode);
            return;
        }
        if (now->link != shown.link) {
            shown.link = now->link;
            draw_link(now->link);
            return;
        }
        if (now->caps != shown.caps) {
            shown.caps = now->caps;
            start_field(small, 6, 76, "CAPS", now->caps ? 35 : 0, now->caps ? 255 : 0, now->caps ? 255 : 90);
            field.inverted = now->caps;
            return;
        }
        if (now->mac != shown.mac) {
            shown.mac = now->mac;
            start_field(small, 154 - qp_textwidth(small, "WIN"), 76, now->mac ? "MAC" : "WIN", GREY);
            return;
        }
        if (now->battery != shown.battery || now->charging != shown.charging || now->charged != shown.charged) {
            shown.battery  = now->battery;
            shown.charging = now->charging;
            shown.charged  = now->charged;
            gauge_due      = true;
            draw_percent(now);
            return;
        }
        if (gauge_due) {
            gauge_due = false;
            draw_gauge(now);
            return;
        }
    }

    /* the panel sleeps while it is dark and needs 120 ms to wake up */
    if (!on && light != DARK) {
        light = DARK;
        backlight(false);
        qp_power(lcd, false);
        send_command(0x10);
    } else if (on && light == DARK) {
        light    = WAKING;
        woken_at = timer_read32();
        send_command(0x11);
    } else if (light == WAKING && timer_elapsed32(woken_at) > 120) {
        light = LIT;
        qp_power(lcd, true);
        backlight(true);
    }
}

void display_task(const display_state_t *now, bool on) {
    if (!lcd) {
        return;
    }
    use_panel(true);
    update(now, on);
    use_panel(false);
}
