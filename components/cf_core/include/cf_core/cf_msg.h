/*
 * Door display protocol v1 messages and the sealed envelope's plaintext (docs/PROTOCOL.md "Messages", "Envelope").
 * Fixed layouts with strict lengths; every decoder rejects trailing or missing bytes. Pure C.
 * Encoders write a frame payload (wrap it with cf_frame_encode_line).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CF_PROTOCOL_VERSION 1
#define CF_NONCE_LEN 16
#define CF_X25519_KEY_LEN 32
#define CF_BUS_KEY_LEN 16
#define CF_PROVISION_ID_LEN 16
#define CF_PROOF_LEN 16
#define CF_MAC_LEN 6
#define CF_MAX_FIRMWARE_LEN 31
#define CF_MAX_BUS_NUMBER_LEN 15
#define CF_MAX_CODE_LEN 96
#define CF_MAX_ERROR_MESSAGE_LEN 80
#define CF_STEP_SECONDS 2
#define CF_ENVELOPE_FORMAT 1
#define CF_HPKE_INFO "campusfleet/bus-display/provision/v1"
/** STATUS_REPLY temperature when the clock module cannot be read (0x8000). */
#define CF_TEMPERATURE_UNKNOWN INT16_MIN

enum {
    CF_MSG_HELLO = 0x01,
    CF_MSG_INFO = 0x81,
    CF_MSG_PROVISION = 0x02,
    CF_MSG_PROVISIONED = 0x82,
    CF_MSG_STATUS = 0x03,
    CF_MSG_STATUS_REPLY = 0x83,
    CF_MSG_ERROR = 0x7F,
};

enum {
    CF_ERR_BAD_FRAME = 1,
    CF_ERR_UNSUPPORTED = 2,
    CF_ERR_BAD_PAYLOAD = 3,
    CF_ERR_SEAL_INVALID = 4,
    CF_ERR_NONCE_MISMATCH = 5,
    CF_ERR_STORAGE = 6,
    CF_ERR_CLOCK = 7,
    CF_ERR_BUSY = 8,
};

enum {
    CF_FLAG_SET_UP = 1 << 0,
    CF_FLAG_CLOCK_FOUND = 1 << 1,
    CF_FLAG_CLOCK_VALID = 1 << 2,
    CF_FLAG_SCREEN = 1 << 3,
};

/** Label text (firmware version, bus number): ASCII [0-9A-Za-z .-]. */
bool cf_label_ok(const char *s, size_t n);

/** Printable ASCII 0x20..0x7E (QR text, error messages). */
bool cf_printable_ok(const char *s, size_t n);

/* ─── HELLO (0x01) and STATUS (0x03): hostNonce[16] ─────────────────────── */

bool cf_nonce_msg_decode(const uint8_t *p, size_t len, uint8_t nonce[CF_NONCE_LEN]);
bool cf_nonce_msg_encode(const uint8_t nonce[CF_NONCE_LEN], uint8_t *out, size_t cap, size_t *len);

/* ─── INFO (0x81) ───────────────────────────────────────────────────────── */

typedef struct {
    uint8_t protocol;
    uint8_t chip;
    uint16_t chip_revision;
    uint8_t mac[CF_MAC_LEN];
    uint8_t device_public_key[CF_X25519_KEY_LEN];
    uint8_t device_nonce[CF_NONCE_LEN];
    uint8_t host_nonce[CF_NONCE_LEN];
    uint8_t flags;
    uint32_t bus_id;
    uint32_t key_version;
    uint64_t time_ms;
    char firmware_version[CF_MAX_FIRMWARE_LEN + 1]; /* 1..31 label characters, NUL-terminated */
    char bus_number[CF_MAX_BUS_NUMBER_LEN + 1];     /* 0..15 label characters, NUL-terminated */
} cf_info_t;

#define CF_INFO_MAX_LEN (92 + CF_MAX_FIRMWARE_LEN + 1 + CF_MAX_BUS_NUMBER_LEN)

bool cf_info_encode(const cf_info_t *m, uint8_t *out, size_t cap, size_t *len);
bool cf_info_decode(const uint8_t *p, size_t len, cf_info_t *m);

/* ─── PROVISION (0x02): elapsedMs u16 · envelopeLen u16 · envelope ──────── */

typedef struct {
    uint16_t elapsed_ms;
    const uint8_t *envelope; /* points into the decoded payload */
    size_t envelope_len;
} cf_provision_t;

bool cf_provision_decode(const uint8_t *p, size_t len, cf_provision_t *m);
bool cf_provision_encode(uint16_t elapsed_ms, const uint8_t *envelope, size_t envelope_len, uint8_t *out, size_t cap,
                         size_t *len);

/* ─── PROVISIONED (0x82), 65 bytes ──────────────────────────────────────── */

typedef struct {
    uint8_t provision_id[CF_PROVISION_ID_LEN];
    uint32_t bus_id;
    uint32_t key_version;
    uint8_t proof[CF_PROOF_LEN];
    uint64_t time_ms;
    uint8_t flags;
    uint8_t device_nonce[CF_NONCE_LEN];
} cf_provisioned_t;

#define CF_PROVISIONED_LEN 65

bool cf_provisioned_encode(const cf_provisioned_t *m, uint8_t *out, size_t cap, size_t *len);
bool cf_provisioned_decode(const uint8_t *p, size_t len, cf_provisioned_t *m);

/* ─── STATUS_REPLY (0x83) ───────────────────────────────────────────────── */

typedef struct {
    uint8_t host_nonce[CF_NONCE_LEN];
    uint8_t flags;
    uint32_t bus_id;
    uint32_t key_version;
    uint64_t time_ms;
    int16_t temperature_cx100;        /* CF_TEMPERATURE_UNKNOWN when not known */
    char code[CF_MAX_CODE_LEN + 1]; /* printable ASCII, NUL-terminated, may be empty */
} cf_status_reply_t;

#define CF_STATUS_REPLY_MAX_LEN (36 + CF_MAX_CODE_LEN)

bool cf_status_reply_encode(const cf_status_reply_t *m, uint8_t *out, size_t cap, size_t *len);
bool cf_status_reply_decode(const uint8_t *p, size_t len, cf_status_reply_t *m);

/* ─── ERROR (0x7F): requestType u8 · errorCode u8 · messageLen u8 · message ─ */

typedef struct {
    uint8_t request_type;
    uint8_t code;
    char message[CF_MAX_ERROR_MESSAGE_LEN + 1]; /* non-printable bytes are shown as '?' when decoding */
} cf_error_t;

#define CF_ERROR_MAX_LEN (3 + CF_MAX_ERROR_MESSAGE_LEN)

/** Like encodeDeviceError: the message is cut to 80 characters, and sent empty if it is not printable ASCII. */
bool cf_error_encode(uint8_t request_type, uint8_t code, const char *message, uint8_t *out, size_t cap, size_t *len);
bool cf_error_decode(const uint8_t *p, size_t len, cf_error_t *m);

/* ─── Envelope plaintext (sealed by the server, opened only by the board) ── */

typedef struct {
    uint8_t provision_id[CF_PROVISION_ID_LEN];
    uint8_t device_nonce[CF_NONCE_LEN];
    uint32_t bus_id;
    uint32_t key_version;
    uint8_t bus_key[CF_BUS_KEY_LEN];
    uint64_t server_time_ms;
    uint8_t step_seconds;
    char bus_number[CF_MAX_BUS_NUMBER_LEN + 1]; /* 1..15 label characters */
} cf_envelope_content_t;

#define CF_ENVELOPE_CONTENT_MIN_LEN 68
#define CF_ENVELOPE_CONTENT_MAX_LEN (67 + CF_MAX_BUS_NUMBER_LEN)

/** Same checks as decodeEnvelopeContent: format 1, exact length, bus number 1..15 label chars, keyVersion >= 1. */
bool cf_envelope_content_decode(const uint8_t *p, size_t len, cf_envelope_content_t *m);
bool cf_envelope_content_encode(const cf_envelope_content_t *m, uint8_t *out, size_t cap, size_t *len);

#ifdef __cplusplus
}
#endif
