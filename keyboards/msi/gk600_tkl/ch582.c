// Copyright 2026 Umut Çağan DEMİRER (@c8dhjp4tyv-bit)
// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Link to the CH582F radio module: UART2, 115200 8N1. Protocol as in the AJAZZ AK820 Pro port by Fernando Birra.
 *
 * Every frame ends with the 8 bit sum of the bytes before it and is answered with 61 0D 0A.
 *   to the module    A1 boot keyboard report, A3 consumer usage, A6 mode or query, AB message to the receiver
 *   from the module  5A keyboard LEDs, 5B link state, 5C battery percent, 81 32 byte request of the computer
 *                    through the receiver, answered with a 91 frame
 */
#include "ch582.h"
#include "quantum.h"
#include "bluetooth.h"
#include <hal.h>

#define FRAME_MAX 34
#define QUEUE_LEN 16
#define ACK_TIMEOUT 10 // ms
#define RETRIES 8
#define GAP 5            // ms of silence that end a broken frame
#define BATTERY_POLL 15000

static const uint8_t ACK[3] = {0x61, 0x0D, 0x0A};

static struct {
    uint8_t len, data[11];
} queue[QUEUE_LEN];
static uint8_t  head, tail, retries;
static bool     in_flight;
static uint16_t sent_at;

static uint8_t  rx[FRAME_MAX], rx_len;
static uint16_t rx_at;

static uint8_t      mode = CH582_USB, battery = 0xFF, leds;
static ch582_link_t link;
static bool         alive, asleep, greet;
static uint32_t     mode_at, polled_at, linked_at;

static void queue_frame(const uint8_t *data, uint8_t len) {
    uint8_t next = (tail + 1) % QUEUE_LEN, sum = 0;

    if (next == head) {
        return;
    }
    for (uint8_t i = 0; i < len; i++) {
        queue[tail].data[i] = data[i];
        sum += data[i];
    }
    queue[tail].data[len] = sum;
    queue[tail].len       = len + 1;
    tail                  = next;
}

static void command(uint8_t value) {
    queue_frame((uint8_t[]){0xA6, value}, 2);
}

static void drop_head(void) {
    if (head != tail) {
        head = (head + 1) % QUEUE_LEN;
    }
    in_flight = false;
    retries   = 0;
}

static void transmit(void) {
    if (in_flight) {
        if (timer_elapsed(sent_at) < ACK_TIMEOUT) {
            return;
        }
        if (++retries > RETRIES) {
            drop_head();
        }
    }
    if (head == tail) {
        return;
    }
    /* never blocks: a frame that does not fit is sent again after the timeout */
    sdWriteTimeout(&SD2, queue[head].data, queue[head].len, TIME_IMMEDIATE);
    sent_at   = timer_read();
    in_flight = true;
}

static void set_link(ch582_link_t state) {
    if (state != LINK_UP) {
        leds = 0;
    } else if (link != LINK_UP) {
        linked_at = timer_read32();
        greet     = mode == CH582_24G;
    }
    link = state;
}

static void receive_state(uint8_t type, uint8_t value) {
    if (type == 0x5C) {
        if (value <= 100) {
            battery = value;
        }
        return;
    }
    if (mode == CH582_USB) {
        return;
    }
    if (type == 0x5A) {
        if (value >> 5) {
            return;
        }
        asleep = false;
        set_link(LINK_UP);
        leds = value;
        return;
    }
    switch (value) {
        case 0x31:
            set_link(LINK_PAIRING);
            break;
        case 0x32:
            asleep = false;
            set_link(LINK_UP);
            break;
        case 0x33: // the module sleeps until it is told to connect again
            asleep = true;
            set_link(LINK_SEARCHING);
            break;
        case 0x34:
        case 0x36:
            set_link(LINK_SEARCHING);
            break;
    }
}

/* A request the computer sent through the receiver. Only the battery level is served; settings are VIA's. */
static void receive_request(const uint8_t *request) {
    uint8_t reply[FRAME_MAX] = {0x91, request[0], request[1], request[2]}, *body = reply + 1;

    if (request[0] != 0x20) {
        return;
    }
    body[3] = battery <= 100 ? battery : 0;
    for (uint8_t i = 0; i < 31; i++) {
        body[31] += body[i];
    }
    for (uint8_t i = 0; i < FRAME_MAX - 1; i++) {
        reply[FRAME_MAX - 1] += reply[i];
    }
    sdWriteTimeout(&SD2, reply, sizeof(reply), TIME_IMMEDIATE);
}

/* Returns how many bytes of the buffer are done with, 0 while the frame is not complete. */
static uint8_t parse(void) {
    uint8_t len, sum = 0;

    switch (rx[0]) {
        case 0x61:
        case 0x5A ... 0x5C:
            len = 3;
            break;
        case 0x81:
            len = FRAME_MAX;
            break;
        default:
            return 1;
    }
    if (rx_len < len) {
        return 0;
    }
    if (rx[0] == 0x61) {
        if (memcmp(rx, ACK, 3)) {
            return 1;
        }
        alive = true;
        if (in_flight) {
            drop_head();
        }
        return len;
    }
    for (uint8_t i = 0; i < len - 1; i++) {
        sum += rx[i];
    }
    if (sum != rx[len - 1]) {
        return 1;
    }
    alive = true;
    if (rx[0] == 0x81) {
        receive_request(rx + 1);
    } else {
        sdWriteTimeout(&SD2, ACK, 3, TIME_IMMEDIATE);
        receive_state(rx[0], rx[1]);
    }
    return len;
}

static void receive(void) {
    uint8_t byte, done;

    for (uint8_t budget = 64; budget && sdReadTimeout(&SD2, &byte, 1, TIME_IMMEDIATE) == 1; budget--) {
        rx[rx_len++] = byte;
        rx_at        = timer_read();
        while (rx_len && (done = parse())) {
            rx_len -= done;
            memmove(rx, rx + done, rx_len);
        }
    }
    if (rx_len && timer_elapsed(rx_at) > GAP) {
        rx_len = 0;
    }
}

/* Reports wait for room in the queue, so that fast macros are not cut; a dead module cannot block for long. */
static void send_report(const uint8_t *data, uint8_t len) {
    uint16_t start = timer_read();

    if (asleep) {
        asleep = false;
        command(0x00); // wakes the module up, then it connects again
    }
    while (alive && (tail + 1) % QUEUE_LEN == head && timer_elapsed(start) < 50) {
        receive();
        transmit();
    }
    queue_frame(data, len);
    transmit();
}

void ch582_select(uint8_t value) {
    uint16_t start = timer_read();

    /* the old computer still gets the release of the keys that are held */
    while (link == LINK_UP && head != tail && timer_elapsed(start) < 50) {
        receive();
        transmit();
    }
    mode   = value;
    asleep = false;
    greet  = false;
    /* nothing else typed for it may reach the new one */
    head      = 0;
    tail      = 0;
    retries   = 0;
    in_flight = false;
    set_link(value == CH582_USB ? LINK_OFF : LINK_SEARCHING);
    mode_at = timer_read32();
    command(value);
}

void ch582_pair(void) {
    if (mode != CH582_USB) {
        command(0x51);
    }
}

void ch582_sleep(void) {
    uint16_t start = timer_read();

    if (link == LINK_UP) {
        if (mode == CH582_24G) {
            queue_frame((uint8_t[]){0xAB, 0xA6, 0xFE, 0x02}, 4);
        } else {
            command(0x55);
        }
    }
    while (alive && head != tail && timer_elapsed(start) < 100) {
        receive();
        transmit();
    }
}

void ch582_wake(void) {
    rx_len = 0;
    if (link == LINK_UP && mode == CH582_24G) {
        queue_frame((uint8_t[]){0xAB, 0xA6, 0xFF, 0x01}, 4);
    }
}

ch582_link_t ch582_link(void) {
    return link;
}

uint8_t ch582_battery(void) {
    return battery;
}

void bluetooth_init(void) {
    static const SerialConfig config = {.speed = 115200, .UART_WordLength = 3, .UART_Oversampling = 16};

    SN_PFPA->UART_b.UTXD2 = 3;
    SN_PFPA->UART_b.URXD2 = 3;
    sdStart(&SD2, &config);
}

void bluetooth_task(void) {
    receive();
    /* the module starts slower than the keyboard: repeat the mode until it answers, but not later, because
     * that would restart its search for the computer */
    if (!alive && head == tail && timer_elapsed32(mode_at) > 500) {
        mode_at = timer_read32();
        command(mode);
    }
    if (greet && timer_elapsed32(linked_at) > 1500) {
        greet = false;
        queue_frame((uint8_t[]){0xAB, 0xA6, 0xFF, 0x01}, 4); // tells the receiver that the keyboard is awake
    }
    if (alive && timer_elapsed32(polled_at) > (battery == 0xFF ? 1000 : BATTERY_POLL) && (mode == CH582_USB || link == LINK_UP)) {
        polled_at = timer_read32();
        command(!gpio_read_pin(CABLE_PIN) ? 0x53 : gpio_read_pin(CHARGED_PIN) ? 0xA4 : 0xA3);
    }
    transmit();
}

bool bluetooth_is_connected(void) {
    return link == LINK_UP;
}

bool bluetooth_can_send_nkro(void) {
    return false;
}

uint8_t bluetooth_keyboard_leds(void) {
    return leds;
}

void bluetooth_send_keyboard(report_keyboard_t *report) {
    uint8_t frame[9] = {0xA1, report->mods};

    memcpy(frame + 3, report->keys, 6);
    send_report(frame, sizeof(frame));
}

void bluetooth_send_consumer(uint16_t usage) {
    send_report((uint8_t[]){0xA3, usage & 0xFF, usage >> 8}, 3);
}
