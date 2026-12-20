/* Copyright 2020 Kasper
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef RAW_ENABLE
#    error "RAW_ENABLE is not enabled"
#endif

#include "version.h"
#include "quantum.h"
#include "openrgb.h"
#include "raw_hid.h"
#include "string.h"
#include <color.h>

#if !defined(OPENRGB_DIRECT_MODE_STARTUP_RED)
#    define OPENRGB_DIRECT_MODE_STARTUP_RED 0
#endif

#if !defined(OPENRGB_DIRECT_MODE_STARTUP_GREEN)
#    define OPENRGB_DIRECT_MODE_STARTUP_GREEN 0
#endif

#if !defined(OPENRGB_DIRECT_MODE_STARTUP_BLUE)
#    define OPENRGB_DIRECT_MODE_STARTUP_BLUE 255
#endif

#if !defined(OPENRGB_DIRECT_MODE_UNBUFFERED)
RGB g_openrgb_direct_mode_colors[DRIVER_LED_TOTAL] = {[0 ... DRIVER_LED_TOTAL - 1] = {OPENRGB_DIRECT_MODE_STARTUP_GREEN, OPENRGB_DIRECT_MODE_STARTUP_RED, OPENRGB_DIRECT_MODE_STARTUP_BLUE}};
#endif

/* Array of supported effects of the keyboard */
static const uint8_t openrgb_rgb_matrix_effects_indexes[] = {
    1,  // DIRECT
    2,  // SOLID COLOR
#ifdef ENABLE_RGB_MATRIX_ALPHAS_MODS
    3,
#endif
#ifdef ENABLE_RGB_MATRIX_GRADIENT_UP_DOWN
    4,
#endif
#ifdef ENABLE_RGB_MATRIX_GRADIENT_LEFT_RIGHT
    5,
#endif
#ifdef ENABLE_RGB_MATRIX_BREATHING
    6,
#endif
#ifdef ENABLE_RGB_MATRIX_BAND_SAT
    7,
#endif
#ifdef ENABLE_RGB_MATRIX_BAND_VAL
    8,
#endif
#ifdef ENABLE_RGB_MATRIX_BAND_PINWHEEL_SAT
    9,
#endif
#ifdef ENABLE_RGB_MATRIX_BAND_PINWHEEL_VAL
    10,
#endif
#ifdef ENABLE_RGB_MATRIX_BAND_SPIRAL_SAT
    11,
#endif
#ifdef ENABLE_RGB_MATRIX_BAND_SPIRAL_VAL
    12,
#endif
#ifdef ENABLE_RGB_MATRIX_CYCLE_ALL
    13,
#endif
#ifdef ENABLE_RGB_MATRIX_CYCLE_LEFT_RIGHT
    14,
#endif
#ifdef ENABLE_RGB_MATRIX_CYCLE_UP_DOWN
    15,
#endif
#ifdef ENABLE_RGB_MATRIX_RAINBOW_MOVING_CHEVRON
    16,
#endif
#ifdef ENABLE_RGB_MATRIX_CYCLE_OUT_IN
    17,
#endif
#ifdef ENABLE_RGB_MATRIX_CYCLE_OUT_IN_DUAL
    18,
#endif
#ifdef ENABLE_RGB_MATRIX_CYCLE_PINWHEEL
    19,
#endif
#ifdef ENABLE_RGB_MATRIX_CYCLE_SPIRAL
    20,
#endif
#ifdef ENABLE_RGB_MATRIX_DUAL_BEACON
    21,
#endif
#ifdef ENABLE_RGB_MATRIX_RAINBOW_BEACON
    22,
#endif
#ifdef ENABLE_RGB_MATRIX_RAINBOW_PINWHEELS
    23,
#endif
#ifdef ENABLE_RGB_MATRIX_RAINDROPS
    24,
#endif
#ifdef ENABLE_RGB_MATRIX_JELLYBEAN_RAINDROPS
    25,
#endif
#ifdef ENABLE_RGB_MATRIX_HUE_BREATHING
    26,
#endif
#ifdef ENABLE_RGB_MATRIX_HUE_PENDULUM
    27,
#endif
#ifdef ENABLE_RGB_MATRIX_HUE_WAVE
    28,
#endif
// TODO: need openrgb qmk controller to support these 2 new effects
/*
#ifdef ENABLE_RGB_MATRIX_PIXEL_RAIN
    28,
#endif
#ifdef ENABLE_RGB_MATRIX_PIXEL_FRACTAL
    29,
#endif
 */
#if defined(RGB_MATRIX_FRAMEBUFFER_EFFECTS) && defined(ENABLE_RGB_MATRIX_TYPING_HEATMAP)
    29,
#endif
#if defined(RGB_MATRIX_FRAMEBUFFER_EFFECTS) && defined(ENABLE_RGB_MATRIX_DIGITAL_RAIN)
    30,
#endif
#ifdef RGB_MATRIX_KEYREACTIVE_ENABLED
#    ifdef ENABLE_RGB_MATRIX_SOLID_REACTIVE_SIMPLE
    31,
#    endif
#    ifdef ENABLE_RGB_MATRIX_SOLID_REACTIVE
    32,
#    endif
#    ifdef ENABLE_RGB_MATRIX_SOLID_REACTIVE_WIDE
    33,
#    endif
#    ifdef ENABLE_RGB_MATRIX_SOLID_REACTIVE_MULTIWIDE
    34,
#    endif
#    ifdef ENABLE_RGB_MATRIX_SOLID_REACTIVE_CROSS
    35,
#    endif
#    ifdef ENABLE_RGB_MATRIX_SOLID_REACTIVE_MULTICROSS
    36,
#    endif
#    ifdef ENABLE_RGB_MATRIX_SOLID_REACTIVE_NEXUS
    37,
#    endif
#    ifdef ENABLE_RGB_MATRIX_SOLID_REACTIVE_MULTINEXUS
    38,
#    endif
#    ifdef ENABLE_RGB_MATRIX_SPLASH
    39,
#    endif
#    ifdef ENABLE_RGB_MATRIX_MULTISPLASH
    40,
#    endif
#    ifdef ENABLE_RGB_MATRIX_SOLID_SPLASH
    41,
#    endif
#    ifdef ENABLE_RGB_MATRIX_SOLID_MULTISPLASH
    42,
#    endif
#endif
};
static uint8_t raw_hid_buffer[RAW_EPSIZE];

_Static_assert(RAW_EPSIZE >= 8, "OpenRGB responses require at least 8 bytes");
_Static_assert(sizeof(openrgb_rgb_matrix_effects_indexes) + 2 < RAW_EPSIZE, "OpenRGB modes exceed response capacity");

/* Reports may arrive short through the transport. Never inspect a field until
 * its bytes are present. Bulk updates intentionally have no response in 0x0D. */
static bool openrgb_request_valid(const uint8_t *data, uint8_t length) {
    switch (data[0]) {
        case OPENRGB_GET_PROTOCOL_VERSION:
        case OPENRGB_GET_QMK_VERSION:
        case OPENRGB_GET_DEVICE_INFO:
        case OPENRGB_GET_MODE_INFO:
        case OPENRGB_GET_ENABLED_MODES:
            return true;
        case OPENRGB_GET_LED_INFO:
            return length >= 3 && data[2] <= (RAW_EPSIZE - 2) / 7;
        case OPENRGB_SET_MODE:
            return length >= 7;
        case OPENRGB_DIRECT_MODE_SET_SINGLE_LED:
            return length >= 5;
        case OPENRGB_DIRECT_MODE_SET_LEDS:
            return length >= 2 && data[1] <= (length - 2) / 4;
        default:
            return false;
    }
}

void raw_hid_receive(uint8_t *data, uint8_t length) {
    if (data == NULL || length == 0 || length > RAW_EPSIZE) {
        return;
    }

    memset(raw_hid_buffer, 0, sizeof(raw_hid_buffer));
    if (!openrgb_request_valid(data, length)) {
        if (data[0] != OPENRGB_DIRECT_MODE_SET_LEDS) {
            raw_hid_buffer[0]              = data[0];
            raw_hid_buffer[RAW_EPSIZE - 2] = OPENRGB_FAILURE;
            raw_hid_buffer[RAW_EPSIZE - 1] = OPENRGB_END_OF_MESSAGE;
            raw_hid_send(raw_hid_buffer, RAW_EPSIZE);
        }
        return;
    }

    switch (*data) {
        case OPENRGB_GET_PROTOCOL_VERSION:
            openrgb_get_protocol_version();
            break;
        case OPENRGB_GET_QMK_VERSION:
            openrgb_get_qmk_version();
            break;
        case OPENRGB_GET_DEVICE_INFO:
            openrgb_get_device_info();
            break;
        case OPENRGB_GET_MODE_INFO:
            openrgb_get_mode_info();
            break;
        case OPENRGB_GET_LED_INFO:
            openrgb_get_led_info(data);
            break;
        case OPENRGB_GET_ENABLED_MODES:
            openrgb_get_enabled_modes();
            break;

        case OPENRGB_SET_MODE:
            openrgb_set_mode(data);
            break;
        case OPENRGB_DIRECT_MODE_SET_SINGLE_LED:
            openrgb_direct_mode_set_single_led(data);
            break;
        case OPENRGB_DIRECT_MODE_SET_LEDS:
            openrgb_direct_mode_set_leds(data);
            break;
    }

    if (*data != OPENRGB_DIRECT_MODE_SET_LEDS) {
        raw_hid_buffer[RAW_EPSIZE - 1] = OPENRGB_END_OF_MESSAGE;
        raw_hid_send(raw_hid_buffer, RAW_EPSIZE);
        memset(raw_hid_buffer, 0x00, RAW_EPSIZE);
    }
}

void openrgb_get_protocol_version(void) {
    raw_hid_buffer[0] = OPENRGB_GET_PROTOCOL_VERSION;
    raw_hid_buffer[1] = OPENRGB_PROTOCOL_VERSION;
}
void openrgb_get_qmk_version(void) {
    raw_hid_buffer[0]    = OPENRGB_GET_QMK_VERSION;
    uint8_t current_byte = 1;
    for (uint8_t i = 0; (current_byte < (RAW_EPSIZE - 2)) && (QMK_VERSION[i] != 0); i++) {
        raw_hid_buffer[current_byte] = QMK_VERSION[i];
        current_byte++;
    }
}
void openrgb_get_device_info(void) {
    raw_hid_buffer[0] = OPENRGB_GET_DEVICE_INFO;
    raw_hid_buffer[1] = DRIVER_LED_TOTAL;
    raw_hid_buffer[2] = MATRIX_COLS * MATRIX_ROWS;

#define MASSDROP_VID 0x04D8
#if VENDOR_ID == MASSDROP_VID
#    define PRODUCT_STRING PRODUCT
#    define MANUFACTURER_STRING MANUFACTURER
#else
#    define PRODUCT_STRING STR(PRODUCT)
#    define MANUFACTURER_STRING STR(MANUFACTURER)
#endif

    uint8_t current_byte = 3;
    for (uint8_t i = 0; (current_byte < ((RAW_EPSIZE - 2) / 2)) && (PRODUCT_STRING[i] != 0); i++) {
        raw_hid_buffer[current_byte] = PRODUCT_STRING[i];
        current_byte++;
    }
    raw_hid_buffer[current_byte] = 0;
    current_byte++;

    for (uint8_t i = 0; (current_byte + 2 < RAW_EPSIZE) && (MANUFACTURER_STRING[i] != 0); i++) {
        raw_hid_buffer[current_byte] = MANUFACTURER_STRING[i];
        current_byte++;
    }
}
void openrgb_get_mode_info(void) {
    const HSV hsv_color = rgb_matrix_get_hsv();

    raw_hid_buffer[0] = OPENRGB_GET_MODE_INFO;
    raw_hid_buffer[1] = rgb_matrix_get_mode();
    raw_hid_buffer[2] = rgb_matrix_get_speed();
    raw_hid_buffer[3] = hsv_color.h;
    raw_hid_buffer[4] = hsv_color.s;
    raw_hid_buffer[5] = hsv_color.v;
}
void openrgb_get_led_info(uint8_t *data) {
    const uint8_t first_led   = data[1];
    const uint8_t number_leds = data[2];

    raw_hid_buffer[0] = OPENRGB_GET_LED_INFO;

    if (number_leds > (RAW_EPSIZE - 2) / 7) {
        raw_hid_buffer[RAW_EPSIZE - 2] = OPENRGB_FAILURE;
        return;
    }

    for (uint8_t i = 0; i < number_leds; i++) {
        const uint16_t led_idx  = (uint16_t)first_led + i;
        const size_t   data_idx = (size_t)i * 7;

        if (led_idx >= DRIVER_LED_TOTAL) {
            raw_hid_buffer[data_idx + 3] = OPENRGB_FAILURE;
            raw_hid_buffer[data_idx + 7] = KC_NO;
            continue;
        } else {
            raw_hid_buffer[data_idx + 1] = g_led_config.point[led_idx].x;
            raw_hid_buffer[data_idx + 2] = g_led_config.point[led_idx].y;
            raw_hid_buffer[data_idx + 3] = g_led_config.flags[led_idx];

#ifdef OPENRGB_DIRECT_MODE_UNBUFFERED
            raw_hid_buffer[data_idx + 4] = 0;
            raw_hid_buffer[data_idx + 5] = 0;
            raw_hid_buffer[data_idx + 6] = 0;
#else
            raw_hid_buffer[data_idx + 4] = g_openrgb_direct_mode_colors[led_idx].r;
            raw_hid_buffer[data_idx + 5] = g_openrgb_direct_mode_colors[led_idx].g;
            raw_hid_buffer[data_idx + 6] = g_openrgb_direct_mode_colors[led_idx].b;
#endif
        }

        uint8_t row   = 0;
        uint8_t col   = 0;
        uint8_t found = 0;

        for (row = 0; row < MATRIX_ROWS; row++) {
            for (col = 0; col < MATRIX_COLS; col++) {
                if (g_led_config.matrix_co[row][col] == led_idx) {
                    found = 1;
                    break;
                }
            }

            if (found == 1) {
                break;
            }
        }

        if (col >= MATRIX_COLS || row >= MATRIX_ROWS) {
            raw_hid_buffer[data_idx + 7] = KC_NO;
        } else {
            raw_hid_buffer[data_idx + 7] = pgm_read_byte(&keymaps[0][row][col]);
        }
    }
}
void openrgb_get_enabled_modes(void) {
    raw_hid_buffer[0]  = OPENRGB_GET_ENABLED_MODES;
    const uint8_t size = sizeof openrgb_rgb_matrix_effects_indexes / sizeof openrgb_rgb_matrix_effects_indexes[0];
    for (int i = 0; i < size; i++) {
        raw_hid_buffer[i + 1] = openrgb_rgb_matrix_effects_indexes[i];
    }
    raw_hid_buffer[size + 1] = RGB_MATRIX_OPENRGB_DIRECT;
}

void openrgb_set_mode(uint8_t *data) {
    const uint8_t h     = data[1];
    const uint8_t s     = data[2];
    const uint8_t v     = data[3];
    const uint8_t mode  = data[4];
    const uint8_t speed = data[5];
    const uint8_t save  = data[6];

    raw_hid_buffer[0] = OPENRGB_SET_MODE;

    if (mode >= RGB_MATRIX_EFFECT_MAX) {
        raw_hid_buffer[RAW_EPSIZE - 2] = OPENRGB_FAILURE;
        return;
    }

    if (save == 1) {
        rgb_matrix_mode(mode);
        rgb_matrix_set_speed(speed);
        rgb_matrix_sethsv(h, s, v);
    } else {
        rgb_matrix_mode_noeeprom(mode);
        rgb_matrix_set_speed_noeeprom(speed);
        rgb_matrix_sethsv_noeeprom(h, s, v);
    }

    raw_hid_buffer[RAW_EPSIZE - 2] = OPENRGB_SUCCESS;
}
void openrgb_direct_mode_set_single_led(uint8_t *data) {
    const uint8_t led = data[1];
    const uint8_t r   = data[2];
    const uint8_t g   = data[3];
    const uint8_t b   = data[4];

    raw_hid_buffer[0] = OPENRGB_DIRECT_MODE_SET_SINGLE_LED;

    if (led >= DRIVER_LED_TOTAL) {
        raw_hid_buffer[RAW_EPSIZE - 2] = OPENRGB_FAILURE;
        return;
    }

#ifdef OPENRGB_DIRECT_MODE_UNBUFFERED
    rgb_matrix_set_color(led, r, g, b);
#else
    g_openrgb_direct_mode_colors[led].r = r;
    g_openrgb_direct_mode_colors[led].g = g;
    g_openrgb_direct_mode_colors[led].b = b;
#endif

    raw_hid_buffer[RAW_EPSIZE - 2] = OPENRGB_SUCCESS;
}
void openrgb_direct_mode_set_leds(uint8_t *data) {
    const uint8_t number_leds = data[1];

    if (number_leds > (RAW_EPSIZE - 2) / 4) {
        return;
    }

    /* Validate the whole batch before changing any LED. An invalid final
     * record must not leave a partially applied packet. */
    for (uint8_t i = 0; i < number_leds; i++) {
        if (data[2 + (size_t)i * 4] >= DRIVER_LED_TOTAL) {
            return;
        }
    }

    for (uint8_t i = 0; i < number_leds; i++) {
#ifdef OPENRGB_DIRECT_MODE_UNBUFFERED
        uint8_t *p = data + (size_t)i * 4 + 2;
        rgb_matrix_set_color(p[0], p[1], p[2], p[3]);
#else
        const size_t data_idx = (size_t)i * 4;
        const uint8_t color_idx = data[data_idx + 2];

        g_openrgb_direct_mode_colors[color_idx].r = data[data_idx + 3];
        g_openrgb_direct_mode_colors[color_idx].g = data[data_idx + 4];
        g_openrgb_direct_mode_colors[color_idx].b = data[data_idx + 5];
#endif
    }
}
