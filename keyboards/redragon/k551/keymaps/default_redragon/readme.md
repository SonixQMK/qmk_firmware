# Redragon K551 Stock-Style Keymap

This keymap mirrors the Fn shortcuts and lighting controls of the stock Redragon firmware.

## Multimedia Keys

| Shortcut | Action            |
|----------|-------------------|
| Fn+F1    | Open media player |
| Fn+F2    | Volume down       |
| Fn+F3    | Volume up         |
| Fn+F4    | Mute              |
| Fn+F5    | Stop              |
| Fn+F6    | Previous track    |
| Fn+F7    | Play/Pause        |
| Fn+F8    | Next track        |
| Fn+F9    | Email             |
| Fn+F10   | Browser home      |
| Fn+F11   | Calculator        |
| Fn+F12   | Search            |

## Keyboard and Lighting Controls

| Shortcut        | Action                                                 |
|-----------------|--------------------------------------------------------|
| Fn+Windows      | Lock or unlock the Windows and Menu keys               |
| Fn+`-` / Fn+`=` | Decrease or increase the animation speed (4 levels)    |
| Fn+Up / Fn+Down | Increase or decrease the brightness                    |
| Fn+Left         | Reverse the animation direction                        |
| Fn+Right        | Switch to the next color                               |
| Fn+`~`          | Show or edit the per-key custom colors                 |
| Fn+Print Screen | Reset the lighting and custom colors to their defaults |
| Fn+Escape       | Enter the bootloader                                   |

Fn+Right cycles through red, orange, yellow, green, cyan, blue, purple, and violet.

## Lighting Modes

Each of these keys cycles through three lighting modes. The QMK effects approximate the stock Redragon modes.

| Shortcut     | Redragon mode        | QMK effect                          | Reversible |
|--------------|----------------------|-------------------------------------|------------|
| Fn+Insert    | The Trial of Light   | `RGB_MATRIX_CYCLE_ALL`              | Yes        |
|              | Breathing            | `RGB_MATRIX_BREATHING`              |            |
|              | Normally On          | `RGB_MATRIX_SOLID_COLOR`            |            |
| Fn+Home      | Ripple Graff         | `RGB_MATRIX_MULTISPLASH`            |            |
|              | Pass Without Trace   | `RGB_MATRIX_SOLID_REACTIVE_SIMPLE`  |            |
|              | Coastal              | Per-key custom colors               |            |
| Fn+Page Up   | Hurricane            | `RGB_MATRIX_PIXEL_FRACTAL`          |            |
|              | Accumulate           | `RGB_MATRIX_CYCLE_SPIRAL`           | Yes        |
|              | Digital Times        | `RGB_MATRIX_STARLIGHT_SMOOTH`       |            |
| Fn+Delete    | Go With The Stream   | `RGB_MATRIX_CYCLE_LEFT_RIGHT`       | Yes        |
|              | Clouds Fly           | `RGB_MATRIX_RAINBOW_MOVING_CHEVRON` | Yes        |
|              | Winding Paths        | `RGB_MATRIX_CYCLE_PINWHEEL`         | Yes        |
| Fn+End       | Flowers Blooming     | `RGB_MATRIX_FLOWER_BLOOMING`        | Yes        |
|              | Snow Winter Jasmine  | `RGB_MATRIX_CYCLE_UP_DOWN`          | Yes        |
|              | Swift Action         | `RGB_MATRIX_STARLIGHT`              |            |
| Fn+Page Down | Both Ways            | `RGB_MATRIX_BAND_VAL`               | Yes        |
|              | Surmount             | `RGB_MATRIX_HUE_BREATHING`          |            |
|              | Fast and the Furious | `RGB_MATRIX_CYCLE_OUT_IN`           | Yes        |

Go with the Stream is the default mode. Reversible effects are wrapped in `rgb_matrix_user.inc` so that Fn+Left can change their direction.

## Per-Key Custom Colors

The Coastal mode shows a layout in which each key has its own color. By default, WASD and the arrow keys are lit red.

1. Press Fn+`~` to switch to Coastal.
2. Press Fn+`~` again to start editing. The Num Lock, Caps Lock, and Scroll Lock indicators flash, and the `~` key shows the selected color.
3. Press Fn+Right to choose the next color. The choices are the eight colors listed above, followed by off.
4. Press any key to give it the selected color. Key presses are not sent to the computer while editing. The Fn key also takes the selected color whenever it is pressed.
5. Press Fn+`~` to save the layout and stop editing.

While editing, Fn+Up and Fn+Down still adjust the brightness. Switching to another lighting mode also saves the layout. The colors are stored on the keyboard and remain after it is unplugged.
