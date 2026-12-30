// Copyright 2026 Umut Çağan DEMİRER (@c8dhjp4tyv-bit)
// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Deep sleep as in the stock firmware: slow clock, PLL off, power mode 2.
 * All rows are low and the columns have pull-ups, so any key pulls a column down.
 */
#include "power.h"
#include "quantum.h"
#include <hal.h>

#define USB_PHY (mskESD_EN | mskPHY_EN)

#define COLS_A 0x000000F1
#define COLS_C 0x000043FF
#define ROWS_A (1 << 18 | 1 << 19)
#define ROWS_B (1 << 14 | 1 << 15 | 1 << 19)
#define ROWS_D (1 << 19)
#define LEDS_A 0x00000B00
#define LEDS_B 0x00000030
#define LEDS_C 0x00003C00
#define LEDS_D 0x00073F00
#define RADIO_B (1 << 2)                        // moved by the module when it has something to say
#define SWITCHES_B (1 << 12 | 1 << 13 | 1 << 17) // slider and cable

/* on any change of these pins */
#define WAKE_ON(port, pins)        \
    do {                           \
        (port)->IS  = 0;           \
        (port)->IBS = (pins);      \
        (port)->IC  = 0xFFFFFFFF;  \
        (port)->IE  = (pins);      \
    } while (0)

void deep_sleep(void) {
    static const IRQn_Type ports[] = {P0_IRQn, P1_IRQn, P2_IRQn};

    chSysLock();
    NVIC_DisableIRQ(CT16B1_IRQn); // LEDs and key scan
    uint32_t systick = SysTick->CTRL, inten = SN_USB->INTEN;
    uint32_t mode[] = {SN_GPIO0->MODE, SN_GPIO1->MODE, SN_GPIO2->MODE, SN_GPIO3->MODE};
    uint32_t cfg[]  = {SN_GPIO0->CFG, SN_GPIO1->CFG, SN_GPIO2->CFG, SN_GPIO3->CFG};
    SysTick->CTRL = 0;

    SN_GPIO0->BCLR = LEDS_A | ROWS_A;
    SN_GPIO1->BCLR = LEDS_B | ROWS_B;
    SN_GPIO2->BCLR = LEDS_C;
    SN_GPIO3->BCLR = LEDS_D | ROWS_D;
    SN_GPIO0->CFG &= ~0x0000FF03; // pull-ups on the columns
    SN_GPIO2->CFG &= ~0x300FFFFF;
    SN_GPIO0->MODE = (mode[0] & ~COLS_A) | LEDS_A | ROWS_A;
    SN_GPIO1->MODE = mode[1] | LEDS_B | ROWS_B;
    SN_GPIO2->MODE = (mode[2] & ~COLS_C) | LEDS_C;
    SN_GPIO3->MODE = mode[3] | LEDS_D | ROWS_D;
    for (uint32_t i = 0; i < 1000; i++) { // the columns charge up; wait_us() would unlock the interrupts
        __NOP();
    }

    WAKE_ON(SN_GPIO0, COLS_A);
    WAKE_ON(SN_GPIO1, SWITCHES_B | RADIO_B);
    WAKE_ON(SN_GPIO2, COLS_C);
    for (uint8_t i = 0; i < ARRAY_SIZE(ports); i++) {
        NVIC_ClearPendingIRQ(ports[i]);
        NVIC_EnableIRQ(ports[i]);
    }

    SN_USB->INTEN = 0;
    SN_USB->CFG &= ~USB_PHY;

    /* a key that is already down gives no edge */
    if ((SN_GPIO0->DATA & COLS_A) == COLS_A && (SN_GPIO2->DATA & COLS_C) == COLS_C) {
        SN_SYS0->CLKCFG = 1; // 32 kHz
        while (!(SN_SYS0->CLKCFG & 0x10)) {
        }
        SN_SYS0->AHBCP = 2;
        SN_SYS0->PLLCTRL &= ~(1 << 15);
        SN_SYS0->ANBCTRL &= ~0x11;
        SN_PMU->CTRL = 2;
        /* Interrupts are locked: this wakes up, but runs no handler. Unless the instruction is word aligned, the chip
         * hangs on waking up. */
        __asm__ volatile(".balign 4\n wfi\n nop");
        SN_PMU->CTRL = 0;
        SN_SYS0->ANBCTRL |= 1;
        SystemInit();
        sn32_clock_init();
    }

    SN_USB->CFG |= USB_PHY;
    SN_USB->INTEN = inten;
    SN_GPIO0->IE = SN_GPIO1->IE = SN_GPIO2->IE = 0;
    for (uint8_t i = 0; i < ARRAY_SIZE(ports); i++) {
        NVIC_DisableIRQ(ports[i]);
        NVIC_ClearPendingIRQ(ports[i]);
    }
    /* an idle row is high: a low one would show the key in the wrong row */
    SN_GPIO0->BSET = ROWS_A;
    SN_GPIO1->BSET = ROWS_B;
    SN_GPIO3->BSET = ROWS_D;
    SN_GPIO0->MODE = mode[0];
    SN_GPIO1->MODE = mode[1];
    SN_GPIO2->MODE = mode[2];
    SN_GPIO3->MODE = mode[3];
    SN_GPIO0->CFG  = cfg[0];
    SN_GPIO1->CFG  = cfg[1];
    SN_GPIO2->CFG  = cfg[2];
    SN_GPIO3->CFG  = cfg[3];
    SysTick->CTRL  = systick;
    NVIC_EnableIRQ(CT16B1_IRQn);
    chSysUnlock();
}
