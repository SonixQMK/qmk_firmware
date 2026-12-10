/* Copyright 2026 jasonfen
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 */
#pragma once

/* RGB sink rows, one R,B,G triplet per key row (decoded from the stock V1.09 firmware). */
#define SN32F2XX_RGB_MATRIX_ROW_PINS { \
    A10, A9,  A8,  \
    A13, A12, A11, \
    B0,  A15, A14, \
    B3,  B2,  B1,  \
    B5,  B7,  B4,  \
    B10, B14, D3   \
}

/* LED index of the three case indicators (switchless matrix slots (5,5), (5,7), (5,8)) */
#define KN85_LED_CAPS   85
#define KN85_LED_SCROLL 86
#define KN85_LED_WINLK  87

#define RGB_MATRIX_KEYPRESSES
