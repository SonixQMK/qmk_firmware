# Kisnt KN85

85-key compact TKL tri-mode keyboard (Retro Beige and other colorways), sold by Kisnt and built on the
"X88" platform. The MCU is marked HFD "…1101KBA" (LQFP64). This port is **wired only**, because QMK doesn't
drive the separate Bluetooth/2.4 GHz radio.

* Keyboard Maintainer: [jasonfen](https://github.com/jasonfen)
* Hardware Supported: Kisnt KN85 whose ROM bootloader reports an **SN32F240B** (stock USB ID `0C45:8006`)
* Hardware Availability: https://www.kisnt.cn

Tested on hardware: all 85 keys, per-key RGB, the three case indicators, bootmagic and `QK_BOOT`.

**Hardware variants.** Boards with the same "…1101KBA" marking exist with different dies. A board whose
stock firmware enumerates as `05AC:024F` had a ROM bootloader that reported an **SN32F240** (chip id 1),
not an SN32F240B. This port is untested on that variant. Don't flash it there, and don't flash Kisnt's
V1.09 updater (built for the 24xB) onto it.

Make example for this keyboard (after setting up your build environment):

    make kisnt/kn85:default

Flashing example for this keyboard:

    make kisnt/kn85:default:flash

See the [build environment setup](https://docs.qmk.fm/#/getting_started_build_tools) and the
[make instructions](https://docs.qmk.fm/#/getting_started_make_guide) for more information. Brand new to QMK?
Start with our [Complete Newbs Guide](https://docs.qmk.fm/#/newbs).

## Bootloader

Enter the bootloader in 3 ways:

* **Bootmagic reset**: Hold down Esc while plugging in the cable
* **Keycode in layout**: Press Fn+Esc (`QK_BOOT`)
* **Physical reset**: Short the MCU BOOT pin (LQFP64 pin 3, P2.2) to GND while plugging in

From the stock firmware, the HFD ISP command `AA 42 89 5A FF 71 62 CC` (64-byte feature report on the
vendor interface, usage page `0xFF13`) jumps to the ROM bootloader in place. The device keeps its stock
USB ID while in ISP mode.
