# RK61 RGB

![RK61 RGB](https://i.pinimg.com/originals/01/e2/1f/01e21f1ba56526a0f2fe5047b6d25f11.png)

Royal Kludge RK61 non-hotswap RGB edition. The firmware advertises USB
VID `0x0C45` / PID `0x8016` (`keyboard.json`).

- MCU: HFD2201KBA (rebrand SN32F248BF)
- PCB: RK61-JX-RGB-HFD; REV: 01; 2019/08/13
- Available in wired-only and dual-mode variants. Dual-mode PCBs carry an
  ITON Bluetooth module; see the [Bluetooth section](#bluetooth-iton-module) below.

Based on previous work by [euwbah](https://github.com/euwbah).

Keyboard Maintainer: [fpb](https://github.com/fpb)

For the white-backlit non-rgb version of the RK61, check out [Diff-fusion's repo](https://github.com/Diff-fusion/qmk_firmware)

See [keymap.c](keymaps/default/keymap.c) for the layer diagrams, and the [list
of QMK keycodes](https://beta.docs.qmk.fm/using-qmk/simple-keycodes/keycodes) for the keycodes used.

## Using the keyboard

### Layers

The default keymap defines five layers. The per-key diagrams in the comments
of [keymap.c](keymaps/default/keymap.c) are the authoritative reference:

| Layer | How to reach | What it provides |
| ----- | ------------ | ---------------- |
| `WINBASE` / `MACBASE` | active at power-on | normal typing, Windows or Mac modifier order |
| `WINFN` / `MACFN` | hold `Fn` | media/volume, RGB controls, Bluetooth profile & pair keys, navigation keys |
| `FNS` | hold `Fn`, then hold right `Shift` | `F1`–`F12` on the number row, Bluetooth pairing reset on `P`, saturation on `.`/`/` |

- The `Fn` key is the bottom-right-most key of the base layers.
- **Windows ↔ Mac:** from the Windows layout, `Fn`+`S` switches to the Mac
  layout; from the Mac layout, `Fn`+`A` switches back. The choice is written
  to EEPROM (`set_single_persistent_default_layer`) and survives power
  cycles.
- Both `Fn` layers carry the same Bluetooth, media and RGB controls. They
  differ in OS-specific keys: the Windows layer has Task Viewer (`Win`+`Tab`)
  and File Explorer (`Win`+`E`); the Mac layer has Mission Control and
  Launchpad, plus media keys on `Z`–`B`.
- Navigation on the `Fn` layers: `PrtSc`/`ScrL`/`Pau` on `Y`/`U`/`I`,
  `Ins`/`Home`/`PgUp` on `H`/`J`/`K`, `Del`/`End`/`PgDn` on `N`/`M`/`,`.
- `Fn` + `Left Ctrl` enters the bootloader — see
  [Entering the bootloader](#entering-the-bootloader-isp-mode).

### Default keymap vs stock firmware and keycaps

The stock keycaps carry secondary Fn legends (photo above): `F1`–`F12` on the
number row, `PrtSc`/`ScrL`/`Pau` on `Y`/`U`/`I`, `Ins`/`Home`/`PgUp` on
`H`/`J`/`K`, `Del`/`End`/`PgDn` on `N`/`M`/`,`, lighting icons on `[` `]`
`\` `;` `'` `.` `/`, and a pairing icon on `P`. This keymap follows those
legends for the navigation cluster and the `[` `]` `\` `;` `'` and `P`
positions.

Where it departs from stock:

- The keycaps print `F1`–`F12` on the number row, i.e. the stock
  firmware reaches them from `Fn`+number. Here `Fn`+number carries the
  brightness, RGB, OS-shortcut and media keys listed above instead, and
  `F1`–`F12` live one modifier deeper, on the `FNS` layer (`Fn` +
  right `Shift` + number row).
- Saturation and the Bluetooth pairing reset share that `FNS` layer,
  next to the right-`Shift` trigger that opens it.
- Royal Kludge publishes no Fn-combination manual for this PCB revision,
  so the diagrams in [keymap.c](keymaps/default/keymap.c) and this readme
  are the layout reference; the stock firmware's own RGB-setting
  combinations are not reproduced here.

### RGB and media keys (`Fn` layer)

The `Fn` layer uses QMK's built-in rgb-matrix keycodes — the `RM_*` aliases
of `QK_RGB_MATRIX_*` from `quantum/keycodes.h` — plus standard media and
brightness keys:

| Control | Keys (Windows `Fn` layer) |
| ------- | ------------------------- |
| Brightness up/down (`KC_BRIU`/`KC_BRID`) | `1` / `2` |
| RGB brightness down/up (`RM_VALD`/`RM_VALU`) | `5` / `6`, and `[` / `]` |
| RGB on/off toggle (`RM_TOGG`) | `Backspace` |
| Next effect (`RM_NEXT`) | `\` |
| Animation speed down/up (`RM_SPDD`/`RM_SPDU`) | `;` / `'` |
| Hue up (`RM_HUEU`) | `.` |
| Media: prev / play / next / mute / vol- / vol+ | `7` `8` `9` `0` `-` `=` |

Saturation (`RM_SATD`/`RM_SATU`) lives on the `FNS` layer, on `.`/`/` —
next to the right-`Shift` trigger that opens it.

`RM_NEXT` cycles through the effects enabled in the `"animations"` block of
`keyboard.json`: the twelve built-in effects (breathing, solid reactive,
typing heatmap, digital rain, splash, two gradients, three color cycles,
band val, raindrops) plus the custom `bt_pairing_effect` from
[rgb_matrix_kb.inc](rgb_matrix_kb.inc). Add more names to that block to
extend the cycle.

Every RGB setting — current effect, brightness, speed, hue, saturation and
the on/off flag — is written to emulated EEPROM (see [Storage
layout](#storage-layout-sn32f248b)) and persists across reboots,
unplug/replug and USB↔Bluetooth host switches. It resets only when the
firmware is reflashed, or when BootMagic clears the EEPROM: hold `Esc`
while plugging the board in.

## Bluetooth (ITON module)

Applies to dual-mode PCBs with an ITON Bluetooth module fitted. The firmware
cannot detect module presence; on a wired-only PCB the Bluetooth code is
inert and the keyboard works over USB.

### Hardware mapping

| Signal | SN32 pin | Direction | Notes |
| ------ | -------- | --------- | ----- |
| SPI | SPI0 peripheral | module = master, MCU = slave | CPOL=0, CPHA=0, 200 kHz (ITON spec §1) |
| `IRQ` | PA0 | MCU output | MCU→module "data ready", active high |
| `INT` | PA1 | MCU input | module→MCU "data ready", active high |

These are the driver defaults in
[`drivers/bluetooth/iton_bt.c`](../../../drivers/bluetooth/iton_bt.c) and do
not collide with the key matrix pins declared in `keyboard.json`. The full
protocol (command bytes, hand-shake, spec citations) is documented in
[`drivers/bluetooth/ITON.md`](../../../drivers/bluetooth/ITON.md), which
links the vendor datasheets — [V1.8 (Chinese)](https://github.com/SonixQMK/Mechanical-Keyboard-Database/blob/main/docs/Bluetooth%20chip/ITON_Bluetooth_USB-V1.8.pdf)
and
[V1.9 (English)](https://github.com/SonixQMK/Mechanical-Keyboard-Database/blob/main/docs/Bluetooth%20chip/Electronic_Dual_Mode_Keyboard_Bluetooth_5.1_Module_and_USB_Chip_Communication_Protocol.pdf)
— in the
[Mechanical-Keyboard-Database](https://github.com/SonixQMK/Mechanical-Keyboard-Database/tree/main/docs/Bluetooth%20chip).

### Command scheme

The driver speaks the V1.8 head numbering by default (command heads
`0xA1`…`0xB6`, as used in the tables below) — no known hardware speaks
V1.9. A board confirmed to carry a V1.9-edition module (heads renumbered
to `0x51`…`0x66`) opts in with `OPT_DEFS += -DITON_BT_CMD_SCHEME=ITON_BT_SCHEME_V19`
in `rules.mk`; payloads are identical either way. See
[`drivers/bluetooth/ITON.md`](../../../drivers/bluetooth/ITON.md) §5.3.

### Key combinations (default keymap)

| Function | Keys | What the firmware sends |
| -------- | ---- | ----------------------- |
| Select BT profile 1 / 2 / 3 | hold `Fn` (bottom-right), then `Q` / `W` / `E` | `0xA6 0x51 0x81`…`0x83` (switch to host 1–3, ITON spec §2.1) |
| Pair the selected profile | hold `Fn`, then `P` | `0xA6 0x51 0x89` (enter pairing). Ignored unless a profile was selected first |
| Clear all pairings | hold `Fn`, then right `Shift` (opens the FNS layer), then `P` | `0xA6 0x51 0x70` (reset module pairing information) |

The three control commands are queued and sent from the driver task, so
pressing them never stalls key scanning or lighting (`drivers/bluetooth/ITON.md`
§4.1). A dropped control frame is not re-sent — press the key again.

Every frame the driver sends is queued the same way, including the `Fn`
media keys: a press only fills a queue slot and returns, and the driver
pumps frames to the module one per main-loop pass. Volume/transport keys
are therefore never the reason a keystroke or an RGB update waits.

The `Fn` key is the bottom-right key of the base layer; `Q`/`W`/`E`/`P` keep
their letter positions on the `Fn` layers.

### Pairing procedure

1. Select a profile slot with `Fn` + `Q`/`W`/`E`. The selection is only
   remembered for the current power cycle (it is not persisted — see
   [Limitations](#limitations-current-firmware)).
2. Press `Fn` + `P`. The module enters pairing mode; the RGB enters the
   pairing effect: all LEDs dim and the LED of the selected profile key
   flashes (`bt_pairing_effect` in [rgb_matrix_kb.inc](rgb_matrix_kb.inc)).
3. On the target device, pair with the Bluetooth device the keyboard
   announces. This may be the module's factory name rather than
   `"RK61 RGB"` — see [Device name](#device-name).
4. When the module reports "connected" (spec notification `0x76`), the saved
   RGB effect is restored.

### Device name

The keyboard sends `ITON_BT_DEVICE_NAME` (`"RK61 RGB"`, set in `config.h`)
to the module shortly after boot and answers the module's device-name query
with it ([`drivers/bluetooth/ITON.md`](../../../drivers/bluetooth/ITON.md)
§3, §5.1–§5.2).

**Known issue:** pairing may show the module's factory name instead, because
the name frame is queued behind the enter-pairing command. Changing
`ITON_BT_DEVICE_NAME` will not change what the host lists until that is fixed
([`ITON.md`](../../../drivers/bluetooth/ITON.md) §12.4).

### Indicators and host switching

- Caps Lock indicator ([keymap.c](keymaps/default/keymap.c),
  `rgb_matrix_indicators_advanced_user`): with Caps Lock on, the LED shows
  white while the Bluetooth host is active and orange over USB; with Caps
  Lock off the active RGB effect shows through.
- Low battery: the Caps Lock LED blinks red while the module reports low
  battery, taking precedence over the white/orange host-state colors
  (threshold notifications `0x06`/`0x07` set the state, `0x0A` on exit
  clears it — see [`drivers/bluetooth/ITON.md`](../../../drivers/bluetooth/ITON.md) §5.2).
- With the default auto host configuration, plugging in USB switches the
  keyboard to USB mode; unplugging returns to Bluetooth when a Bluetooth link
  is up (`connection_auto_detect_host()`,
  `quantum/connection/connection.c`).
- The ITON working-mode answer to the module's `0xA0` query (see
  [`drivers/bluetooth/ITON.md`](../../../drivers/bluetooth/ITON.md) §5.2, §6)
  is kept in sync with the active host by the ITON driver itself, which
  implements the `connection_active_host_changed()` hook — no keyboard
  code needed.

### Limitations (current firmware)

- The selected profile resets to "none" on every boot (not stored in
  EEPROM; see `drivers/bluetooth/ITON.md` §12.1 for why it is not
  auto-restored).
- Default-keymap scope: profile keys for 3 of the 6 hosts the ITON
  protocol supports (spec §2.1, hosts 1–6). All six `BT_PROFILE*`
  keycodes are defined and handled, so the remaining slots can be bound
  in a custom keymap without touching the keyboard source.
- Open hardware-verification items (16-octet NKRO frame, working-mode
  and name-query replies, INT robustness): see the test checklist in
  [`drivers/bluetooth/ITON.md`](../../../drivers/bluetooth/ITON.md) §13.

## Building

Bluetooth is enabled by default via `keyboard.json`
(`"features": {"bluetooth": true}` + `"bluetooth": {"driver": "iton_bt"}`):

    make royal_kludge/rk61_rgb:default

To build without Bluetooth, set `"bluetooth": false` in `keyboard.json` (the
keymap then omits the BT keys via `#ifdef BLUETOOTH_ENABLE`).

The build also copies the firmware image to the repository root as
`royal_kludge_rk61_rgb_default.bin`, padded to the full 64 KiB flash size.

See the [build environment setup](https://docs.qmk.fm/#/getting_started_build_tools)
and the [make instructions](https://docs.qmk.fm/#/getting_started_make_guide) for
more information. Brand new to QMK? Start with the [Complete Newbs Guide](https://docs.qmk.fm/#/newbs).

## Flashing

> **⚠️ Variant check before flashing.** This board's MCU is the HFD2201KBA
> — an SN32F248B rebrand (listed at the top) — which enumerates as
> `0c45:7040` in bootloader/ISP mode and is flashed at offset `0` (the
> procedure below). The wider RK61/RK68 product line also includes
> **SN32F26X**-based variants: those enumerate as `0c45:7010`, need a
> guard jumploader at `0x0` with the firmware at a `0x200` offset, and
> flashing one of them like a SN32F248B can erase its bootloader and brick
> the board. Model names overlap across variants — confirm your board
> matches this doc's variant before flashing anything (next section).

### Confirm your board's variant

This doc describes the SN32F248B variant; the check takes seconds.
Corroborating evidence: the Mechanical-Keyboard-Database keeps RK61
**RGB** stock firmwares under `stockFWs/RoyalKludge/240B/` only — its
`stockFWs/RoyalKludge/260/` RK61 file (`RoyalKludge_RK61_Blue_Rev1_260.bin`)
is the white-backlit non-RGB variant.

1. Enter the bootloader / ISP mode as described below (physical short; if
   the stock firmware is still installed it may also answer a reboot
   request — see [Entering the
   bootloader](#entering-the-bootloader-isp-mode)).
2. List connected devices with `sonixflasher -c` and check the USB ID:
   - `0c45:7040` → SN32F24XB — this board's variant; follow the flashing
     procedure below.
   - `0c45:7010` → an SN32F26X-based board, **not** the variant this doc
     describes — stop; use the jumploader + `0x200` offset flow described
     in "Flash offset — when it applies" below.
3. If in doubt, `sonixflasher -v 0c45/7040 -i` (or `-v 0c45/7010 -i`)
   prints the chip family, memory size and security level; you can also
   read the marking on the MCU package on the PCB. On this board it
   reported `SN32F24XB` at security level CS1.

### Back up the stock firmware first

`sonixflasher` can only **write**: its documented option set (`-v`, `-f`,
`-o`, `-j`, `-r`, `-k`, `-u`, `-i`, `-l`, `-c`) contains no
read/dump command, so there is no way to snapshot the firmware currently
on the board with the documented tooling. Use the stock images published
in the [Mechanical-Keyboard-Database](https://github.com/SonixQMK/Mechanical-Keyboard-Database)
as your restore point instead — for an RK61 RGB on the 240B chip:

- `stockFWs/RoyalKludge/240B/RoyalKludge_RK61_RGB_240B.bin`
- `stockFWs/RoyalKludge/240B/RoyalKludge_RK61_RGB_v1.35_240B.bin`

**Which of the two matches your board — there is no way to know in
advance, and "v1.35 is the latest" cannot be confirmed.** The `v1.35`
in the filename is simply the version of that particular dump, published
to the database in 2023; neither image carries an embedded version or
date string, and the two files share no readable identifiers. Royal Kludge
never published a firmware version
list for this legacy RK61 RGB, its official
[firmware page](https://en.rkgaming.com/firmware/) only serves current
RK61 models (different hardware), and `sonixflasher` cannot read the
flash back to compare. So: download **both** images **before** flashing
and keep them; whichever one restores your board to its original
behaviour is your stock firmware. See
[Restoring the stock firmware](#restoring-the-stock-firmware) for
flashing one back. `sonixflasher -i` prints a flash checksum you can
compare afterwards to confirm the image landed intact.

### Tooling

All commands below assume a POSIX shell (Linux/macOS); on Windows, run
them from the QMK_MSYS environment described in the [build docs](https://docs.qmk.fm/#/getting_started_build_tools)
(linked in [Building](#building)).

- [`SonixFlasherC`](https://github.com/SonixQMK/SonixFlasherC) (`sonixflasher`)
  — the SonixQMK CLI flasher; cross-platform (Linux/macOS/Windows),
  default USB backend libusb, with a legacy `hidapi` backend selectable
  via `make BACKEND=hidapi`. It accepts raw `.bin` images only; the
  `.hex` file QMK also builds is not supported. The older Python
  `sonix-flasher` GUI is archived upstream. Platform notes:
  - **Linux:** libusb needs access permission for `0c45:7040` — run the
    flasher with `sudo` or install a udev rule; building needs the
    libusb (or hidapi) development package and pkg-config.
  - **Windows:** the libusb backend needs the ISP device bound to a
    WinUSB-class driver (e.g. installed with Zadig); alternatively build
    with `BACKEND=hidapi`, which uses the standard Windows HID stack and
    needs no driver replacement.
  - **macOS:** build with the Xcode command line tools and libusb (e.g.
    `brew install libusb pkg-config`).
- [SonixDocs](https://sonixqmk.github.io/SonixDocs/) — the SonixQMK project's
  general guide for Sonix boards: identifying the MCU (with an
  HFD2201KBA ↔ SN32F248B mapping), the BOOT-pin short method with photos,
  and GUI flashing. It warns that "there is a small chance that you may
  brick your keyboard in the flashing process".
- `qmk flash -kb royal_kludge/rk61_rgb -km default` — for `sn32-dfu`
  boards this invokes `sonixflasher`
  ([`lib/python/qmk/flashers.py`](../../../lib/python/qmk/flashers.py),
  `_flash_sonixflasher`).
- `make royal_kludge/rk61_rgb:default flash` — runs
  `sonixflasher -f .build/royal_kludge_rk61_rgb_default.bin`
  ([`platforms/chibios/flash.mk`](../../../platforms/chibios/flash.mk),
  `EXEC_SONIX_FLASHER`).

### Entering the bootloader (ISP mode)

Flashing requires the board to be in ISP (bootloader) mode, where it
enumerates on USB with its ISP ID (`0c45:7040` for SN32F24XB, `0c45:7010`
for SN32F26X) instead of the normal-mode keyboard ID. Which entry method
works depends on what is currently loaded:

- **QMK firmware loaded** — `Fn` + `Left Ctrl` sends the `QK_BOOT` keycode
  (`case QK_BOOTLOADER: reset_keyboard()` in
  [`quantum/process_keycode/process_quantum.c`](../../../quantum/process_keycode/process_quantum.c)),
  which reaches the factory bootloader (see [Bootloader
  internals](#bootloader-internals)).
- **Stock (OEM) firmware loaded** — two options, and on the RK61 neither
  requires opening the board:
  1. The BOOT/GND contact short during power-up: the two contacts to the
     left of the space bar switch are the BOOT/GND test pads. The SN32F248B
     enters its factory ISP bootloader when its BOOT pin is tied to GND at
     power-up ([SonixDocs](https://sonixqmk.github.io/SonixDocs/)). Short
     them with a wire/paperclip **before plugging the board in**.
  2. Let the flasher send the OEM "reboot to bootloader" command over the
     running keyboard's normal USB HID interface:
     `sonixflasher -v <VID/PID the board enumerates as now> -f firmware.bin -r hfd`
     — "some devices support flashing while running their OEM firmware. In
     those cases, use `--reboot` to expose the ISP mode" (SonixFlasherC
     README). The reboot types are magic HID reports
     ([`src/device.c`](https://github.com/SonixQMK/SonixFlasherC/blob/main/src/device.c):
     `hfd` = `0x5A8942AA`/`0xCC6271FF`, `sonix`/`evision` =
     `0x5AA555AA`/`0xCC3300FF`). This board's MCU is an HFD2201KBA — an
     SN32F248B rebrand
     ([SonixQMK PR #363](https://github.com/SonixQMK/qmk_firmware/pull/363),
     [SonixDocs](https://sonixqmk.github.io/SonixDocs/)) — so try `-r hfd`
     first, then `-r sonix` / `-r evision`. Find the VID/PID the running
     board enumerates with (Linux: `lsusb`; Windows: Device Manager under
     "Universal Serial Bus controllers"; macOS: Apple menu → About This
     Mac → System Report → USB) — the QMK build advertises
     `0x0C45`/`0x8016`. **Verified on this board:** the stock RK61 RGB
     firmware enumerates with the same VID/PID (product string `USB
     DEVICE` instead of `RK61-RGB`), answered `-r hfd`, and
     re-enumerated as `0c45:7040` without disassembly. The flasher
     documents OEM-reboot support as device-dependent, so other variants
     may differ.
- **No valid firmware loaded** — the factory bootloader enters itself when
  the stored firmware is invalid: it "works by checking the validity of the
  reset vector" ([sonix-keyboard-bootloader README](https://github.com/SonixQMK/sonix-keyboard-bootloader)).
  Just plug the board in and continue.
- **Community jumploader installed** — the
  [sonix-keyboard-bootloader](https://github.com/SonixQMK/sonix-keyboard-bootloader)
  project enters the bootloader by holding a keyboard-matrix button during
  power-up, but it ships **no target for the RK61** (its only Royal Kludge
  target is `royal_kludge_rk68`, for the SN32F260-based non-RGB RK68,
  entered via the spacebar). This method does not apply to this board unless
  you build a target for it.

After entering, `sonixflasher -c` must show one of the two IDs above before
flashing. To return the board to normal operation afterwards,
`sonixflasher -v 0c45/7040 -u` (or `-v 0c45/7010 -u`) reboots the device
back to user mode from bootloader state.

### Safe flashing procedure (SN32F248B)

1. Enter the bootloader (see above). In ISP mode the board enumerates as
   `0c45:7040` — the VID/PID of the SN32F24XB ISP bootloader in the
   sonixflasher README table (the normal-mode VID/PID is `0x0C45`/`0x8016`,
   `keyboard.json`).
2. Confirm the device: `sonixflasher -c` lists connected supported devices;
   `sonixflasher -v 0c45/7040 -i` prints chip family, memory size, security
   level and a flash checksum.
3. Flash with **no offset** (the sonixflasher default):

       sonixflasher -v 0c45/7040 -f royal_kludge_rk61_rgb_default.bin

4. Keep the USB cable connected until the flasher reports completion.
5. Reboot into the new firmware: `sonixflasher -v 0c45/7040 -u` (or just
    unplug and replug the board).

If the stock (OEM) firmware is still installed, sonixflasher can also request
a reboot into ISP mode over the running keyboard's USB HID interface instead
of the BOOT/GND short: add `-r hfd` to the flash command, with `-v` set to
the VID/PID the *stock* firmware enumerates as (check as described above —
`lsusb` / Device Manager / System Report), e.g.
`sonixflasher -v 0c45/8016 -f royal_kludge_rk61_rgb_default.bin -r hfd`.
`sonix` and `evision` are the other reboot types. Only some devices' OEM
firmware answers these — `-r hfd` is verified on the RK61 RGB stock
firmware (see [Entering the bootloader](#entering-the-bootloader-isp-mode)).

### Restoring the stock firmware

Enter ISP mode the same way as for flashing, then flash the stock image
downloaded in [Back up the stock firmware
first](#back-up-the-stock-firmware-first) — same command, same offset 0:

    sonixflasher -v 0c45/7040 -f RoyalKludge_RK61_RGB_240B.bin

(or the `..._v1.35_240B.bin` file — see
[Back up the stock firmware first](#back-up-the-stock-firmware-first) for
why you should try both), then reboot with
`sonixflasher -v 0c45/7040 -u` or by unplugging. The 240B images above are
for the SN32F248B; the 260-directory `RoyalKludge_RK61_Blue_Rev1_260.bin`
is the white-backlit **non-RGB** RK61 and is not a restore target for this
board.

### Unbricking and recovery

**SN32F248B (`0c45:7040`) — a normal flash cannot brick this board.**

- The factory ISP bootloader lives at `0x1FFF0000`, outside the 64 KiB
  application flash region, so flashing at offset 0 cannot erase it.
- Bad QMK firmware: the board is recoverable. The bootloader enters itself
  when the stored firmware is invalid (reset-vector check — see [Entering
  the bootloader](#entering-the-bootloader-isp-mode)), so simply plug the
  board in and run `sonixflasher -c` / `-i`; if the bad firmware hijacks
  USB or the `Fn` + `Left Ctrl` shortcut, use the physical contact short
  instead, then re-flash a known-good `.bin`.
- To return to stock, flash a Mechanical-Keyboard-Database backup the same
  way — see [Restoring the stock firmware](#restoring-the-stock-firmware).

**SN32F26X (`0c45:7010`) — the variant that can be bricked.**

- On this family part of the ISP bootloader lives inside the user flash
  region; flashing without a guard jumploader "can erase the bootloader"
  and brick the board
  ([sonix-keyboard-bootloader README](https://github.com/SonixQMK/sonix-keyboard-bootloader)).
  Prevention — jumploader at `0x0` first, firmware at `0x200` afterwards —
  is the only documented safeguard.
- If the bootloader has been erased, the board no longer enumerates as
  `0c45:7010`, and the upstream projects document **no software recovery
  path**: the board is then beyond the documented tooling and would need
  chip-level programming. This is why the variant check above is mandatory
  for this family.
- The bootloader project supports building per-keyboard jumploaders
  (`add_bootloader(<keyboard>)` in its `CMakeLists.txt`). Its only Royal
  Kludge target is `royal_kludge_rk68` (SN32F260, bootloader key: spacebar)
  — for the SN32F260-based non-RGB RK68; there is no RK61 or RK68-RGB
  target.

## Reference

### Storage layout (SN32F248B)

| Region | Address / size | Reference |
| ------ | -------------- | --------- |
| Application flash (QMK firmware) | `0x00000000`, 64 KiB — 1 bank, 1024 sectors × 64 B, 4-byte program granularity; firmware linked at `0x0` | [sn32_registry.h](../../../lib/chibios-contrib/os/hal/ports/SN32/SN32F240B/sn32_registry.h), [SN32F240B.ld](../../../lib/chibios-contrib/os/common/startup/ARMCMx/compilers/GCC/ld/SN32F240B.ld) |
| Emulated EEPROM (dynamic keymap, persisted Win/Mac default layer) | Last 2 KiB of the application flash (32 × 64 B sectors) with wear leveling; logical EEPROM size 1 KiB | [wear_leveling_efl.c](../../../platforms/chibios/drivers/wear_leveling/wear_leveling_efl.c), [wear_leveling_efl_config.h](../../../platforms/chibios/drivers/wear_leveling/wear_leveling_efl_config.h) |
| Factory ISP bootloader | `0x1FFF0000` — outside the 64 KiB application flash | [sonix-keyboard-bootloader README](https://github.com/SonixQMK/sonix-keyboard-bootloader) (SN32F248B memory layout) |
| RAM | `0x20000000` | same |

Because the factory bootloader sits outside the application flash region, a
normal flash at offset 0 cannot overwrite it. If a flashed firmware turns out
to be bad, the board can always be re-flashed by re-entering ISP mode via the
physical short. To go back to the OEM firmware, see
[Restoring the stock firmware](#restoring-the-stock-firmware).

### Flash offset — when it applies (SN32F26X caveat)

- The MCU used by this keyboard (SN32F248BF) needs **no offset**: flash the
  image at offset `0` (sonixflasher's default).
- The [sonix-keyboard-bootloader](https://github.com/SonixQMK/sonix-keyboard-bootloader)
  project lists the chips that expose part of their ISP bootloader inside the
  user flash region as `sn32f26x`. On those chips, flashing without a guard
  jumploader can erase the bootloader and brick the board; the documented
  flow is to flash a jumploader at `0x0` (`sonixflasher -v 0c45/7010 -f
  jumploader.bin -j` takes the image as-is; with other flashers, pad it to
  512 bytes first — `truncate -s 512 jumploader.bin` on Linux/macOS, or any
  file-padding tool on Windows), link the firmware at offset
  `0x200` (size 64 KiB − `0x200` = 65,024 bytes) and flash it with
  `-o 0x200`. sonixflasher runs an offset validation for the SN32F26X
  flows (bypass with `-k, --no-offset-check`). See [Unbricking and
  recovery](#unbricking-and-recovery) before attempting this.
- **Getting a jumploader:** none ships prebuilt for these boards. Build one
  from [sonix-keyboard-bootloader](https://github.com/SonixQMK/sonix-keyboard-bootloader)
  (recent GNU Arm Embedded Toolchain required):

      git clone https://github.com/SonixQMK/sonix-keyboard-bootloader
      cd sonix-keyboard-bootloader
      # 1. append  add_bootloader(my_board)  to CMakeLists.txt
      # 2. add a  #elif defined(TARGET_MY_BOARD)  entry with the matrix
      #    pins (BL_OUTPUT_BANK / BL_OUTPUT_PIN / BL_INPUT_BANK /
      #    BL_INPUT_PIN) to src/config.h — the README's "Adding a new
      #    keyboard" section has a worked example
      mkdir build && cd build
      cmake .. -DCMAKE_TOOLCHAIN_FILE=../toolchain/gcc.cmake
      make -j8

  The result is `build/bootloader-my_board.bin`; flash it with `-j` as
  above. The project's only Royal Kludge target, `royal_kludge_rk68`, is
  for the SN32F260-based non-RGB RK68 — do not use it on this board.
- Royal Kludge boards in this family exist on both MCU generations, and the
  Mechanical-Keyboard-Database keeps stock firmwares under both
  `stockFWs/RoyalKludge/240B/` (`RoyalKludge_RK61_RGB_240B.bin`) and
  `stockFWs/RoyalKludge/260/` (`RoyalKludge_RK61_Blue_Rev1_260.bin`, the
  non-RGB variant). If the variant check above showed `0c45:7010`, your
  board is an SN32F26X-based one — do not follow the flashing procedure
  above; use this flow.
- `qmk flash` passes `-o 0x200` automatically when it detects
  `0c45:7010`
  ([`lib/python/qmk/flashers.py`](../../../lib/python/qmk/flashers.py));
  the `make ... flash` path in `flash.mk` does not.

### Bootloader internals

The `QK_BOOT` path calls `bootloader_jump()` in
[`platforms/chibios/bootloaders/sn32_dfu.c`](../../../platforms/chibios/bootloaders/sn32_dfu.c):
it writes the magic value `0xDEADBEEF` to the last word of RAM
(`__ram0_end__ - 4`) and resets; on the next boot the reset handler checks
the flag and jumps to the factory bootloader at `SN32_BOOTLOADER_ADDRESS` =
`0x1FFF0301` (SN32F248BF section of
[`platforms/chibios/mcu_selection.mk`](../../../platforms/chibios/mcu_selection.mk)).

> **Naming:** this factory bootloader is the same thing whether you reach
> it from QMK, from the stock firmware, or from a BOOT-pin short. QMK's
> platform code names the USB driver `sn32-dfu`; SonixDocs and
> `sonixflasher` call the resulting USB state *ISP* or *bootloader* mode
> (enumerating as `0c45:7040` / `0c45:7010`). One bootloader, three names.
