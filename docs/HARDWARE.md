# Waveshare ESP32-S3-CAN-2CH

| Port | CAN controller | ESP32-S3 pins | Termination |
| --- | --- | --- | --- |
| CAN_1 / J6 | On-chip TWAI | TX 15, RX 16 | H3 / R23, 120 Ω |
| CAN_2 / J7 | XINLUDA XL2515QF20, Y3 16 MHz | CS 17, INT 18, SCK 21, MOSI 41, MISO 42 | H4 / R30, 120 Ω |

Both connectors carry differential Classical CAN. The transceivers at U8 and U10 use 5 V VCC, 3.3 V VIO and an isolated SGND domain shared between channels. The public schematic gives their pinout but omits orderable part numbers. Confirm markings on your board if the exact part is needed. The firmware uses default 500 kbit/s on CAN 1 and 125 kbit/s on CAN 2. The controller interfaces support extended, standard and remote frames. CAN FD, single-wire GMLAN and fault-tolerant CAN require different hardware.

Use USB-C for bench power or 7–36 V DC at the board's dedicated power terminal, observing its marked polarity. Use the silkscreen to identify H/L and termination jumpers. ESP32 logic ground and isolated SGND are different nets.

- [Waveshare board and wiring documentation](https://docs.waveshare.com/ESP32-S3-CAN-2CH)
- [Official schematic](https://github.com/waveshareteam/ESP32-S3-CAN-2CH/blob/main/hardware/schematics/ESP32-S3-CAN-2CH.pdf)
- [Waveshare Arduino examples and ESP-IDF BSP](https://github.com/waveshareteam/ESP32-S3-CAN-2CH/tree/main/examples)
- [XL2515 controller data sheet](https://datasheet.lcsc.com/lcsc/2209061800_XINLUDA-XL2515QF20_C5121692.pdf)
- [Espressif TWAI driver](https://docs.espressif.com/projects/esp-idf/en/v4.4.7/esp32s3/api-reference/peripherals/twai.html)
