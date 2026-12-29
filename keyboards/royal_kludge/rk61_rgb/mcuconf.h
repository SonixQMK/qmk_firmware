// Copyright 2026 QMK
// SPDX-License-Identifier: GPL-2.0-or-later

/**
 * SPI driver settings
 */
#ifdef BLUETOOTH_ITON_BT
#define SN32_SPI_USE_SPI0   TRUE
#endif

#include_next <mcuconf.h>
