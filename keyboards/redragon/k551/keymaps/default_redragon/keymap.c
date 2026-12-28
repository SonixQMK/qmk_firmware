// Copyright 2026 Zach Schimke (@retsamedoc)
// SPDX-License-Identifier: GPL-2.0-or-later

#include QMK_KEYBOARD_H

enum layer_names {
    _BASE,
    _FN,
};

enum custom_keycodes {
    RGB_INS = QK_USER,
    RGB_HOM,
    RGB_PGU,
    RGB_DEL,
    RGB_END,
    RGB_PGD,
    RGB_DIR,
    RGB_COL,
    RGB_RST,
    RGB_CST,
};

extern bool          k551_rgb_reversed;
extern const uint8_t k551_rgb_hues[8];
extern uint8_t       k551_custom_colors[RGB_MATRIX_LED_COUNT];
extern bool          k551_custom_editing;
extern uint8_t       k551_custom_palette;

typedef struct {
    uint8_t reversed;
    uint8_t custom_colors[(RGB_MATRIX_LED_COUNT + 1) / 2];
} k551_config_t;

STATIC_ASSERT(sizeof(k551_config_t) == EECONFIG_USER_DATA_SIZE, "EECONFIG_USER_DATA_SIZE must match k551_config_t");

static k551_config_t k551_config;
static matrix_row_t  k551_painted_keys[MATRIX_ROWS];
static uint16_t      k551_blink_timer;
static bool          k551_blink_on;

// Each group approximates the three stock backlighting modes on the same key.
static const uint8_t rgb_mode_groups[][3] = {
    {RGB_MATRIX_CUSTOM_K551_CYCLE_ALL, RGB_MATRIX_BREATHING, RGB_MATRIX_SOLID_COLOR},                                                // Trial of Light, Breathing, Normally on
    {RGB_MATRIX_MULTISPLASH, RGB_MATRIX_SOLID_REACTIVE_SIMPLE, RGB_MATRIX_CUSTOM_K551_CUSTOM_COLORS},                                // Ripple Graff, Pass without Trace, Coastal
    {RGB_MATRIX_PIXEL_FRACTAL, RGB_MATRIX_CUSTOM_K551_CYCLE_SPIRAL, RGB_MATRIX_STARLIGHT_SMOOTH},                                    // Hurricane, Accumulate, Digital Times
    {RGB_MATRIX_CUSTOM_K551_CYCLE_LEFT_RIGHT, RGB_MATRIX_CUSTOM_K551_RAINBOW_MOVING_CHEVRON, RGB_MATRIX_CUSTOM_K551_CYCLE_PINWHEEL}, // Go with the Stream, Clouds Fly, Winding Paths
    {RGB_MATRIX_CUSTOM_K551_FLOWER_BLOOMING, RGB_MATRIX_CUSTOM_K551_CYCLE_UP_DOWN, RGB_MATRIX_STARLIGHT},                            // Flowers Blooming, Snow Winter Jasmine, Swift Action
    {RGB_MATRIX_CUSTOM_K551_BAND_VAL, RGB_MATRIX_HUE_BREATHING, RGB_MATRIX_CUSTOM_K551_CYCLE_OUT_IN},                                // Both Ways, Surmount, Fast and the Furious
};

// Four animation speed levels, matching the stock firmware.
static const uint8_t rgb_speeds[] = {64, 128, 192, 255};

static void step_rgb_speed(bool faster) {
    uint8_t current = rgb_matrix_get_speed();
    uint8_t last    = ARRAY_SIZE(rgb_speeds) - 1;

    if (faster) {
        for (uint8_t i = 0; i < last; i++) {
            if (rgb_speeds[i] > current) {
                rgb_matrix_set_speed(rgb_speeds[i]);
                return;
            }
        }
        rgb_matrix_set_speed(rgb_speeds[last]);
    } else {
        for (uint8_t i = last; i > 0; i--) {
            if (rgb_speeds[i] < current) {
                rgb_matrix_set_speed(rgb_speeds[i]);
                return;
            }
        }
        rgb_matrix_set_speed(rgb_speeds[0]);
    }
}

static void set_rgb_reversed(bool reversed) {
    k551_rgb_reversed    = reversed;
    k551_config.reversed = reversed;
    eeconfig_update_user_datablock_field(k551_config, reversed);
}

static void save_custom_colors(void) {
    memset(k551_config.custom_colors, 0, sizeof(k551_config.custom_colors));
    for (uint8_t i = 0; i < RGB_MATRIX_LED_COUNT; i++) {
        k551_config.custom_colors[i / 2] |= (k551_custom_colors[i] & 0x0F) << ((i % 2) * 4);
    }
    eeconfig_update_user_datablock_field(k551_config, custom_colors);
}

static void load_custom_colors(void) {
    for (uint8_t i = 0; i < RGB_MATRIX_LED_COUNT; i++) {
        k551_custom_colors[i] = (k551_config.custom_colors[i / 2] >> ((i % 2) * 4)) & 0x0F;
    }
}

// Start with WASD and the arrow keys lit in red.
static void set_default_custom_colors(void) {
    static const uint8_t defaults[][2] = {{2, 2}, {3, 1}, {3, 2}, {3, 3}, {4, 15}, {5, 14}, {5, 15}, {5, 16}};
    memset(k551_custom_colors, 0, sizeof(k551_custom_colors));
    for (uint8_t i = 0; i < ARRAY_SIZE(defaults); i++) {
        uint8_t led = g_led_config.matrix_co[defaults[i][0]][defaults[i][1]];
        if (led != NO_LED) {
            k551_custom_colors[led] = 1;
        }
    }
}

void eeconfig_init_user_datablock(void) {
    k551_config.reversed = 0;
    eeconfig_update_user_datablock_field(k551_config, reversed);
    set_default_custom_colors();
    save_custom_colors();
}

static void paint_key(keypos_t key) {
    uint8_t led = g_led_config.matrix_co[key.row][key.col];
    if (led != NO_LED) {
        k551_custom_colors[led] = k551_custom_palette;
    }
}

static void stop_custom_editing(void) {
    if (!k551_custom_editing) {
        return;
    }
    k551_custom_editing = false;
    save_custom_colors();
    led_update_kb(host_keyboard_led_state());
}

static void handle_custom_key(void) {
    if (k551_custom_editing) {
        stop_custom_editing();
    } else if (rgb_matrix_is_enabled() && rgb_matrix_get_mode() == RGB_MATRIX_CUSTOM_K551_CUSTOM_COLORS) {
        k551_custom_editing = true;
        k551_blink_on       = true;
        k551_blink_timer    = timer_read();
        led_update_ports((led_t){.num_lock = true, .caps_lock = true, .scroll_lock = true});
    } else {
        rgb_matrix_enable();
        rgb_matrix_mode(RGB_MATRIX_CUSTOM_K551_CUSTOM_COLORS);
    }
}

bool led_update_user(led_t led_state) {
    return !k551_custom_editing;
}

void housekeeping_task_user(void) {
    if (k551_custom_editing && timer_elapsed(k551_blink_timer) >= 250) {
        k551_blink_timer = timer_read();
        k551_blink_on    = !k551_blink_on;
        led_update_ports((led_t){.num_lock = k551_blink_on, .caps_lock = k551_blink_on, .scroll_lock = k551_blink_on});
    }
}

static void cycle_rgb_mode_group(const uint8_t *group) {
    uint8_t next = group[0];

    if (rgb_matrix_is_enabled()) {
        uint8_t current = rgb_matrix_get_mode();
        for (uint8_t i = 0; i < 3; i++) {
            if (group[i] == current) {
                next = group[(i + 1) % 3];
                break;
            }
        }
    } else {
        rgb_matrix_enable();
    }

    rgb_matrix_mode(next);
}

static void cycle_rgb_color(void) {
    if (k551_custom_editing) {
        k551_custom_palette = (k551_custom_palette + 1) % (ARRAY_SIZE(k551_rgb_hues) + 1);
        return;
    }

    uint8_t current = rgb_matrix_get_hue();
    uint8_t next    = k551_rgb_hues[0];
    for (uint8_t i = 0; i < ARRAY_SIZE(k551_rgb_hues); i++) {
        if (k551_rgb_hues[i] > current) {
            next = k551_rgb_hues[i];
            break;
        }
    }
    rgb_matrix_sethsv(next, 255, rgb_matrix_get_val());
}

static void reset_rgb(void) {
    stop_custom_editing();
    set_rgb_reversed(false);
    set_default_custom_colors();
    save_custom_colors();
    eeconfig_update_rgb_matrix_default();
    rgb_matrix_mode(rgb_matrix_get_mode());
}

void keyboard_post_init_user(void) {
    eeconfig_read_user_datablock(&k551_config, 0, sizeof(k551_config));
    k551_rgb_reversed = k551_config.reversed != 0;
    load_custom_colors();
}

bool process_record_user(uint16_t keycode, keyrecord_t *record) {
    keypos_t key = record->event.key;
    if (IS_KEYEVENT(record->event) && !record->event.pressed && (k551_painted_keys[key.row] & ((matrix_row_t)1 << key.col))) {
        k551_painted_keys[key.row] &= ~((matrix_row_t)1 << key.col);
        return false;
    }

    if (k551_custom_editing && record->event.pressed && IS_KEYEVENT(record->event)) {
        switch (keycode) {
            case RGB_CST:
            case RGB_COL:
            case RGB_INS ... RGB_PGD:
            case RGB_RST:
            case RM_VALU:
            case RM_VALD:
                break;
            case QK_BOOT:
                stop_custom_editing();
                break;
            case MO(_FN):
                paint_key(key);
                break;
            default:
                paint_key(key);
                k551_painted_keys[key.row] |= (matrix_row_t)1 << key.col;
                return false;
        }
    }

    switch (keycode) {
        case KC_APP:
            return !keymap_config.no_gui;
        case RGB_CST:
            if (record->event.pressed) {
                handle_custom_key();
            }
            return false;
        case RGB_INS ... RGB_PGD:
            if (record->event.pressed) {
                stop_custom_editing();
                cycle_rgb_mode_group(rgb_mode_groups[keycode - RGB_INS]);
            }
            return false;
        case RGB_DIR:
            if (record->event.pressed) {
                set_rgb_reversed(!k551_rgb_reversed);
            }
            return false;
        case RGB_COL:
            if (record->event.pressed) {
                cycle_rgb_color();
            }
            return false;
        case RM_SPDU:
        case RM_SPDD:
            if (record->event.pressed) {
                step_rgb_speed(keycode == RM_SPDU);
            }
            return false;
        case RGB_RST:
            if (record->event.pressed) {
                reset_rgb();
            }
            return false;
        default:
            return true;
    }
}

// clang-format off
const uint16_t PROGMEM keymaps[][MATRIX_ROWS][MATRIX_COLS] = {
    /*
     * ┌───┐   ┌───┬───┬───┬───┐ ┌───┬───┬───┬───┐ ┌───┬───┬───┬───┐ ┌───┬───┬───┐
     * │Esc│   │F1 │F2 │F3 │F4 │ │F5 │F6 │F7 │F8 │ │F9 │F10│F11│F12│ │PSc│Scr│Pse│
     * └───┘   └───┴───┴───┴───┘ └───┴───┴───┴───┘ └───┴───┴───┴───┘ └───┴───┴───┘
     * ┌───┬───┬───┬───┬───┬───┬───┬───┬───┬───┬───┬───┬───┬───────┐ ┌───┬───┬───┐ ┌───┬───┬───┬───┐
     * │ ` │ 1 │ 2 │ 3 │ 4 │ 5 │ 6 │ 7 │ 8 │ 9 │ 0 │ - │ = │ Backsp│ │Ins│Hom│PgU│ │Num│ / │ * │ - │
     * ├───┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─────┤ ├───┼───┼───┤ ├───┼───┼───┼───┤
     * │ Tab │ Q │ W │ E │ R │ T │ Y │ U │ I │ O │ P │ [ │ ] │  \  │ │Del│End│PgD│ │ 7 │ 8 │ 9 │   │
     * ├─────┴┬──┴┬──┴┬──┴┬──┴┬──┴┬──┴┬──┴┬──┴┬──┴┬──┴┬──┴┬──┴─────┤ └───┴───┴───┘ ├───┼───┼───┤ + │
     * │ Caps │ A │ S │ D │ F │ G │ H │ J │ K │ L │ ; │ ' │  Enter │               │ 4 │ 5 │ 6 │   │
     * ├──────┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴─┬─┴────────┤     ┌───┐     ├───┼───┼───┼───┤
     * │ Shift  │ Z │ X │ C │ V │ B │ N │ M │ , │ . │ / │    Shift │     │ ↑ │     │ 1 │ 2 │ 3 │   │
     * ├────┬───┴┬──┴─┬─┴───┴───┴───┴───┴───┴──┬┴───┼───┴┬────┬────┤ ┌───┼───┼───┐ ├───┴───┼───┤Ent│
     * │Ctrl│GUI │Alt │                        │ Alt│ Fn │Menu│Ctrl│ │ ← │ ↓ │ → │ │   0   │ . │   │
     * └────┴────┴────┴────────────────────────┴────┴────┴────┴────┘ └───┴───┴───┘ └───────┴───┴───┘
     */
    [_BASE] = LAYOUT_fullsize_ansi(
        KC_ESC,           KC_F1,   KC_F2,   KC_F3,   KC_F4,   KC_F5,   KC_F6,   KC_F7,   KC_F8,   KC_F9,   KC_F10,  KC_F11,  KC_F12,     KC_PSCR, KC_SCRL, KC_PAUS,

        KC_GRV,  KC_1,    KC_2,    KC_3,    KC_4,    KC_5,    KC_6,    KC_7,    KC_8,    KC_9,    KC_0,    KC_MINS, KC_EQL,  KC_BSPC,    KC_INS,  KC_HOME, KC_PGUP,    KC_NUM,  KC_PSLS, KC_PAST, KC_PMNS,
        KC_TAB,  KC_Q,    KC_W,    KC_E,    KC_R,    KC_T,    KC_Y,    KC_U,    KC_I,    KC_O,    KC_P,    KC_LBRC, KC_RBRC, KC_BSLS,    KC_DEL,  KC_END,  KC_PGDN,    KC_P7,   KC_P8,   KC_P9,   KC_PPLS,
        KC_CAPS, KC_A,    KC_S,    KC_D,    KC_F,    KC_G,    KC_H,    KC_J,    KC_K,    KC_L,    KC_SCLN, KC_QUOT,          KC_ENT,                                   KC_P4,   KC_P5,   KC_P6,
        KC_LSFT,          KC_Z,    KC_X,    KC_C,    KC_V,    KC_B,    KC_N,    KC_M,    KC_COMM, KC_DOT,  KC_SLSH,          KC_RSFT,             KC_UP,               KC_P1,   KC_P2,   KC_P3,   KC_PENT,
        KC_LCTL, KC_LGUI, KC_LALT,                            KC_SPC,                             KC_RALT, MO(_FN), KC_APP,  KC_RCTL,    KC_LEFT, KC_DOWN, KC_RGHT,    KC_P0,            KC_PDOT
    ),
    [_FN] = LAYOUT_fullsize_ansi(
        QK_BOOT,          KC_MSEL, KC_VOLD, KC_VOLU, KC_MUTE, KC_MSTP, KC_MPRV, KC_MPLY, KC_MNXT, KC_MAIL, KC_WHOM, KC_CALC, KC_WSCH,    RGB_RST, _______, _______,

        RGB_CST, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, RM_SPDD, RM_SPDU, _______,    RGB_INS, RGB_HOM, RGB_PGU,    _______, _______, _______, _______,
        _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,    RGB_DEL, RGB_END, RGB_PGD,    _______, _______, _______, _______,
        _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,          _______,                                  _______, _______, _______,
        _______,          _______, _______, _______, _______, _______, _______, _______, _______, _______, _______,          _______,             RM_VALU,             _______, _______, _______, _______,
        _______, GU_TOGG, _______,                            _______,                            _______, _______, _______, _______,    RGB_DIR, RM_VALD, RGB_COL,    _______,          _______
    )
};
// clang-format on
