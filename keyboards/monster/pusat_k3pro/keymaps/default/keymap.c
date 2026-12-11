// Copyright 2026 upboi
// SPDX-License-Identifier: GPL-2.0-or-later
#include QMK_KEYBOARD_H

// The full matrix is listed (not LAYOUT()) because it is the stock key table: rows 0-6, columns 0-19, and
// LED index = row x 20 + column. Two positions are not in LAYOUT because the ISO board has no key there:
// (2, 13) ANSI backslash and (4, 12) JIS Ro. They are kept as in the stock table.
// Row 6 is the top strip: G1-G5 = F13-F17, Rec = F18, M1-M4 and MR = K3_DESIGN_1-5.
// clang-format off
const uint16_t PROGMEM keymaps[][MATRIX_ROWS][MATRIX_COLS] = {
    [0] = {
        { KC_ESC,        KC_F1,         KC_F2,         KC_F3,         KC_F4,         KC_F5,         KC_F6,         KC_F7,         KC_F8,         KC_F9,         KC_F10,        KC_F11,        KC_F12,        KC_MNXT,       KC_PSCR,       KC_SCRL,       KC_PAUS,       K3_KNOB_MODE,  KC_MPRV,       KC_MPLY },
        { KC_GRV,        KC_1,          KC_2,          KC_3,          KC_4,          KC_5,          KC_6,          KC_7,          KC_8,          KC_9,          KC_0,          KC_MINS,       KC_EQL,        KC_BSPC,       KC_INS,        KC_HOME,       KC_PGUP,       KC_NUM,        KC_PSLS,       KC_PAST },
        { KC_TAB,        KC_Q,          KC_W,          KC_E,          KC_R,          KC_T,          KC_Y,          KC_U,          KC_I,          KC_O,          KC_P,          KC_LBRC,       KC_RBRC,       KC_BSLS,       KC_DEL,        KC_END,        KC_PGDN,       KC_P7,         KC_P8,         KC_P9 },
        { KC_CAPS,       KC_A,          KC_S,          KC_D,          KC_F,          KC_G,          KC_H,          KC_J,          KC_K,          KC_L,          KC_SCLN,       KC_QUOT,       KC_BSLS,       KC_ENT,        KC_NO,         KC_NO,         KC_NO,         KC_P4,         KC_P5,         KC_P6 },
        { KC_LSFT,       KC_NUBS,       KC_Z,          KC_X,          KC_C,          KC_V,          KC_B,          KC_N,          KC_M,          KC_COMM,       KC_DOT,        KC_SLSH,       KC_INT1,       KC_RSFT,       KC_NO,         KC_UP,         KC_NO,         KC_P1,         KC_P2,         KC_P3 },
        { KC_LCTL,       KC_LGUI,       KC_LALT,       KC_SPC,        KC_RALT,       MO(1),         KC_APP,        KC_PMNS,       KC_RCTL,       KC_PENT,       KC_PPLS,       KC_NO,         KC_NO,         KC_NO,         KC_LEFT,       KC_DOWN,       KC_RGHT,       KC_NO,         KC_P0,         KC_PDOT },
        { KC_F13,        KC_F14,        KC_F15,        KC_F16,        KC_F17,        KC_F18,        KC_NO,         KC_NO,         KC_NO,         KC_NO,         KC_NO,         KC_NO,         KC_NO,         KC_NO,         KC_NO,         K3_DESIGN_1,   K3_DESIGN_2,   K3_DESIGN_3,   K3_DESIGN_4,   K3_DESIGN_5 },
    },
    [1] = {
        { QK_BOOT,       KC_MSEL,       KC_VOLD,       KC_VOLU,       KC_MUTE,       KC_MSTP,       KC_MPRV,       KC_MPLY,       KC_MNXT,       KC_MAIL,       KC_WHOM,       KC_CALC,       KC_WSCH,       KC_TRNS,       EE_CLR,        KC_TRNS,       K3_SIDE_MODE,  KC_TRNS,       KC_TRNS,       KC_TRNS },
        { KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       K3_SPEED_DOWN, K3_SPEED_UP,   KC_TRNS,       K3_RGB_TOGGLE, K3_HUE_UP,     K3_SAT_UP,     KC_TRNS,       KC_TRNS,       KC_TRNS },
        { KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       K3_HUE_DOWN,   K3_SAT_DOWN,   KC_TRNS,       KC_TRNS,       KC_TRNS },
        { KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_NO,         KC_NO,         KC_NO,         KC_TRNS,       KC_TRNS,       KC_TRNS },
        { KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_NO,         K3_VAL_UP,     KC_NO,         KC_TRNS,       KC_TRNS,       KC_TRNS },
        { KC_TRNS,       GU_TOGG,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_NO,         KC_NO,         KC_NO,         K3_MODE_PREV,  K3_VAL_DOWN,   K3_MODE_NEXT,  KC_NO,         KC_TRNS,       KC_TRNS },
        { KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       K3_LED_TEST,   KC_NO,         KC_NO,         KC_NO,         KC_NO,         KC_NO,         KC_NO,         KC_NO,         KC_NO,         KC_NO,         KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS,       KC_TRNS },
    },
};
// clang-format on
