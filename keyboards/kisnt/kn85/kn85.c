/* Copyright 2026 jasonfen
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */
#include "quantum.h"

#ifdef RGB_MATRIX_ENABLE
/* The Caps / Scr / Win-lock lights on the case are ordinary RGB matrix LEDs.
 * Keep them dark unless their state is active, regardless of the running effect. */
static void kn85_indicator(uint8_t index, bool on) {
    if (on) {
        rgb_matrix_set_color(index, RGB_WHITE);
    } else {
        rgb_matrix_set_color(index, RGB_OFF);
    }
}

bool rgb_matrix_indicators_advanced_kb(uint8_t led_min, uint8_t led_max) {
    if (!rgb_matrix_indicators_advanced_user(led_min, led_max)) {
        return false;
    }
    led_t state = host_keyboard_led_state();
    if (KN85_LED_CAPS >= led_min && KN85_LED_CAPS < led_max) kn85_indicator(KN85_LED_CAPS, state.caps_lock);
    if (KN85_LED_SCROLL >= led_min && KN85_LED_SCROLL < led_max) kn85_indicator(KN85_LED_SCROLL, state.scroll_lock);
    if (KN85_LED_WINLK >= led_min && KN85_LED_WINLK < led_max) kn85_indicator(KN85_LED_WINLK, keymap_config.no_gui);
    return true;
}
#endif
