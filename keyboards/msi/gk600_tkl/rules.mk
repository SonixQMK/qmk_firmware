# The CH582F radio module, driven through QMK's Bluetooth driver API. Also carries the 2.4 GHz mode.
BLUETOOTH_ENABLE = yes
BLUETOOTH_DRIVER = custom
SRC += ch582.c

QUANTUM_PAINTER_ENABLE = yes
QUANTUM_PAINTER_DRIVERS += st7735_spi
SRC += display.c gif.c power.c font_small.qff.c font_big.qff.c
