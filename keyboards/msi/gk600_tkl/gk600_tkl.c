// Copyright 2026 Umut Çağan DEMİRER (@c8dhjp4tyv-bit)
// SPDX-License-Identifier: GPL-2.0-or-later
#include "gk600_tkl.h"
#include "ch582.h"
#include "connection.h"
#include "display.h"
#include "led.h"
#include "power.h"
#include "usb_main.h"

#define USB_REMOTE_WAKEUP_ENABLED 2 // in the USB device status

static struct {
    uint8_t bt_slot; // 0-2
    bool    show_gif;
} saved;

static uint8_t mode = CH582_USB;

static uint8_t read_slider(void) {
    if (!gpio_read_pin(MODE_BT_PIN)) {
        return CH582_BT1 + saved.bt_slot;
    }
    return gpio_read_pin(MODE_24G_PIN) ? CH582_USB : CH582_24G;
}

static void set_mode(uint8_t new_mode) {
    mode = new_mode;
    clear_keyboard(); // releases the keys on the old computer
    connection_set_host_noeeprom(mode == CH582_USB ? CONNECTION_HOST_USB : CONNECTION_HOST_BLUETOOTH);
    host_task();
    ch582_select(mode);
}

static void slider_task(void) {
    static uint8_t  last_mode = CH582_USB;
    static bool     last_mac, settled;
    static uint16_t changed_at;
    uint8_t         now_mode = read_slider();
    bool            now_mac  = !gpio_read_pin(MAC_PIN);

    if (now_mode != last_mode || now_mac != last_mac) {
        last_mode  = now_mode;
        last_mac   = now_mac;
        changed_at = timer_read();
        settled    = false;
    } else if (!settled && timer_elapsed(changed_at) > 50) {
        settled = true;
        if (mode != now_mode) {
            set_mode(now_mode);
        }
        keymap_config.swap_lalt_lgui = now_mac;
        keymap_config.swap_ralt_rgui = now_mac;
    }
}

/*
 * As in the stock firmware: pull-ups on unused inputs, the picture flash deselected, unused lines low.
 */
static void init_unused_pins(void) {
    static const pin_t low[] = {B6, B7, B9, WIN_LOCK_LED_PIN};

    SN_GPIO0->CFG = 0x20000000;
    SN_GPIO1->CFG = 0xA0000000;
    SN_GPIO2->CFG = 0;
    SN_GPIO3->CFG = 0;
    gpio_write_pin_high(FLASH_CS_PIN);
    gpio_set_pin_output(FLASH_CS_PIN);
    for (uint8_t i = 0; i < ARRAY_SIZE(low); i++) {
        gpio_write_pin_low(low[i]);
        gpio_set_pin_output(low[i]);
    }
}

void keyboard_pre_init_kb(void) {
    init_unused_pins();
    gpio_set_pin_input_high(MODE_BT_PIN);
    gpio_set_pin_input_high(MODE_24G_PIN);
    gpio_set_pin_input_high(MAC_PIN);
    gpio_set_pin_input_high(CABLE_PIN);
    gpio_set_pin_input_high(CHARGED_PIN);
    keyboard_pre_init_user();
}

void keyboard_post_init_kb(void) {
    eeconfig_read_kb_datablock(&saved, 0, sizeof(saved));
    set_mode(read_slider());
    display_init();
    keyboard_post_init_user();
}

static bool     computer_sleeps;
static uint16_t pair_since;
static bool     pair_held;

/* As on the stock keyboard: a tap connects, holding for 3 seconds pairs. */
bool process_record_kb(uint16_t keycode, keyrecord_t *record) {
    if (computer_sleeps && record->event.pressed && (USB_DRIVER.status & USB_REMOTE_WAKEUP_ENABLED)) {
        usbWakeupHost(&USB_DRIVER);
    }
    if (!process_record_user(keycode, record)) {
        return false;
    }
    if (keycode == SCR_GIF) {
        if (record->event.pressed) {
            saved.show_gif = !saved.show_gif;
            eeconfig_update_kb_datablock(&saved, 0, sizeof(saved));
        }
        return false;
    }
    if (keycode < RF_24G || keycode > RF_BT3) {
        return true;
    }

    pair_held = false;
    if (record->event.pressed && (mode == CH582_24G) == (keycode == RF_24G) && mode != CH582_USB) {
        if (keycode != RF_24G && saved.bt_slot != keycode - RF_BT1) {
            saved.bt_slot = keycode - RF_BT1;
            eeconfig_update_kb_datablock(&saved, 0, sizeof(saved));
        }
        set_mode(read_slider());
        pair_since = timer_read();
        pair_held  = true;
    }
    return false;
}

/* QMK's own handling is not compiled in together with a radio driver. */
static void usb_suspend_task(void) {
    bool suspended = mode == CH582_USB && USB_DRIVER.state == USB_SUSPENDED;

    if (suspended != computer_sleeps) {
        computer_sleeps = suspended;
        rgb_matrix_set_suspend_state(suspended);
        if (suspended) {
            led_suspend();
        } else {
            led_wakeup();
        }
    }
}

static void screen_task(void) {
    bool            cable = gpio_read_pin(CABLE_PIN), full = gpio_read_pin(CHARGED_PIN);
    display_state_t now    = {
           .mode     = mode,
           .link     = ch582_link(),
           .battery  = ch582_battery(),
           .charging = cable && !full,
           .charged  = cable && full,
           .caps     = host_keyboard_led_state().caps_lock,
           .mac      = keymap_config.swap_lalt_lgui,
           .gif      = saved.show_gif,
    };
    display_task(&now, !computer_sleeps && last_input_activity_elapsed() < RGB_MATRIX_TIMEOUT);
}

/* Only on battery. */
static void sleep_task(void) {
    static uint32_t awake_since;

    if (mode == CH582_USB || gpio_read_pin(CABLE_PIN) || pair_held || ch582_link() == LINK_PAIRING) {
        return;
    }
    if (last_input_activity_elapsed() < RGB_MATRIX_TIMEOUT + 1000 || timer_elapsed32(awake_since) < 1000) {
        return;
    }
    for (uint8_t row = 0; row < MATRIX_ROWS; row++) {
        if (matrix_get_row(row)) {
            return;
        }
    }
    ch582_sleep();
    led_suspend();
    gpio_write_pin_low(WIN_LOCK_LED_PIN);
    deep_sleep();
    led_wakeup();
    ch582_wake();
    awake_since = timer_read32();
}

void housekeeping_task_kb(void) {
    slider_task();
    usb_suspend_task();
    gpio_write_pin(WIN_LOCK_LED_PIN, keymap_config.no_gui && !computer_sleeps);
    screen_task();
    sleep_task();
    if (pair_held && timer_elapsed(pair_since) > 3000) {
        pair_held = false;
        ch582_pair();
    }
}

#ifdef RGB_MATRIX_ENABLE
bool rgb_matrix_indicators_advanced_kb(uint8_t led_min, uint8_t led_max) {
    if (!rgb_matrix_indicators_advanced_user(led_min, led_max)) {
        return false;
    }
    if (host_keyboard_led_state().caps_lock) {
        RGB_MATRIX_INDICATOR_SET_COLOR(g_led_config.matrix_co[3][0], 200, 200, 200);
    }
    /* Q, W, E, R: 2.4 GHz and the Bluetooth slots. Blinks while searching, faster while pairing. */
    ch582_link_t link = ch582_link();
    if (link == LINK_SEARCHING || link == LINK_PAIRING) {
        uint8_t on = timer_read() & (link == LINK_PAIRING ? 128 : 512) ? 200 : 0;
        RGB_MATRIX_INDICATOR_SET_COLOR(g_led_config.matrix_co[2][1 + mode - CH582_24G], on, on, on);
    }
    return true;
}
#endif
