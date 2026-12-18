// Copyright 2026 QMK
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "quantum.h"

enum rk68_rgb_keycodes {
    BT_PROFILE1 = SAFE_RANGE,
    BT_PROFILE2,
    BT_PROFILE3,
    BT_PROFILE4,
    BT_PROFILE5,
    BT_PROFILE6,
    BT_PAIR,
    BT_RESET,
    RK68_RGB_SAFE_RANGE,
};

#ifdef BLUETOOTH_ENABLE
/** True while the ITON module reports low battery. Read by the keymap
 *  indicator. */
bool rk68_bt_battery_low(void);
#endif
