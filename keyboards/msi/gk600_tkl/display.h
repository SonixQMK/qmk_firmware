// Copyright 2026 Umut Çağan DEMİRER (@c8dhjp4tyv-bit)
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t mode; // as in ch582.h
    uint8_t link; // ch582_link_t
    uint8_t battery;
    uint8_t charging, charged, caps, mac, gif;
} display_state_t;

void display_init(void);
void display_task(const display_state_t *now, bool on);
