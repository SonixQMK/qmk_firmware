# ITON Bluetooth driver (`iton_bt`)

SPI driver for the ITON dual-mode keyboard Bluetooth module on the
SN32 / ChibiOS platform. The driver itself is keyboard-agnostic: all
board-specific concerns (pins, lighting, keycodes) live in the keyboard's
own directory, so any keyboard can integrate it — `royal_kludge/rk61_rgb`
and `rk68_rgb` are the in-tree reference integrations, and §11 is the
complete list of what a new board must do.

This document serves two audiences: **maintainers** who need to understand
how the driver behaves across the keyboard MCU, ChibiOS, and the Bluetooth
module (§1–§9), and **porters** adding the driver to another keyboard
(§10–§11). §5 is the protocol reference for the module's vendor spec.

Citation conventions: `[SPEC §n]` refers to the vendor protocol document —
[V1.8 Chinese edition (PDF)](https://github.com/SonixQMK/Mechanical-Keyboard-Database/blob/main/docs/Bluetooth%20chip/ITON_Bluetooth_USB-V1.8.pdf)
and [V1.9 English edition (PDF)](https://github.com/SonixQMK/Mechanical-Keyboard-Database/blob/main/docs/Bluetooth%20chip/Electronic_Dual_Mode_Keyboard_Bluetooth_5.1_Module_and_USB_Chip_Communication_Protocol.pdf),
both in the SonixQMK [Mechanical-Keyboard-Database](https://github.com/SonixQMK/Mechanical-Keyboard-Database/tree/main/docs/Bluetooth%20chip).
The edition titles differ in the module's Bluetooth branding — *"Dual Mode
Keyboard Bluetooth 3.0 Module and USB Chip Communication Protocol"* (V1.8)
vs *"Electronic Dual Mode Keyboard Bluetooth 5.1 Module and USB Chip
Communication Protocol"* (V1.9) — while the protocol-level difference is
only the command-byte scheme (§5.3). `[CODE path]` refers to a file in
this repository. The driver implements only the command surface the
reference integrations need; a board that wants more can call the
`iton_bt_*` control functions (§7) directly.

## 1. Stack overview

```mermaid
flowchart TB
    host(["Host — PC, tablet, or phone"])
    subgraph kb ["ITON-based keyboard"]
        mcu["Keyboard MCU<br/>SN32 / ChibiOS + QMK firmware<br/>key scan, host routing, iton_bt driver"]
        mod["ITON BT module<br/>BLE peripheral; SPI master"]
    end
    host <-->|"BLE HID (reports, pairing)"| mod
    host <-->|"USB HID (when cabled)"| mcu
    mcu <-->|"SPI slave + IRQ/INT handshake"| mod
```

The module is the SPI **master** and the MCU the **slave** [SPEC §1]: the
module generates the clock and decides when the bus may carry a frame
(§4.3). SPI mode 0 (CPOL=0, CPHA=0) at 200 kHz [SPEC §1]. Two hand-shake
lines arbitrate direction — `IRQ` (MCU → module) and
`INT` (module → MCU), both idle-low, active-high [SPEC §1]. QMK defaults:
`IRQ` = PA0, `INT` = PA1, peripheral SPID0 (overridable, §10.2). The
vendor document's own timing diagram is in its final section ("Reference
timing").

The USB edge of the diagram is the MCU's own, not the module's. The spec
names the MCU side "USB MCU" / "USB chip" throughout and gives it
commands that only make sense with a local USB device stack — `0xA6 0x58
0x01` "USB MCU detects USB", `0xA6 0x51 0x62` "USB MCU enters Bluetooth
mode", and the working-mode query `0xB6 0x5A 0xA0` whose reply encodes
"Mode = 0, USB mode" (§5.2, §6) [SPEC]. The module never touches the USB bus;
every command in its set is an SPI frame. On the firmware side the SN32
has a USB device peripheral (`lib/chibios-contrib`, SN32F2xx USB LLD) and
the boards declare a `usb` block in `keyboard.json`; `host.c` selects
between the USB driver and the Bluetooth driver at runtime, so cabled and
wireless operation are mutually exclusive host modes.

Stack layers, top to bottom:

| Layer | Code | Role |
| ----- | ---- | ---- |
| Host | — | BLE peripheral target, or USB HID when cabled |
| ITON module | hardware | BLE link, device name (§3), battery monitor [SPEC] |
| Keyboard | `keyboards/<vendor>/<board>/` (reference: `royal_kludge/rk6{1,8}_rgb/`) | Weak hooks (RGB, battery), BT keycodes, `halconf.h` / `mcuconf.h` |
| Host routing | `tmk_core/protocol/host.c`, `quantum/connection/` | USB vs. Bluetooth driver selection; active-host hook (§6) |
| Bluetooth API | `drivers/bluetooth/bluetooth.h`, `bluetooth.c`, `bluetooth_drivers.c` | Weak no-op API; dispatch to `iton_bt` under `BLUETOOTH_ITON_BT` (§10.3) |
| `iton_bt` driver | `drivers/bluetooth/iton_bt.{c,h}` | Frame encode/decode, bus arbitration, retransmit, event queue (§2, §4) |
| ChibiOS | `lib/chibios`, `lib/chibios-contrib` (`sn32_develop`) | SPI slave LLD, PAL line callbacks; SN32 FIFO fix (§4.4) |

## 2. Driver internals

```mermaid
classDiagram
    class BluetoothAPI {
        <<bluetooth.h, bluetooth_drivers.c>>
        +bluetooth_init()
        +bluetooth_task()
        +bluetooth_is_connected() bool
        +bluetooth_keyboard_leds() uint8
        +bluetooth_send_keyboard(report)
        +bluetooth_send_consumer(usage)
        +bluetooth_send_system(usage)
    }
    class ItonBtDriver {
        <<iton_bt.c>>
        +iton_bt_init()
        +iton_bt_task()
        +iton_bt_send_keyboard(report) queued
        +iton_bt_send_consumer(usage) queued
        +iton_bt_send_system(usage) queued
        +iton_bt_switch_profile(n) queued
        +iton_bt_enter_pairing() queued
        +iton_bt_reset_pairing() queued
        +iton_bt_set_working_mode(mode)
        +iton_bt_get_working_mode() enum iton_bt_mode
        bool is_connected volatile
        uint8 led_state volatile
    }
    note for ItonBtDriver "Every sender only fills a slot and returns; iton_bt_tx_pump() is the only code that touches the bus (§4.1)"

    class ControlQueue {
        <<task context only, one slot>>
        bool pending
        uint8 sub
        uint8 param
    }
    class ReportQueue {
        <<task context only, FIFO ring of 8>>
        uint8 queue cmd + len + payload
        uint8 count entries queued
        uint8 head producer
        uint8 tail pump
    }
    class TxPump {
        <<task context only, one transition per pass>>
        bool armed_frame
        uint32 deadline
        enum tx_source armed_src
        bool armed_is_kb_delta
        uint8 armed_cache
        uint8 armed_data
        uint32 armed_kb_seq
    }
    class BusState {
        <<flags and buffers shared by ISR and thread>>
        bool tx_active
        bool tx_armed
        bool rx_active
        bool rx_deferred
        bool tx_done volatile
        uint8 tx_buffer
        uint8 rx_buffer
    }
    class EventQueue {
        <<SPSC ring of 16>>
        uint8 queue
        uint8 head ISR-written
        uint8 tail task-written
    }
    class KbdRetransmit {
        <<task context only>>
        uint8 last_key 0xFF-sentinel
        uint8 head_cache
        bool pending_frame
        bool pending_is_delta
        uint8 pending_cache
        uint32 pending_seq  bumped per stash
        uint32 rearm_throttle
        uint16 backoff_gap
    }
    BluetoothAPI <.. ItonBtDriver : dispatched under BLUETOOTH_ITON_BT
    ItonBtDriver *-- BusState : serializes SPI access (§4.3)
    ItonBtDriver *-- EventQueue : ISR produces, task consumes (§4.2)
    ItonBtDriver *-- TxPump : sole bus accessor, drains the slots (§4.1)
    ItonBtDriver *-- KbdRetransmit : outlives QMK report dedup (§4.1)
    ItonBtDriver *-- ControlQueue : key context queues, pump drains (§4.1)
    ItonBtDriver *-- ReportQueue : media keys and query replies (§4.1)
    TxPump ..> ControlQueue : drains control first
    TxPump ..> KbdRetransmit : then keyboard, with backoff
    TxPump ..> ReportQueue : then the FIFO ring
```

Concurrency model: the ISRs (INT edges, SPI completion) produce;
`iton_bt_task()` — called from `bluetooth_task()` every main-loop pass
[CODE quantum/keyboard.c] — consumes. `iton_bt_is_connected` and
`iton_bt_led_state` are written directly in the ISR; everything else
crosses the boundary through the event queue (§4.2).

**Weak notification hooks** — no-ops in `iton_bt.c`, overridden freely by
keyboards; dispatched from `iton_bt_task()` in thread context, so heavy
work (EEPROM, flash, RGB reloads) is safe:

| Hook | Module notification | Reference implementation |
| ---- | ------------------- | ------------------------ |
| `iton_bt_connection_successful()` | `0x76` connected | restore saved RGB effect |
| `iton_bt_entered_pairing()` | `0x77` pairing | switch to pairing RGB effect |
| `iton_bt_disconnected()` | `0x78` disconnected | restore saved RGB effect |
| `iton_bt_enters_connection_state()` | `0x79` reconnecting | (unused) |
| `iton_bt_battery_voltage_low()` | `0x06` voltage low | set low-battery flag |
| `iton_bt_battery_exit_low_battery_mode()` | `0x0A` exit low-battery | clear low-battery flag |
| `iton_bt_battery_low_power_shutdown()` | `0x07` shutdown | set low-battery flag |
| `iton_bt_led_state_changed()` | `0xB1` lock state | (unused; octet in `iton_bt_led_state`) |

[CODE drivers/bluetooth/iton_bt.c, keyboards/royal_kludge/rk61_rgb/rk61_rgb.c]

## 3. Initialization

```mermaid
sequenceDiagram
    autonumber
    participant KT as keyboard_post_init (quantum/keyboard.c)
    participant CN as connection.c
    participant DR as iton_bt
    participant OS as ChibiOS (PAL, SPI)
    participant MD as ITON module

    Note over KT: connection_init() has already run (EECONFIG desired host)
    KT->>DR: bluetooth_init() calls iton_bt_init()
    DR->>OS: IRQ output low, INT input, PAL callback armed on both INT edges
    DR->>OS: spiStart(SPID0): slave, 8-bit frames, completion data_cb
    DR->>CN: connection_get_host() seeds working mode from resolved host
    Note over DR,CN: first resolution fires connection_active_host_changed() [6]
    Note over DR: bounded re-push armed, 6 attempts 500 ms apart (no protocol ACK)
    Note over KT,MD: first set-name push is sent from iton_bt_task(), not init
    loop every main-loop pass
        KT->>DR: bluetooth_task() calls iton_bt_task()
    end
```

Why the name push: the module keeps a vendor default Bluetooth name until
told otherwise (§5.1); the module also queries for the name (§5.2). The
protocol carries no ACK, so the push is backed by a bounded re-push: six
attempts 500 ms apart, drained by `iton_bt_task()` so `iton_bt_init()` stays
non-blocking. The name may not be visible to the host during pairing
(§12.4).

[CODE drivers/bluetooth/iton_bt.c, iton_bt_init(), iton_bt_task()]

## 4. Runtime behaviour

### 4.1 MCU → module: the async TX queue

When the active host is Bluetooth, `host_keyboard_send()` routes through
`bt_driver.send_keyboard` [CODE tmk_core/protocol/host.c]; under
`CONNECTION_HOST_USB` the same scan results go out through the ChibiOS USB
HID stack instead (§6).

**Nothing sends inline.** Every sender fills a queue slot and returns; the
SN32 is the SPI *slave*, so "send" really means "queue a frame and wait
for the module (the master) to clock it out". `iton_bt_tx_pump()`, called
from `iton_bt_task()` each main-loop pass, is the single place that touches
the bus. No sender ever waits on the module.

```mermaid
sequenceDiagram
    autonumber
    participant KT as keyboard_task
    participant HS as host.c (bt_driver)
    participant KB as iton_bt_send_keyboard()
    participant Q as TX queue (3 slots)
    participant PU as iton_bt_tx_pump()
    participant SL as SN32 SPIv2 (slave)
    participant MD as ITON module

    KT->>HS: host_keyboard_send(report)
    HS->>KB: driver send_keyboard
    KB->>Q: stash frame + cache value to advance on delivery
    KB-->>KT: return (no bus access, no wait)
    Note over PU: next main-loop pass
    PU->>PU: claim tx_active under chSysLock (before re-checking rx_active)
    PU->>SL: IRQ high, fill TX buffer, spiStartSendI
    PU-->>PU: record arm time + budget, return
    SL-->>MD: module clocks the frame out (SPI master)
    SL->>PU: data_cb (ISR): IRQ low, tx_done = true
    Note over PU: a later pass collects it
    alt delivery confirmed
        PU->>PU: advance delta caches from the armed-frame snapshot
    else budget expired, unconfirmed
        PU->>SL: abort (spiStopTransferI), FIFO reset [4.4]
        PU->>Q: keyboard slot stays pending, gap doubles (backoff)
    end
```

Frame selection: the module reads only the first five key slots of the HID
report, so a change in the sixth slot is sent as a single-key `0xA2` NKRO
delta whenever the head (mods + reserved + slots 0–4) is unchanged since
the last HID report; simultaneous edits fall back to the full HID report
[CODE drivers/bluetooth/iton_bt.c, iton_bt_send_keyboard()]. The caches
reset on (dis)connect — the module rebuilds its report state per connection.

The caches advance **only on confirmed delivery**, never at queue time:
the value each frame will advance is recorded in the slot when it is
queued (`iton_bt_kb_pending_cache`), because the payload cannot answer that
question later — a release frame's NKRO bitmap is zeroed, so the released
keycode is unrecoverable from the bytes that went out. A frame replaced by
a newer report before it went out therefore never advances a cache it did
not deliver.

Delivery applies its bookkeeping **only while the keyboard slot still holds
the frame that went out**. The armed frame is a snapshot, so
`iton_bt_kb_pending_seq` (bumped on every stash) versus
`iton_bt_tx_armed_kb_seq` (captured at arm) is what tells "still ours" from
"replaced or discarded while in flight"; comparing payload bytes cannot,
because two reports can carry an identical payload while only one has been
sent. Two things go wrong without that check:

- clearing the slot would drop a report queued while the armed frame was in
  flight — it had already overwritten the slot, and QMK's dedup would never
  re-send it, so for a release that means a key stuck on the module;
- advancing the caches would undo a (dis)connect reset, leaving the next
  report taking the delta path against a module that never saw the press.

Both are why every stash-discarding path ((dis)connect, leaving Bluetooth)
goes through `iton_bt_kb_discard()`, which bumps the sequence rather than
clearing the flag alone.

Three slots, because the three frame classes differ in what "dropped"
means. All are task-context only — the ISR never touches them, and every
producer runs in the main-loop thread — so no cross-context
synchronisation is needed:

| Slot | Contents | Drop policy |
|---|---|---|
| Control | profile switch / pairing / pairing-reset | newest replaces; a drop is not retried — the user re-presses |
| Keyboard | HID report or NKRO delta | newest replaces; a drop is retried on a backoff ladder |
| Report | media/system keys, query replies, set-name | FIFO ring of 8; overflow drops the **oldest** |

The pump drains them control-first, then keyboard, then report. Control is
user intent and should not wait behind a keystroke; the report ring is
FIFO because order matters among those frames (a press before its release,
a reply before the next query).

Report-ring overflow drops the oldest entry so the newest always gets
through. These frames arrive in press/release pairs, so losing a release
sticks the usage on the module — `host_consumer_send()` dedups on the
usage, and the next press of the same key is swallowed, so the release
never goes out. Dropping the oldest loses a superseded press instead,
which the following release still closes.

Keyboard reliability: QMK's report dedup never re-sends a report it
believes was delivered, so without a retry a lost release frame would stick
the key on the module forever. The re-arm ladder bounds the main-loop cost
two ways:

- **Short abort budget.** `ITON_BT_TX_DONE_TIMEOUT_MS` (20 ms) bounds how
  long an armed frame may go unconfirmed before the pump abandons it.
  Nothing *blocks* on it — the pump checks elapsed time once per pass — so
  it decides how long a stuck frame holds the bus slot, not how long the
  main loop stalls. It is short because every frame the pump sends is
  retryable: the driver re-arms the keyboard stash and the name pushes on
  its own ladders, and the module re-sends its own query frames (the spec
  does not state their cadence, so a dropped reply is retried on the
  module's next query).

  **Why 20 ms, and why it is not the same as the RX bounds.** The two
  handshake lines differ in who drives them and what a false timeout costs,
  so the budgets differ deliberately (§4.3):

  | | TX (`IRQ`) | RX / stuck-`INT` (`INT`) |
  |---|---|---|
  | Line belongs to | the MCU — we can force it low (`iton_bt_tx_abort()`) | the module — we never drive it |
  | False timeout costs | one frame, retried on the backoff ladder | one notification, no retry of its own |
  | Budget | 20 ms | 50 ms (§4.3) |

  A retryable frame on a line we control can afford a tight budget; a
  non-retryable notification on a line we do not control cannot. The 20 ms
  also sits at the floor of the re-arm ladder (`ITON_BT_KB_REARM_MS`), so a
  timed-out keystroke re-arms on the next ladder step with no dead time.
  The bound is reasoned, not measured: the spec never states how fast the
  module must clock frames out, and a healthy module waiting for its next
  BLE connection event can legitimately exceed it. Normal typing on
  rk61_rgb over Bluetooth felt as responsive as USB with no stuck keys,
  but that is one session under light load; the §13
  checklist asks for the keystroke-latency-under-load measurement that
  would turn this from reasoned to verified.
- **Exponential backoff.** The 20 ms floor (`ITON_BT_KB_REARM_MS`) spaces
  out attempts that fail fast; each timeout instead doubles the gap,
  20 → 40 → … → 320 ms (`ITON_BT_KB_REARM_BACKOFF_MAX_MS`). A success —
  or a stash-clearing (dis)connect / host change — resets the ladder.

Re-arm also runs only while Bluetooth is the resolved active host, and
leaving Bluetooth clears every slot (`connection_active_host_changed()`,
§6): the stash is module-facing state, and chasing a module nobody listens
to while the board runs over USB would tax the main loop for no benefit.
Confirmation covers clock-out, not LLD-level corruption (§4.4). A
stuck-high `IRQ` is force-recovered by the next pump pass (§4.3); a
stuck-high `INT` cannot be cleared from our side — the pin belongs to the
module — but the pump no longer waits on it indefinitely: `ITON_BT_INT_TIMEOUT_MS`
bounds how long it may stay high before the pump sends anyway, trading one
lost notification for a keyboard that keeps working (§4.3).

The one bounded wait left in the driver is `iton_bt_wait_irq_low()`:
before arming, the pump checks that `IRQ` has returned to idle-low
([SPEC §2.1]). It tests the pin before the first sleep, so an idle bus
costs nothing, and gives up after `ITON_BT_IRQ_TIMEOUT_MS` (10 ms) rather
than stalling the loop on a module that stopped responding. It is polled
rather than edge-driven deliberately: "the line has been quiet" cannot be
expressed by an edge callback, which a rising `INT` with no following
falling edge would block on until some unrelated event woke it.

### 4.2 Module notifications: module → hook

```mermaid
sequenceDiagram
    autonumber
    participant MD as ITON module
    participant PA as PAL ISR (INT edges)
    participant SL as SN32 SPIv2 (slave)
    participant EQ as event queue (SPSC, 16)
    participant TK as iton_bt_task()
    participant HK as keyboard hooks (weak)

    MD->>PA: INT rising edge
    alt TX in flight
        PA->>PA: rx_deferred = true (armed from data_cb)
    else bus free
        PA->>SL: spiStartReceiveI (36 octets)
    end
    MD->>SL: clocks a notification frame out
    MD->>PA: INT falling edge
    PA->>SL: spiStopTransferI, rx_len derived from not_transferred
    PA->>PA: parse 0xB1 / 0xB6, length-checked
    PA->>EQ: push event, connected flag written directly in ISR
    TK->>EQ: drain queue
    TK->>HK: call hooks in thread context
```

A full queue drops the event (the connect flag and LED octet are written
directly, so they never miss). The task loop also answers the module's
queries (§5.2), re-arms stashed keyboard frames (§4.1), and drains the
set-name re-push budget (§3).

**How the received length is derived.** `INT` falling ends the frame, and
the module may drop `INT` after any number of octets — a full frame, or a
glitch mid-frame. `iton_bt_rx_cb()` calls `spiStopTransferI()` and takes
`rx_len = ITON_BT_BUFFER_LEN - not_transferred` from the count the LLD
reports. Two LLD behaviours make that arithmetic exact rather than
approximate, and both are worth knowing before changing it:

- `spi_lld_stop_transfer()` reports `count - idx`, and the LLD ISR only
  advances `idx` for octets it actually stored (`idx < count` guards the
  write), so a partial frame yields its true length.
- `spiStopTransferI()` skips the LLD entirely unless the driver is
  `SPI_ACTIVE` or `SPI_COMPLETE`, leaving `not_transferred` at its
  initialised 0 and `rx_len` at the full 36. That is only reachable when
  the transfer *completed* — `__spi_isr_complete_code()` sets `SPI_READY`
  exclusively at `++idx >= count` — so a full frame reports 36, which is
  correct. A driver in `SPI_STOP` would also skip the LLD, but nothing in
  this driver calls `spiStop()`, so that state is unreachable.

The `rx_len < 2` guard then rejects frames too short to carry a head byte
plus one argument, rather than parsing stale buffer contents.

### 4.3 Bus arbitration

The SN32 SPIv2 LLD offers no bus arbitration: `spi_lld_exchange()`
overwrites the transfer parameters unconditionally, and the HAL's
`SPI_READY` precondition is a debug assert compiled out of QMK builds.
Starting a second transfer while one is in flight silently clobbers the
first — so the driver serializes the bus itself: never overlap, defer
instead [CODE drivers/bluetooth/iton_bt.c].

Both halves of that premise are worth checking rather than assuming, so
here they are at source:

- `spi_lld_exchange()` (`hal_spi_v2_lld.c`) has no "already busy"
  branch at all — it unconditionally rewrites `txbuf`, `rxbuf`, `count`,
  `idx` and `txidx`, then preloads the TX FIFO. A second arm mid-transfer
  repoints the live transfer at the new buffers.
- `spiStartExchangeI()` guards that with
  `osalDbgAssert(spip->state == SPI_READY, "not ready")`
  (`hal_spi_v2.inc`). `osalDbgAssert` compiles to nothing when
  `CH_DBG_ENABLE_ASSERTS` is `FALSE`, which is the QMK setting, so in a
  production build there is no runtime check between a driver in
  `SPI_ACTIVE` and a second `spiStartExchangeI()`.

The driver's own `tx_active` / `rx_active` flags are therefore the only
serialization on this bus, and every claim below about "the ISR defers"
rests on them being read and written under the interrupt-disabling lock.

```mermaid
stateDiagram-v2
    [*] --> Free
    Free --> RxAry: INT rising, bus free
    Free --> TxBusy: send claims tx_active, IRQ high, arms SPI
    RxAry --> Free: INT falling, parse and queue the frame
    RxAry --> RxAry: INT rising again mid-frame, glitch ignored
    TxBusy --> Free: data_cb lowers IRQ, stores tx_done for the pump
    TxBusy --> RxAry: INT rising mid-TX, rx_deferred armed from data_cb
    Free --> RxAry: pump finds rx_deferred pending, bus free, INT high
    RxAry --> Free: RX budget blown, pump stops the transfer

    note right of RxAry
        rx_active is only cleared by the falling
        edge, so a module that stops clocking
        mid-frame would hold the bus forever. The
        pump bounds the wait and releases it.
        INT is the module's line, so a separate
        bound covers the line itself.
    end note

    note right of TxBusy
        tx_active is claimed under chSysLock
        before re-checking rx_active: an INT
        edge landing between the unlocked
        fast-path check and the claim is
        caught by the re-check, and the ISR
        defers to the TX completion callback
        instead of clobbering either frame.
    end note
```

- The INT ISR never touches the bus while `tx_active` is set: a rising
  edge only sets `rx_deferred`, and the TX completion callback arms RX
  once the bus is free, `IRQ` has gone low and `INT` is still high — a
  falling edge during the TX already consumed the request (legal:
  ChibiOS sets the driver READY before invoking `data_cb`, so chaining a
  transfer from the callback is the documented pattern).
- **A deferred request must not outlive its sender.** The completion
  callback only runs when a TX *completes*; a frame abandoned on its
  budget (`iton_bt_tx_abort()`) or one whose arm failed never reaches it,
  and the pump's own `bus_claim()` can lose the race with an edge for the
  same reason. So the pump services a pending `rx_deferred` itself when it
  finds the bus free, `INT` still high and no transfer in flight —
  re-checking all three under the lock before consuming the flag, since
  `chSysLock()` is a global PRIMASK disable and an edge cannot land
  mid-section. Arming RX as slave while `INT` is high is legal: the module
  is the master and supplies the clock. Symmetrically, the pump clears
  `rx_deferred` when `INT` is low, mirroring the falling-edge path in
  `iton_bt_rx_cb()` — a flag set by a TX that outlived the request must
  not make a later pass arm a receive against an idle bus. Both directions
  go through `iton_bt_rx_arm_locked()`, the single place that starts a receive
  transfer, so the ISR and the pump cannot drift apart.
- Before arming, the pump waits for `IRQ` low: the spec requires the line
  to be idle-low before the next frame ([SPEC §2.1]). If `IRQ` is still
  high when the bounded wait expires the pump returns without arming and
  retries on a later pass, rather than colliding with a module that is
  still mid-transaction.
- Delivery confirmation is a single ISR store, not a semaphore:
  `data_cb()` sets `tx_done` and `iton_bt_tx_pump()` reads it on a later
  pass. Nothing waits on it — the pump checks elapsed time once per
  main-loop pass and abandons the frame past `ITON_BT_TX_DONE_TIMEOUT_MS`
  (§4.1).
- The abort path re-reads `tx_done` **inside the lock it already holds**
  (`iton_bt_tx_abort()` returns whether the frame turned out to have been
  delivered). A completion can land between the pump's unlocked
  confirmation check and its deadline check; without the re-read the pump
  would abort a frame that was delivered in that window and apply backoff
  to a success. (On this ARMv6-M target `chSysLock()` is a global PRIMASK
  disable — Cortex-M0 has no BASEPRI — so the lock genuinely excludes the
  ISR while it is held; the re-read still matters because the gap between
  the pump's two checks is *not* inside the lock.) A timed-out transfer is
  aborted with `spiStopTransferI()` (FIFO reset, §4.4) before the frame is
  dropped, and the next arm resets `tx_done` under `chSysLock`.
- The pump claims the bus **before** consuming anything from a slot, so a
  claim that loses the race with an `INT` edge leaves the frame queued for
  the next pass — there is no consume-then-undo path, and therefore no
  window in which a frame can be lost between "consumed" and "armed".
  Only one transition happens per pass, so the armed-frame record and the
  bus claim are never inconsistent for longer than one pass.
- **A received frame is bounded too.** `ITON_BT_RX_TIMEOUT_MS` (50 ms)
  bounds how long `INT` may stay high for one frame. This is not a
  performance knob — without it the driver has a state it cannot leave.
  `rx_active` is cleared in exactly one place, the falling-edge branch of
  `iton_bt_rx_cb()`, so a module that raises `INT` and then stops clocking
  leaves the bus claimed forever. Because `iton_bt_bus_claim()` refuses the
  bus while `rx_active` is set, that wedges **TX along with RX**, and no
  event remains that could clear it: the only exit would be a power cycle.
  The module's own `0x78` "disconnected and enters sleep" transition is one
  way to get there.

  The pump services it before the bus-free gate, deliberately: a wedged
  `rx_active` is precisely what makes that gate fail, so testing "is the
  bus free" first would be testing the flag being cleared. Recovery stops
  the transfer, clears both `rx_active` and `rx_deferred` (the request died
  with the frame), and drops the frame rather than parsing it — a partial
  frame is exactly what the guard exists for, and `iton_bt_rx_cb()` already
  rejects frames too short to carry a head byte plus one argument.

  **Why 50 ms.** The nominal wire time is not the constraint. The longest
  frame the module can send is the 36-octet buffer plus the one idle octet
  [SPEC §2.1], i.e. 37 × 8 / 200 000 Hz ≈ **1.48 ms**. What actually bounds
  the wait is how long the module's firmware may legitimately stall
  mid-frame, and the BLE link offers no help: a peripheral's supervision
  timeout is *seconds* (2.56 s in NimBLE's default, 4 s in Zephyr's), so
  its application task can block far longer than one SPI frame without the
  link noticing. The bound must therefore be generous, and generous is
  cheap here because the costs are asymmetric — a false positive drops one
  notification, which the module's own query cadence and repeating status
  frames recover, while a false negative leaves the keyboard wedged for the
  duration and no bound at all leaves it wedged until power cycle.

  50 ms is ~34× the nominal frame, the same order as the SMBus clock-low
  timeout (`TTIMEOUT`, 25–35 ms) that bounds "a defective device holding a
  line low indefinitely", ~2× the TX abort budget above, and far below any
  plausible supervision timeout so it never fights the BLE link.

  **This bound alone does not un-wedge the driver, and saying it did would
  be wrong.** It releases the bus, but `INT` is the module's line: with the
  module dead mid-frame nothing drops it, and the "`INT` high means the
  module is clocking" rule below would then refuse every TX forever. The
  wedge moves rather than disappearing. `ITON_BT_INT_TIMEOUT_MS` is the
  bound that actually closes it.
- **A stuck `INT` is bounded too.** `ITON_BT_INT_TIMEOUT_MS` (50 ms) bounds
  how long `INT` may stay high *while the bus is idle and nothing of ours is
  armed* before the pump sends anyway. A driver being dead because of the
  driver is not acceptable, so the line is bounded rather than waited on —
  and unlike the RX case it cannot be cleared from our side at all, because
  we do not drive that pin.

  What sending anyway costs: the SPI engine carries one armed transaction at
  a time and its direction is fixed by which buffer it was armed with, so
  arming a TX while `INT` is high does not corrupt the bus — it means the
  module's frame is not captured, because we are not listening. One lost
  notification, recovered by the module's query cadence, versus a keyboard
  that never recovers.

  The clock is cleared whenever the line is found low, so it measures one
  continuous high period and never a stretch spanning two frames. It is
  paired with an explicit "measuring" flag rather than a sentinel
  timestamp, because `timer_read32()` is a free-running millisecond counter
  and 0 is a legitimate reading — at boot, for one.
- The bounded `IRQ` wait is consolidated in `iton_bt_wait_irq_low()`:
  the pin is tested before the first sleep (so an idle bus costs nothing)
  and a high line sleeps in 1 ms slices with a wrap-safe
  `timer_elapsed32()` deadline check each iteration, so a stalled module
  costs idle time rather than CPU — `wait_ms()` is `chThdSleepMilliseconds()`
  on this platform, so a stalled module blocks the thread and lets the
  scheduler run, rather than spinning. It stays polled rather than
  edge-driven deliberately: the condition the pump needs is "the line has
  been quiet", which edge events cannot express — a
  rising `INT` with no following falling edge (glitch, or the module
  dying mid-frame) would leave an edge-driven wait blocked until some
  unrelated event woke it.

### 4.4 SN32 SPI TX FIFO flush (MCU-specific)

Back-to-back SPI transfers on the SN32 SPIv2 slave port corrupt each other
unless the LLD resets its FIFOs when a transfer is armed: the previous
transfer's reply-tail refill leaves a `0x00` in the TX FIFO, and a frame
armed without draining it is clocked out shifted by one octet
(`[0x00, 0xA1, ...]`) — the ITON module silently drops a shifted frame.
The shift is invisible to delivery confirmation (§4.1): the module still
clocks the bytes out, so the pump records a confirmed delivery and the
stash/re-arm never engages.

`iton_bt` therefore requires the FIFO-resetting SN32 SPIv2 slave LLD from
`SonixQMK/ChibiOS-Contrib` (`sn32_develop`, the branch recorded by this
tree's submodule pin): `spi_lld_exchange()` resets both FIFOs at arm time
and disables `DFDLY` for slave transfers (with it enabled the slave
prefetches stale TX data). The fix lives in the shared LLD because every
back-to-back transfer on the port is affected, not only ITON frames.

The three pieces, at source:

- The stray octet is created by the reply-tail refill. On completion the
  ISR pushes a `0x00` into the TX FIFO so the engine does not underflow
  while the peer keeps clocking (`hal_spi_v2_lld.c`, the
  `if (spip->config->slave) spip->spi->DATA = 0x00;` branch). That byte
  is still in the FIFO when the next frame is armed.
- `spi_lld_fifo_reset()` drains it. `SPI_FIFO_FRESET` sets the
  `CTRL0.FRESET` field to `0b11`, and the helper spins on a bounded loop
  until the bit self-clears — bounded so it stays safe in ISR context,
  which matters because the reset runs on the arm path the INT callback
  also uses.
- `spi_lld_configure()` clears `DFDLY` for slaves
  (`!spip->config->slave && ...`). In slave mode SCK comes from the peer,
  so the `clkdiv`-derived clock that gates `DFDLY` is meaningless and the
  feature only lets the port prefetch stale TX data.

Note the reset is a spin, not a blocking wait — it is the one bounded
busy-wait in this path, and it is bounded by `SPI_FIFO_RESET_TIMEOUT`
rather than by the hardware, because FRESET is documented as
self-clearing and the loop exists only to avoid racing the clear.

## 5. Protocol reference

Frames are `[cmd][payload...]`; one frame fits `ITON_BT_BUFFER_LEN`
(36 octets, §10.2). The command heads in the tables below are the V1.8
default scheme; the V1.9 edition renumbers every head one-to-one (§5.3).

### 5.1 MCU → module (`enum iton_bt_cmd`) `[CODE drivers/bluetooth/iton_bt.h]`

| Byte | Frame | Meaning |
| ---- | ----- | ------- |
| `0xA1` | modifier + reserved + 6×usage | Standard HID keyboard report (Usage Page 0x06) `[SPEC §2.1]` |
| `0xA2` | bitmap | NKRO report, one bit per key (128-key bitmap), Usage Page 0x06 `[SPEC §2.1]` — the 17-octet frame must fit `ITON_BT_BUFFER_LEN` (§10.2) |
| `0xA3` | 2×usage, high byte first | Consumer report (Usage Page 0x0C); spec example: Mute = `0xA3 0x00 0xE2` `[SPEC §2.1]` |
| `0xA4` | usage | System control: `0xA8` power down, `0xA9` sleep, `0xAA` wake up. The driver maps the QMK Usage Page 0x01 codes (`0x81/0x82/0x83`) to these module codes; unknown usages are dropped `[SPEC §2.1]` `[CODE drivers/bluetooth/iton_bt.c, iton_bt_send_system()]` |
| `0xA6` | sub + param | Control commands, table below `[SPEC §2.1]` |
| `0xA7` | checksum(2, hi) + len(1) + name | Set Bluetooth device name; checksum = sum of name bytes; no NUL; name < 32 bytes `[SPEC §2.1]`. The driver reuses this frame to answer the module's name query (see §5.2) with `ITON_BT_DEVICE_NAME` |
| `0xA8` | `0x5A` + mode(1) | Working-mode query response: mode 0 = USB, 1 = Bluetooth `[SPEC §2.3]` (sent by the driver in answer to `0xB6 0x5A 0xA0`; the head is shared with the low-battery threshold frames `0xA8 0x51`–`0x53`, which the driver does not send) |

Control commands (`0xA6`, `enum iton_bt_control_cmd` /
`enum iton_bt_control_param`):

| Sub | Param | Meaning |
| --- | ----- | ------- |
| `0x58` | `0x01` | MCU has detected USB `[SPEC §2.1]` — declared in the enums, never sent (see below) |
| `0x51` | `0x62` | Enter Bluetooth mode `[SPEC §2.1]` — declared in the enums, never sent (see below) |
| `0x51` | `0x70` | Reset module pairing information `[SPEC §2.1]` |
| `0x51` | `0x89` | Enter pairing `[SPEC §2.1]` |
| `0x51` | `0x81`–`0x86` | Switch to Bluetooth host 1–6 (V1.6 raised the limit from 5 to 6) `[SPEC §2.1]` |

The spec also defines frames the driver does not send: the Fn-key report
(`0xA5`), host-OS selection (`0xA6 0x51 0x74` MAC / `0x75` Windows, added
in V1.8), and low-battery voltage-threshold configuration
(`0xA8 0x51`–`0x53`, added in V1.7) `[SPEC §2.1]`. Two control commands
are declared in `enum iton_bt_control_cmd` / `enum iton_bt_control_param`
but likewise never sent: "USB MCU detects USB" (`0xA6 0x58 0x01`) and
"USB MCU enters Bluetooth mode" (`0xA6 0x51 0x62`) — the driver conveys
the working mode only passively, by answering the module's `0xA0` query
(§5.2, §6), instead of announcing USB plug/unplug events proactively.
These are not version-specific; a board that needs them needs a new
sender in `iton_bt.c` that queues the frame through the report slot
(`iton_bt_queue_report()`, §4.1) — it is file-static, so the queue is not
reachable from a keyboard.

### 5.2 Module → MCU (`0xB1` LED state, `0xB6` notifications)

| Frame | Meaning |
| ----- | ------- |
| `0xB1 led` | Num/Caps/Scroll lock state from the module `[SPEC §2.2]` |
| `0xB6 0x5A 0x06` | Battery voltage low `[SPEC §2.2]` |
| `0xB6 0x5A 0x0A` | Exit low-battery mode `[SPEC §2.2]` |
| `0xB6 0x5A 0x07` | Low-power shutdown `[SPEC §2.2]` |
| `0xB6 0x51 0x76` | Bluetooth connected `[SPEC §2.2]` |
| `0xB6 0x51 0x77` | Bluetooth entered pairing `[SPEC §2.2]` |
| `0xB6 0x51 0x78` | Disconnected `[SPEC §2.2]` — see caveat below |
| `0xB6 0x51 0x79` | Reconnecting `[SPEC §2.2]` |
| `0xB6 0x5A 0xA0` | Query MCU working mode; the MCU answers `0xA8 0x5A <mode>` (0=USB, 1=BT) `[SPEC §2.3]` — answered by the driver with the mode last recorded via `iton_bt_set_working_mode()`, which the driver keeps in sync with the active host by implementing `connection_active_host_changed()` (§6) |
| `0xB6 0x5A 0xA1` | Query Bluetooth device name `[SPEC §2.3]` — answered by the driver with the set-name frame (§5.1) carrying `ITON_BT_DEVICE_NAME` |

**Disconnect caveat** `[SPEC §2.2]`: `0x78` is also sent when the module
switches hosts — it disconnects the current host *before* connecting the
next one. Firmware must consider its own state before treating every
`0x78` as "going to sleep"; any future sleep support must honor this.

### 5.3 Command-prefix versions (V1.8 vs V1.9)

The V1.8 (Chinese) and V1.9 (English) editions share the same change
history through V1.8 (2019-09-17, host-OS commands). V1.9 adds exactly
one change: **every command byte starting with `0xA`/`0xB` is renumbered
to start with `0x5`/`0x6`** — a pure byte-scheme change with no new
commands, payloads, or features. The mapping is one-to-one:

| Purpose | V1.8 | V1.9 |
| ------- | --------------- | ---- |
| Standard HID report | `0xA1` | `0x51` |
| NKRO report | `0xA2` | `0x52` |
| Consumer report | `0xA3` | `0x53` |
| System control | `0xA4` | `0x54` |
| Fn report | `0xA5` | `0x55` |
| Control commands | `0xA6` | `0x56` |
| Set device name | `0xA7` | `0x57` |
| Low-battery thresholds / mode reply | `0xA8` | `0x58` |
| LED state | `0xB1` | `0x61` |
| Notifications / queries | `0xB6` | `0x66` |

All payload bytes (including the `0x5A`/`0x51` sub-bytes) are unchanged
between the schemes.

The driver defaults to the V1.8 scheme (`0xA1`…`0xB6`): the V1.9
numbering belongs to modules running the English-edition firmware, no
known hardware speaks it today, and a board only opts in once its module
is confirmed to. The protocol defines no version-query command, so
firmware cannot ask the module which scheme it speaks. Options, in order
of preference:

1. **Identify the module on the bench** (silkscreen/part number, or a
   logic capture of its first frames) and pin the scheme at port time —
   see §13.
2. **Compile-time switch** (implemented): `ITON_BT_CMD_SCHEME` selects
   the numbering by edition, defaulting to `ITON_BT_SCHEME_V18`. A board
   whose module speaks the V1.9 numbering sets `ITON_BT_SCHEME_V19` —
   same `#ifndef` override shape as `ITON_BT_DEVICE_NAME`, so `config.h`
   or `OPT_DEFS += -DITON_BT_CMD_SCHEME=ITON_BT_SCHEME_V19` in `rules.mk`
   both work. The selector scales: a future edition that renumbers heads
   only adds one `ITON_BT_SCHEME_*` constant and one head table in
   `iton_bt.h`; the enum and the driver never change, and an unknown
   selector fails loudly at compile time. It renumbers `enum iton_bt_cmd`
   and the working-mode reply head; payload bytes are scheme-invariant,
   so nothing else moves. Note the V1.9 reply head `0x58` is numerically
   equal to the `control_usb` sub-byte — different frame positions, so no
   ambiguity, but worth knowing when reading logic captures.
3. **Passive runtime detection**: the module is the SPI master and sends
   the first frames (notifications, queries). Its outbound first byte is
   `0xB1`/`0xB6` under the V1.8 scheme and `0x61`/`0x66` under V1.9 —
   the two ranges never overlap, so the scheme could be latched from the
   first received frame and outbound commands remapped accordingly. Not
   implemented: `iton_bt_init()` arms the boot-time device-name pushes
   before any frame has been received, so detection would add a window
   where the scheme is unknown, and no supported board currently needs
   it.

Because V1.9 introduces no features beyond the renumbering, there is
nothing to gate "version-specifically" — only the command-byte scheme
would ever need selecting.

## 6. Host selection and working mode

`quantum/connection/` keeps a *desired* host (EECONFIG;
`CONNECTION_HOST_AUTO` by default) and resolves an *active* host: USB wins
when cabled, otherwise Bluetooth when `bluetooth_is_connected()`, otherwise
none [CODE quantum/connection/connection.c].

```mermaid
flowchart LR
    UD[usb_connected_state] --> DET{desired host}
    BC[bluetooth_is_connected] --> DET
    DET -->|AUTO| RES["USB when cabled, else BT, else none"]
    DET -->|fixed| CFG[configured host]
    RES --> ACT[active host]
    CFG --> ACT
    ACT -->|USB| U[usb host_driver]
    ACT -->|BLUETOOTH| B["bt_driver: iton_bt"]
```

`host_task()` swaps the active `host_driver_t` whenever the resolved host
changes [CODE tmk_core/protocol/host.c]; `connection_get_host()` fires the
weak `connection_active_host_changed()` hook on every *resolved* change —
including USB plug/unplug under `AUTO`, which the configured-host hooks
never see [CODE quantum/connection/connection.h].

`iton_bt` implements the `connection_active_host_changed()` hook: USB →
`working_mode_usb`, everything else → `working_mode_bt`; leaving Bluetooth
also clears the driver's pending control-frame slot and keyboard stash
(§4.1) — module-facing state that the bus will not carry in USB mode. The
module queries the MCU's working mode (`0xB6 0x5A 0xA0`, §5.2) — the spec
says it sends the query but not how often, so the cadence is an open bench
item (§13); the driver answers `0xA8 0x5A <mode>` from that variable, so
the answer always tracks the host QMK actually routes reports to, with no
per-keyboard code. Keyboards that define the hook themselves must still
call `iton_bt_set_working_mode()`. The mode defaults to Bluetooth
(dual-mode keyboards of this class are battery-powered), and
`iton_bt_init()` seeds it from the resolved host (§3).

## 7. Pairing

All pairing state lives in the module; the firmware only triggers it.

```mermaid
sequenceDiagram
    autonumber
    participant US as user
    participant KM as keymap Fn layer
    participant DR as iton_bt
    participant MD as ITON module
    participant HS as host BLE stack

    US->>KM: Fn + profile key (board-defined keymap)
    KM->>DR: iton_bt_switch_profile(n), validates 0-5, queues the frame
    Note over DR: sent from iton_bt_task(), key context never blocks [4.1]
    DR->>MD: 0xA6 0x51 0x81+n (switch to host n+1)
    US->>KM: Fn + P
    KM->>DR: iton_bt_enter_pairing (ignored unless a profile was selected), queued
    DR->>MD: 0xA6 0x51 0x89 (enter pairing), control slot drains first
    MD-->>DR: 0xB6 0x51 0x77 (entered pairing)
    Note over MD: may advertise the factory name [12.4]
    DR->>MD: set-name 0xA7 re-push, report slot, after advertising starts
    DR->>KM: iton_bt_entered_pairing hook, pairing RGB effect
    HS->>MD: BLE bond
    MD-->>DR: 0xB6 0x51 0x76 (connected)
    DR->>KM: iton_bt_connection_successful hook, restore RGB effect
    Note over DR: (dis)connect resets delta caches and the pending frame
```

`Fn` + right `Shift` then `P` sends `0xA6 0x51 0x70` (reset pairing
information) in the reference integrations' default keymaps; each board's
readme carries the user-facing procedure. The keyboard only remembers the
selected profile to gate the pairing key (`curr_bt_profile`); it is not
persisted (§12.1). The spec's disconnect caveat (§5.2) applies to profile
switching: the module sends `0x78` when it disconnects the current host
before connecting the next. The advertised name during pairing may be the
module's factory name (§12.4).

## 8. Lighting and indicators

The ITON module drives no keyboard LEDs — lighting is entirely MCU-side.
What the driver contributes is event timing through the §2 hooks; what a
keyboard does with them is a board decision. A board integrating the
driver is expected to provide:

- **Pairing feedback** — `iton_bt_entered_pairing()` should put the board
  into a persistent "waiting to bond" state, and
  `iton_bt_connection_successful()` / `iton_bt_disconnected()` should
  restore normal operation.
- **Battery feedback** — the battery hooks maintain a keyboard-side
  low-battery flag; the indicator policy is the board's.
- **Lock state** — generic and already wired: the module tracks
  Num/Caps/Scroll lock and reports it (`0xB1`, §5.2);
  `bluetooth_keyboard_leds()` exposes that octet, so the firmware's LED
  state matches what the OS sees on the BLE side. It returns `0` unless
  the module reports itself connected: the module only pushes lock-state
  frames while connected, so the octet is whatever the previous link left
  behind once the connection drops, and the disconnect notification
  (`0x78`) carries no replacement state (`[SPEC §2.2]`). `host_update_active_driver()`
  clears the MCU-side lock state on a host switch, so gating on the flag
  keeps both sides consistent rather than leaving the board lit from a
  stale report.

Reference implementation (rk61_rgb / rk68_rgb):

- **Pairing effect** — `iton_bt_entered_pairing()` switches to
  `RGB_MATRIX_CUSTOM_bt_pairing_effect`: all LEDs ramp up while the LED of
  the currently selected profile key stays lit (`BT_PROFILE_KEY_BASE +
  profile`, overridable in `config.h`)
  [CODE keyboards/royal_kludge/rk61_rgb/rgb_matrix_kb.inc].
- **Effect restore** — the connect/disconnect hooks call
  `rgb_matrix_reload_from_eeprom()`, undoing the pairing effect.
- **Battery indicator** — the battery hooks maintain a `bt_battery_low`
  flag; the keymap blinks the Caps Lock LED red on a ~2 s cycle while it
  is set, taking precedence over the host-state colors
  [CODE keyboards/royal_kludge/rk61_rgb/keymaps/default/keymap.c].

## 9. Low power

The firmware has no autonomous low-power policy: the main loop runs
continuously and BLE link-layer sleep is the module's job. What exists:

- **Bounded blocking.** The driver is fully async: no sender waits on the
  module, and the only sleep left is the pre-arm `IRQ`-low wait
  (`ITON_BT_IRQ_TIMEOUT_MS`, 10 ms; §10.2), which tests the pin before
  sleeping and then sleeps in 1 ms slices between deadline checks. An
  armed frame that the module never clocks out is abandoned after
  `ITON_BT_TX_DONE_TIMEOUT_MS` (20 ms) and retried on the backoff ladder
  (§4.1) — so an absent or stuck module degrades to dropped frames and
  idle time, never a hang: a wired-only board with no module fitted is
  fine (§10.1).
- **Module-initiated notifications.** Battery voltage low (`0x06`),
  low-power shutdown (`0x07`), and exit low-battery mode (`0x0A`) surface
  through the §2 hooks; the reference integrations turn them into an
  indicator (§8).
- **Host-initiated system control.** When the OS sends a system-control
  usage (sleep, power down, wake), `host_system_send()` routes it to
  `bluetooth_send_system()` → `iton_bt_send_system()`, which maps the
  Usage Page 0x01 codes to the module codes `0xA9` / `0xA8` / `0xAA`
  [CODE drivers/bluetooth/iton_bt.c]. Only usages the host actually sends
  produce a frame.
- **No keyboard-initiated sleep.** The driver never sends a sleep command
  on its own, and a physical power switch cuts MCU power with no software
  event — host-side visibility of power-off is hardware-dependent
  (§12.3).

## 10. Build integration

### 10.1 Opt-in

- A keyboard opts in via `keyboard.json`:
  `"features": { "bluetooth": true }` plus
  `"bluetooth": { "driver": "iton_bt" }`.
  `[CODE keyboards/royal_kludge/rk61_rgb/keyboard.json]`
- `builddefs/common_features.mk` maps `BLUETOOTH_DRIVER` to
  `-DBLUETOOTH_ENABLE` plus `-DBLUETOOTH_<DRIVER>` (uppercased) — for this
  driver, `-DBLUETOOTH_ITON_BT` — and validates the driver name against
  `VALID_BLUETOOTH_DRIVER_TYPES`. `[CODE builddefs/common_features.mk]`
- The reference integrations ship Bluetooth **on** by default: the
  driver's bounded IRQ waits make a module-less board safe (frames are
  dropped; the board never hangs), so wired-only users set
  `"bluetooth": false` instead of needing a separate build flag.
- The keyboard must provide `halconf.h` / `mcuconf.h` gated on
  `BLUETOOTH_ITON_BT`: PAL line callbacks, `HAL_USE_SPI`, SPI slave without
  mutual exclusion, and IRQ priorities of 0 for GPIOA and SPI0 (nonzero
  priorities cause erratic behavior).
  `[CODE keyboards/royal_kludge/rk61_rgb/halconf.h, mcuconf.h]`

### 10.2 Compile-time overrides

| Macro | Default | Purpose |
| ----- | ------- | ------- |
| `ITON_BT_SPI_PORT` | `SPID0` | SPI peripheral |
| `ITON_BT_IRQ_LINE` | `A0` | MCU→module hand-shake |
| `ITON_BT_INT_LINE` | `A1` | Module→MCU hand-shake |
| `ITON_BT_BUFFER_LEN` | `36` | RX/TX buffer size; also clamps TX length (must fit the 17-byte NKRO frame and the name-query reply) |
| `ITON_BT_IRQ_TIMEOUT_MS` | `10` | `IRQ`-low wait before arming a frame (ms); the legitimate line-high window is one 36-octet frame at the 200 kHz module clock plus the idle byte, ~1.5 ms, so 10 ms keeps a ≥5× margin. The pin is tested before the first sleep, so an idle bus costs nothing (§4.3) |
| `ITON_BT_TX_DONE_TIMEOUT_MS` | `20` | Abort budget (ms) for an armed frame the module has not clocked out. The module is the SPI master and must clock the frame out, which can legitimately wait for its next BLE connection event; past the budget the pump aborts the transfer and applies the owning slot's retry policy (§4.1). Nothing blocks on it — the pump checks elapsed time once per main-loop pass |
| `ITON_BT_RX_TIMEOUT_MS` | `50` | Bound (ms) on how long `INT` may stay high for one received frame before the pump declares the frame dead and releases the bus. Prevents a permanent wedge: `rx_active` is only cleared by the falling edge, so a module that stops clocking mid-frame would otherwise hold the bus — and `bus_claim()` refuses the bus while it is set, wedging TX too (§4.3). Sized from peer-stall tolerance, not wire time (~1.48 ms nominal); ~34× nominal, same order as SMBus `TTIMEOUT`, far below a BLE supervision timeout |
| `ITON_BT_INT_TIMEOUT_MS` | `50` | Bound (ms) on how long `INT` may stay high while the bus is idle and nothing of ours is armed, before the pump sends anyway. The RX bound releases the bus but cannot drop `INT` — the module's line — so without this a dead module mid-frame would block every TX forever (§4.3). Same reasoning and sizing as the RX bound; kept separate because it guards a line we did not arm |
| `ITON_BT_DEVICE_NAME` | `"SonixQMK Keyboard"` | Device name pushed from the task after init and sent in the name-query reply (§3, §5.2) |
| `ITON_BT_CMD_SCHEME` | `ITON_BT_SCHEME_V18` | Frame-head numbering by module firmware edition — V1.8 (`0xA1`…`0xB6`) or V1.9 (`0x51`…`0x66`); payload bytes are scheme-invariant (§5.3) |
| `ITON_BT_REPORT_QUEUE_LEN` | `8` | Depth of the ring queueing media/system/name/mode frames for the pump; each slot costs 37 bytes of static RAM (`ITON_BT_BUFFER_LEN + 1`). Keyboard reports use a separate single-slot path, so key input is unaffected - when full the oldest queued frame is dropped (§4.1) |

`[CODE drivers/bluetooth/iton_bt.c, iton_bt.h]`

### 10.3 Dispatch

`bluetooth_drivers.c` dispatches under `BLUETOOTH_ITON_BT`:
`bluetooth_init()` → `iton_bt_init()`, `bluetooth_task()` →
`iton_bt_task()` (deferred notification dispatch),
`bluetooth_is_connected()` → `iton_bt_is_connected`, LED state, and
system/consumer/keyboard send. `[CODE drivers/bluetooth/bluetooth_drivers.c]`

Host selection is shared QMK infrastructure (§6).

## 11. Porting to another keyboard (checklist)

1. Dual-mode PCB actually fitted with an ITON module — the firmware cannot
   detect module presence.
2. `keyboard.json`: enable `features.bluetooth`, set
   `"bluetooth": { "driver": "iton_bt" }`.
3. Copy and adapt `halconf.h` / `mcuconf.h` from rk61_rgb (PAL callbacks,
   SPI0 slave, IRQ priority 0).
4. Verify IRQ/INT/SPI pins against the schematic; override via
   `ITON_BT_IRQ_LINE` / `ITON_BT_INT_LINE` / `ITON_BT_SPI_PORT` (§10.2) if
   they are not PA0/PA1/SPID0. Check matrix-pin collisions.
5. Override `ITON_BT_DEVICE_NAME` in `config.h` with a product-specific
   name — the driver pushes it from the task after init and sends it in
   the name-query reply (§3, §5.2).
6. Confirm the command-head scheme fits the fitted module (§5.3): the
   default `ITON_BT_SCHEME_V18` covers all known hardware; override
   `ITON_BT_CMD_SCHEME` only after bench confirmation of a V1.9 module
   (§13).
7. Define your own keycodes from `SAFE_RANGE` and call the `iton_bt_*`
   control functions from `process_record_kb()`; they are queued, not
   sent inline, so key processing never blocks on the module (§4.1).
   `iton_bt_switch_profile()` validates its argument (0–5, §7).
8. Override the weak hooks for UI feedback — they run in thread context
   via `bluetooth_task()` → `iton_bt_task()`, so heavy work (EEPROM/flash,
   RGB reloads) is safe (§2). The battery hooks drive the low-battery
   indicator (§8, §9).
9. Nothing to do for working-mode tracking: the driver implements
   `connection_active_host_changed()` itself (§6). Only if the keyboard
   defines that hook itself must it also call
   `iton_bt_set_working_mode()` to keep the `0xA0` answer accurate.
10. Confirm the FIFO-resetting SN32 SPIv2 LLD is in the ChibiOS-Contrib
    submodule pin (§4.4) — required, not optional.

### 11.1 Integration example

Both reference integrations follow the same five-step pattern; the
snippets below are taken from `keyboards/royal_kludge/rk61_rgb/`
(`rk68_rgb` differs only in board-specific details).

**1. Opt in** — `keyboard.json`:

```json
"features": {
    "bluetooth": true
},
"bluetooth": {
    "driver": "iton_bt"
}
```

**2. ChibiOS configuration** — `halconf.h` / `mcuconf.h`, gated on the
driver macro so a wired-only build is untouched (§10.1). The IRQ
priorities must be 0:

```c
// halconf.h
#ifdef BLUETOOTH_ITON_BT
#define PAL_USE_CALLBACKS               TRUE
#define SN32_GPIOA_IRQ_PRIORITY         0
#define HAL_USE_SPI                     TRUE
#define SPI_USE_MUTUAL_EXCLUSION        FALSE
#define SPI_USE_WAIT                    FALSE
#define SPI_USE_ASSERT_ON_ERROR         FALSE
#define SPI_SELECT_MODE                 SPI_SELECT_MODE_NONE
#define SN32_SPI_SPI0_IRQ_PRIORITY      0
#endif

#include_next <halconf.h>

// mcuconf.h
#ifdef BLUETOOTH_ITON_BT
#define SN32_SPI_USE_SPI0   TRUE
#endif

#include_next <mcuconf.h>
```

**Why the priorities must be 0.** On this target both IRQs default to
priority **3** — the *lowest* of the four levels the SN32F24xB offers
(`__NVIC_PRIO_BITS` is 2, `hal_pal_lld.h`, `hal_spi_v2_lld.h`). Raising
them to 0 puts the GPIOA and SPI0 handlers at the *highest* level, which
is what the driver's arbitration relies on: on Cortex-M an ISR at a given
priority is never preempted by an ISR at the same or a lower priority, so
with both at 0 the INT-edge handler and the SPI transfer handler cannot
interrupt each other. The driver's flags are the only serialization on
this bus (§4.3), and a `rx_active` / `tx_active` transition observed
half-finished by the other handler would arm a transfer onto a bus the
driver believes is busy.

Setting 0 is also *safe* for the rest of the system: the remaining wired
IRQs on this build (USB, PWM, and the four GPIO port vectors) are
driver-internal and do not share state with the Bluetooth driver, so
nothing else is starved by the two handlers being top priority.

**3. Device name** — `config.h` (§10.2):

```c
#define ITON_BT_DEVICE_NAME "RK61 RGB"
```

The reference boards leave the command-head scheme at the V1.8 default
(§5.3). A board whose module is confirmed to run the English-edition
firmware adds the sibling knob in the same `config.h` (or via
`OPT_DEFS += -DITON_BT_CMD_SCHEME=ITON_BT_SCHEME_V19` in `rules.mk`;
§5.3, §10.2):

```c
#define ITON_BT_CMD_SCHEME ITON_BT_SCHEME_V19
```

**4. Keycodes and dispatch** — define board keycodes from `SAFE_RANGE`
and route them to the driver API; consume both edges so the release
never leaks to the user handler (§7). The `iton_bt_*` control functions
are queued and sent from `iton_bt_task()`, so calling them from
`process_record_kb()` never blocks (§4.1). Track the selected profile in a
keyboard-side variable so the pairing key is ignored until one has been
chosen (§12.1):

```c
// rk61_rgb.h
enum rk61_rgb_keycodes {
    BT_PROFILE1 = SAFE_RANGE,
    BT_PROFILE2,
    BT_PROFILE3,
    BT_PROFILE4,
    BT_PROFILE5,
    BT_PROFILE6,
    BT_PAIR,
    BT_RESET,
    RK61_RGB_SAFE_RANGE,
};

// rk61_rgb.c
// Currently selected Bluetooth profile, or -1 when no profile was chosen yet.
int8_t curr_bt_profile = -1;

bool process_record_kb(uint16_t keycode, keyrecord_t *record) {
#ifdef BLUETOOTH_ENABLE
    switch (keycode) {
        case BT_PROFILE1:
        case BT_PROFILE2:
        case BT_PROFILE3:
        case BT_PROFILE4:
        case BT_PROFILE5:
        case BT_PROFILE6:
            if (record->event.pressed) {
                curr_bt_profile = (int8_t)(keycode - BT_PROFILE1);
                iton_bt_switch_profile((uint8_t)curr_bt_profile); // queued, non-blocking (§4.1)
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
```

**5. UI hooks** — override the weak hooks for indicator feedback; they
run in thread context, so EEPROM writes and RGB reloads are safe (§2,
§8, §9):

```c
#ifdef BLUETOOTH_ENABLE
void iton_bt_connection_successful(void) {
    rgb_matrix_reload_from_eeprom();
}

void iton_bt_entered_pairing(void) {
    rgb_matrix_mode_noeeprom(RGB_MATRIX_CUSTOM_bt_pairing_effect);
}

void iton_bt_disconnected(void) {
    rgb_matrix_reload_from_eeprom();
}

// Low-battery state: set on voltage-low (0x06) and low-power-shutdown
// (0x07), cleared on exit low-battery mode (0x0A) (§5.2).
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

bool rk61_bt_battery_low(void) {
    return bt_battery_low;
}
#endif
```

`[CODE keyboards/royal_kludge/rk61_rgb/]`

## 12. Limitations

1. **Profile selection is not persisted** across power cycles. The module
   keeps its own last-active host, and per the spec's §2.2 caveat a
   spontaneous re-switch on boot would trigger a disconnect/reconnect
   cycle on the host, so persisting/restoring is deliberately left to the
   host-selection UX (the keyboard tracks the selected profile in
   `curr_bt_profile` for pairing-key gating only).
2. **No mouse dispatch.** The spec's command table (§5.1) defines no
   mouse-report command, so `bluetooth_send_mouse()` has no ITON path.
3. **Power-off visibility on the host is hardware-dependent.** The `0xA4`
   power-down/sleep notifications (§5.1) only go out on a
   `REPORT_ID_SYSTEM` host report (`tmk_core/protocol/host.c` →
   `bluetooth_send_system()`); a physical power switch cuts MCU power with
   no software event, so no notification can be sent at that moment.
   Whether the paired host stops seeing the device then depends on the
   module's supply rail: a module on the switched rail loses power and the
   BLE link drops; a module on an always-on rail keeps the link alive, so
   the host may keep listing the device as connected and repeating the
   last report it received. A power cycle produces a disconnect/reconnect
   that clears any stale state on the host. Possible mitigations, in order
   of invasiveness: wire a soft-sleep path to send `0xA9`/`0xA8` before the
   MCU powers down; adopt the vendor reference's optional ack mechanism
   (`ITON_BT_ENABLE_ACK` in `fpb/qmk_firmware`) so connect/disconnect
   notifications get acked; or move the module to the switched rail.
4. **The device name may not be visible during pairing.** The set-name
   frame is queued in the report ring, so `Fn`+`P` (control slot) reaches
   the module first and the host may see its factory name. The spec does
   not say when a set-name frame takes effect or whether it applies to an
   advertising session already in progress. Candidate fixes, untested:
   send the name through the control slot ahead of the enter-pairing
   command, and re-push it on `0x76` "connected"; if the module reads the
   name only when advertising restarts, pairing must be re-entered after
   it lands.

## 13. Hardware verification checklist

Items are checked when confirmed against real hardware, with the board
tested noted; unchecked items have not been verified:

- [ ] NKRO with more than 6 keys held: confirm the module accepts the
      16-octet bitmap frame (§5.1, V1.5 change history). The 16 octets are
      deliberate: the vendor reference driver sends a 15-octet bitmap,
      which cannot encode keys 120–127 without an out-of-bounds write and
      contradicts the V1.5 spec.
- [x] Stuck-key regression (§4.4), single tap: verified on rk61_rgb — a
      single tap delivers both the press and the release; the host does
      not auto-repeat.
- [x] Stuck-key regression (§4.4), rapid pairs: verified on rk61_rgb —
      rapid press/release bursts (back-to-back TX frames, the case the
      FIFO-reset fix targets) all arrive; no stuck or auto-repeating key.
- [ ] Working-mode query reply (§5.2): verify the module accepts the
      `0xA8 0x5A <mode>` reply, that it flips to USB when the cable is
      plugged in (§6), and the set-name-frame reply to the name query (the
      spec does not pin down the name-query response frame). Also record
      the module's query cadence: the spec says the module sends the
      `0xA0`/`0xA1` queries but never states how often, which is what the
      shortened task budget for query replies rests on (§4.1).
- [ ] INT line robustness (§4.2, §4.3): glitched double rising edge,
      falling edge with no transfer, and short/truncated frames are
      ignored without side effects; the dropped-frame NKRO retry recovers
      on the next report change.
- [ ] Deferred-RX recovery (§4.3): trigger a module notification while a
      keyboard frame is armed (battery-low during typing), then remove the
      module mid-handshake so the TX is abandoned on its budget; confirm
      the notification is still received on a later pass rather than being
      dropped, and that the module re-raises `INT` (or the frame is
      otherwise recoverable) if it does not.
- [ ] Module-raised `INT` during an MCU TX frame: confirm on the bench
      that a notification triggered mid-keypress (e.g. battery low while
      typing) neither loses the keystroke nor wedges the `IRQ` line (bus
      serialization per §4.3). The residual protocol violation (module
      clocking a frame *while* `IRQ` is high) cannot be fixed in software
      and would need module firmware cooperation.
- [ ] **Stuck `INT` recovery (§4.3)** — the case `ITON_BT_RX_TIMEOUT_MS`
      and `ITON_BT_INT_TIMEOUT_MS` jointly exist for, and the one thing
      here that cannot be verified by reading code. Force the module to
      raise `INT` and stop clocking without dropping it: the reliable
      trigger is to pull the module's supply (or reset it) mid-notification,
      since `0x78` "disconnected and enters sleep" is a legitimate way for
      `INT` to be left high. Confirm both halves: (a) the keyboard keeps
      working afterwards — a wedge would block TX as well as RX, because
      `bus_claim()` refuses the bus while `rx_active` is set, and because
      the "`INT` high means the module is clocking" rule would then refuse
      every TX even after the RX bound released the bus; and (b) recovery
      takes roughly 50 ms per bound, not a power cycle. If the module can
      be made to stall mid-frame *without* dying (a heavy BLE connection
      event, or RF interference), also record the longest legitimate
      `INT`-high duration seen — that number is what would justify
      tightening or loosening the 50 ms, and it is the only way to bound
      the false-positive rate rather than reason about it.
- [ ] Sixth-key delta under simultaneous edit (§4.1): hold six keys, then
      change a first-five-slot key and the sixth slot within the same
      scan; confirm no key sticks on the host (the driver falls back to
      the full HID report in that case). Note: a single sixth-key press
      with the first five held was verified on rk61_rgb; the
      simultaneous-edit fallback is still untested.
- [x] Sixth-key delta press/release (§4.1): verified on rk61_rgb — a key
      landing in the sixth slot with the first five held stable registers
      the press; no stuck key. This verifies the driver's assumption that
      the module treats each bitmap frame as the *current* set of excess
      keys (replace semantics, per [SPEC §2.1]) rather than ORing into a
      sticky state — a zeroed release bitmap only clears the key under
      replace semantics.
- [ ] Keystroke latency under BLE load (§4.1): type normally while the
      module is under load (host far away, congested 2.4 GHz, or a second
      device paired). This is the measurement that would turn
      `ITON_BT_TX_DONE_TIMEOUT_MS` (20 ms) from reasoned to verified: if
      frames visibly time out under load — dropped keys recovering via the
      backoff ladder — raise the budget toward the module's actual
      connection-event interval; if keystrokes stay clean, 20 ms is
      validated. First positive data point: normal typing on rk61_rgb over
      Bluetooth felt as responsive as USB with no stuck keys, but that is
      one session under light load, not the load test.
- [ ] Profile switching across all six hosts; confirm the `0x78`-during-
      switch caveat (§5.2) does not disturb indicators.
- [ ] Pairing, connect, disconnect, reconnect notifications (§7).
- [ ] **Device name visible during pairing (§12.4)** — currently fails on
      rk61_rgb: the host lists the module's factory name. On hardware, check
      whether a set-name frame sent before enter-pairing is advertised, whether
      a new name applies to a session in progress, and whether the name
      survives a power cycle.
- [ ] Power-off visibility (§12.3): determine which supply rail the ITON
      module is on (teardown/multimeter), and whether the host drops the
      device on its own if the board is left off long enough for the BLE
      supervision timeout to expire.
- [ ] Battery notifications (§5.2): confirm the module actually emits
      `0x06`/`0x07` at its thresholds and `0x0A` on exit, and that the
      board's indicator reacts (reference integrations: Caps Lock red
      blink while low, off after exit).
- [ ] `BT_RESET` (pairing-info reset) actually clears bonds.
- [ ] USB plug/unplug fail-over (§6).
- [ ] Lock-state staleness (§8): disconnect from the host with Caps Lock
      held, confirm the Caps indicator goes dark rather than staying lit
      from the last `0xB1` frame; then reconnect and confirm the module
      re-sends its lock state (or that the octet is otherwise refreshed).
      Also record whether the module pushes `0xB1` spontaneously on connect
      — the spec does not say.
- [ ] Whether the module accepts V1.8 command bytes (§5.3).
- [ ] USB regression on a wired-only PCB (no module fitted).

## 14. Future work

1. If profile persistence is ever wanted (see §12.1), store
   `curr_bt_profile` via the connection EECONFIG datablock and restore it
   on boot without re-sending the host-switch command.
2. Host-OS selection (`0xA6 0x51 0x74` MAC / `0x75` Windows, §5.1): the
   reference integrations switch between Windows and Mac layouts
   (`Fn`+`S` / `Fn`+`A`, persisted in EEPROM); sending the matching host-OS
   command when the default layer changes would keep the module informed
   of the active layout. The spec does not document when the module acts
   on it, so this needs bench verification first.
3. Proactive USB/host-mode notifications (`0xA6 0x58 0x01`,
   `0xA6 0x51 0x62`, §5.1): announcing USB plug/unplug from
   `connection_active_host_changed()` instead of waiting for the module's
   `0xA0` query could shorten the mode-switch latency. The query-reply
   path already keeps the module consistent, so the benefit is unproven.
4. Low-battery voltage thresholds (`0xA8 0x51`–`0x53`, §5.1): boards with
   a known battery chemistry could tune the full/low/shutdown voltages at
   init instead of accepting the module's defaults.

## References

Source precedence: the vendor spec is authoritative for protocol details;
where it is silent the driver makes flagged inferences or follows QMK
integration conventions.

- ITON vendor protocol specification, in the [SonixQMK Mechanical
  Keyboard Database](https://github.com/SonixQMK/Mechanical-Keyboard-Database):
  [V1.8 Chinese edition (PDF)](https://github.com/SonixQMK/Mechanical-Keyboard-Database/blob/main/docs/Bluetooth%20chip/ITON_Bluetooth_USB-V1.8.pdf)
  — *"Dual Mode Keyboard Bluetooth 3.0 Module and USB Chip Communication
  Protocol"* — and [V1.9 English edition (PDF)](https://github.com/SonixQMK/Mechanical-Keyboard-Database/blob/main/docs/Bluetooth%20chip/Electronic_Dual_Mode_Keyboard_Bluetooth_5.1_Module_and_USB_Chip_Communication_Protocol.pdf)
  — *"Electronic Dual Mode Keyboard Bluetooth 5.1 Module and USB Chip
  Communication Protocol"*. Protocol-wise, the two editions differ only
  in the command-byte scheme (§5.3).
- `drivers/bluetooth/iton_bt.c`, `drivers/bluetooth/iton_bt.h` — driver
  implementation (see copyright headers).
- `keyboards/royal_kludge/rk61_rgb/`, `keyboards/royal_kludge/rk68_rgb/` —
  keyboard-side integration and user documentation.