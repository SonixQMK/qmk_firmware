// Copyright 2026 Umut Çağan DEMİRER (@c8dhjp4tyv-bit)
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Values of the mode command */
enum { CH582_USB = 0x11, CH582_24G = 0x30, CH582_BT1 = 0x31, CH582_BT2, CH582_BT3 };

typedef enum { LINK_OFF, LINK_SEARCHING, LINK_PAIRING, LINK_UP } ch582_link_t;

void         ch582_select(uint8_t mode);
void         ch582_pair(void);
void         ch582_sleep(void); // before and after the chip sleeps
void         ch582_wake(void);
ch582_link_t ch582_link(void);
uint8_t      ch582_battery(void); // percent, 0xFF: not known yet
