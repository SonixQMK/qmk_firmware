# Redragon K551 Vara (RGB)

![K551](https://www.makotekcomputers.com/cdn/shop/files/REDRAGON-K551RGB-2-MITRA-V2-SINGLE-LED-BLACK-WIRED-USB-2_0-OUTEMO-RED-SWITCH-CLICKY-104-KEYS-100-LAYOUT-DESIGN-UP-TO-1000-HZ-FULL-N-KEY-ROLLOVER-RGB-COLOR-EFFECTS-ERGONOMIC-LAYO-3.webp?v=1793058124)

A full-size 104-key mechanical keyboard with per-key RGB lighting.
Only the K551RGB-2 is supported, as other K551 models such as the K551RGB-1 can use different hardware.

* Keyboard Maintainer: [Zach Schimke](https://github.com/retsamedoc)
* Based on [Redragon K556](../k556) by [Adam Honse](https://github.com/CalcProgrammer1)
* Hardware Supported: Redragon K551RGB-2 (SN32F24XB)
* Hardware Availability: [Redragon](https://redragonshop.com/)

Make example for this keyboard (after setting up your build environment):

    make redragon/k551:default

Flashing example for this keyboard:

    make redragon/k551:default:flash

To use a [keymap that mirrors the stock Redragon firmware's lighting controls and Fn shortcuts](keymaps/default_redragon/readme.md):

    make redragon/k551:default_redragon

See the [build environment setup](https://docs.qmk.fm/#/getting_started_build_tools) and the [make instructions](https://docs.qmk.fm/#/getting_started_make_guide) for more information. Brand new to QMK? Start with our [Complete Newbs Guide](https://docs.qmk.fm/#/newbs).

## Flashing from Stock Firmware

Flashing QMK overwrites the stock firmware, and the bootloader cannot read it back out. Keep a copy of the stock firmware if you want to be able to restore it.

When the stock firmware switches to the bootloader, the keyboard keeps its `0c45:5004` USB ID. The `:flash` target looks for `0c45:7040`, so use [sonixflasher](https://github.com/SonixQMK/SonixFlasherC) directly for the first flash.

Before flashing, check your keyboard. These steps do not change its firmware.

1. Find the stock firmware version, which is the USB device version:
    * Linux: `lsusb -v -d 0c45:5004 | grep bcdDevice`
    * Windows: In Device Manager, open the properties of the keyboard's USB device and look for `REV_` under Details > Hardware Ids.
    * macOS: In System Information, select the keyboard under USB and look at Version.
2. Read the chip model and flash checksum. This puts the keyboard into its bootloader:

   ```
   sonixflasher -v 0c45:5004 -r sonix -i
   ```

   The `Device` line should read `SN32F24XB`. Note the `Flash checksum` value.
3. Return the keyboard to normal operation:

   ```
   sonixflasher -v 0c45:5004 -u
   ```

That firmware matches the [`Redragon_K578_RGB_240B.bin`](https://github.com/SonixQMK/Mechanical-Keyboard-Database/blob/main/stockFWs/Redragon/240B/Redragon_K578_RGB_240B.bin) image in the SonixQMK keyboard database. Check that your keyboard reports the same version and checksum before using this image to restore the stock firmware.

To flash QMK from the stock firmware:

    sonixflasher -v 0c45:5004 -r sonix -f redragon_k551_default.bin

## Bootloader

Once QMK is installed, enter the bootloader in one of these ways:

* **Bootmagic reset**: Hold down Escape while plugging in the keyboard
* **Keycode in layout**: Press Fn+Escape (`QK_BOOT`) in either keymap
