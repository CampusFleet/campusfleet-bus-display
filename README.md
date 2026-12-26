# CampusFleet bus door display

Firmware for the screen at a bus door. It shows a QR code that changes every 2 seconds; students scan it with the
CampusFleet app to check in to that bus. The display works offline: it keeps time with a DS3231 clock module and
computes each code from a key that only this display and the CampusFleet server know.

The display has no Wi-Fi and no Bluetooth, and the firmware image contains no secret. An engineer sets a display up
over USB from CampusFleet: the server seals the bus key to that one board, and the setup screen only passes the sealed
bytes along. The protocol is specified in [docs/PROTOCOL.md](docs/PROTOCOL.md).

Built with ESP-IDF v5.5 for the ESP32 (ESP32-WROOM-32 DevKit, 4 MB flash).

## Parts

- ESP32 DevKit board (ESP32-WROOM-32, 30 or 38 pins)
- 3.5" SPI screen with an ST7796 controller (480 × 320)
- DS3231 clock module (ZS-042 or similar) with a coin cell (CR2032 or LIR2032)
- Breadboard or a small board to share 3V3 and GND
- About 14 jumper wires (female–female, or what your breadboard needs)
- USB data cable (not a charge-only cable)

## Wiring

This is the pin map the firmware is built with. It is the same as the wiring guide in CampusFleet (website, desktop
app, Staff app); both come from the platform's `src/lib/bus-display/shared/wiring.ts` (wiring version 1).

### Clock module (DS3231)

| Module pin | ESP32 pin | Wire colour | Role |
|---|---|---|---|
| VCC | 3V3 | red | Power (3.3 V) |
| GND | GND | black | Ground |
| SDA | GPIO 21 | blue | Data |
| SCL | GPIO 22 | yellow | Clock line |

Leave SQW and 32K unconnected. Put the coin cell in first: it keeps the time while the bus is switched off. With a
CR2032 (not rechargeable) on a ZS-042 module, remove the small charging diode, or use an LIR2032 cell.

### Screen (ST7796, 3.5" SPI)

| Module pin | ESP32 pin | Wire colour | Role |
|---|---|---|---|
| VCC | 3V3 | red | Power (3.3 V) |
| GND | GND | black | Ground |
| CS | GPIO 25 | orange | Chip select |
| RESET | GPIO 33 | purple | Reset |
| DC/RS | GPIO 27 | green | Data or command |
| SDI (MOSI) | GPIO 23 | blue | Picture data |
| SCK | GPIO 18 | yellow | SPI clock |
| LED | 3V3 | red | Backlight |

Leave SDO (MISO), the touch pins (T_CLK, T_CS, T_DIN, T_DO, T_IRQ) and the SD card pins unconnected. The board has
one 3V3 pin: take 3V3 and GND to the breadboard rails and connect all red and black wires there.

The pins changed from the earlier Arduino firmware: CS moved from GPIO 15 to GPIO 25, DC from GPIO 2 to GPIO 27,
RESET from GPIO 4 to GPIO 33, the backlight (LED) goes to 3V3, and MISO (GPIO 19) is no longer used. No boot
strapping pin (GPIO 0, 2, 5, 12, 15) is used, so the board starts and accepts new firmware normally with everything
connected.

Before you power it on, check that nothing is connected to 5V or VIN, that SDA and SCL are not swapped, and that no
bare wire ends touch each other.

In the bus, power the display from a 12/24 V to 5 V USB adapter (2 A) on the bus supply, solder the wires or use a
screw-terminal board (jumper wires shake loose), and mount the screen where students can hold a phone 20–40 cm from
it, out of direct sun.

## What the screen shows

| Screen | When |
|---|---|
| Door display not set up | No bus key stored yet. Shows the board's device id (MAC) and firmware version. |
| QR code, "Bus" and the bus number, "Scan to check in", a 2-second countdown | Set up and the clock is valid. The QR is redrawn when the 2-second block changes. |
| Clock module not found | The DS3231 does not answer on I2C. The firmware keeps looking every 2 seconds. |
| Clock not set | The DS3231 lost its time (oscillator-stop flag), for example after the coin cell ran out. |
| Saving the key… | A setup is running. |

A red "DEV BUILD" badge is shown on every screen when the firmware trusts the public development key (see
[Security model](#security-model)).

## How setup works

1. An engineer signs in to CampusFleet and opens **Engineer → Bus door displays**: on the website or the desktop app
   in Chrome or Edge (they support Web Serial), or in the CampusFleet Staff app on Android (USB OTG cable).
2. The engineer connects the display's ESP32 by USB, picks the bus and starts the setup.
3. If the board does not run the firmware version CampusFleet pins, the setup screen installs it over USB. It writes
   the bootloader, the partition table and the app only; the NVS partition with the device key and the bus setup is
   kept.
4. The board reports its public key and a one-time nonce. The server makes a new key version for the bus, seals the
   bus key and the current time to that board's key, and the setup screen forwards the sealed envelope. The board
   opens it, sets its clock, stores the key and answers with a proof that it holds the key. Only then does the server
   make the display active; the bus's previous display stops working at once.
5. The setup screen reads the code on the screen over USB and checks it with the server, which records how far the
   display's clock is off.

The setup app never holds the bus key in a readable form. In **Transit settings**, the transport engineer turns on
the "ESP32 door display" check and can limit it to some buses ("Buses that use the door display").

## Security model

- **No secret in the firmware.** The image contains only the server's public seal key. Each board makes its own
  X25519 device key on first start from the hardware random number generator (with the SAR ADC entropy source
  switched on, since the radio is never started) and keeps it in NVS. Firmware updates do not change it.
- **Sealed per board.** The bus key reaches the board in an HPKE (RFC 9180) envelope in Auth mode: only this board's
  private key opens it, and it opens only if the CampusFleet server's seal key made it. A display that trusts another
  server's key, or receives an envelope made for another board, answers `SEAL_INVALID` and changes nothing.
- **No replay.** The envelope contains the board's current nonce, which is new at every start and after every
  setup. An old envelope gets `NONCE_MISMATCH`.
- **Proof before activation.** The board answers with an HMAC proof made from the stored key; the server activates
  the display only when it matches.
- **One key per display.** Every setup makes a new key version for the bus. Removing a display or setting up a new
  one for the bus stops the old key at once.
- **Rolling codes.** A code is `cf://b/<busId>?t=<block>&k=<token>`, with the token an HMAC-SHA256 of the bus id and
  the 2-second block. The server accepts a block within ±3 steps of the display's measured clock, once per student
  per block.
- **Small surface.** No Wi-Fi, no Bluetooth; the only interface is the USB serial link, with strict decoding (fixed
  layouts, length and CRC checks, lines over 512 characters dropped). The firmware never logs or prints the bus key
  or the device key.
- **Development key.** Local builds trust the public development key, whose secret is published so anyone can set
  up such a display; the screen then shows "DEV BUILD". Release builds are made by CI with the production key and
  refuse the development key.

Limits: flash encryption and secure boot are off in 1.0.0, so that CampusFleet can keep installing firmware over USB.
Someone who takes a display and reads its flash can get that bus's key and make valid codes for that bus until the
display is removed or replaced in **Bus door displays**. The `nvs_keys` partition is reserved for NVS encryption in a
later release.

## Build and flash

Install [ESP-IDF v5.5](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32/get-started/) (CI uses v5.5.6), then:

```sh
. ~/esp/esp-idf/export.sh
idf.py set-target esp32
idf.py build
idf.py -p /dev/ttyUSB0 flash      # macOS: /dev/cu.usbserial-*, /dev/cu.wchusbserial-* or /dev/cu.SLAB_USBtoUART
```

The managed components (ST7796 driver, esp_lvgl_port, LVGL 9) are fetched on the first build at the versions in
`dependencies.lock`.

Without a server key setting, the build trusts the public development key and shows "DEV BUILD". To trust a real
server, print its public key in the platform repo and set `CONFIG_CF_SERVER_SEAL_PUBKEY`:

```sh
# in the platform repo
BUS_DISPLAY_SECRET=... node tools/bus-display-seal-key.mjs   # the server's key (43 characters)
node tools/bus-display-seal-key.mjs --dev                     # the development key

# here: either idf.py menuconfig → CampusFleet door display → Trusted server seal public key, or
printf 'CONFIG_CF_SERVER_SEAL_PUBKEY="%s"\n' "<key>" > sdkconfig.server
rm -f sdkconfig
idf.py -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.server" build
```

`CONFIG_CF_SERVER_SEAL_PUBKEY_2` can hold a second trusted key while moving to a new server secret. A malformed key
stops the build.

To flash the release files without ESP-IDF:

```sh
python -m esptool --chip esp32 -b 460800 write_flash \
  0x1000 bootloader.bin 0x8000 partition-table.bin 0x10000 campusfleet-bus-display.bin
```

`idf.py monitor` shows the boot log and the `CF1:` frames. Opening a serial monitor resets most DevKit boards. Do not
run `idf.py erase-flash` on a display in use: it deletes the device key and the bus setup, and the display has to be
set up again.

Options in `idf.py menuconfig` → **CampusFleet door display**: trusted keys, pins (defaults as above), I2C speed
(400 kHz), SPI clock (40 MHz), and screen settings (BGR colour order on, invert off, mirror X off, mirror Y off,
swap X/Y on for landscape). If you change a pin, change `wiring.ts` in the platform as well and bump its
`WIRING_VERSION`.

## Host tests

`components/cf_core` (framing, messages, HPKE, rolling codes, clock maths) has no ESP-IDF dependency other than
mbedtls, so it is tested on a PC with clang, AddressSanitizer and UndefinedBehaviorSanitizer, against ESP-IDF's
mbedtls in its default configuration:

```sh
export IDF_PATH=~/esp/esp-idf      # only components/mbedtls/mbedtls is used
cmake -S test/host -B build-host -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++
cmake --build build-host
ctest --test-dir build-host --output-on-failure
```

The tests cover RFC 9180 A.1.3 (Auth mode, X25519, HKDF-SHA256, AES-128-GCM), RFC 7748 and RFC 5869 vectors, every
item in `docs/test-vectors/provision-v1.json` (the file the platform generates: envelope, plaintext, bus key, proof,
codes, and every frame, with the board's frames re-encoded byte for byte), and 200,000 random and mutated inputs into
every decoder and the line reader. `test/host/gen_vectors.py` turns the JSON into a C header at build time.

## Releases

1. Add the changes to `CHANGELOG.md` and set the new version in `version.txt` (for example `1.1.0`). Merge to `main`.
2. Tag the commit and push the tag: `git tag v1.1.0 && git push origin v1.1.0`.
3. CI (`.github/workflows/firmware.yml`) checks that the tag matches `version.txt` and that the repository variable
   `CF_SERVER_SEAL_PUBKEY` is set and is not the development key, builds with the production key, and publishes a
   GitHub Release with `bootloader.bin`, `partition-table.bin`, `campusfleet-bus-display.bin`, `SHA256SUMS` and
   `manifest.json` (version, chip, ESP-IDF version, file offsets, sizes and SHA-256, wiring version, server key).
4. In the platform repo, open a pull request that sets `BUS_DISPLAY_FIRMWARE` in `src/lib/bus-display/firmware.ts`
   to the `version` and `files` from `manifest.json`. CampusFleet installs only that pinned release and refuses a
   download whose size or SHA-256 differs. Displays get the new firmware the next time an engineer sets them up.

Pull requests and pushes to `main` run the host tests and a development-key build. The release build uses the
`espressif/idf:v5.5.6` image and the component versions in `dependencies.lock`.

## Troubleshooting

- **The setup screen says the board did not answer.** Use a USB data cable, close other programs that hold the
  serial port (`idf.py monitor`, Arduino IDE), and check the board's power light. On Windows, install the driver for
  the board's USB chip (CP210x or CH340). Press EN on the board and try again.
- **"Clock module not found".** Check VCC → 3V3, GND → GND, SDA → GPIO 21 and SCL → GPIO 22 (not swapped). The
  module must answer at I2C address 0x68.
- **"Clock not set".** The clock module lost its time, usually because the coin cell is empty or missing. Fit a new
  cell and set the display up again (setup sets the clock).
- **Coin cell runs flat or swells.** ZS-042 modules charge the cell through a diode and resistor. With a CR2032,
  remove that diode (or the resistor next to it), or use a rechargeable LIR2032.
- **Wrong colours or orientation.** Red and blue swapped: turn off "Panel uses BGR colour order". White shown as
  black: turn on "Invert colours". Mirror image: toggle "Mirror X". Upside down: turn on both "Mirror X" and "Mirror Y".
  These are build options (`idf.py menuconfig` → CampusFleet door display → Screen), so a panel that needs other
  values than the defaults needs its own build; tell the developer which module you use.
- **Codes are refused or the check says the clock is off.** Set the display up again; it sets the clock. If it keeps
  drifting, replace the clock module.
- **"DEV BUILD" on the screen, or "The board refused the key".** The firmware trusts another server's key (for
  example the development key). In the setup screen choose **Reinstall the firmware** so the released firmware
  replaces it, then set the display up.

## Project layout

| Path | Contents |
|---|---|
| `main/` | Application: serial link (`serial_link`, `requests`), NVS storage (`store`), device key (`device`), DS3231 (`rtc_ds3231`, `timekeeper`), screen and UI (`display`, `ui`, `fonts/`), `Kconfig.projbuild` |
| `components/cf_core/` | Protocol, crypto and clock maths in C with mbedtls only |
| `test/host/` | Host tests (CMake, clang, sanitizers) |
| `docs/` | Protocol specification and shared test vectors |
| `tools/release_manifest.py` | Builds `SHA256SUMS` and `manifest.json` for a release |
| `partitions.csv` | nvs 0x9000 (24 KB), phy_init 0xF000, factory app 0x10000 (1984 KB), nvs_keys 0x200000 |

## License

MIT, see [LICENSE](LICENSE). The bundled glyphs in `main/fonts/` come from Montserrat (SIL Open Font License 1.1).
