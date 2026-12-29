// Copyright 2026 upboi
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Monster Pusat K3 Pro: custom keycodes and the raw HID protocol.
#pragma once

#include "quantum.h"

enum k3_keycodes {
    K3_KNOB_MODE = QK_KB_0, // volume knob: volume <-> RGB brightness (first key above the numpad on stock)
    K3_VAL_UP,
    K3_VAL_DOWN,
    K3_SPEED_UP,
    K3_SPEED_DOWN,
    K3_MODE_NEXT,
    K3_MODE_PREV,
    K3_HUE_UP,
    K3_HUE_DOWN,
    K3_SAT_UP,
    K3_SAT_DOWN,
    K3_RGB_TOGGLE,
    K3_SIDE_MODE, // side LEDs: follow the effect / off / solid colour
    K3_LED_TEST,  // light the LEDs one by one (for mapping)
    K3_DESIGN_1,  // M1-M4 and MR: show the design stored on the keyboard; press again to go back to the effect
    K3_DESIGN_2,
    K3_DESIGN_3,
    K3_DESIGN_4,
    K3_DESIGN_5,
};

// Raw HID protocol (32-byte reports). Used by a companion app; the keyboard works fine without it.
// Byte 0 = command, byte 1 = 'K' (0x4B). The reply is the same report with byte 1 = status (0 = OK).
#define K3_MAGIC 0x4B
enum k3_commands {
    K3_HELLO = 0x50, // -> version, LED count, rows, cols, live mode on
    K3_LIVE_ON,      // [2] = timeout (x100 ms, 0 = 2 s)
    K3_LIVE_OFF,
    K3_MASK,       // [2..19] = 140-bit mask (LED i -> byte i/8, bit i%8)
    K3_COLOR,      // [2] = first LED, [3] = count (<= 9), [4..] = R G B ...
    K3_FILL,       // [2..4] = R G B, whole live buffer
    K3_KEEP,       // only refreshes the timeout
    K3_BOOTLOADER, // [2..9] = K3_BOOT_SEQUENCE -> reply, then ROM bootloader (recovery that needs no keys)
    // Version 2: designs stored on the keyboard (written to flash, only when the host asks).
    K3_DESIGN_SAVE,   // 0x58: [2] = design 1-5. Writes the live buffer to flash -> [3] pages written, [4] verified
    K3_DESIGN_READ,   // 0x59: [2] = design 1-5, [3] = first LED, [4] = count (<= 9) -> [5..] R G B ...
    K3_DESIGN_SELECT, // 0x5A: [2] = 0 (effect) or 1-5 (must be stored)
    // Version 2: the keyboard's own effects (same settings as the FN keys).
    K3_EFFECT_GET, // 0x5B: -> [2] mode, [3] hue, [4] saturation, [5] brightness, [6] speed, [7] RGB on,
                   //          [8] effect count, [9] max brightness, [10] side LED mode,
                   //          [11] idle timeout (minutes, 0 = never)
    K3_EFFECT_SET, // 0x5C: [2] mode, [3] H, [4] S, [5] V, [6] speed, [7] RGB on, [8] side LED mode,
                   //       [9] bit 0 = leave the selected design (show the effect), [10] idle timeout (minutes).
                   //       Saved to flash after 3 s without changes.
    K3_ACTIVE,     // 0x5D: the user is active on the host (e.g. mouse): resets the idle timeout
};
// Same sequence the stock firmware uses to enter the bootloader (0x5AA555AA, 0xCC3300FF).
// Required so the command cannot be triggered by accident.
#define K3_BOOT_SEQUENCE \
    { 0xAA, 0x55, 0xA5, 0x5A, 0xFF, 0x00, 0x33, 0xCC }
#define K3_PROTOCOL_VERSION 2
#define K3_STATUS_OK 0
#define K3_STATUS_ERROR 1
#define K3_STATUS_FLASH 2 // flash erase / program error
// HELLO reply (version 2): [7] design count, [8] selected design (0 = effect), [9] stored designs (bit 0 = M1)
#define K3_DESIGN_COUNT 5
// The lights turn off after this many minutes without a key press (or K3_ACTIVE from the host);
// the first key press turns them back on. Default = Windows' default display timeout on AC power.
#define K3_IDLE_TIMEOUT_DEFAULT 30
