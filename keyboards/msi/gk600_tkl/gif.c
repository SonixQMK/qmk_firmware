// Copyright 2026 Umut Çağan DEMİRER (@c8dhjp4tyv-bit)
// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Plays the GIF of the 16 MB picture flash on SPI1, in the format of the stock firmware: a 256 byte header at
 * 0x3C0000 (number of frames, then their times in 2 ms), followed by raw 160 x 96 pictures. The chip copies a
 * picture from the flash to the panel by itself (SPI to SPI DMA).
 * Only the area of the GIF is ever written; the pictures of the stock firmware stay in place.
 */
#include "gif.h"
#include "quantum.h"
#include "raw_hid.h"
#include "via.h"
#include <hal.h>

#define GIF_START 0x3C0000
#define GIF_FRAMES (GIF_START + 0x100)
#define FRAME_SIZE (160 * 96 * 2)
#define GIF_END (GIF_START + 0x10000 * 120) // room for 255 frames, in erase blocks

#define SPI_OFF 0x40700 // 8 bit master, chip select by hand
#define SPI_ON (SPI_OFF | 1)
#define SPI_RESET_FIFO 0xC0
#define SPI_BUSY (1 << 4)
#define SPI_RECEIVED (1 << 2)
#define DMA_DONE (1 << 5)

enum { READ = 0x03, PROGRAM = 0x02, STATUS = 0x05, WRITE_ENABLE = 0x06, ERASE_64K = 0xD8, WAKE_UP = 0xAB };

static uint8_t  times[256]; // times[0]: number of frames
static uint8_t  frame;
static bool     moving, held;
static uint32_t due, held_at;

static uint8_t flash_byte(uint8_t out) {
    SN_SPI1->DATA = out;
    while (SN_SPI1->STAT & SPI_BUSY) {
    }
    return SN_SPI1->DATA;
}

static void flash_command(uint8_t command, uint32_t address) {
    SN_SPI1->CTRL0 = SPI_ON | SPI_RESET_FIFO; // a transfer by DMA leaves the FIFOs in disorder
    gpio_write_pin_low(FLASH_CS_PIN);
    flash_byte(command);
    flash_byte(address >> 16);
    flash_byte(address >> 8);
    flash_byte(address);
}

static void flash_read(uint32_t address, uint8_t *data, uint16_t length) {
    flash_command(READ, address);
    while (length--) {
        *data++ = flash_byte(0);
    }
    gpio_write_pin_high(FLASH_CS_PIN);
}

static bool flash_busy(void) {
    SN_SPI1->CTRL0 = SPI_ON | SPI_RESET_FIFO;
    gpio_write_pin_low(FLASH_CS_PIN);
    flash_byte(STATUS);
    uint8_t status = flash_byte(0);
    gpio_write_pin_high(FLASH_CS_PIN);
    return status & 1;
}

static void load_header(void) {
    flash_read(GIF_START, times, sizeof(times));
    if (times[0] == 0xFF && times[1] == 0xFF) {
        times[0] = 0; // erased
    }
    frame = 0;
    due   = timer_read32();
}

void gif_init(void) {
    sys1EnableSPI1();
    SN_SPI1->CTRL0  = SPI_OFF;
    SN_SPI1->DFDLY  = 1;
    SN_SPI1->CLKDIV = 0;
    SN_SPI1->CTRL1  = 0;
    SN_SPI1->IE     = SPI_RECEIVED;             // requests the DMA, not used as an interrupt
    SN_SPI1->CTRL0  = SPI_OFF | SPI_RESET_FIFO; // reset the FIFOs first, then start
    SN_SPI1->CTRL0  = SPI_ON | SPI_RESET_FIFO;
    gpio_write_pin_low(FLASH_CS_PIN);
    flash_byte(WAKE_UP);
    gpio_write_pin_high(FLASH_CS_PIN);
    wait_us(50);
    load_header();
}

bool gif_available(void) {
    return times[0] != 0;
}

static void start_frame(painter_device_t lcd) {
    SN_SPI1->CTRL0 = SPI_ON | SPI_RESET_FIFO;
    qp_viewport(lcd, 0, 0, 159, 95); // leaves SPI0 stopped
    sys1EnableSPI0();
    SN_SPI0->CTRL1    = 0;
    SN_SPI0->CLKDIV   = 0;
    SN_SPI0->DFDLY    = 1;
    SN_SPI0->IE       = 0;
    SN_SPI0->CTRL0    = SPI_OFF | SPI_RESET_FIFO;
    SN_SPI0->CTRL0    = SPI_ON | SPI_RESET_FIFO;
    SN_SPI0->DMACTRL  = 0;
    SN_SPI0->DMACNT   = FRAME_SIZE;
    SN_SPI0->DMAHTCNT = FRAME_SIZE / 2;
    gpio_write_pin_high(LCD_DC_PIN);
    flash_command(READ, GIF_FRAMES + (uint32_t)frame * FRAME_SIZE);
    gpio_write_pin_low(LCD_CS_PIN);
    SN_SPI0->IC      = 0x3F;
    SN_SPI1->IC      = 0x3F;
    SN_SPI0->IE      = DMA_DONE; // the interrupt itself stays off in the NVIC
    SN_SPI0->DMACTRL = 1;
    moving           = true;
}

static bool finish_frame(void) {
    if (!(SN_SPI0->RIS & DMA_DONE)) {
        return false; // takes 10 ms
    }
    gpio_write_pin_high(FLASH_CS_PIN);
    gpio_write_pin_high(LCD_CS_PIN);
    SN_SPI0->IE      = 0;
    SN_SPI0->IC      = 0x3F;
    SN_SPI0->DMACTRL = 0;
    SN_SPI0->CTRL0   = SPI_OFF;
    sys1DisableSPI0();
    moving = false;
    return true;
}

bool gif_task(painter_device_t lcd, bool play) {
    if (moving) {
        return !finish_frame();
    }
    if (held) {
        if (timer_elapsed32(held_at) < 3000 || flash_busy()) {
            return false;
        }
        held = false;
        load_header();
    }
    if (!play) {
        due = timer_read32();
    }
    if (!play || !times[0] || !timer_expired32(timer_read32(), due)) {
        return false;
    }

    uint8_t next = frame + 1 < times[0] ? frame + 1 : 0, ticks = times[next ? next : times[0]];
    start_frame(lcd);
    due = timer_read32() + (ticks > 15 ? ticks * 2 : 50);
    frame = next;
    return true;
}

#ifdef VIA_ENABLE
static void flash_write_enable(void) {
    gpio_write_pin_low(FLASH_CS_PIN);
    flash_byte(WRITE_ENABLE);
    gpio_write_pin_high(FLASH_CS_PIN);
}

/*
 * Upload over the VIA channel: 'G', command, address (3 bytes), length, up to 24 bytes.
 * 0 version, 1 erase the 64 KB block, 2 write, 3 busy?, 4 read. The answer repeats the request; byte 1 is 0xFF when it
 * was refused or the flash is still busy.
 */
bool via_command_kb(uint8_t *data, uint8_t length) {
    if (data[0] != 'G') {
        return false;
    }

    uint32_t address = (uint32_t)data[2] << 16 | data[3] << 8 | data[4];
    uint8_t  count   = data[5];
    bool     inside  = address >= GIF_START && address < GIF_END && address + count <= GIF_END && count <= 24;

    while (moving && !finish_frame()) {
    }
    held    = true;
    held_at = timer_read32();
    if (data[1] == 0) {
        data[2] = 1;
    } else if (data[1] == 3) {
        data[2] = flash_busy();
    } else if (!inside || flash_busy()) {
        data[1] = 0xFF;
    } else if (data[1] == 1) {
        flash_write_enable();
        flash_command(ERASE_64K, address);
        gpio_write_pin_high(FLASH_CS_PIN);
    } else if (data[1] == 2) {
        for (uint8_t i = 0; i < count;) {
            flash_write_enable();
            flash_command(PROGRAM, address + i);
            do { // a page write must not cross the page
                flash_byte(data[6 + i++]);
            } while (i < count && (address + i) & 0xFF);
            gpio_write_pin_high(FLASH_CS_PIN);
            while (flash_busy()) {
            }
        }
    } else if (data[1] == 4) {
        flash_read(address, data + 6, count);
    } else {
        data[1] = 0xFF;
    }
    raw_hid_send(data, length);
    return true;
}
#endif
