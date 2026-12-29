// Copyright 2026 Zach Schimke (@retsamedoc)
// SPDX-License-Identifier: GPL-2.0-or-later

// Reversible versions of QMK's built-in RGB effects.
RGB_MATRIX_EFFECT(K551_CYCLE_ALL)
RGB_MATRIX_EFFECT(K551_CYCLE_LEFT_RIGHT)
RGB_MATRIX_EFFECT(K551_CYCLE_UP_DOWN)
RGB_MATRIX_EFFECT(K551_RAINBOW_MOVING_CHEVRON)
RGB_MATRIX_EFFECT(K551_CYCLE_OUT_IN)
RGB_MATRIX_EFFECT(K551_CYCLE_PINWHEEL)
RGB_MATRIX_EFFECT(K551_CYCLE_SPIRAL)
RGB_MATRIX_EFFECT(K551_FLOWER_BLOOMING)
RGB_MATRIX_EFFECT(K551_BAND_VAL)
// Per-key custom colors, shown as the stock "Coastal" mode.
RGB_MATRIX_EFFECT(K551_CUSTOM_COLORS)

#ifdef RGB_MATRIX_CUSTOM_EFFECT_IMPLS

// Pull in the built-in implementations without registering them as separate effects.
#    ifndef ENABLE_RGB_MATRIX_CYCLE_ALL
#        define ENABLE_RGB_MATRIX_CYCLE_ALL
#        include "cycle_all_anim.h"
#        undef ENABLE_RGB_MATRIX_CYCLE_ALL
#    endif
#    ifndef ENABLE_RGB_MATRIX_CYCLE_LEFT_RIGHT
#        define ENABLE_RGB_MATRIX_CYCLE_LEFT_RIGHT
#        include "cycle_left_right_anim.h"
#        undef ENABLE_RGB_MATRIX_CYCLE_LEFT_RIGHT
#    endif
#    ifndef ENABLE_RGB_MATRIX_CYCLE_UP_DOWN
#        define ENABLE_RGB_MATRIX_CYCLE_UP_DOWN
#        include "cycle_up_down_anim.h"
#        undef ENABLE_RGB_MATRIX_CYCLE_UP_DOWN
#    endif
#    ifndef ENABLE_RGB_MATRIX_RAINBOW_MOVING_CHEVRON
#        define ENABLE_RGB_MATRIX_RAINBOW_MOVING_CHEVRON
#        include "rainbow_moving_chevron_anim.h"
#        undef ENABLE_RGB_MATRIX_RAINBOW_MOVING_CHEVRON
#    endif
#    ifndef ENABLE_RGB_MATRIX_CYCLE_OUT_IN
#        define ENABLE_RGB_MATRIX_CYCLE_OUT_IN
#        include "cycle_out_in_anim.h"
#        undef ENABLE_RGB_MATRIX_CYCLE_OUT_IN
#    endif
#    ifndef ENABLE_RGB_MATRIX_CYCLE_PINWHEEL
#        define ENABLE_RGB_MATRIX_CYCLE_PINWHEEL
#        include "cycle_pinwheel_anim.h"
#        undef ENABLE_RGB_MATRIX_CYCLE_PINWHEEL
#    endif
#    ifndef ENABLE_RGB_MATRIX_CYCLE_SPIRAL
#        define ENABLE_RGB_MATRIX_CYCLE_SPIRAL
#        include "cycle_spiral_anim.h"
#        undef ENABLE_RGB_MATRIX_CYCLE_SPIRAL
#    endif
#    ifndef ENABLE_RGB_MATRIX_FLOWER_BLOOMING
#        define ENABLE_RGB_MATRIX_FLOWER_BLOOMING
#        include "flower_blooming_anim.h"
#        undef ENABLE_RGB_MATRIX_FLOWER_BLOOMING
#    endif
#    ifndef ENABLE_RGB_MATRIX_BAND_VAL
#        define ENABLE_RGB_MATRIX_BAND_VAL
#        include "colorband_val_anim.h"
#        undef ENABLE_RGB_MATRIX_BAND_VAL
#    endif

bool k551_rgb_reversed = false;

static bool k551_run_reversible(effect_params_t *params, bool (*effect)(effect_params_t *)) {
    uint32_t timer = g_rgb_timer;
    if (k551_rgb_reversed) {
        g_rgb_timer = -timer;
    }
    bool rendering = effect(params);
    g_rgb_timer    = timer;
    return rendering;
}

#    define K551_REVERSIBLE_EFFECT(name)                   \
        static bool K551_##name(effect_params_t *params) { \
            return k551_run_reversible(params, name);      \
        }

K551_REVERSIBLE_EFFECT(CYCLE_ALL)
K551_REVERSIBLE_EFFECT(CYCLE_LEFT_RIGHT)
K551_REVERSIBLE_EFFECT(CYCLE_UP_DOWN)
K551_REVERSIBLE_EFFECT(RAINBOW_MOVING_CHEVRON)
K551_REVERSIBLE_EFFECT(CYCLE_OUT_IN)
K551_REVERSIBLE_EFFECT(CYCLE_PINWHEEL)
K551_REVERSIBLE_EFFECT(CYCLE_SPIRAL)
K551_REVERSIBLE_EFFECT(FLOWER_BLOOMING)
K551_REVERSIBLE_EFFECT(BAND_VAL)

#    undef K551_REVERSIBLE_EFFECT

// Red, orange, yellow, green, cyan, blue, purple, violet.
const uint8_t k551_rgb_hues[8] = {0, 21, 43, 85, 128, 170, 191, 213};

// 0 turns an LED off; 1 to 8 select a color from k551_rgb_hues.
uint8_t k551_custom_colors[RGB_MATRIX_LED_COUNT];
bool    k551_custom_editing = false;
uint8_t k551_custom_palette = 1;

static bool K551_CUSTOM_COLORS(effect_params_t *params) {
    RGB_MATRIX_USE_LIMITS(led_min, led_max);

    uint8_t palette_led = g_led_config.matrix_co[1][0];
    for (uint8_t i = led_min; i < led_max; i++) {
        RGB_MATRIX_TEST_LED_FLAGS();
        uint8_t color = (k551_custom_editing && i == palette_led) ? k551_custom_palette : k551_custom_colors[i];
        if (color == 0 || color > ARRAY_SIZE(k551_rgb_hues)) {
            rgb_matrix_set_color(i, 0, 0, 0);
        } else {
            rgb_t rgb = rgb_matrix_hsv_to_rgb((hsv_t){k551_rgb_hues[color - 1], 255, rgb_matrix_config.hsv.v});
            rgb_matrix_set_color(i, rgb.r, rgb.g, rgb.b);
        }
    }
    return rgb_matrix_check_finished_leds(led_max);
}

#endif // RGB_MATRIX_CUSTOM_EFFECT_IMPLS
