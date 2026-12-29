# Monster Pusat K3 Pro

Full size mechanical keyboard (ISO, Turkish Q) with a top strip (G1-G5, Rec, M1-M4, MR), a volume knob,
per-key RGB and side LEDs.

* Keyboard Maintainer: [upboi](https://github.com/upboi)
* Hardware Supported: Monster Pusat K3 Pro, SN32F248B, stock USB ID `0C45:5004`
* Hardware Availability: Monster Notebook (Turkey)

Make example for this keyboard (after setting up your build environment):

    make monster/pusat_k3pro:default

## Bootloader

* **From the stock firmware:** the stock firmware jumps to the ROM bootloader when it receives the 8-byte
  feature report `AA 55 A5 5A FF 00 33 CC` on **interface 0** (the keyboard collection). The bootloader takes
  over the existing USB connection, so the device keeps the stock USB ID. This is the same sequence as
  SonixFlasherC's `-r evision`, but on Windows SonixFlasherC opens the first HID collection it finds and cannot
  choose the interface; on interface 1 the sequence goes to the stock firmware's own protocol instead.
* **FN + Esc** (QMK).
* **Bootmagic:** hold Esc while plugging in the cable.
* **Raw HID:** the `K3_BOOTLOADER` command in `pusat_k3pro.h` (works even if the matrix does not).
* **Hardware:** BOOT (P2.2, chip pin 3) to GND while plugging in; the bootloader then shows up as `0C45:7040`.

Flash at offset 0 (no jumploader on SN32F248B):

    sonixflasher -v 0c45/7040 -f monster_pusat_k3pro_default.bin

The ROM bootloader has no read command, so the stock firmware cannot be backed up over USB. Monster's official
updater contains the stock image.

## Notes

* The matrix and LED order follow the stock firmware: LED index = row × 20 + column, 140 channels including the
  side LEDs. Rows 0-5 are the main keys, row 6 is the top strip.
* G1-G5 send F13-F17, Rec sends F18.
* M1-M4 and MR show a design stored on the keyboard; pressing the selected one again goes back to the effect.
  Designs are written by a host app over raw HID (`K3_DESIGN_SAVE`); until then these keys do nothing.
* The LEDs of the top strip and of the 4 keys above the numpad are single colour white on the red channel
  (patch: `sn32f2xx_adjust_color_kb`).
* Lights turn off after 30 minutes without a key press (adjustable over raw HID, 0 = never).

FN layer (legends of the Turkish Q board):

| FN + | Does |
|---|---|
| Esc | bootloader |
| F1-F12 | media player, volume down / up, mute, stop, previous, play, next, mail, browser, calculator, search |
| PrtSc | reset settings (EE_CLR) |
| Pause | side LEDs: follow the effect / off / solid colour |
| the two keys left of Backspace | effect speed down / up |
| Ins | RGB on / off |
| Home / End | hue up / down |
| PgUp / PgDn | saturation up / down |
| ↑ / ↓ | brightness up / down |
| ← / → | previous / next effect |
| Left Win | Win key lock |
| Rec | LED test (← → ↑ ↓ to move, Enter types the index, Esc exits) |

While FN is held, only the keys that do something with FN are lit. The first key above the numpad switches the
knob between volume and brightness; while FN is held the knob always changes brightness.
