/* Copyright 2020 Adam Honse <calcprogrammer1@gmail.com>
 * Copyright 2023 Stephan Reichholf <stephan@reichholf.net>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#define SN32F2XX_RGB_MATRIX_ROW_PINS { C0, C1, C3, C4, C5, C6, C7, C8, C9, C10, C11, C12, B6, B7, B8, B9, B10, B11 }

// With ROW2COL PWM, the R, G, and B channels of a column turn on together and white shows red.
// With COL2ROW PWM, one channel turns on at a time.
#define SN32F2XX_PWM_DIRECTION COL2ROW
