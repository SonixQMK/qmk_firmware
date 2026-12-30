// Copyright 2026 Umut Çağan DEMİRER (@c8dhjp4tyv-bit)
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

/* LED sinks, six groups of R, B, G. Columns are shared with the key matrix. */
#define SN32F2XX_RGB_MATRIX_ROW_PINS { A11, B4, B5, A8, A9, D8, D9, D10, D11, D12, D13, D16, D17, D18, C10, C11, C12, C13 }
#define SN32F2XX_PWM_CONTROL SOFTWARE_PWM // 16 columns do not fit the 12 PWM outputs of CT16B1

/* A pressed key must not pull its shared column to the active (low) level of the LEDs. */
#define MATRIX_UNSELECT_DRIVE_HIGH

/* Slider and charger inputs */
#define MODE_BT_PIN B12   // low: Bluetooth
#define MODE_24G_PIN B13  // low: 2.4 GHz, both high: USB
#define MAC_PIN B1        // low: Mac
#define CABLE_PIN B17     // high: charging cable plugged in
#define CHARGED_PIN B16   // high: battery full

#define WIN_LOCK_LED_PIN B18 // Caps Lock and Scroll Lock are in keyboard.json

#define EECONFIG_KB_DATA_SIZE 2

/* Screen: 160 x 96, ST7735 commands */
#define SPI_DRIVER SPID0
#define SPI_SCK_PIN D0
#define SPI_MOSI_PIN D2
#define SPI_MISO_PIN NO_PIN
#define LCD_CS_PIN B8
#define LCD_DC_PIN D14
#define LCD_RST_PIN A17
#define LCD_BACKLIGHT_PIN A16
#define QUANTUM_PAINTER_DISPLAY_TIMEOUT 0

/* Picture flash on SPI1 */
#define FLASH_CS_PIN A13
