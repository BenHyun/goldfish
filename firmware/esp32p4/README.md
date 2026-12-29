# Goldfish on the Guition JC1060P470C_I_W_Y

An experimental port to a 7" ESP32-P4 board: 1024x600 touch screen (JD9165,
GT911), OV02C10 camera. The app is `../src/app`, the same code the RP2350 board
and the simulator run; this folder is an ESP-IDF project with the hardware.

The app has its own layout for the wide panel (`GOLDFISH_WIDE`): 512x300,
doubled to fill all 1024x600 pixels. Content is on the left, buttons on the
right. The simulator shows it when built with `-DGOLDFISH_WIDE`.

It also reads and shows seeds as **dot plates**: a blank 50 mm metal plate with
one punched dot for each bit of a word's number, twelve words to a plate. Back
up, Dot plate shows where to punch; Load mnemonic, Dot plate takes a photo, reads
it and lets you correct single dots on the photo. The layout is Kern's "blank
plate", so either device reads the other's. The code is `../src/app/ui_plate.inc`
(`GOLDFISH_PLATE`; the simulator needs `components/seed_plate`,
`components/dice_detect` and `components/dot_qr/blob_grid.c` with it).

**Metal plates** sold for seeds, with a square for each bit, work too: 12 or 24
rows, twelve columns from 2048 to 1 or from 1 to 2048. Back up, Metal plate shows
which squares to mark, and Load mnemonic, Metal plate reads a photo of one. The
code is `../src/app/ui_grid.inc`.

New seed also takes a **dice photo**: 50 loose dice are read at once, each
number is shown on the photo, and every die can be compared and corrected one by
one. The rolls count row by row from the top left and make the same seed as
tapping them in would. 24 words take two photos. The code is
`../src/app/ui_dice.inc`.

**Test seeds only for now.** What differs from the RP2350 board:

- The board has a Wi-Fi and Bluetooth chip, an ESP32-C6. The firmware holds it
  in reset from the first thing it does until the power goes, and no radio code
  is compiled. Between power-on and that moment (the bootloader) the chip runs
  whatever is on it.
- The ESP32-P4 has a USB serial and JTAG port in hardware, and JTAG can read
  RAM. It stays on, so that the board can be flashed at any time: with a seed
  loaded, plug it into a charger or power bank, not a computer.
  `CONFIG_GOLDFISH_USB_OFF=y` disconnects it at start instead. Either way the
  firmware prints nothing, crashes included.
- This isn't a lock on the chip. Whoever has the board in hand while a seed is
  loaded can restart it into the ROM's download mode with its BOOT and RESET
  buttons, and what was in the external RAM may still be readable then. Forget
  the seed or unplug the board (and its battery) before leaving it.
- Part of the app's memory is in the external PSRAM chip. Unplugging
  clears it. No seed is ever written to flash. One thing can be: the code of
  the calculator cover, below, and only while the cover is on.

It needs chip revision v3.x. Guition fits two different panels: if the screen
stays blank, try `CONFIG_GOLDFISH_OLD_PANEL`.

## Calculator cover

Home, Calculator cover: the board then starts as a working calculator, which
also takes the screensaver's place. A code of 4 to 9 digits, typed on its own
and followed by `=`, opens Goldfish. It is off until a code is chosen.

It hides what the device is from someone who glances at it or tries it. It
doesn't protect anything: the code is in flash, unencrypted, and a seed that is
loaded stays loaded behind the calculator.

The code has a sector of its own (`cover` in `partitions.csv`), which flashing
doesn't touch. If it is forgotten, flash the bundle `./bundle.sh` makes with
`reset-cover` (the workflow uploads it as `goldfish-guition-7-reset-cover`): the
same firmware, and a blank for that sector. `esptool erase-region 0x610000
0x1000` does it too.

## Together with Kern

`sdkconfig.dual` makes the build that shares the board with the 7" port of
[Kern](https://github.com/BenHyun/Kern): Kern starts first and offers the choice,
and any restart leads back to it. Only the app is used, signed and put in the
third app slot by Kern's `scripts/bundle_dual.sh`:

```bash
idf.py -B build-dual -D SDKCONFIG=build-dual/sdkconfig \
    -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.dual" build
```

## Build

ESP-IDF v6.1.1:

```bash
git submodule update --init --recursive
cd firmware/esp32p4
idf.py build
./bundle.sh build firmware-guition-7
```

`.github/workflows/esp32p4.yml` does the same and uploads the bundle. Flash it
with `idf.py flash`, with esptool (see `bundle.sh`), or with a web flasher that
takes a ZIP with a `flasher_args.json`.

If the flasher can't connect, hold BOOT while plugging the board in. A build
with `CONFIG_GOLDFISH_USB_OFF=y` needs that, or Update firmware on Home, then
Restart, every time; unplug the board once after flashing.

## Where the hardware code comes from

- Panel tables, camera streaming, `components/bus_timeout`, the camera's image
  tuning: [Kern](https://github.com/odudex/kern) and its Guition 7" port, MIT,
  see `LICENSE-kern`.
- `components/k_quirc`: [Kern's QR decoder](https://github.com/odudex/k_quirc),
  MIT, in place of `../lib/quirc`. It reads codes with a shadow over them; it
  stops at version 27 (125x125 modules).
- `components/dot_qr`: Kern's reader of SeedQRs marked as one dot a module or
  punched as dents in metal, MIT, see `LICENSE-kern`. It runs on the second
  core, as one look can take longer than several frames.
- `components/dice_detect`: Kern's dice reader, MIT, see `LICENSE-kern`.
- `components/seed_plate`: Kern's reader of metal plates, MIT, see
  `LICENSE-kern`.
- `components/esp_lcd_jd9165`, `components/esp_cam_ov02c10`: Espressif's and
  Guition's drivers as adapted there, Apache-2.0 (in their headers).
