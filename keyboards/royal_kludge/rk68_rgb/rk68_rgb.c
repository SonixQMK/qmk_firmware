// Copyright 2026 QMK
// SPDX-License-Identifier: GPL-2.0-or-later

#include "rk68_rgb.h"

#ifdef BLUETOOTH_ENABLE
#    include "iton_bt.h"
#endif

/* Currently selected Bluetooth profile, or -1 when no profile was chosen yet. */
int8_t curr_bt_profile = -1;

#ifdef BLUETOOTH_ENABLE
void iton_bt_connection_successful(void) {
    // Restore the saved RGB effect; the pairing effect may have replaced it.
    rgb_matrix_reload_from_eeprom();
}

void iton_bt_entered_pairing(void) {
    rgb_matrix_mode_noeeprom(RGB_MATRIX_CUSTOM_bt_pairing_effect);
}

void iton_bt_disconnected(void) {
    rgb_matrix_reload_from_eeprom();
}

// Low-battery state, driven by the module's threshold notifications
// ([SPEC §2.2], see drivers/bluetooth/ITON.md §5.2): set on voltage-low
// (0x06) and low-power-shutdown (0x07), cleared on exit low-battery
// mode (0x0A).
static bool bt_battery_low = false;

void iton_bt_battery_voltage_low(void) {
    bt_battery_low = true;
}

void iton_bt_battery_exit_low_battery_mode(void) {
    bt_battery_low = false;
}

void iton_bt_battery_low_power_shutdown(void) {
    bt_battery_low = true;
}

bool rk68_bt_battery_low(void) {
    return bt_battery_low;
}
#endif

bool process_record_kb(uint16_t keycode, keyrecord_t *record) {
#ifdef BLUETOOTH_ENABLE
    // Consume both edges: the module action fires on press; the release
    // edge must not leak to the user handler or action layer.
    switch (keycode) {
        case BT_PROFILE1:
        case BT_PROFILE2:
        case BT_PROFILE3:
        case BT_PROFILE4:
        case BT_PROFILE5:
        case BT_PROFILE6:
            if (record->event.pressed) {
                curr_bt_profile = (int8_t)(keycode - BT_PROFILE1);
                iton_bt_switch_profile((uint8_t)curr_bt_profile);
            }
            return false;
        case BT_PAIR:
            if (record->event.pressed && curr_bt_profile >= 0 && curr_bt_profile <= 5) {
                iton_bt_enter_pairing();
            }
            return false;
        case BT_RESET:
            if (record->event.pressed) {
                iton_bt_reset_pairing();
            }
            return false;
        default:
            break;
    }
#endif

    return process_record_user(keycode, record);
}
