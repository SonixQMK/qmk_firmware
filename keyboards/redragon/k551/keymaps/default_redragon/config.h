// Copyright 2026 Zach Schimke (@retsamedoc)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// These effects are replaced by the reversible versions in rgb_matrix_user.inc.
#undef ENABLE_RGB_MATRIX_BAND_VAL
#undef ENABLE_RGB_MATRIX_CYCLE_ALL
#undef ENABLE_RGB_MATRIX_CYCLE_LEFT_RIGHT
#undef ENABLE_RGB_MATRIX_CYCLE_OUT_IN
#undef ENABLE_RGB_MATRIX_CYCLE_PINWHEEL
#undef ENABLE_RGB_MATRIX_CYCLE_SPIRAL
#undef ENABLE_RGB_MATRIX_CYCLE_UP_DOWN
#undef ENABLE_RGB_MATRIX_FLOWER_BLOOMING
#undef ENABLE_RGB_MATRIX_RAINBOW_MOVING_CHEVRON
#undef ENABLE_RGB_MATRIX_GRADIENT_LEFT_RIGHT

#define RGB_MATRIX_DEFAULT_MODE RGB_MATRIX_CUSTOM_K551_CYCLE_LEFT_RIGHT
#define RGB_MATRIX_DEFAULT_SPD 128

// One byte for the animation direction, then two 4-bit custom colors per byte.
#define EECONFIG_USER_DATA_SIZE 53
