// Copyright 2026 Umut Çağan DEMİRER (@c8dhjp4tyv-bit)
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "qp.h"

void gif_init(void);
bool gif_available(void);
/* Plays the GIF; call often. Returns true while a picture is on its way and the panel must be left alone. */
bool gif_task(painter_device_t lcd, bool play);
