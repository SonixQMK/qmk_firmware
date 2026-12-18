// Copyright 2024 1Conan (@1Conan) <me@1conan.com>
// Copyright 2026 Benson Liu <6139421+bliu13@users.noreply.github.com>
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "report.h"

/** Bluetooth device name given to the module: pushed in a set-name frame
 *  at boot and answered to its name query; override with
 *  -DITON_BT_DEVICE_NAME='"..."'. */
#ifndef ITON_BT_DEVICE_NAME
#    define ITON_BT_DEVICE_NAME "SonixQMK Keyboard"
#endif

/** Command-head scheme: the frame-head numbering of the ITON module
 *  firmware edition this build speaks. Payload bytes are scheme-invariant
 *  — only the frame heads move between editions. The default is V1.8:
 *  no known hardware speaks V1.9 and the protocol has no version-query
 *  command (ITON.md §5.3). Override like ITON_BT_DEVICE_NAME —
 *  config.h or OPT_DEFS += -DITON_BT_CMD_SCHEME=ITON_BT_SCHEME_V19 in
 *  rules.mk. */

/* One constant per ITON firmware edition that changes the frame-head
 * numbering; the value is the edition number. */
#define ITON_BT_SCHEME_V18 18 /* Chinese edition: heads 0xA1…0xB6 */
#define ITON_BT_SCHEME_V19 19 /* English edition: heads 0x51…0x66 */

#ifndef ITON_BT_CMD_SCHEME
#    define ITON_BT_CMD_SCHEME ITON_BT_SCHEME_V18
#endif

/* Frame-head table for the selected scheme. Supporting a future edition
 * means adding one ITON_BT_SCHEME_* constant and one table below —
 * nothing in the driver itself changes. Note ITON_HEAD_MODE_REPLY: under
 * V1.8 it is numerically distinct from the control_usb sub-byte; under
 * V1.9 the two collide (0x58) — different frame positions, so no
 * ambiguity, but worth knowing when reading logic captures. */
#if ITON_BT_CMD_SCHEME == ITON_BT_SCHEME_V18
#    define ITON_HEAD_REPORT_HID 0xA1
#    define ITON_HEAD_REPORT_NKRO 0xA2
#    define ITON_HEAD_REPORT_CONSUMER 0xA3
#    define ITON_HEAD_REPORT_SYSTEM 0xA4
#    define ITON_HEAD_CONTROL 0xA6
#    define ITON_HEAD_SET_NAME 0xA7
#    define ITON_HEAD_LED_STATE 0xB1
#    define ITON_HEAD_NOTIFICATION 0xB6
#    define ITON_HEAD_MODE_REPLY 0xA8
#elif ITON_BT_CMD_SCHEME == ITON_BT_SCHEME_V19
#    define ITON_HEAD_REPORT_HID 0x51
#    define ITON_HEAD_REPORT_NKRO 0x52
#    define ITON_HEAD_REPORT_CONSUMER 0x53
#    define ITON_HEAD_REPORT_SYSTEM 0x54
#    define ITON_HEAD_CONTROL 0x56
#    define ITON_HEAD_SET_NAME 0x57
#    define ITON_HEAD_LED_STATE 0x61
#    define ITON_HEAD_NOTIFICATION 0x66
#    define ITON_HEAD_MODE_REPLY 0x58
#else
#    error "ITON_BT_CMD_SCHEME: unsupported scheme — add an ITON_BT_SCHEME_* constant and a head table above"
#endif

/** Keyboard report shape the module expects ([SPEC §2.1]). The full HID
 *  report is mods + reserved + six key octets; the single-key NKRO delta
 *  fallback encodes one keycode (0…127) as a bit in a 128-key bitmap. */
#define ITON_BT_HID_REPORT_LEN 8                               // mods + reserved + keys[0..5]
#define ITON_BT_NKRO_MAX_KEYCODE 128                           // keycodes 0…127 fit the bitmap
#define ITON_BT_NKRO_BITMAP_LEN (ITON_BT_NKRO_MAX_KEYCODE / 8) // 16 octets

/** Bluetooth host slots the module supports ([SPEC §2.1]: hosts 1-6). */
#define ITON_BT_MAX_PROFILE 5 // 0-based; spec allows 0-5 (hosts 1-6)

/**
 * Driver Structures
 */
enum iton_bt_cmd {
    // mcu to iton
    report_hid      = ITON_HEAD_REPORT_HID,
    report_nkro     = ITON_HEAD_REPORT_NKRO,
    report_consumer = ITON_HEAD_REPORT_CONSUMER,
    report_system   = ITON_HEAD_REPORT_SYSTEM,
    control         = ITON_HEAD_CONTROL,
    set_name        = ITON_HEAD_SET_NAME,
    mode_reply      = ITON_HEAD_MODE_REPLY,

    // iton to mcu
    led_state    = ITON_HEAD_LED_STATE,
    notification = ITON_HEAD_NOTIFICATION,
};

enum iton_bt_control_cmd {
    control_usb = 0x58,
    control_bt  = 0x51,
};

enum iton_bt_control_param {
    // control_usb
    mode_usb = 0x01,

    // control_bt
    mode_bt        = 0x62,
    reset_pairing  = 0x70,
    enter_pairing  = 0x89,
    switch_profile = 0x81, // + 0-5 profiles
};

/** Module-specific system-control codes for the system report head
 *  (ITON_HEAD_REPORT_SYSTEM: 0xA4 under V1.8, 0x54 under V1.9) ([SPEC §2.1]). */
enum iton_bt_system_cmd {
    sys_cmd_power_down = 0xA8,
    sys_cmd_sleep      = 0xA9,
    sys_cmd_wake_up    = 0xAA,
};

/** Notification category byte ([SPEC §2.2]). The same category byte also
 *  prefixes the MCU's working-mode reply (§2.3): `0xA8 0x5A <mode>` under
 *  V1.8, `0x58 0x5A <mode>` under V1.9 — the category is scheme-invariant. */
enum iton_bt_notification_type {
    notif_battery   = 0x5A,
    notif_bluetooth = 0x51,
};

enum iton_bt_notification_param {
    // notif_battery
    batt_voltage_low           = 0x06,
    batt_exit_low_battery_mode = 0x0A,
    batt_low_power_shutdown    = 0x07,

    // notif_bluetooth
    bt_connection_success = 0x76,
    bt_entered_pairing    = 0x77,
    bt_disconnected       = 0x78,
    bt_enters_connection  = 0x79,

    // [SPEC §2.3] query commands (module -> MCU)
    query_working_mode = 0xA0,
    query_bt_name      = 0xA1,
};

/** MCU working mode as answered to the module's query ([SPEC §2.3]). */
enum iton_bt_mode {
    working_mode_usb = 0, // USB
    working_mode_bt  = 1, // Bluetooth
};

/**
 * Exported Variables
 *
 * Written from ISR context, read from thread context.
 */
extern volatile uint8_t iton_bt_led_state;
extern volatile bool    iton_bt_is_connected;

/**
 * Driver Callbacks
 */
void iton_bt_battery_voltage_low(void);
void iton_bt_battery_exit_low_battery_mode(void);
void iton_bt_battery_low_power_shutdown(void);

void iton_bt_connection_successful(void);
void iton_bt_entered_pairing(void);
void iton_bt_disconnected(void);
void iton_bt_enters_connection_state(void);
/** The module reported new lock state (LED-state frame: head
 *  ITON_HEAD_LED_STATE — 0xB1 under V1.8, 0x61 under V1.9); the octet is
 *  in iton_bt_led_state. */
void iton_bt_led_state_changed(void);

/**
 * Driver Functions
 */
void iton_bt_init(void);

/** Run the driver's async TX state machine and dispatch queued module
 *  events. Call once per main-loop pass (QMK does, from keyboard_task()).
 *  Every sender below only fills a queue slot and returns; this is where
 *  frames actually reach the bus, and it never blocks on the module. */
void iton_bt_task(void);

/** Control commands ([SPEC §2.1]; control-frame head ITON_HEAD_CONTROL —
 *  0xA6 under V1.8, 0x56 under V1.9). */
/** The three control commands below are *queued*, not sent inline: key
 *  processing (process_record_kb) must never block on the module's bus
 *  handshake. The queue holds one pending control frame; a newer request
 *  replaces a pending one. Sent from iton_bt_task(), and dropped when the
 *  active host leaves Bluetooth (ITON.md §4.1). */
void iton_bt_switch_profile(uint8_t profile);
void iton_bt_enter_pairing(void);
void iton_bt_reset_pairing(void);
/** Set the working mode answered to the module's query ([SPEC §2.3]); the
 *  driver keeps it in sync with the active host automatically. */
void              iton_bt_set_working_mode(enum iton_bt_mode mode);
enum iton_bt_mode iton_bt_get_working_mode(void);

/** Media/system keys and keyboard reports are queued, not sent inline:
 *  none of them may block on the module's bus handshake. The driver keeps
 *  the frames until the module clocks them out, and a keyboard frame that
 *  is dropped is retried on a backoff ladder; a media key that is dropped
 *  is re-sent by the next press (ITON.md §4.1). */
void iton_bt_send_system(uint16_t data);
void iton_bt_send_consumer(uint16_t data);
void iton_bt_send_keyboard(report_keyboard_t *report);
