// Copyright 2026 upboi
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Monster Pusat K3 Pro: keyboard level code.
//
// - RGB settings with FN: changes are made in RAM and written to flash once after K3_SAVE_DELAY_MS without
//   changes (so the knob or a held key does not write on every step).
// - Volume knob: volume or brightness (K3_KNOB_MODE), always brightness while FN is held.
// - Side LED mode.
// - Indicators: NUM / CAP / SCR are in keyboard.json (B13 / B14 / B15), WIN lock is here (B12). All active LOW
//   (stock firmware 0x5090).
// - Single colour white LEDs (top strip keys, the 4 keys above the numpad): the brightest channel of the colour
//   goes to red.
// - K3_LED_TEST: lights the LEDs one by one.
// - FN hint: while FN is held, only the keys that do something with FN are lit, coloured by what they do.
// - Idle timeout: the lights turn off after the set number of minutes without a key press, and come back on
//   the first key press.
// - Designs: M1-M4 and MR (M5) show a design stored on the keyboard; pressing the selected one again goes back
//   to the effect. Designs live in flash, in a region reserved inside the image; they are written only when
//   the host sends K3_DESIGN_SAVE.
// - Live mode (RAW_ENABLE): the host writes LED colours to RAM, never to flash.
// - K3_BOOTLOADER (RAW_ENABLE): enter the ROM bootloader from the host. Lets the board be reflashed as long as
//   USB works, even if keys / matrix do not (in addition to FN + Esc and bootmagic).
#include <string.h>
#include <hal.h>
#include "pusat_k3pro.h"
#ifdef RAW_ENABLE
#    include "raw_hid.h"
#endif

#define K3_LED_COUNT RGB_MATRIX_LED_COUNT
#define WIN_LOCK_LED_PIN B12 // active LOW

// Side LED channels (stock firmware list at 0x90FC).
static const uint8_t side_leds[] = {126, 127, 128, 129, 130, 131, 132, 133, 134, 74, 75, 76, 94, 96};

enum { SIDE_FOLLOW, SIDE_OFF, SIDE_SOLID, SIDE_MODE_COUNT };

typedef union {
    uint32_t raw;
    struct {
        uint8_t side_mode : 2;
        bool    knob_rgb : 1;
        uint8_t design : 3;   // 0 = effect, 1-5 = stored design
        uint8_t idle_min : 8; // idle timeout, minutes (0 = never)
    };
} k3_config_t;

static k3_config_t kb_config;
static bool        rgb_save_pending;
static bool        kb_save_pending;
static uint32_t    save_timer;

static void schedule_rgb_save(void) {
    rgb_save_pending = true;
    save_timer       = timer_read32();
}

static void schedule_kb_save(void) {
    kb_save_pending = true;
    save_timer      = timer_read32();
}

void eeconfig_init_kb(void) {
    kb_config.raw      = 0;
    kb_config.idle_min = K3_IDLE_TIMEOUT_DEFAULT;
    eeconfig_update_kb(kb_config.raw);
    eeconfig_init_user();
}

static bool suspended;

void keyboard_pre_init_kb(void) {
    gpio_set_pin_output(WIN_LOCK_LED_PIN);
    gpio_write_pin_high(WIN_LOCK_LED_PIN);
    keyboard_pre_init_user();
}

static void update_stored_designs(void);

static uint8_t stored_designs; // stored designs, bit 0 = M1

void keyboard_post_init_kb(void) {
    kb_config.raw = eeconfig_read_kb();
    if (kb_config.side_mode >= SIDE_MODE_COUNT) kb_config.side_mode = SIDE_FOLLOW;
    update_stored_designs();
    if (kb_config.design > K3_DESIGN_COUNT || (kb_config.design && !(stored_designs & (1 << (kb_config.design - 1))))) {
        kb_config.design = 0; // designs were erased (firmware update): effect
    }
    keyboard_post_init_user();
}

void suspend_power_down_kb(void) {
    suspended = true;
    gpio_write_pin_high(WIN_LOCK_LED_PIN);
    suspend_power_down_user();
}

void suspend_wakeup_init_kb(void) {
    suspended = false;
    suspend_wakeup_init_user();
}

// Like stock: the LEDs of G1-G5, Rec, M1-M4, MR and the 4 keys above the numpad are single colour white, on
// the red channel (the green / blue channels light nothing). The brightest channel of the colour becomes the
// brightness: they light up in every effect and design, always white. The sn32f2xx driver calls this hook
// for every colour it sets.
void sn32f2xx_adjust_color_kb(int i, uint8_t *r, uint8_t *g, uint8_t *b) {
    bool white = (i >= 120 && i <= 125) || (i >= 135 && i <= 139) || i == 13 || (i >= 17 && i <= 19);
    if (!white) return;
    uint8_t v = *r > *g ? *r : *g;
    if (*b > v) v = *b;
    *r = v;
    *g = 0;
    *b = 0;
}

void housekeeping_task_kb(void) {
    gpio_write_pin(WIN_LOCK_LED_PIN, suspended || !keymap_config.no_gui); // HIGH = off

    if ((rgb_save_pending || kb_save_pending) && timer_elapsed32(save_timer) > K3_SAVE_DELAY_MS) {
        if (rgb_save_pending) {
            // Writes the whole RGB config at once (also works while RGB is off).
            rgb_matrix_set_flags(rgb_matrix_get_flags());
            rgb_save_pending = false;
        }
        if (kb_save_pending) {
            eeconfig_update_kb(kb_config.raw);
            kb_save_pending = false;
        }
    }
    housekeeping_task_user();
}

// newlib's rand() pulls in all of stdio through assert -> fprintf (~400 bytes of RAM; the chip has 8 KB).
// A small xorshift is enough for the animations.
static uint32_t rng_state = 2463534242UL;

int rand(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return (int)(rng_state & 0x7FFFFFFF);
}

void srand(unsigned int seed) {
    rng_state = seed ? seed : 2463534242UL;
}

// ---------------------------------------------------------------------------------------------------
// K3_LED_TEST: only one LED is lit, white. Left / right step by one, up / down by twenty; Enter types the
// index; Esc exits.

static bool    led_test_on;
static uint8_t led_test_index;

static void led_test_step(int8_t step) {
    led_test_index = (uint8_t)((led_test_index + K3_LED_COUNT + step) % K3_LED_COUNT);
}

static bool led_test_key(uint16_t keycode, bool pressed) {
    if (!pressed) return false;
    switch (keycode) {
        case KC_RGHT:
            led_test_step(1);
            break;
        case KC_LEFT:
            led_test_step(-1);
            break;
        case KC_DOWN:
            led_test_step(20);
            break;
        case KC_UP:
            led_test_step(-20);
            break;
        case KC_ENT:
        case KC_PENT: {
            char text[5];
            text[0] = '0' + led_test_index / 100;
            text[1] = '0' + led_test_index / 10 % 10;
            text[2] = '0' + led_test_index % 10;
            text[3] = ' ';
            text[4] = 0;
            send_string(text);
            break;
        }
        case KC_ESC:
            led_test_on = false;
            break;
        default:
            return true; // other keys work as usual
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------
// Designs (M1-M4, MR = M5)
//
// Each design is 7 flash pages (448 bytes): 140 LEDs x RGB, then "K3T" + format version and a 2-byte
// Fletcher-16 checksum. If the signature or the checksum does not match, the design is ignored (e.g. an
// interrupted write).
//
// The region is part of the image (.rodata): the linker reserves it, so it cannot overlap code. A firmware
// update writes the whole image and therefore erases the designs; the host app saves them again from its copy.

#define DESIGN_PAGE 64
#define DESIGN_RGB_SIZE (K3_LED_COUNT * 3)
#define DESIGN_SIZE ((DESIGN_RGB_SIZE + 6 + DESIGN_PAGE - 1) / DESIGN_PAGE * DESIGN_PAGE)
_Static_assert(DESIGN_SIZE == 448, "a design must be 7 pages");

// volatile: the content changes at run time through the flash controller; the compiler must not fold reads
// to "always zero".
__attribute__((section(".rodata.k3_designs"), aligned(DESIGN_PAGE), used)) static const volatile uint8_t design_area[K3_DESIGN_COUNT][DESIGN_SIZE] = {{0}};

static const uint8_t design_signature[4] = {'K', '3', 'T', 1};

static uint16_t fletcher(uint8_t (*byte_at)(uint16_t), uint16_t n) {
    uint16_t a = 0, b = 0;
    for (uint16_t i = 0; i < n; i++) {
        a = (a + byte_at(i)) % 255;
        b = (b + a) % 255;
    }
    return (uint16_t)(b << 8 | a);
}

static uint8_t checked_design;
static uint8_t flash_byte(uint16_t i) {
    return design_area[checked_design][i];
}

static bool design_is_stored(uint8_t n) { // n: 0-4
    const volatile uint8_t *d = design_area[n];
    for (uint8_t i = 0; i < sizeof(design_signature); i++) {
        if (d[DESIGN_RGB_SIZE + i] != design_signature[i]) return false;
    }
    checked_design = n;
    uint16_t s     = fletcher(flash_byte, DESIGN_RGB_SIZE);
    return d[DESIGN_RGB_SIZE + 4] == (s & 0xFF) && d[DESIGN_RGB_SIZE + 5] == (s >> 8);
}

static void update_stored_designs(void) {
    stored_designs = 0;
    for (uint8_t n = 0; n < K3_DESIGN_COUNT; n++) {
        if (design_is_stored(n)) stored_designs |= 1 << n;
    }
}

static uint8_t scale(uint8_t c, uint8_t v) {
    return (uint16_t)c * v / RGB_MATRIX_MAXIMUM_BRIGHTNESS;
}

// ---------------------------------------------------------------------------------------------------
// Idle timeout

static uint32_t last_host_active; // the host sent K3_ACTIVE

static bool lights_idle(void) {
    if (!kb_config.idle_min) return false;
    const uint32_t timeout = (uint32_t)kb_config.idle_min * 60000;
    return last_input_activity_elapsed() > timeout && timer_elapsed32(last_host_active) > timeout;
}

// ---------------------------------------------------------------------------------------------------
// FN hint: while FN is held, the keys that do something on the FN layer light up, coloured by what they do;
// the rest are off.

static rgb_t fn_hint_color(uint16_t keycode) {
    switch (keycode) {
        case KC_TRNS:
        case KC_NO:
            return (rgb_t){.r = 0, .g = 0, .b = 0};
        case QK_BOOT:
        case EE_CLR:
            return (rgb_t){.r = 255, .g = 0, .b = 0}; // careful: bootloader, factory settings
        case MO(1):
            return (rgb_t){.r = 255, .g = 255, .b = 255}; // the FN key itself
        case GU_TOGG:
            return (rgb_t){.r = 0, .g = 255, .b = 60}; // Win lock
    }
    if (IS_KB_KEYCODE(keycode)) return (rgb_t){.r = 255, .g = 150, .b = 0}; // RGB settings, LED test
    return (rgb_t){.r = 0, .g = 110, .b = 255};                             // media and applications
}

// ---------------------------------------------------------------------------------------------------
// Live mode

#ifdef RAW_ENABLE
static bool     live_on;
static uint32_t live_last;
static uint16_t live_timeout_ms = 2000;
static uint8_t  live_mask[(K3_LED_COUNT + 7) / 8];
static rgb_t    live_color[K3_LED_COUNT];

// Writes the design in the live buffer (loaded by the host with K3_COLOR / K3_FILL) to slot n (0-4). Only the
// pages whose content changes are erased and written. Then compares flash with the buffer.
static uint16_t saved_checksum;

static uint8_t buffer_byte(uint16_t i) {
    rgb_t c = live_color[i / 3];
    return i % 3 == 0 ? c.r : i % 3 == 1 ? c.g : c.b;
}
static uint8_t wanted_byte(uint16_t i) {
    if (i < DESIGN_RGB_SIZE) return buffer_byte(i);
    i -= DESIGN_RGB_SIZE;
    if (i < sizeof(design_signature)) return design_signature[i];
    if (i == 4) return saved_checksum & 0xFF;
    if (i == 5) return saved_checksum >> 8;
    return 0;
}

static uint8_t design_save(uint8_t n, uint8_t *pages_written, bool *verified) {
    *pages_written = 0;
    *verified      = false;
    if (n >= K3_DESIGN_COUNT) return K3_STATUS_ERROR;
    saved_checksum = fletcher(buffer_byte, DESIGN_RGB_SIZE);

    const uintptr_t area_start = (uintptr_t)&design_area[0][0];
    const uintptr_t area_end   = area_start + sizeof(design_area);
    BaseFlash      *flash      = (BaseFlash *)&EFLD1;
    uint8_t         status     = K3_STATUS_OK;
    uint8_t         page[DESIGN_PAGE] __attribute__((aligned(4)));

    if (eflStart(&EFLD1, NULL) != HAL_RET_SUCCESS) return K3_STATUS_FLASH;
    for (uint16_t s = 0; s < DESIGN_SIZE / DESIGN_PAGE && status == K3_STATUS_OK; s++) {
        bool same = true;
        for (uint8_t j = 0; j < DESIGN_PAGE; j++) {
            page[j] = wanted_byte(s * DESIGN_PAGE + j);
            if (page[j] != design_area[n][s * DESIGN_PAGE + j]) same = false;
        }
        if (same) continue;

        const uintptr_t addr = (uintptr_t)&design_area[n][s * DESIGN_PAGE];
        // Safety: only inside the design region, page aligned.
        if (addr < area_start || addr + DESIGN_PAGE > area_end || addr % DESIGN_PAGE != 0) {
            status = K3_STATUS_ERROR;
            break;
        }
        if (flashStartEraseSector(flash, addr / DESIGN_PAGE) != FLASH_NO_ERROR || flashWaitErase(flash) != FLASH_NO_ERROR) {
            status = K3_STATUS_FLASH;
            break;
        }
        for (uint8_t j = 0; j < DESIGN_PAGE; j += 4) {
            if (flashProgram(flash, addr + j, 4, &page[j]) != FLASH_NO_ERROR) {
                status = K3_STATUS_FLASH;
                break;
            }
        }
        (*pages_written)++;
    }
    eflStop(&EFLD1);

    *verified = true;
    for (uint16_t i = 0; i < DESIGN_SIZE; i++) {
        if (design_area[n][i] != wanted_byte(i)) {
            *verified = false;
            break;
        }
    }
    update_stored_designs();
    if (kb_config.design && !(stored_designs & (1 << (kb_config.design - 1)))) kb_config.design = 0;
    return status;
}

static bool live_active(void) {
    if (live_on && timer_elapsed32(live_last) > live_timeout_ms) {
        live_on = false; // the host app crashed or was closed: back to the keyboard's own effect
    }
    return live_on;
}

static void handle_raw(uint8_t *v, uint8_t length) {
    if (length < 2 || v[1] != K3_MAGIC) return;
    uint8_t status = K3_STATUS_OK;
    switch (v[0]) {
        case K3_HELLO:
            v[2] = K3_PROTOCOL_VERSION;
            v[3] = K3_LED_COUNT;
            v[4] = MATRIX_ROWS;
            v[5] = MATRIX_COLS;
            v[6] = live_active();
            v[7] = K3_DESIGN_COUNT;
            v[8] = kb_config.design;
            v[9] = stored_designs;
            break;
        case K3_LIVE_ON:
            live_timeout_ms = v[2] ? (uint16_t)v[2] * 100 : 2000;
            if (!live_on) memset(live_mask, 0xFF, sizeof(live_mask));
            live_on = true;
            break;
        case K3_LIVE_OFF:
            live_on = false;
            break;
        case K3_MASK:
            if (2 + sizeof(live_mask) > length) {
                status = K3_STATUS_ERROR;
                break;
            }
            memcpy(live_mask, &v[2], sizeof(live_mask));
            break;
        case K3_COLOR: {
            uint8_t first = v[2], count = v[3];
            if (count > 9 || 4 + count * 3 > length || first + count > K3_LED_COUNT) {
                status = K3_STATUS_ERROR;
                break;
            }
            for (uint8_t i = 0; i < count; i++) {
                live_color[first + i] = (rgb_t){.r = v[4 + i * 3], .g = v[5 + i * 3], .b = v[6 + i * 3]};
            }
            break;
        }
        case K3_FILL:
            for (uint8_t i = 0; i < K3_LED_COUNT; i++) {
                live_color[i] = (rgb_t){.r = v[2], .g = v[3], .b = v[4]};
            }
            break;
        case K3_KEEP:
            break;
        case K3_ACTIVE:
            last_host_active = timer_read32();
            break;
        case K3_DESIGN_SAVE: {
            uint8_t n = v[2], pages_written;
            bool    verified;
            if (n < 1 || n > K3_DESIGN_COUNT) {
                status = K3_STATUS_ERROR;
                break;
            }
            status = design_save(n - 1, &pages_written, &verified);
            v[3]   = pages_written;
            v[4]   = verified;
            break;
        }
        case K3_DESIGN_READ: {
            uint8_t n = v[2], first = v[3], count = v[4];
            if (n < 1 || n > K3_DESIGN_COUNT || count > 9 || 5 + count * 3 > length || first + count > K3_LED_COUNT) {
                status = K3_STATUS_ERROR;
                break;
            }
            for (uint8_t i = 0; i < count * 3; i++) {
                v[5 + i] = design_area[n - 1][first * 3 + i];
            }
            break;
        }
        case K3_DESIGN_SELECT: {
            uint8_t n = v[2];
            if (n > K3_DESIGN_COUNT || (n && !(stored_designs & (1 << (n - 1))))) {
                status = K3_STATUS_ERROR;
                break;
            }
            kb_config.design = n;
            schedule_kb_save();
            break;
        }
        case K3_EFFECT_GET:
            v[2]  = rgb_matrix_get_mode();
            v[3]  = rgb_matrix_get_hue();
            v[4]  = rgb_matrix_get_sat();
            v[5]  = rgb_matrix_get_val();
            v[6]  = rgb_matrix_get_speed();
            v[7]  = rgb_matrix_is_enabled();
            v[8]  = RGB_MATRIX_EFFECT_MAX - 1;
            v[9]  = RGB_MATRIX_MAXIMUM_BRIGHTNESS;
            v[10] = kb_config.side_mode;
            v[11] = kb_config.idle_min;
            break;
        case K3_EFFECT_SET: {
            uint8_t mode = v[2], side = v[8];
            if (mode < 1 || mode >= RGB_MATRIX_EFFECT_MAX || side >= SIDE_MODE_COUNT) {
                status = K3_STATUS_ERROR;
                break;
            }
            // Selecting the same effect again must not restart the animation.
            if (mode != rgb_matrix_get_mode()) rgb_matrix_mode_noeeprom(mode);
            rgb_matrix_sethsv_noeeprom(v[3], v[4], v[5]);
            rgb_matrix_set_speed_noeeprom(v[6]);
            if (v[7] != rgb_matrix_is_enabled()) {
                if (v[7]) {
                    rgb_matrix_enable_noeeprom();
                } else {
                    rgb_matrix_disable_noeeprom();
                }
            }
            schedule_rgb_save();
            if (side != kb_config.side_mode || ((v[9] & 1) && kb_config.design) || v[10] != kb_config.idle_min) {
                kb_config.side_mode = side;
                kb_config.idle_min  = v[10];
                if (v[9] & 1) kb_config.design = 0;
                schedule_kb_save();
            }
            break;
        }
        case K3_BOOTLOADER: {
            static const uint8_t seq[8] = K3_BOOT_SEQUENCE;
            if (length < 10 || memcmp(&v[2], seq, sizeof(seq)) != 0) {
                status = K3_STATUS_ERROR;
                break;
            }
            v[1] = K3_STATUS_OK;
            raw_hid_send(v, length);
            wait_ms(20);      // let the reply reach the host
            reset_keyboard(); // RAM flag + system reset -> ROM bootloader (0C45:7040)
            return;
        }
        default:
            return; // not one of our commands
    }
    live_last = timer_read32();
    v[1]      = status;
    raw_hid_send(v, length);
}

#    ifdef VIA_ENABLE
void raw_hid_receive_kb(uint8_t *data, uint8_t length) {
    handle_raw(data, length);
}
#    else
void raw_hid_receive(uint8_t *data, uint8_t length) {
    handle_raw(data, length);
}
#    endif
#endif // RAW_ENABLE

// ---------------------------------------------------------------------------------------------------
// Light layers: effect -> side LED mode -> design -> live mode -> FN hint -> idle -> LED test (top).

bool rgb_matrix_indicators_advanced_kb(uint8_t led_min, uint8_t led_max) {
    if (!rgb_matrix_indicators_advanced_user(led_min, led_max)) return false;

    if (kb_config.side_mode != SIDE_FOLLOW) {
        rgb_t side = {0, 0, 0};
        if (kb_config.side_mode == SIDE_SOLID) {
            hsv_t h = rgb_matrix_get_hsv();
            side    = hsv_to_rgb(h);
        }
        for (uint8_t i = 0; i < ARRAY_SIZE(side_leds); i++) {
            RGB_MATRIX_INDICATOR_SET_COLOR(side_leds[i], side.r, side.g, side.b);
        }
    }

    // Designs and live mode follow the global brightness (FN + up / down, the knob).
    const uint8_t v = rgb_matrix_get_val();

    if (kb_config.design && (stored_designs & (1 << (kb_config.design - 1)))) {
        const volatile uint8_t *d = design_area[kb_config.design - 1];
        for (uint8_t i = led_min; i < led_max; i++) {
            rgb_matrix_set_color(i, scale(d[i * 3], v), scale(d[i * 3 + 1], v), scale(d[i * 3 + 2], v));
        }
        // The M1-M4 and MR LEDs are part of the design too: an indicator, if wanted, is painted in the design.
    }

#ifdef RAW_ENABLE
    if (live_active()) {
        for (uint8_t i = led_min; i < led_max; i++) {
            if (live_mask[i / 8] & (1 << (i % 8))) {
                rgb_matrix_set_color(i, scale(live_color[i].r, v), scale(live_color[i].g, v), scale(live_color[i].b, v));
            }
        }
    }
#endif

    if (IS_LAYER_ON(1)) {
        for (uint8_t i = led_min; i < led_max; i++) {
            keypos_t pos     = {.row = i / MATRIX_COLS, .col = i % MATRIX_COLS};
            uint16_t keycode = keymap_key_to_keycode(1, pos);
            // The FN key is KC_TRNS on the FN layer: look at MO(1) on the base layer.
            if (keycode == KC_TRNS && keymap_key_to_keycode(0, pos) == MO(1)) keycode = MO(1);
            rgb_t c = fn_hint_color(keycode);
            rgb_matrix_set_color(i, scale(c.r, v), scale(c.g, v), scale(c.b, v));
        }
    }

    if (lights_idle()) {
        for (uint8_t i = led_min; i < led_max; i++) {
            rgb_matrix_set_color(i, 0, 0, 0);
        }
    }

    if (led_test_on) {
        for (uint8_t i = led_min; i < led_max; i++) {
            if (i == led_test_index) {
                rgb_matrix_set_color(i, 255, 255, 255);
            } else {
                rgb_matrix_set_color(i, 0, 0, 0);
            }
        }
    }
    return false;
}

// ---------------------------------------------------------------------------------------------------
// Keys and knob

static void change_brightness(bool up) {
    if (up) {
        rgb_matrix_increase_val_noeeprom();
    } else {
        rgb_matrix_decrease_val_noeeprom();
    }
    schedule_rgb_save();
}

bool encoder_update_kb(uint8_t index, bool clockwise) {
    if (!encoder_update_user(index, clockwise)) return false;
    if (kb_config.knob_rgb || IS_LAYER_ON(1)) {
        change_brightness(clockwise);
    } else {
        tap_code_delay(clockwise ? KC_VOLU : KC_VOLD, 10);
    }
    return false;
}

bool process_record_kb(uint16_t keycode, keyrecord_t *record) {
    if (led_test_on && !led_test_key(keycode, record->event.pressed)) return false;
    if (!process_record_user(keycode, record)) return false;
    if (!record->event.pressed) return true;

    switch (keycode) {
        case K3_KNOB_MODE:
            kb_config.knob_rgb = !kb_config.knob_rgb;
            schedule_kb_save();
            return false;
        case K3_SIDE_MODE:
            kb_config.side_mode = (kb_config.side_mode + 1) % SIDE_MODE_COUNT;
            schedule_kb_save();
            return false;
        case K3_LED_TEST:
            led_test_on    = !led_test_on;
            led_test_index = 0;
            return false;
        case K3_DESIGN_1 ... K3_DESIGN_5: {
            uint8_t n = keycode - K3_DESIGN_1 + 1;
            if (kb_config.design == n) {
                kb_config.design = 0; // pressing the selected one again: effect
            } else if (stored_designs & (1 << (n - 1))) {
                kb_config.design = n;
            } else {
                return false; // no design stored on this M key
            }
            schedule_kb_save();
            return false;
        }
        case K3_VAL_UP:
            change_brightness(true);
            return false;
        case K3_VAL_DOWN:
            change_brightness(false);
            return false;
        case K3_SPEED_UP:
            rgb_matrix_increase_speed_noeeprom();
            break;
        case K3_SPEED_DOWN:
            rgb_matrix_decrease_speed_noeeprom();
            break;
        case K3_MODE_NEXT:
            rgb_matrix_step_noeeprom();
            break;
        case K3_MODE_PREV:
            rgb_matrix_step_reverse_noeeprom();
            break;
        case K3_HUE_UP:
            rgb_matrix_increase_hue_noeeprom();
            break;
        case K3_HUE_DOWN:
            rgb_matrix_decrease_hue_noeeprom();
            break;
        case K3_SAT_UP:
            rgb_matrix_increase_sat_noeeprom();
            break;
        case K3_SAT_DOWN:
            rgb_matrix_decrease_sat_noeeprom();
            break;
        case K3_RGB_TOGGLE:
            rgb_matrix_toggle_noeeprom();
            break;
        default:
            return true;
    }
    schedule_rgb_save();
    return false;
}
