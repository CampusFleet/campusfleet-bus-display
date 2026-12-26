# Door display setup protocol (v1)

How the CampusFleet platform, the setup screen (website / desktop app / CampusFleet Staff app) and the display
firmware talk to each other. Byte layouts here are normative: the platform (`platform/src/lib/bus-display/`) and the
firmware (`components/cf_core/`) both implement them and both test against `docs/test-vectors/`.

## Who holds what

| Secret | Where it lives | Who can read it |
|---|---|---|
| `BUS_DISPLAY_SECRET` (server env, ≥ 32 bytes) | Vercel env | the server |
| Seal key pair `(skS, pkS)` = HPKE `DeriveKeyPair(HKDF(secret, "campusfleet/bus-display/seal/v1"))` | derived on the server | server (`skS`); `pkS` is public and compiled into the firmware |
| Display key master = `HKDF(secret, "campusfleet/bus-display/key-master/v1")` | derived on the server | the server |
| Bus key = first 16 bytes of `HMAC-SHA256(master, "CFLEET-DISPLAY-KEY:v1:<busId>:<keyVersion>")` | derived on demand, never stored | server; the one display it was sealed to |
| Device key pair `(skR, pkR)` (X25519) | generated on the board at first boot, NVS | the board (`skR`); `pkR` is sent to the server |

HKDF here is HKDF-SHA256 (RFC 5869) with an empty salt and L = 32. The setup screen only forwards opaque bytes:
it never holds the bus key in a readable form.

## Rolling code (unchanged for students)

- `keyHex` = lowercase hex of the 16-byte bus key (32 ASCII characters, used as the HMAC key bytes).
- `block` = `floor(unixSeconds / 2)`.
- `token` = uppercase hex of the first 8 bytes of `HMAC-SHA256(keyHex, "CFLEET:<busId>:<block>")`.
- QR text: `cf://b/<busId>?t=<block>&k=<token>`. `busId` is `buses.id` (not the bus number).

The server accepts a block within ±3 steps of `now + clock_offset_ms` (the offset is measured when an engineer
sets up or checks the display). Single use per student per block (Redis), as before.

## Serial link

- UART0 through the board's USB chip, 115200 8N1. The host does not change DTR/RTS after opening the port.
- One frame per line: `"CF1:" + base64url(frame) + "\n"` (no padding; a `\r` before `\n` is ignored).
  Other lines are boot or log text and are ignored by both sides. Lines longer than 512 characters are dropped.
- `frame = type (1) || length (2, big-endian) || payload (length) || crc32 (4, big-endian)`.
  CRC-32 is the zlib/IEEE polynomial over `type || length || payload`. Payload ≤ 300 bytes.
- A frame with a bad CRC, bad base64url or a length that does not match is answered with `ERROR BAD_FRAME`
  when the type byte is readable, else ignored. Every field below has a fixed size or a length prefix with a maximum
  (1 byte; 2 bytes for the PROVISION envelope).
- Integers are big-endian unsigned unless noted. `firmwareVersion` and `busNumber` are ASCII `[0-9A-Za-z .-]`;
  `code` and the ERROR `message` are printable ASCII (0x20–0x7E).

### Messages

| Type | Name | Direction | Payload |
|---|---|---|---|
| `0x01` | HELLO | host → board | `hostNonce[16]` |
| `0x81` | INFO | board → host | see below |
| `0x02` | PROVISION | host → board | `elapsedMs u16` · `envelopeLen u16` · `envelope[envelopeLen]` |
| `0x82` | PROVISIONED | board → host | see below |
| `0x03` | STATUS | host → board | `hostNonce[16]` |
| `0x83` | STATUS_REPLY | board → host | see below |
| `0x7F` | ERROR | board → host | `requestType u8` · `errorCode u8` · `messageLen u8 (≤ 80)` · `message` |

INFO (`0x81`):

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | `protocol` = 1 |
| 1 | 1 | `chip` (`esp_chip_model_t`: 1 = ESP32, 2 = ESP32-S2, 9 = ESP32-S3, 5 = ESP32-C3) |
| 2 | 2 | `chipRevision` (major × 100 + minor) |
| 4 | 6 | `mac` (base MAC from eFuse) |
| 10 | 32 | `devicePublicKey` (X25519, RFC 7748 encoding) |
| 42 | 16 | `deviceNonce` (new at every boot and after every successful PROVISION) |
| 58 | 16 | `hostNonce` (copied from HELLO) |
| 74 | 1 | `flags` (below) |
| 75 | 4 | `busId` (0 = not set up) |
| 79 | 4 | `keyVersion` (0 = not set up) |
| 83 | 8 | `timeMs` (board's unix time in ms; 0 when the clock is not valid) |
| 91 | 1 | `firmwareLen` (1–31) |
| 92 | n | `firmwareVersion` (e.g. `1.0.0`) |
| 92+n | 1 | `busNumberLen` (0–15) |
| 93+n | m | `busNumber` |

Flags: bit 0 set up (has a bus key), bit 1 clock module found, bit 2 clock time valid, bit 3 screen started.

PROVISIONED (`0x82`): `provisionId[16]` · `busId u32` · `keyVersion u32` · `proof[16]` · `timeMs u64` · `flags u8` ·
`deviceNonce[16]` (the next nonce). 65 bytes.

STATUS_REPLY (`0x83`): `hostNonce[16]` · `flags u8` · `busId u32` · `keyVersion u32` · `timeMs u64` ·
`temperatureCx100 i16` (`0x8000` = unknown) · `codeLen u8 (≤ 96)` · `code` (the QR text shown now).

Error codes: 1 `BAD_FRAME`, 2 `UNSUPPORTED`, 3 `BAD_PAYLOAD`, 4 `SEAL_INVALID` (not made by the CampusFleet server
for this board, or damaged), 5 `NONCE_MISMATCH` (made for an earlier connection), 6 `STORAGE`, 7 `CLOCK`
(clock module missing or not writable), 8 `BUSY`.

## Envelope (server → board, sealed)

HPKE (RFC 9180) mode **Auth** (`0x02`), KEM `DHKEM(X25519, HKDF-SHA256)` (`0x0020`), KDF `HKDF-SHA256` (`0x0001`),
AEAD `AES-128-GCM` (`0x0001`), single-shot (sequence 0). Recipient `pkR` = the board's key, sender `skS` = the
server seal key, `info` = `campusfleet/bus-display/provision/v1`, `aad` = empty.
Wire format: `enc[32] || ciphertext` (ciphertext includes the 16-byte GCM tag).

Plaintext:

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | `format` = 1 |
| 1 | 16 | `provisionId` (the `bus_displays.id` UUID bytes) |
| 17 | 16 | `deviceNonce` (must equal the board's current nonce) |
| 33 | 4 | `busId` |
| 37 | 4 | `keyVersion` (≥ 1) |
| 41 | 16 | `busKey` |
| 57 | 8 | `serverTimeMs` |
| 65 | 1 | `stepSeconds` = 2 |
| 66 | 1 | `busNumberLen` (1–15) |
| 67 | n | `busNumber` |

The board tries each trusted server public key compiled into the firmware. On success it: checks `format`, the
nonce, the lengths; checks that the clock module answers (else `ERROR CLOCK`, nothing changed); sets the clock to
`serverTimeMs + min(elapsedMs, 10000) + its own processing time`; stores the bus key (NVS, one commit); then replies
PROVISIONED with

`proof` = first 16 bytes of `HMAC-SHA256(keyHex, "CFLEET-ACK:" + hex(provisionId) + ":" + busId + ":" + keyVersion)`

(`hex` lowercase, 32 characters). The server checks the proof before it makes the display active, so a display is
only active once the board shows it holds the right key.

## Setup sequence

1. Host sends HELLO every 500 ms until INFO (8 s). No INFO, or a `firmwareVersion` other than the one pinned by the
   platform → install the pinned firmware, then HELLO again.
2. `POST /api/engineer/bus-displays/provision` with the INFO fields → `{ provisionId, envelope, keyVersion, busNumber }`.
3. PROVISION (with the time since step 2 answered) → PROVISIONED. The host checks `provisionId`, `busId`, `keyVersion`.
4. `POST /api/engineer/bus-displays/<provisionId>/confirm { proof, deviceTimeMs }` (`proof` as 32 hex characters,
   `deviceTimeMs` = PROVISIONED `timeMs`) → the display is active; the bus's previous display (older key version)
   stops working at once.
5. STATUS → `POST /api/engineer/bus-displays/check { code, source: "usb", deviceTimeMs, ageMs }` → clock offset.

## Clock

The DS3231 keeps whole seconds. To set it, the board waits for the next whole second and writes that second (the
DS3231 restarts its count when the seconds register is written). At boot and every 10 minutes the board waits for
the seconds register to change and sets its system time to that second, so the code changes on time to ~10 ms.
A clock that stopped (oscillator-stop flag) is "not valid" until the display is set up again.
