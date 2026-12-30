// Copyright 2026 Umut Çağan DEMİRER (@c8dhjp4tyv-bit)
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include_next <mcuconf.h>

#define SN32_PWM_USE_CT16B1 TRUE
#define SN32_PWM_NO_RESET TRUE

/* The radio link loses data when it is served late, the LEDs do not. */
#define SN32_SERIAL_USE_UART2 TRUE
#define SN32_SERIAL_UART2_PRIORITY 1
#define SN32_PWM_CT16B1_IRQ_PRIORITY 3

#define SN32_SPI_USE_SPI0 TRUE
