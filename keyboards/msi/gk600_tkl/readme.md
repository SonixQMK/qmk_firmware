# MSI FORGE GK600 TKL WIRELESS

![MSI FORGE GK600 TKL WIRELESS](https://i.imgur.com/XzYqA4Z.jpeg)

Tenkeyless keyboard with per-key RGB, a 160 x 96 screen, USB, 2.4 GHz and Bluetooth.

* Keyboard Maintainer: [Umut Çağan DEMİRER](https://github.com/c8dhjp4tyv-bit)
* Hardware Supported: MSI FORGE GK600 TKL WIRELESS (HFD80CP100 = Sonix SN32F299, CH582F radio module)
* Hardware Availability: [MSI](https://www.msi.com/Gaming-Gear/FORGE-GK600-TKL-WIRELESS-SKY)

Make example for this keyboard (after setting up your build environment):

    make msi/gk600_tkl:default

MSI does not publish the stock firmware of this model: it cannot be restored after flashing.

Flashing example for this keyboard:

    make msi/gk600_tkl:default:flash

See the [build environment setup](https://docs.qmk.fm/#/getting_started_build_tools) and the [make instructions](https://docs.qmk.fm/#/getting_started_make_guide) for more information. Brand new to QMK? Start with our [Complete Newbs Guide](https://docs.qmk.fm/#/newbs).

## Keys

* Fn+Q: 2.4 GHz, Fn+W, E, R: Bluetooth 1 to 3. Tap to connect, hold for 3 seconds to pair. The slider selects the mode.
* Fn+Win: locks the Win keys, shown by the Win LED
* Fn+F6: status screen or the GIF in the picture flash

## Bootloader

Enter the bootloader in 2 ways:

* **Bootmagic reset**: Hold down Esc while the keyboard starts
* **Keycode in layout**: Press Fn+Esc
