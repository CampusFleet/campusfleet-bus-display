# Changelog

## 1.0.0 (2026-12-26)

First release of the ESP-IDF firmware, replacing the Arduino sketch.

- Setup over USB from CampusFleet (protocol v1, docs/PROTOCOL.md): HELLO/INFO, PROVISION/PROVISIONED,
  STATUS/STATUS_REPLY and ERROR frames on UART0 at 115200.
- Per-display bus keys sealed to the board with HPKE (RFC 9180, Auth mode, X25519, HKDF-SHA256, AES-128-GCM).
  No secret in the firmware image; the old shared master key and the Wi-Fi time sync are removed.
- Device key made on the board from the hardware random number generator, kept in NVS across updates.
- DS3231 clock set at setup on a whole-second boundary; system clock follows the module at boot and every
  10 minutes; oscillator-stop detection.
- 480 × 320 ST7796 screen with LVGL 9: QR code with a 2-second countdown, setup and clock status screens,
  "DEV BUILD" badge when the development key is trusted.
- New pin map (wiring version 1): CS GPIO 25, DC GPIO 27, RESET GPIO 33, backlight on 3V3; no strapping pins.
- Host tests with sanitizers against RFC 9180 and the shared test vectors; CI release with SHA256SUMS and manifest.json.
