// Copyright 2026 upboi
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Monster Pusat K3 Pro (SN32F248B).
#pragma once

// Key scan: the stock firmware drives a column LOW and reads the rows -> ROW2COL.
#define MATRIX_UNSELECT_DRIVE_HIGH

// LED rows, in the R, B, G order the driver expects (7 rows x 3 = 21 pins).
#define SN32F2XX_RGB_MATRIX_ROW_PINS \
    { C0, C1, C3, C4, C5, C6, C7, C8, C9, C10, C11, C12, B6, B7, B8, B9, B10, B11, C13, A15, C14 }

// PWM on the columns (like stock: CT16B1 PWM0-14 = A0-A14, PWM16-20 = B0-B4).
// It cannot go on the rows: A15 and C7, C14 and B6 share a PWM channel ((port * 16 + pin) % 24).
#define SN32F2XX_PWM_DIRECTION COL2ROW
// Stock: PWMCTRL = 0 (PWM mode 1 = active LOW) on the columns; on the rows only the current phase's pin is HIGH.
#define SN32F2XX_PWM_OUTPUT_ACTIVE_LEVEL SN32F2XX_PWM_OUTPUT_ACTIVE_LOW
#define SN32F2XX_RGB_OUTPUT_ACTIVE_LEVEL SN32F2XX_RGB_OUTPUT_ACTIVE_HIGH

// Settings changed with the FN keys or the knob are written to flash once, after this long without changes.
#define K3_SAVE_DELAY_MS 3000

// EEPROM emulation (wear-levelled, in flash). The logical size is cached in RAM; the default 1 KB does not
// fit in the 8 KB of RAM next to 140 LEDs. The persistent settings (QMK core + 4 bytes of keyboard
// settings) are far below 256 bytes. Backing store in flash: 1 KB (16 pages).
#define WEAR_LEVELING_BACKING_SIZE 1024
#define WEAR_LEVELING_LOGICAL_SIZE 256
