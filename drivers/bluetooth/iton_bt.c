// Copyright 2024 1Conan (@1Conan) <me@1conan.com>
// Copyright 2026 Benson Liu <6139421+bliu13@users.noreply.github.com>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <string.h>
#include <ch.h>
#include <hal.h>
#include "gpio.h"
#include "timer.h"
#include "wait.h"
#include "config.h"
#include "connection.h"
#include "iton_bt.h"

#ifndef ITON_BT_SPI_PORT
#    define ITON_BT_SPI_PORT SPID0
#endif

#ifndef ITON_BT_IRQ_LINE
#    define ITON_BT_IRQ_LINE A0
#endif

#ifndef ITON_BT_INT_LINE
#    define ITON_BT_INT_LINE A1
#endif

#ifndef ITON_BT_BUFFER_LEN
#    define ITON_BT_BUFFER_LEN 36
#endif

/**
 * Bound (ms) on how long the task loop may wait out of the main loop for a
 * handshake line to fall before giving up and retrying on a later pass
 * (ITON.md §4.1). A legitimate line-high window is at most one frame
 * (~1.5 ms: 36 octets at 200 kHz plus the idle byte [SPEC §1]), so 10 ms
 * keeps a >=5x margin while bounding worst-case main-loop delay. This is
 * the driver's only sleep, and it is deliberate: "the line has been quiet
 * for a whole frame" cannot be expressed by an edge callback. The pin is
 * tested before the first sleep, so an idle bus costs nothing.
 */
#ifndef ITON_BT_IRQ_TIMEOUT_MS
#    define ITON_BT_IRQ_TIMEOUT_MS 10U
#endif

/** Device-name length limit for the name-query reply ([SPEC §2.1]: name < 32 octets). */
#define ITON_BT_NAME_LEN_MAX 31

/** Set-name frame prefix ([SPEC §2.1]): checksum hi, checksum lo, length,
 *  then the name. */
#define ITON_BT_NAME_HDR_LEN 3

/** Driver-internal retry/throttle policy (not board-overridable, not part
 *  of the wire protocol): how often a dropped keyboard frame is re-armed,
 *  how far apart the boot set-name re-pushes are, and how many of them. */
#define ITON_BT_KB_REARM_MS 20     // minimum gap between keyboard re-arm attempts
#define ITON_BT_NAME_REPUSH_MS 500 // gap between set-name re-pushes
#define ITON_BT_NAME_REPUSH_MAX 6  // re-push budget armed at boot

/**
 * Exponential backoff for dropped-frame re-arm attempts. The 20 ms floor
 * (ITON_BT_KB_REARM_MS) spaces out attempts that fail fast; each timeout
 * instead doubles the gap, up to this cap. A success (or a stash-clearing
 * (dis)connect / host change) resets the ladder. See iton_bt_task().
 */
#define ITON_BT_KB_REARM_BACKOFF_MAX_MS 320

/**
 * Abort budget (ms) for an armed frame the module has not clocked out.
 * The SN32 is the SPI *slave*: arming only queues the frame — delivery
 * happens when the module (the master) clocks it out and data_cb() runs,
 * which can legitimately wait for the next BLE connection event. The bound
 * keeps a dead module from pinning the driver armed forever (ITON.md §4.1).
 * It is short because every frame is retryable, and nothing blocks on it:
 * the pump checks elapsed time once per main-loop pass.
 */
#define ITON_BT_TX_DONE_TIMEOUT_MS 20U

/**
 * Bound (ms) on how long INT may stay high for one received frame, before
 * the pump declares the frame dead and releases the bus.
 *
 * Required because rx_active is cleared in exactly one place — the
 * falling-edge branch of iton_bt_rx_cb(): a module that raises INT and dies
 * before dropping it wedges the bus (iton_bt_bus_claim() refuses it while
 * rx_active is set) until a power cycle. The nominal frame is ~1.48 ms
 * (37 octets at 200 kHz [SPEC §2.1]), but the module's firmware may stall
 * mid-frame for far longer — a BLE peripheral's supervision timeout is
 * seconds — so the bound must be generous; the costs are asymmetric (a
 * false positive drops one cheap, self-repeating notification, a false
 * negative wedges the keyboard). 50 ms is ~34x nominal, ~2x the TX abort
 * budget, and below any supervision timeout. Nothing blocks on it: the pump
 * checks elapsed time once per main-loop pass.
 */
#define ITON_BT_RX_TIMEOUT_MS 50U

/**
 * Bound (ms) on how long INT may stay high while the bus is otherwise idle
 * and no transfer of ours is armed, before the pump sends anyway.
 *
 * Backstop for a wedge the RX budget cannot clear: INT is the *module's*
 * line, and a module dead mid-frame will never drop it, so the pump's
 * "INT high means the module is clocking" rule would refuse every TX
 * forever. Arming a TX while INT is high does not corrupt the bus (the SPI
 * engine holds one transaction at a time) — it only means the module's
 * frame is not captured, costing one lost notification that the module's
 * query cadence recovers. Kept separate from the RX budget because this
 * bounds a line we did not arm; the RX budget bounds one we did.
 */
#define ITON_BT_INT_TIMEOUT_MS 50U

/** Event-queue depth. Must be a power of two (the ring mask relies on
 *  it). Sized one above the plausible burst (lock-state frames plus a
 *  couple of notifications); overflow drops the event, which is safe by
 *  design — the connect flag and LED octet are written directly in the
 *  ISR, so only hook dispatch can be lost (ITON.md §4.2). */
#define ITON_BT_EVENT_QUEUE_LEN 16

/**
 * Function definitions
 */
void iton_bt_data_cb(SPIDriver *spip);

/**
 * Asynchronous TX queue.
 *
 * Nothing sends inline: every sender — the keyboard path, the module's
 * query replies, the boot set-name re-pushes, the media/system keys — fills
 * a slot and returns. iton_bt_tx_pump(), called from iton_bt_task() each
 * main-loop pass, is the single place that touches the bus; it arms at most
 * one frame per pass and collects delivery confirmation from
 * iton_bt_data_cb() on a later pass. No sender ever waits on the module.
 *
 * Three slots (all task-context only — the ISR never touches them), because
 * the frame classes differ in what "dropped" means:
 * - Control: user intent (switch-profile / pairing / reset), not replayable.
 *   A newer request replaces the pending one; a frame the module will not
 *   clock out is dropped, not re-armed (the user re-presses).
 * - Keyboard: *latest state wins*. QMK's dedup never re-sends a report it
 *   believes was delivered, so a dropped release would stick the key; a
 *   newer report replaces the pending one. Retried on a throttle + backoff
 *   ladder (ITON_BT_KB_REARM_BACKOFF_MAX_MS).
 * - Report: media/system keys and query replies. Order matters (a press
 *   before its release, a reply before the next query) so they queue FIFO;
 *   overflow drops the oldest so the newest gets through (losing a release
 *   would stick the usage, since host_consumer_send() dedups on it).
 *
 * The pump drains them control-first, then keyboard, then report.
 */

/** Control slot: one pending [sub][param] pair, replace-not-append. */
static bool    iton_bt_cmd_pending     = false;
static uint8_t iton_bt_cmd_pending_sub = 0;
static uint8_t iton_bt_cmd_pending_par = 0;

/** Keyboard slot: one pending frame, replace-not-append, backoff-retried. */
static bool     iton_bt_kb_pending     = false;
static uint8_t  iton_bt_kb_pending_cmd = 0;
static uint8_t  iton_bt_kb_pending_len = 0;
static uint8_t  iton_bt_kb_pending_data[ITON_BT_BUFFER_LEN - 1];
static uint32_t iton_bt_kb_pending_next = 0; // re-arm throttle timestamp
static uint16_t iton_bt_kb_pending_gap  = 0; // current backoff gap (ms); doubles per dropout

/**
 * Bumped on every stash. Distinguishes "the slot still holds the frame we
 * armed" from "a newer report replaced it while in flight", which the
 * bytes alone cannot answer: two reports can carry an identical payload
 * (a repeated keystroke) while only one of them has been sent. Without
 * this, delivery would clear a pending release frame and stick the key.
 * Plain counter, wraps harmlessly — only equality against the armed
 * snapshot matters.
 */
static uint32_t iton_bt_kb_pending_seq = 0;

/**
 * The delta-cache value this keyboard frame advances on *confirmed*
 * delivery (ITON.md §4.1): the sixth keycode for a single-key NKRO delta,
 * the first report octet (mods) for a full HID report. Saved at queue time
 * because the cache must advance only when the frame actually reaches the
 * module — never for a frame that was replaced before it went out. The
 * payload cannot answer that question on delivery: a delta's bitmap is
 * zeroed on a release, so the key is unrecoverable from the bytes that
 * went out.
 */
static uint8_t iton_bt_kb_pending_cache = 0;

/** True when the pending keyboard frame is a delta (advances
 *  iton_bt_send_kb_last_key) rather than a full HID report (advances
 *  iton_bt_send_kb_head). */
static bool iton_bt_kb_pending_is_delta = false;

/**
 * Discard the keyboard stash. Bumps the sequence number as well as clearing
 * the flag: a keyboard frame armed from this slot may still be in flight,
 * and its delivery must not advance the delta caches against a stash that
 * has since been thrown away. (Dis)connect resets the caches because the
 * module rebuilds its report state per connection; applying an in-flight
 * frame's cache afterwards would undo that reset and leave the next report
 * taking the delta path against a module that never saw the press.
 * Called from the task loop only, like every other writer of the slot.
 */
static void iton_bt_kb_discard(void) {
    iton_bt_kb_pending = false;
    iton_bt_kb_pending_seq++;
}

/**
 * Report slot: a FIFO ring of self-describing [cmd][len][payload...] frames
 * — media/system keys and the module's query replies.
 *
 * Depth is a power of two (the ring mask relies on it). Eight is deliberate
 * rather than generous: the pump drains one frame per main-loop pass, so a
 * full ring means the module has stopped clocking frames out, and every
 * entry the pump has not reached is still worth sending. Overflow drops the
 * OLDEST frame, not the newest: these frames come in press/release pairs,
 * and losing a release sticks the usage on the module — host_consumer_send()
 * dedups on the usage, so the next press of the same key is swallowed and
 * the release never goes out. Dropping the oldest loses a superseded press
 * instead, which the following release still closes.
 *
 * Not volatile: every producer (the media/system keys, the query replies)
 * runs in the main-loop thread, as does the pump, so there is no
 * cross-context access. The split indices are kept because they make the
 * consume-before-read ordering in iton_bt_tx_pump() explicit.
 */
#ifndef ITON_BT_REPORT_QUEUE_LEN
#    define ITON_BT_REPORT_QUEUE_LEN 8
#endif

/* Ring-entry layout: the frame head and length are stored alongside the
 * payload so a slot is self-describing when the pump consumes it. */
#define ITON_BT_REPORT_HDR_CMD 0
#define ITON_BT_REPORT_HDR_LEN 1
#define ITON_BT_REPORT_HDR_PAYLOAD 2

static uint8_t iton_bt_report_queue[ITON_BT_REPORT_QUEUE_LEN][ITON_BT_REPORT_HDR_PAYLOAD + ITON_BT_BUFFER_LEN - 1];
static uint8_t iton_bt_report_count = 0; // entries currently queued
static uint8_t iton_bt_report_head  = 0; // producer writes here
static uint8_t iton_bt_report_tail  = 0; // pump reads from here

/**
 * Callbacks
 */
__attribute__((weak)) void iton_bt_battery_voltage_low(void) {}
__attribute__((weak)) void iton_bt_battery_exit_low_battery_mode(void) {}
__attribute__((weak)) void iton_bt_battery_low_power_shutdown(void) {}

__attribute__((weak)) void iton_bt_connection_successful(void) {}
__attribute__((weak)) void iton_bt_entered_pairing(void) {}
__attribute__((weak)) void iton_bt_disconnected(void) {}
__attribute__((weak)) void iton_bt_enters_connection_state(void) {}
__attribute__((weak)) void iton_bt_led_state_changed(void) {}

/**
 * Driver variables
 */
volatile bool    iton_bt_is_connected = false;
volatile uint8_t iton_bt_led_state    = 0x00;

/** Set while an RX transfer is armed (INT rising edge), cleared when the
 *  falling edge stops it; guards against a glitched double rising edge
 *  (ITON.md §4.3). ISR-written, thread-read: volatile. */
static volatile bool iton_bt_rx_active = false;

/** When the current RX was armed (iton_bt_rx_arm_locked()), so the pump can
 *  bound how long INT stays high — see ITON_BT_RX_TIMEOUT_MS. Unlike the
 *  TX deadline this is written from ISR context (the rising edge) as well as
 *  from the pump, so it is volatile for cross-context visibility; the pump
 *  only ever reads it, and a stale read costs one pass, never correctness. */
static volatile uint32_t iton_bt_rx_deadline = 0;

/** When the pump first saw INT high with the bus idle and nothing of ours
 *  armed — the condition iton_bt_tx_pump() would otherwise refuse to send
 *  through. Task-context only: the pump is the sole reader and writer.
 *
 *  Paired with its own flag rather than using a sentinel timestamp: the
 *  counter is a free-running millisecond tick, so 0 is a legitimate reading
 *  (it is the value at boot) and could not double as "not measuring". */
static bool     iton_bt_int_high_pending = false;
static uint32_t iton_bt_int_high_since   = 0;

/** Set while a TX transfer is in flight (IRQ raised, frame not yet fully
 *  clocked out by the module); claimed by iton_bt_bus_claim() under
 *  chSysLock and cleared by iton_bt_data_cb() in ISR context (or by
 *  iton_bt_tx_abort()). The SN32 SPIv2 LLD has no busy check, so starting
 *  a second transfer in flight silently clobbers the first: both the INT
 *  ISR and the pump consult this flag to serialize bus access (ITON.md
 *  §4.3). */
static volatile bool iton_bt_tx_active = false;

/** INT rose while a TX transfer was in flight: RX arming is deferred to
 *  the TX completion callback, which runs with the driver state READY
 *  (set by __spi_isr_complete_code before data_cb) and may legally chain
 *  a new transfer from ISR context (ITON.md §4.3). */
static volatile bool iton_bt_rx_deferred = false;

/** Set while a TX transfer is armed (between the spiStartSendI() in
 *  iton_bt_tx_arm() and the TX completion in iton_bt_data_cb()). The SN32
 *  SPIv2 LLD invokes data_cb() for *any* completed transfer — including a
 *  full RX frame clocking out before INT falls — so data_cb() must not do
 *  TX bookkeeping (tx_active/armed clear, IRQ low, RX deferral) on an RX
 *  completion; this flag distinguishes the two.
 *
 *  volatile because iton_bt_data_cb() reads and writes it from ISR context,
 *  which the compiler cannot see from the task's point of view: without the
 *  qualifier the task-side reads in iton_bt_tx_arm()/iton_bt_tx_abort() could
 *  be cached across the ISR's writes. (On this ARMv6-M target chSysLock() is
 *  a global PRIMASK disable, so the ISR cannot actually preempt a task
 *  critical section — the qualifier is about cross-context visibility, not
 *  preemption.) */
static volatile bool iton_bt_tx_armed = false;

/** Delivery confirmation for the armed TX, set by iton_bt_data_cb() in
 *  ISR context and consumed by iton_bt_tx_pump() in task context. A plain
 *  volatile flag, not a semaphore: nothing blocks on it any more (the
 *  driver is fully async), so the ISR-to-task handoff is a single store
 *  and the task re-reads it each pass. The store happens under
 *  chSysLockFromISR like every other ISR-shared flag; the task-side reads
 *  are unlocked because a stale read costs one pump pass, never
 *  correctness. Note this ARMv6-M target's chSysLock() is a global PRIMASK
 *  disable (there is no BASEPRI on Cortex-M0), so the ISR cannot fire
 *  inside a task critical section at all — the lock pairs the ISR's stores
 *  with the task's, it does not merely raise a priority threshold. */
static volatile bool iton_bt_tx_done = false;

/** Armed-frame bookkeeping (ITON.md §4.1). `iton_bt_tx_armed_frame` says a
 *  frame is on the bus awaiting confirmation and `iton_bt_tx_deadline` is
 *  when it was armed; the pump compares elapsed time against
 *  ITON_BT_TX_DONE_TIMEOUT_MS, never the raw stamps against each other, so
 *  the 32-bit tick wrap is harmless. `iton_bt_tx_armed_src` routes the
 *  delivery bookkeeping to the slot the frame came from.
 *  Task-context only: the ISR writes iton_bt_tx_done and nothing else. */
static bool     iton_bt_tx_armed_frame = false;
static uint32_t iton_bt_tx_deadline    = 0;

/** Which queue the armed frame came from, so delivery routes its
 *  bookkeeping to the right slot. */
enum iton_bt_tx_source { iton_bt_tx_src_cmd, iton_bt_tx_src_kb, iton_bt_tx_src_report };
static enum iton_bt_tx_source iton_bt_tx_armed_src = iton_bt_tx_src_report;

/** True when the armed keyboard frame is a delta, so delivery advances
 *  iton_bt_send_kb_last_key rather than iton_bt_send_kb_head. */
static bool iton_bt_tx_armed_is_kb_delta = false;

/** The cache value the armed frame advances on confirmed delivery: the
 *  sixth keycode for a delta, the mods octet for a full HID report
 *  (ITON.md §4.1). Copied from the keyboard slot at arm time. */
static uint8_t iton_bt_tx_armed_cache = 0;

/** The keyboard slot's sequence number when the armed frame was taken
 *  (iton_bt_kb_pending_seq); delivery only clears the slot if this still
 *  matches, so a report that replaced it in flight survives. */
static uint32_t iton_bt_tx_armed_kb_seq = 0;

/** MCU working mode answered to the module's query ([SPEC §2.3]); defaults
 *  to Bluetooth and is kept in sync via connection_active_host_changed()
 *  (ITON.md §6). */
static enum iton_bt_mode iton_bt_working_mode = working_mode_bt;

static uint8_t iton_bt_rx_buffer[ITON_BT_BUFFER_LEN];

/** TX staging buffers, task-context only. `iton_bt_tx_buffer` is the wire
 *  buffer handed to spiStartSendI() (cmd + payload); `iton_bt_tx_payload`
 *  holds the payload of frames whose bytes are not already in a slot —
 *  today only the control pair, hence the size of 2 ([sub][param]). Kept
 *  separate from the slot arrays so arming never writes into the queue it
 *  is draining. */
static uint8_t iton_bt_tx_buffer[ITON_BT_BUFFER_LEN];
static uint8_t iton_bt_tx_payload[2]; // control frame: [sub][param]

/** Payload of the armed keyboard frame, copied at arm time so delivery can
 *  advance iton_bt_send_kb_head from the bytes that actually went out
 *  (the stash may hold a newer report by then). */
static uint8_t iton_bt_tx_armed_data[ITON_BT_BUFFER_LEN - 1];
// Sentinel marking "no sixth key held yet" (never a valid keycode); reset
// on (dis)connect — the module rebuilds NKRO state per connection.
#define ITON_BT_SIXTH_KEY_UNKNOWN 0xFF
static uint8_t iton_bt_send_kb_last_key = ITON_BT_SIXTH_KEY_UNKNOWN;

// mods + reserved + keys[0..4] of the last HID frame the module saw — the
// first seven report octets, contiguous in report_keyboard_t. The delta
// path's gating policy is documented at its use (iton_bt_send_keyboard()).
// Reset on (dis)connect like iton_bt_send_kb_last_key.
static uint8_t iton_bt_send_kb_head[7];

/** Set-name re-push budget armed by iton_bt_init(): the module may not
 *  accept the frame at boot (still booting / bus busy) and the protocol
 *  carries no ACK (ITON.md §3). */
static uint8_t  iton_bt_name_pushes_left = 0;
static uint32_t iton_bt_name_push_next   = 0;

/**
 * Notifications are parsed in ISR context but hooks may do heavy work, so
 * events are queued here and dispatched from iton_bt_task() in thread
 * context (ITON.md §4.2). ITON_BT_EVENT_QUEUE_LEN must be a power of two.
 */
enum iton_bt_event {
    evt_battery_voltage_low,
    evt_battery_exit_low_battery_mode,
    evt_battery_low_power_shutdown,
    evt_connection_successful,
    evt_entered_pairing,
    evt_disconnected,
    evt_enters_connection_state,
    evt_query_working_mode,
    evt_query_bt_name,
    evt_led_state,
};

// volatile payload + indices: standard SPSC publish pattern between the
// ISR (producer) and the task (consumer); see ITON.md §4.2. Cortex-M
// (single core, normal-memory stores complete in program order) orders
// the payload write before the head publish without a barrier.
#define ITON_BT_RING_NEXT(i, len) ((i + 1) & ((len) - 1))
static volatile uint8_t iton_bt_event_queue[ITON_BT_EVENT_QUEUE_LEN];

static volatile uint8_t iton_bt_event_head = 0; // written by ISR only
static volatile uint8_t iton_bt_event_tail = 0; // written by task only

static inline void iton_bt_event_push(uint8_t event) {
    uint8_t next = ITON_BT_RING_NEXT(iton_bt_event_head, ITON_BT_EVENT_QUEUE_LEN);
    if (next == iton_bt_event_tail) {
        return; // queue full; drop the event
    }
    iton_bt_event_queue[iton_bt_event_head] = event;
    iton_bt_event_head                      = next;
}

static void iton_bt_send_bt_name(void);

const SPIConfig iton_bt_spicfg = {
    .slave   = true,
    .data_cb = iton_bt_data_cb,
#if defined(MCU_SN32)
    .ctrl0 = SPI_DATA_LENGTH(8),
#endif
};

/**
 * Callbacks
 */
#if defined(PAL_USE_CALLBACKS) || defined(PAL_USE_WAIT)
/**
 * Arm a receive transfer for the frame the module is clocking out.
 *
 * Legal from both ISR and task context: the SN32 is the SPI slave, so the
 * module (the master) supplies the clock and arming while INT is already
 * high simply starts capturing from the next edge. The HAL sets the driver
 * to SPI_ACTIVE here; the falling edge stops it (iton_bt_rx_cb()).
 *
 * The lock is the caller's, not the helper's: spiStartReceiveI() is an
 * *I() function, so the kernel must already be held on entry, and which
 * lock/unlock pair balances it depends on the context (chSysLockFromISR()
 * is only correct from an ISR). Keeping the lock outside also keeps this
 * helper's critical section to the register writes the HAL needs.
 *
 * Callers must have established that the bus is free — neither rx_active
 * nor tx_active — before calling. This helper sets iton_bt_rx_active as
 * its first act under that lock, so no caller can observe a started
 * transfer with the bus still marked free; what each side decides about
 * *whether* the bus is theirs stays its own (the ISR owns the edge it is
 * reacting to, the pump owns the claim it is about to make).
 */
static void iton_bt_rx_arm_locked(void) {
    iton_bt_rx_active   = true;
    iton_bt_rx_deadline = timer_read32();
    spiStartReceiveI(&ITON_BT_SPI_PORT, ITON_BT_BUFFER_LEN, &iton_bt_rx_buffer[0]);
}

static void iton_bt_rx_cb(void *arg) {
    if (gpio_read_pin(ITON_BT_INT_LINE)) {
        if (iton_bt_rx_active) {
            return; // INT glitched high again mid-frame; ignore rather
                    // than restarting an in-flight transfer.
        }
        if (iton_bt_tx_active) {
            // Module raised INT while our TX is in flight: arming RX
            // now would clobber the transfer (see iton_bt_tx_active).
            // Defer; the TX completion callback arms RX once the bus
            // is free and IRQ has gone low.
            iton_bt_rx_deferred = true;
            return;
        }
        chSysLockFromISR();
        iton_bt_rx_arm_locked();
        chSysUnlockFromISR();
    } else {
        // The frame ended (or the line glitched low): anything deferred
        // is moot — the module is not clocking right now.
        iton_bt_rx_deferred = false;

        if (iton_bt_tx_active) {
            return; // never touch the bus while our TX is in flight
        }
        if (!iton_bt_rx_active) {
            return; // no transfer to stop; ignore the falling edge
        }
        iton_bt_rx_active = false;

        size_t not_transferred = 0;
        chSysLockFromISR();
        spiStopTransferI(&ITON_BT_SPI_PORT, &not_transferred);
        chSysUnlockFromISR();

        // Octets actually clocked out this frame; reject frames too short
        // to parse rather than reading stale buffer contents.
        size_t rx_len = ITON_BT_BUFFER_LEN - not_transferred;
        if (rx_len < 2) {
            return;
        }

        switch (iton_bt_rx_buffer[0]) {
            case led_state:
                iton_bt_led_state = iton_bt_rx_buffer[1];
                iton_bt_event_push(evt_led_state);
                break;
            case notification:
                // Full notification frame: <notification head> <category>
                // <parameter>; head is 0xB6 under V1.8, 0x66 under V1.9.
                if (rx_len >= 3) {
                    switch (iton_bt_rx_buffer[1]) {
                        case notif_battery:
                            switch (iton_bt_rx_buffer[2]) {
                                case batt_voltage_low:
                                    iton_bt_event_push(evt_battery_voltage_low);
                                    break;
                                case batt_exit_low_battery_mode:
                                    iton_bt_event_push(evt_battery_exit_low_battery_mode);
                                    break;
                                case batt_low_power_shutdown:
                                    iton_bt_event_push(evt_battery_low_power_shutdown);
                                    break;
                                case query_working_mode:
                                    iton_bt_event_push(evt_query_working_mode);
                                    break;
                                case query_bt_name:
                                    iton_bt_event_push(evt_query_bt_name);
                                    break;
                            }
                            break;
                        case notif_bluetooth:
                            switch (iton_bt_rx_buffer[2]) {
                                case bt_connection_success:
                                    iton_bt_is_connected = true;
                                    iton_bt_event_push(evt_connection_successful);
                                    break;
                                case bt_entered_pairing:
                                    iton_bt_event_push(evt_entered_pairing);
                                    break;
                                case bt_disconnected:
                                    iton_bt_is_connected = false;
                                    iton_bt_event_push(evt_disconnected);
                                    break;
                                case bt_enters_connection:
                                    iton_bt_event_push(evt_enters_connection_state);
                                    break;
                            }
                            break;
                    }
                }
                break;
        }
    }
}
#endif

void iton_bt_data_cb(SPIDriver *spip) {
    // The SN32 SPIv2 LLD calls data_cb() for every completed transfer,
    // RX included (a full 36-octet frame can clock out before INT
    // falls). TX bookkeeping belongs to TX completions only.
    if (!iton_bt_tx_armed) {
        return;
    }
    // Release the bus and hand the confirmation to iton_bt_tx_pump(), all
    // under one lock so the pump can never observe a frame that is neither
    // armed nor confirmed. `tx_done` is a plain volatile store rather than
    // a semaphore: nothing blocks on delivery any more, so the ISR costs
    // one store. The FromISR lock is the ChibiOS convention for ISR-shared
    // flags; on this ARMv6-M target chSysLock() is a global PRIMASK disable,
    // so this also guarantees no task critical section observes a torn
    // update (the GPIOA/SPI0 ISRs sit at NVIC priority 0 but cannot preempt
    // a masked task section, and cannot preempt each other either).
    chSysLockFromISR();
    iton_bt_tx_armed  = false;
    iton_bt_tx_active = false;
    iton_bt_tx_done   = true;
    chSysUnlockFromISR();

    // After the bus is released: the IRQ handshake ([SPEC §2.1]) is the
    // MCU's to lower once the frame has gone out, and doing it outside the
    // lock keeps the critical section to register writes.
    gpio_write_pin_low(ITON_BT_IRQ_LINE);

#if defined(PAL_USE_CALLBACKS) || defined(PAL_USE_WAIT)
    // INT rose while this TX was in flight (iton_bt_rx_deferred,
    // ITON.md §4.3): the module wants to clock a frame now that the bus
    // is free. Re-check the line: a falling edge during the TX already
    // consumed the request.
    if (iton_bt_rx_deferred && !iton_bt_rx_active && gpio_read_pin(ITON_BT_INT_LINE)) {
        iton_bt_rx_deferred = false;
        chSysLockFromISR();
        iton_bt_rx_arm_locked();
        chSysUnlockFromISR();
    }
#endif
}

/**
 * Driver Functions
 */
void iton_bt_init(void) {
    gpio_set_pin_output(ITON_BT_IRQ_LINE);
    gpio_set_pin_input(ITON_BT_INT_LINE);

    gpio_write_pin_low(ITON_BT_IRQ_LINE);

    // Start the SPI driver before arming the INT edge callback: the callback
    // calls spiStartReceiveI(), which requires the driver to be in SPI_READY.
    // Enabling the callback first would leave a window in which a spurious INT
    // edge (module boot glitch) reaches spiStartReceiveI() on an un-started
    // driver. spiStart() does not invoke data_cb, and with no transfer armed
    // the SPI ISR cannot fire, so starting it first has no downside.
    spiStart(&ITON_BT_SPI_PORT, &iton_bt_spicfg);

#if defined(PAL_USE_CALLBACKS) || defined(PAL_USE_WAIT)
    palSetLineCallback(ITON_BT_INT_LINE, iton_bt_rx_cb, NULL);
    palEnableLineEvent(ITON_BT_INT_LINE, PAL_EVENT_MODE_BOTH_EDGES);
#endif

    // Seed the working mode from the resolved active host so the module's
    // first working-mode query is answered correctly; connection_init()
    // has already run (quantum/keyboard.c). See ITON.md §3.
    (void)connection_get_host();

    // Arm the boot-time set-name re-push budget (ITON.md §3). The pushes
    // are drained by iton_bt_task() like every other frame: sending one
    // here would stall init on a module that may not be booted yet.
    iton_bt_name_pushes_left = ITON_BT_NAME_REPUSH_MAX;
    iton_bt_name_push_next   = timer_read32();
}

/** Queue a control frame for iton_bt_task() to send (ITON.md §4.1).
 *  Key context: never blocks on the module. A pending request is
 *  replaced by a newer one (user intent, not replayable state). */
static void iton_bt_queue_control(uint8_t sub, uint8_t param) {
    iton_bt_cmd_pending     = true;
    iton_bt_cmd_pending_sub = sub;
    iton_bt_cmd_pending_par = param;
}

/**
 * Wait (bounded) for IRQ to fall before a TX is armed.
 *
 * The line is expected to be quiet for at most one frame — 36 octets at
 * the 200 kHz module clock plus the idle byte, ~1.5 ms [SPEC §1] — so the
 * ITON_BT_IRQ_TIMEOUT_MS bound keeps a >=5x margin while bounding the
 * worst-case main-loop delay.
 *
 * Polled rather than edge-driven, deliberately: the condition the pump
 * needs is "the line has been quiet", which edge events cannot express — a
 * rising INT with no following falling edge (a glitch, or the module dying
 * mid-frame) would leave an edge-driven wait blocked until some unrelated
 * event woke it. An elapsed-time bound is the primitive that matches the
 * actual requirement.
 *
 * The common case costs nothing: the pin is tested before the first
 * sleep, so an idle bus returns immediately instead of paying a tick. Only
 * a genuinely high line sleeps, in 1 ms slices with a wrap-safe
 * timer_elapsed32() check each iteration, so a stalled module costs idle
 * time rather than CPU.
 */
static bool iton_bt_wait_irq_low(void) {
    uint32_t start = timer_read32();
    while (gpio_read_pin(ITON_BT_IRQ_LINE)) {
        if (timer_elapsed32(start) >= ITON_BT_IRQ_TIMEOUT_MS) {
            return false;
        }
        wait_ms(1);
    }
    return true;
}

/**
 * Bus arbitration: may a TX be armed right now?
 *
 * Two rules, both load-bearing:
 *
 * 1. Never overlap transfers. The SN32 SPIv2 LLD has no busy check —
 *    spi_lld_exchange() resets both FIFOs and rewrites count/idx/txidx
 *    unconditionally — so arming a second transfer while one is in flight
 *    silently clobbers the first. iton_bt_tx_active serialises bus access
 *    between the INT ISR and the pump (ITON.md §4.3).
 * 2. tx_active must be claimed *before* rx_active is re-checked. The
 *    unlocked fast-path check above and the lock below are two separate
 *    windows: an INT edge can land between them, and once inside the lock
 *    the re-check is what catches it (chSysLock() is a global PRIMASK
 *    disable on this ARMv6-M target, so no ISR can fire mid-section — the
 *    edge either landed before the claim or is serviced after the unlock).
 *    Claiming TX first means the ISR sees a non-zero tx_active and defers
 *    its RX instead of arming a transfer that would clobber ours.
 *
 * Returns true if the bus is free and tx_active is now claimed. The caller
 * owns that claim: iton_bt_tx_arm() consumes it, or iton_bt_bus_release()
 * gives it back.
 */
static bool iton_bt_bus_claim(void) {
    if (iton_bt_rx_active || iton_bt_tx_active) {
        return false; // RX in flight, or a TX the ISR has not confirmed yet
    }
    chSysLock();
    iton_bt_tx_active = true;
    if (iton_bt_rx_active) {
        // An INT edge landed between the check above and the lock (rule 2).
        // Let the ISR's deferred path own the bus instead.
        iton_bt_tx_active = false;
        chSysUnlock();
        return false;
    }
    chSysUnlock();
    return true;
}

/** Give back a bus claim taken by iton_bt_bus_claim() without arming. */
static void iton_bt_bus_release(void) {
    chSysLock();
    iton_bt_tx_active = false;
    chSysUnlock();
}

/**
 * Arm a frame on the bus ([SPEC §2.1]: raise IRQ, let the module clock the
 * frame out, drop IRQ from the TX completion callback).
 *
 * Non-blocking: returns as soon as spiStartSendI() has queued the frame.
 * Delivery is confirmed asynchronously by iton_bt_data_cb() and collected
 * by iton_bt_tx_pump() on a later pass.
 *
 * Precondition: iton_bt_bus_claim() returned true, len is in
 * [1, ITON_BT_BUFFER_LEN - 1], and both lines are low (the pump checks
 * them once per pass rather than per frame).
 *
 * Returns true if the transfer was armed. On failure the claim is released
 * and the frame is handed back to its slot's retry policy.
 */
static bool iton_bt_tx_arm(uint8_t cmd, const uint8_t *data, uint8_t len) {
    // Fill the TX buffer *before* raising IRQ: the module may start
    // clocking the moment it sees the line, and spiStartSendI() preloads
    // the FIFO from this buffer.
    iton_bt_tx_buffer[0] = cmd;
    memcpy(&iton_bt_tx_buffer[1], data, len);

    gpio_write_pin_high(ITON_BT_IRQ_LINE);

    chSysLock();
    iton_bt_tx_done  = false;
    iton_bt_tx_armed = true;
    bool sent        = spiStartSendI(&ITON_BT_SPI_PORT, len + 1, &iton_bt_tx_buffer[0]) == HAL_RET_SUCCESS;
    if (!sent) {
        // Nothing was queued, so no ISR will ever lower IRQ for this frame.
        // Pull it back down here rather than leaving the line high: the
        // pump's pre-arm wait would otherwise spend ITON_BT_IRQ_TIMEOUT_MS
        // on every pass chasing a line nothing is going to release.
        iton_bt_tx_armed  = false;
        iton_bt_tx_active = false;
    }
    chSysUnlock();
    if (!sent) {
        gpio_write_pin_low(ITON_BT_IRQ_LINE);
    }
    return sent;
}

/**
 * Abort an armed transfer the module has not clocked out, returning true if
 * the ISR delivered it in the meantime.
 *
 * spiStopTransferI() reaches spi_lld_stop_transfer(), which resets both
 * FIFOs — so a partially clocked frame cannot leave stale bytes queued
 * ahead of the next one (ITON.md §4.4). Returns the bus to idle.
 *
 * The confirmation is re-read inside the lock: a completion can land
 * between the caller's unlocked check and this one (the ISR runs whenever
 * the task is not inside a critical section), and the caller must not apply
 * drop-and-backoff to a frame that got through. Reading it under the lock
 * the abort already holds makes the decision atomic with the stop.
 */
static bool iton_bt_tx_abort(void) {
    size_t not_transferred = 0;
    chSysLock();
    bool delivered = iton_bt_tx_done;
    if (delivered) {
        iton_bt_tx_done = false;
    }
    if (iton_bt_tx_armed) {
        iton_bt_tx_armed  = false;
        iton_bt_tx_active = false;
        spiStopTransferI(&ITON_BT_SPI_PORT, &not_transferred);
    } else {
        iton_bt_tx_active = false;
    }
    chSysUnlock();
    gpio_write_pin_low(ITON_BT_IRQ_LINE);
    return delivered;
}

/**
 * A frame was armed but never confirmed (budget blown), or the arm itself
 * failed. Apply the owning slot's retry policy: the keyboard stash stays
 * pending so the backoff ladder re-arms it; every other class is dropped,
 * having already been consumed from its slot at arm time. Control and
 * report frames are not replayable state — a dropped pairing request is
 * re-sent by the next press, and a held media usage is re-sent by the next
 * press (host_consumer_send() dedups on the usage).
 */
static void iton_bt_tx_drop(void) {
    if (iton_bt_tx_armed_src == iton_bt_tx_src_kb && iton_bt_kb_pending) {
        if (iton_bt_kb_pending_gap < ITON_BT_KB_REARM_BACKOFF_MAX_MS) {
            iton_bt_kb_pending_gap = iton_bt_kb_pending_gap ? iton_bt_kb_pending_gap * 2 : ITON_BT_KB_REARM_MS;
        }
    }
}

/**
 * Abandon a received transfer the module stopped clocking mid-frame.
 *
 * The counterpart to iton_bt_tx_abort(), and deliberately shaped like it:
 * stop under the lock the caller already holds, clear the bus claim, and
 * leave the FIFO reset behind so a partial frame cannot leave stale bytes
 * queued ahead of the next one (ITON.md §4.4).
 *
 * Unlike the TX abort this cannot restore the line: INT belongs to the
 * module. Releasing the bus is all that is possible here, which is why
 * ITON_BT_INT_TIMEOUT_MS exists separately — clearing rx_active alone does
 * not let the pump send, because INT would still read high.
 *
 * The frame is dropped rather than parsed: a frame the module did not
 * finish is exactly the state this guard exists for, and iton_bt_rx_cb()
 * already rejects frames too short to carry a head byte plus one argument.
 */
static void iton_bt_rx_abort(void) {
    size_t not_transferred = 0;

    chSysLock();
    // Re-read under the lock: INT may have fallen since the caller's
    // unlocked check, in which case the ISR already stopped the transfer
    // and consumed the frame, and stopping again here would be wrong.
    if (iton_bt_rx_active) {
        iton_bt_rx_active   = false;
        iton_bt_rx_deferred = false; // the request died with the frame
        spiStopTransferI(&ITON_BT_SPI_PORT, &not_transferred);
    }
    chSysUnlock();
}

/**
 * Route a confirmed delivery to the slot the armed frame came from, so each
 * slot's bookkeeping stays local to its own semantics.
 */
static void iton_bt_tx_deliver(void) {
    if (iton_bt_tx_armed_src != iton_bt_tx_src_kb) {
        return; // control/report: consumed at arm time, nothing to clear
    }
    // Everything below applies only while the slot still holds the frame
    // that went out. The armed frame is a snapshot, so iton_bt_kb_pending_seq
    // is what tells "still ours" from "replaced or discarded while in
    // flight" — the bytes cannot, because two reports can carry an
    // identical payload while only one has been sent.
    //
    // If the sequence moved, the stash was either replaced by a newer
    // report or thrown away by a (dis)connect / host change, and this
    // frame's bookkeeping no longer describes the driver's state:
    //
    // - clearing kb_pending would drop the newer frame, and QMK's dedup
    //   never re-sends it, so a lost release sticks the key on the module;
    // - advancing the caches would undo a (dis)connect reset, leaving the
    //   next report taking the delta path against a module that never saw
    //   the press.
    //
    // Either way the right move is to leave the caches and the flag alone.
    if (iton_bt_kb_pending_seq != iton_bt_tx_armed_kb_seq) {
        return;
    }
    // Advance the delta caches only now, on confirmed delivery — never for
    // a frame that was replaced before it went out.
    if (iton_bt_tx_armed_is_kb_delta) {
        iton_bt_send_kb_last_key = iton_bt_tx_armed_cache;
    } else {
        memcpy(iton_bt_send_kb_head, iton_bt_tx_armed_data, sizeof(iton_bt_send_kb_head));
    }
    iton_bt_kb_pending     = false;
    iton_bt_kb_pending_gap = 0; // delivered: retry fast again
}

/**
 * Settle the frame currently on the bus: collect its delivery
 * confirmation, or abandon it once its budget is blown and hand the frame
 * back to its slot's retry policy.
 *
 * Returns true when the caller should stop this pass and return — the
 * frame is still within budget, or it was just settled and the bus is busy
 * with the next transfer the ISR may have armed.
 */
static bool iton_bt_tx_settle(void) {
    if (!iton_bt_tx_armed_frame) {
        return false;
    }

    if (iton_bt_tx_done) {
        iton_bt_tx_done        = false;
        iton_bt_tx_armed_frame = false;
        iton_bt_tx_deliver();
        return true;
    }
    if (timer_elapsed32(iton_bt_tx_deadline) < ITON_BT_TX_DONE_TIMEOUT_MS) {
        return true; // within budget; nothing to do this pass
    }

    // Past the budget. iton_bt_tx_abort() re-reads the confirmation under
    // the lock it already holds and reports whether the frame turned out to
    // have been delivered: a completion can land between the unlocked check
    // above and the abort (the ISR runs whenever the task is outside a
    // critical section). Aborting a frame that was delivered in that window
    // would apply backoff to a success.
    bool delivered = iton_bt_tx_abort();

    iton_bt_tx_armed_frame = false;
    if (delivered) {
        iton_bt_tx_deliver();
    } else {
        iton_bt_tx_drop();
    }
    return true;
}

/**
 * Release the bus from a received frame the module never finished.
 *
 * Returns true when the caller should stop this pass: rx_active is cleared
 * only by the falling edge in iton_bt_rx_cb(), so a module that raises INT
 * and then stops clocking (or dies) leaves the bus claimed forever — and
 * iton_bt_bus_claim() refuses the bus while rx_active is set. Bound the
 * wait the same way an armed TX is bounded; see ITON_BT_RX_TIMEOUT_MS for
 * why the bound is generous and why a false positive is cheap.
 *
 * The pump calls this before its bus-free gate precisely because a wedged
 * rx_active is what makes that gate fail: checking "is the bus free" first
 * would be checking the very flag we are trying to clear.
 */
static bool iton_bt_rx_settle(void) {
    if (iton_bt_rx_active && !iton_bt_tx_active && timer_elapsed32(iton_bt_rx_deadline) >= ITON_BT_RX_TIMEOUT_MS) {
        iton_bt_rx_abort();
        return true;
    }
    return false;
}

/**
 * Wait for the bus to be idle and both handshake lines quiet, then claim
 * it. Returns true with the bus claimed; the caller owns that claim and
 * must release it (iton_bt_bus_release()) if it arms nothing.
 *
 * IRQ high with none of our transfers in flight means the line has not
 * returned to its idle-low state ([SPEC §2.1]): bounded wait, then give up
 * and retry on a later pass rather than stalling the main loop.
 *
 * INT high normally means the module is clocking a frame at us, and
 * arming TX then would collide with its RX (ITON.md §4.3). Bound that
 * assumption: a line high far longer than a frame can take is not a frame
 * in progress, and the module is not going to finish it.
 */
static bool iton_bt_bus_ready(void) {
    if (iton_bt_tx_active || iton_bt_rx_active) {
        return false;
    }
    if (!iton_bt_wait_irq_low()) {
        return false;
    }

    const bool int_high  = gpio_read_pin(ITON_BT_INT_LINE);
    const bool int_stuck = int_high && iton_bt_int_high_pending && timer_elapsed32(iton_bt_int_high_since) >= ITON_BT_INT_TIMEOUT_MS;

    if (int_high && !int_stuck) {
        // First pass of this high period: start the clock. A later pass that
        // finds the line low clears it below, so this measures one continuous
        // high period and never a stretch across two frames.
        if (!iton_bt_int_high_pending) {
            iton_bt_int_high_pending = true;
            iton_bt_int_high_since   = timer_read32();
        }

        // An INT edge that landed while a TX was in flight set
        // rx_deferred, expecting the TX completion callback to arm RX. That
        // callback only runs if the TX *completes*; a TX abandoned on its
        // budget (iton_bt_tx_abort()) or one whose arm failed never reaches
        // it, and the pump's own bus_claim() can lose the race with an edge
        // for the same reason. Either way the request would otherwise sit
        // unserviced with the bus free: nothing lowers INT until the module
        // gives up, and the MCU — the SPI slave — has no transfer armed to
        // capture with. Service it here instead of waiting for a later TX
        // that may never come.
        //
        // The line is re-read and the flag consumed under the same lock the
        // claim takes, so a rising edge cannot land between the check above
        // and the arm: chSysLock() is a global PRIMASK disable on this
        // ARMv6-M target, so the ISR cannot preempt this section.
        if (iton_bt_rx_deferred && !iton_bt_rx_active && !iton_bt_tx_active && gpio_read_pin(ITON_BT_INT_LINE)) {
            chSysLock();
            if (iton_bt_rx_deferred && !iton_bt_rx_active && !iton_bt_tx_active) {
                iton_bt_rx_deferred = false;
                iton_bt_rx_arm_locked();
            }
            chSysUnlock();
        }
        return false;
    }

    // INT is low, or has been high past any frame it could carry: the
    // stuck-line clock no longer describes a live frame.
    iton_bt_int_high_pending = false;

    // Clear any request the ISR deferred, mirroring the falling-edge path in
    // iton_bt_rx_cb(). Without this a deferred flag can outlive the request
    // that set it — the module dropped INT while the TX was still in flight,
    // so it is not clocking anything now — and a later pass would arm a
    // receive against an idle bus.
    //
    // The stuck-INT path clears it too, and for the same reason: whatever
    // raised INT is not going to clock the frame out, so the request is moot
    // and arming a receive against a line the pump has just decided to send
    // through would collide with the frame going out.
    iton_bt_rx_deferred = false;

    // Claim the bus *before* consuming anything from a slot. If the claim
    // loses the race with an INT edge, nothing has been taken yet and the
    // frame stays queued for the next pass — no undo path, so no window in
    // which a frame can be lost between "consumed" and "armed".
    return iton_bt_bus_claim();
}

/**
 * Whether the keyboard stash should be armed this pass: a frame is pending,
 * the re-arm backoff gap has elapsed, and the active host is still Bluetooth.
 *
 * connection_get_host() is not a pure getter: it runs note_active_host() and
 * can fire connection_active_host_changed(), discarding this very slot when
 * the host leaves Bluetooth. The flag is re-read after the host test so a
 * frame the hook just rejected is never armed against caches it reset
 * (ITON.md §4.1, §6).
 */
static bool iton_bt_kb_due(void) {
    if (!iton_bt_kb_pending) {
        return false;
    }
    if (connection_get_host() != CONNECTION_HOST_BLUETOOTH) {
        return false;
    }
    if (!iton_bt_kb_pending) { // re-read: the host test may have discarded it
        return false;
    }
    return timer_elapsed32(iton_bt_kb_pending_next) >= iton_bt_kb_pending_gap;
}

/**
 * Advance the async TX state machine. Called from iton_bt_task() every
 * main-loop pass; it never blocks on the module beyond the bounded
 * handshake-line waits above.
 *
 * Three phases: settle whatever is on the bus, release any received frame
 * the module never finished, then — only if the bus is now free — arm the
 * next queued frame. The later phases run in the same pass as the earlier
 * ones whenever they freed the bus, so a dropout costs one pass rather than
 * two and the queue keeps draining without idle cycles.
 *
 * At most one frame is armed per pass, and the armed-frame record and the
 * bus claim are never inconsistent for longer than one pass.
 */
static void iton_bt_tx_pump(void) {
    if (iton_bt_tx_settle() || iton_bt_rx_settle()) {
        return;
    }
    if (!iton_bt_bus_ready()) {
        return;
    }

    // Pick the next frame: control first (a profile switch or pairing
    // request is user intent that should not wait behind a keystroke or a
    // media key), then the keyboard stash, then the report FIFO.
    uint8_t                cmd;
    uint8_t                len;
    const uint8_t         *payload;
    enum iton_bt_tx_source src;
    bool                   is_delta = false;

    if (iton_bt_cmd_pending) {
        iton_bt_cmd_pending   = false; // consumed whether it lands or not
        src                   = iton_bt_tx_src_cmd;
        iton_bt_tx_payload[0] = iton_bt_cmd_pending_sub;
        iton_bt_tx_payload[1] = iton_bt_cmd_pending_par;
        cmd                   = control;
        payload               = iton_bt_tx_payload;
        len                   = sizeof(iton_bt_tx_payload); // [sub][param]
    } else if (iton_bt_kb_due()) {
        iton_bt_kb_pending_next = timer_read32();
        src                     = iton_bt_tx_src_kb;
        is_delta                = iton_bt_kb_pending_is_delta;
        iton_bt_tx_armed_cache  = iton_bt_kb_pending_cache;
        iton_bt_tx_armed_kb_seq = iton_bt_kb_pending_seq;
        // Snapshot the payload: the stash may hold a newer report by the
        // time delivery is confirmed, and the cache advance must describe
        // the frame that actually went out.
        memcpy(iton_bt_tx_armed_data, iton_bt_kb_pending_data, iton_bt_kb_pending_len);
        cmd     = iton_bt_kb_pending_cmd;
        len     = iton_bt_kb_pending_len;
        payload = iton_bt_tx_armed_data;
    } else if (iton_bt_report_count != 0) {
        uint8_t tail = iton_bt_report_tail;
        // Publish the consume before reading the frame, so the tail move is
        // what marks the slot as taken.
        //
        // The safety here is *not* "a producer can only write head": once
        // count reaches 0 the ring is empty and head == tail, so a producer
        // filling it would write this very slot. What makes the ordering
        // safe is that the producer and the pump are the same main-loop
        // thread and nothing runs between this store and the synchronous
        // memcpy inside iton_bt_tx_arm() — an interrupting ISR never
        // touches the ring (see the slot comment). Reading the frame after
        // the tail move rather than before is what keeps that guarantee
        // true for the whole read, not just up to it.
        iton_bt_report_tail = ITON_BT_RING_NEXT(tail, ITON_BT_REPORT_QUEUE_LEN);
        iton_bt_report_count--;
        cmd     = iton_bt_report_queue[tail][ITON_BT_REPORT_HDR_CMD];
        len     = iton_bt_report_queue[tail][ITON_BT_REPORT_HDR_LEN];
        payload = &iton_bt_report_queue[tail][ITON_BT_REPORT_HDR_PAYLOAD];
        src     = iton_bt_tx_src_report;
    } else {
        iton_bt_bus_release();
        return; // nothing queued
    }

    // Commit the armed-frame record once, after the slot is known.
    iton_bt_tx_armed_frame       = true;
    iton_bt_tx_armed_src         = src;
    iton_bt_tx_armed_is_kb_delta = is_delta;

    if (!iton_bt_tx_arm(cmd, payload, len)) {
        iton_bt_tx_armed_frame = false;
        iton_bt_tx_drop();
        return;
    }

    iton_bt_tx_deadline = timer_read32();
}

void iton_bt_switch_profile(uint8_t profile) {
    if (profile > ITON_BT_MAX_PROFILE) {
        return; // spec allows Bluetooth hosts 1-6 only
    }

    // Queued for iton_bt_task(): key processing must not block on the
    // module's bus handshake (ITON.md §4.1).
    iton_bt_queue_control(control_bt, switch_profile + profile);
}

void iton_bt_enter_pairing(void) {
    iton_bt_queue_control(control_bt, enter_pairing);
}

void iton_bt_reset_pairing(void) {
    iton_bt_queue_control(control_bt, reset_pairing);
}

void iton_bt_set_working_mode(enum iton_bt_mode mode) {
    iton_bt_working_mode = mode;
}

enum iton_bt_mode iton_bt_get_working_mode(void) {
    return iton_bt_working_mode;
}

/**
 * Map the resolved active host onto the working mode the module expects:
 * USB while cabled, Bluetooth otherwise. The hook is weak in
 * quantum/connection/connection.c; an overriding keyboard must still call
 * iton_bt_set_working_mode() (ITON.md §6).
 */
void connection_active_host_changed(connection_host_t host) {
    iton_bt_set_working_mode(host == CONNECTION_HOST_USB ? working_mode_usb : working_mode_bt);

    // Leaving Bluetooth: drop every queued frame. The module never sees
    // them (the bus is idle in USB mode) and the user's intent no longer
    // applies; leaving them would make the re-arm ladder chase a dead
    // module forever while the board runs healthy over USB (ITON.md §4.1).
    // Runs in main-loop context (connection_get_host() from host_task()),
    // the same context as every writer and reader of these slots.
    if (host != CONNECTION_HOST_BLUETOOTH) {
        iton_bt_cmd_pending = false;
        iton_bt_kb_discard();
        iton_bt_kb_pending_gap = 0;
        iton_bt_report_count   = 0; // discard queued reports
        iton_bt_report_head    = iton_bt_report_tail;
    }
}

/**
 * Queue a report frame (media/system key, or one of the module's query
 * replies) for iton_bt_tx_pump() to send. Non-blocking, and ordered: the
 * ring preserves FIFO so a press always precedes its release and a reply
 * precedes the next query.
 *
 * On overflow the oldest entry is discarded to make room, so the newest
 * frame always gets through — see the slot comment for why that is the safe
 * direction for press/release pairs.
 */
static void iton_bt_queue_report(uint8_t cmd, const uint8_t *data, uint8_t len) {
    if (len == 0 || len > ITON_BT_BUFFER_LEN - 1) {
        return; // a bare head byte is not a frame ([SPEC §2.1])
    }
    if (iton_bt_report_count == ITON_BT_REPORT_QUEUE_LEN) {
        // Full: drop the oldest so the newest frame is never lost.
        iton_bt_report_tail = ITON_BT_RING_NEXT(iton_bt_report_tail, ITON_BT_REPORT_QUEUE_LEN);
        iton_bt_report_count--;
    }
    uint8_t *slot                = iton_bt_report_queue[iton_bt_report_head];
    slot[ITON_BT_REPORT_HDR_CMD] = cmd;
    slot[ITON_BT_REPORT_HDR_LEN] = len;
    memcpy(&slot[ITON_BT_REPORT_HDR_PAYLOAD], data, len);
    iton_bt_report_head = ITON_BT_RING_NEXT(iton_bt_report_head, ITON_BT_REPORT_QUEUE_LEN);
    iton_bt_report_count++;
}

/** Push the device name to the module (set-name frame layout [SPEC §2.1];
 *  the spec prescribes no explicit reply frame for the name query, so the
 *  same frame answers it — ITON.md §5.2). The module keeps a vendor default
 *  name until a set-name frame takes effect, so iton_bt_task() pushes
 *  ITON_BT_DEVICE_NAME at boot.
 *
 *  The spec does not say when the frame takes effect, nor whether the module
 *  applies it to an advertising session already in progress, so the pushed
 *  name is not guaranteed to be what a host lists during pairing (§3).
 *
 *  Queued, never sent inline: the re-push ladder fires from the task loop,
 *  and a name push must not compete with a keystroke for the bus on the
 *  same pass. It is retryable (the re-push ladder, the pairing-entry
 *  re-push and the module's own name query all re-send it). */
static void iton_bt_send_bt_name(void) {
    const char *name = ITON_BT_DEVICE_NAME;
    uint8_t     len  = 0;

    while (name[len] != '\0' && len < ITON_BT_NAME_LEN_MAX) {
        len++;
    }
    if (len == 0) {
        return; // nothing to answer with
    }

    uint16_t checksum = 0; // sum of name bytes
    for (uint8_t i = 0; i < len; i++) {
        checksum += (uint8_t)name[i];
    }

    // Built on the stack rather than in iton_bt_tx_payload: that buffer is
    // the pump's scratch for frames whose bytes are not already in a slot,
    // and iton_bt_queue_report() copies out before returning, so nothing
    // outlives this call.
    uint8_t frame[ITON_BT_NAME_HDR_LEN + ITON_BT_NAME_LEN_MAX];
    frame[0] = (uint8_t)(checksum >> 8); // the frame carries the sum hi-first
    frame[1] = (uint8_t)checksum;
    frame[2] = len;
    memcpy(&frame[ITON_BT_NAME_HDR_LEN], name, len);

    iton_bt_queue_report(set_name, frame, ITON_BT_NAME_HDR_LEN + len);
}

void iton_bt_task(void) {
    while (iton_bt_event_tail != iton_bt_event_head) {
        uint8_t tail  = iton_bt_event_tail;
        uint8_t event = iton_bt_event_queue[tail];

        iton_bt_event_tail = ITON_BT_RING_NEXT(tail, ITON_BT_EVENT_QUEUE_LEN);

        switch (event) {
            case evt_battery_voltage_low:
                iton_bt_battery_voltage_low();
                break;
            case evt_battery_exit_low_battery_mode:
                iton_bt_battery_exit_low_battery_mode();
                break;
            case evt_battery_low_power_shutdown:
                iton_bt_battery_low_power_shutdown();
                break;
            case evt_connection_successful:
            case evt_disconnected:
                // The module rebuilds its report state per connection:
                // reset the delta caches and drop any stale frame. The
                // discard bumps the sequence so an in-flight frame cannot
                // advance the caches this just reset.
                iton_bt_send_kb_last_key = ITON_BT_SIXTH_KEY_UNKNOWN;
                memset(iton_bt_send_kb_head, 0, sizeof(iton_bt_send_kb_head));
                iton_bt_kb_discard();
                iton_bt_kb_pending_gap = 0; // fresh connection: retry fast again
                if (event == evt_connection_successful) {
                    iton_bt_connection_successful();
                } else {
                    iton_bt_disconnected();
                }
                break;
            case evt_entered_pairing:
                // Re-push the name in case the boot-time pushes were all
                // dropped. This cannot rename a session already advertising:
                // the enter-pairing command drained first (§3).
                iton_bt_send_bt_name();
                iton_bt_entered_pairing();
                break;
            case evt_enters_connection_state:
                iton_bt_enters_connection_state();
                break;
            case evt_query_working_mode: {
                // [SPEC §2.3]: `<mode_reply> 0x5A <mode>`, mode 0 = USB,
                // 1 = Bluetooth. The head is 0xA8 under V1.8, 0x58 under
                // V1.9 (ITON.md §5.3). Queued: the module sends the query
                // itself, so a dropped reply is retried on its next query.
                uint8_t reply[2] = {notif_battery, (uint8_t)iton_bt_get_working_mode()};
                iton_bt_queue_report(mode_reply, reply, sizeof(reply));
                break;
            }
            case evt_query_bt_name:
                iton_bt_send_bt_name();
                break;
            case evt_led_state:
                iton_bt_led_state_changed();
                break;
        }
    }

    // Advance the TX state machine: collect any delivery confirmation,
    // abandon an overdue frame, or arm the next queued one. Everything
    // above this line only fills slots — the pump is the single place that
    // touches the bus (ITON.md §4.1).
    iton_bt_tx_pump();

    // Drain the bounded set-name re-push budget armed by iton_bt_init().
    if (iton_bt_name_pushes_left && timer_elapsed32(iton_bt_name_push_next) >= ITON_BT_NAME_REPUSH_MS) {
        iton_bt_name_pushes_left--;
        iton_bt_name_push_next = timer_read32();
        iton_bt_send_bt_name();
    }
}

void iton_bt_send_system(uint16_t data) {
    // [SPEC §2.1]: the system control report carries module-specific codes,
    // not the Usage Page 0x01 values tracked internally by the firmware.
    uint8_t cmd;

    switch (data) {
        case SYSTEM_POWER_DOWN:
            cmd = sys_cmd_power_down;
            break;
        case SYSTEM_SLEEP:
            cmd = sys_cmd_sleep;
            break;
        case SYSTEM_WAKE_UP:
            cmd = sys_cmd_wake_up;
            break;
        default:
            return; // no module code defined for this usage
    }

    iton_bt_queue_report(report_system, &cmd, 1);
}

void iton_bt_send_consumer(uint16_t data) {
    uint8_t payload[2] = {(uint8_t)(data >> 8), (uint8_t)data};
    // Queued, not sent inline: media keys arrive from action_exec() via
    // matrix_task(), twice per press (the usage and its release-0), and a
    // synchronous send would stall the main loop on the module's bus
    // handshake for up to the full confirmation budget.
    iton_bt_queue_report(report_consumer, payload, sizeof(payload));
}

void iton_bt_send_keyboard(report_keyboard_t *report) {
    // The module reads only the first five key slots of the HID report,
    // so the sixth slot (keys[5]) is conveyed as a single-key NKRO delta
    // when it changes to or from a keycode below 128 ([SPEC §2.1]: 128-key
    // bitmap; a cleared bitmap releases the key). Repeats and keycodes
    // >= 128 (not encodable in the bitmap) fall back to the full HID
    // report.
    uint8_t key = report->keys[5];

    // The delta path stays off whenever the head — mods + reserved +
    // keys[0..4], the first seven report octets — changed in the same
    // report: the delta frame cannot carry that change, so the full HID
    // report is sent instead (the module reads slots 0-4 from it), and
    // the stale delta cache re-sends the sixth key on the next report
    // whose head is stable. ITON_BT_SIXTH_KEY_UNKNOWN means "no sixth
    // key held yet", keeping the first report after (dis)connect on the
    // HID path. The && chain short-circuits, so the memcmp only runs on
    // reports whose key conditions already qualify for the delta path.
    // clang-format off
    bool delta = key < ITON_BT_NKRO_MAX_KEYCODE && key != iton_bt_send_kb_last_key &&
                 (key != 0 || iton_bt_send_kb_last_key != ITON_BT_SIXTH_KEY_UNKNOWN) &&
                 memcmp(&report->mods, iton_bt_send_kb_head, sizeof(iton_bt_send_kb_head)) == 0;
    // clang-format on

    uint8_t cmd;
    // 16 octets cover both frame shapes: the HID report's first eight
    // octets and the full NKRO bitmap. The NKRO path ORs single bits
    // into a zeroed buffer; the memset only runs on the delta path
    // (the common case during typing), never on HID fallbacks.
    uint8_t payload[ITON_BT_NKRO_BITMAP_LEN];
    uint8_t len;

    if (delta) {
        cmd = report_nkro;
        len = sizeof(payload);
        memset(payload, 0, len);
        if (key != 0) {
            payload[key >> 3] |= (uint8_t)(1u << (key & 7));
        }
    } else {
        cmd = report_hid;
        len = ITON_BT_HID_REPORT_LEN; // mods + reserved + keys[0..5]
        memcpy(payload, &report->mods, len);
    }

    // Queue the frame; iton_bt_tx_pump() sends it and advances the delta
    // caches on confirmed delivery. A fresh stash replaces any older
    // pending frame — only the latest report state matters, and replaying
    // an older one could re-press a key that has since been released. The
    // cache value the frame will advance is recorded here, because the
    // payload cannot answer that question later: a release frame's bitmap
    // is zeroed, so the released keycode is unrecoverable from the bytes
    // that went out.
    iton_bt_kb_pending_cmd      = cmd;
    iton_bt_kb_pending_len      = len;
    iton_bt_kb_pending_is_delta = delta;
    iton_bt_kb_pending_cache    = delta ? key : report->mods;
    memcpy(iton_bt_kb_pending_data, payload, len);
    iton_bt_kb_pending_next = timer_read32();
    iton_bt_kb_pending_gap  = 0; // a fresh stash retries at the fast floor
    iton_bt_kb_pending_seq++;    // marks the slot as holding a new frame
    iton_bt_kb_pending = true;
}
