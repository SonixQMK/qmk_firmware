// Copyright 2026 QMK
// SPDX-License-Identifier: GPL-2.0-or-later

// !!! DO NOT ADD #pragma once !!! //

// Step 1.
// Declare custom effects using the RGB_MATRIX_EFFECT macro
// (note the lack of semicolon after the macro!)
RGB_MATRIX_EFFECT(bt_pairing_effect)

// Step 2.
// Define effects inside the `RGB_MATRIX_CUSTOM_EFFECT_IMPLS` ifdef block
#ifdef RGB_MATRIX_CUSTOM_EFFECT_IMPLS

// LED index of the BT_PROFILE1 key on the WINFN/MACFN layers ([1,1]);
// override in config.h if the layout changes.
#    ifndef BT_PROFILE_KEY_BASE
#        define BT_PROFILE_KEY_BASE 15
#    endif

extern int8_t curr_bt_profile;

static uint16_t intensity_value;

static bool bt_pairing_effect(effect_params_t *params) {
    if (params->init) {
        intensity_value = 0;
    }

    RGB_MATRIX_USE_LIMITS(led_min, led_max);

    // Step once per frame, not once per LED: the ramp speed is the same
    // on boards with different LED counts.
    uint8_t v = (intensity_value++) >> 2;

    for (uint8_t i = led_min; i < led_max; i++) {
        RGB_MATRIX_TEST_LED_FLAGS();
        if (curr_bt_profile >= 0 && i == (uint8_t)(BT_PROFILE_KEY_BASE + curr_bt_profile)) {
            rgb_matrix_set_color(i, v, v, v);
        } else {
            rgb_matrix_set_color(i, 1, 1, 1);
        }
    }

    return rgb_matrix_check_finished_leds(led_max);
}

#endif // RGB_MATRIX_CUSTOM_EFFECT_IMPLS