Board support for building with the Adafruit nRF52 Arduino core (1.7.0):
- copy variant.h/.cpp to variants/wio_tracker_l1_eink/ (from Meshtastic, GPL-3.0)
- copy nrf52840_s140_v7.ld to cores/nRF5/linker/
- append boards_entry.txt to boards.txt
- platform.local.txt: points at a system arm-none-eabi-gcc and CMSIS headers (edit paths)
- library: RadioLib 8.x
