// Copyright 2026 Zach Schimke (@retsamedoc)
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// SN32 has no hardware ID support, so leave out the USB serial number.
#define SERIAL_NUMBER_USE_HARDWARE_ID FALSE

#define MATRIX_UNSELECT_DRIVE_HIGH

#define SN32F2XX_RGB_MATRIX_ROW_PINS {C0, C1, C3, C4, C5, C6, C7, C8, C9, C10, C11, C12, B6, B7, B8, B9, B10, B11}
#define SN32F2XX_PWM_OUTPUT_ACTIVE_LEVEL SN32F2XX_PWM_OUTPUT_ACTIVE_HIGH
#define SN32F2XX_RGB_OUTPUT_ACTIVE_LEVEL SN32F2XX_RGB_OUTPUT_ACTIVE_LOW
