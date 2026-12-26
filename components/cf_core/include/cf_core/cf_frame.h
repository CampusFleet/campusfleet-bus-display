/*
 * Serial frames: one per line, "CF1:" + base64url(type || length16 || payload || crc32) + "\n".
 * docs/PROTOCOL.md "Serial link". Pure C.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CF_FRAME_PREFIX "CF1:"
#define CF_FRAME_PREFIX_LEN 4
/** Longest accepted line, not counting the "\n" and an optional "\r" before it. */
#define CF_MAX_LINE_CHARS 512
#define CF_MAX_PAYLOAD 300
/** type (1) + length (2) + crc32 (4) */
#define CF_FRAME_OVERHEAD 7
/** Most bytes a line of CF_MAX_LINE_CHARS can decode to. */
#define CF_MAX_FRAME_BYTES (((CF_MAX_LINE_CHARS - CF_FRAME_PREFIX_LEN) * 3) / 4)
/** Longest line cf_frame_encode_line writes, including the "\n" ("CF1:" + 410 + 1). */
#define CF_MAX_ENCODED_LINE 415

typedef enum {
    CF_FRAME_OK = 0,
    CF_FRAME_ERR_TOO_LONG, /* more than CF_MAX_LINE_CHARS: type unreadable */
    CF_FRAME_ERR_BASE64,   /* not strict base64url: type unreadable */
    CF_FRAME_ERR_LENGTH,   /* shorter than 7 bytes, payload over 300 or length mismatch */
    CF_FRAME_ERR_CRC,
} cf_frame_err_t;

typedef struct {
    cf_frame_err_t err;
    /** Frame type, or -1 when the type byte is not readable (then the board ignores the line). */
    int type;
    size_t payload_len;
    uint8_t payload[CF_MAX_PAYLOAD];
} cf_frame_t;

/**
 * Parses one line (without its "\n"; a trailing "\r" is ignored).
 * Returns false when the line is not a frame at all (boot or log text). Otherwise returns true and fills `out`:
 * out->err == CF_FRAME_OK for a good frame, else the reason and out->type when it is readable.
 */
bool cf_frame_decode_line(const char *line, size_t len, cf_frame_t *out);

/** Writes one frame as a full line ("CF1:...\n"). Fails for a payload over CF_MAX_PAYLOAD or a short buffer. */
bool cf_frame_encode_line(uint8_t type, const uint8_t *payload, size_t len, char *out, size_t out_cap, size_t *out_len);

/**
 * Splits a byte stream into lines. A line longer than CF_MAX_LINE_CHARS + 1 characters (room for a "\r") is
 * dropped up to the next "\n", so a noisy port cannot grow memory. Same rules as createLineSplitter in protocol.ts.
 */
typedef struct {
    char buf[CF_MAX_LINE_CHARS + 1];
    size_t len;
    bool dropping;
    bool ready;
} cf_line_reader_t;

void cf_line_reader_init(cf_line_reader_t *r);

/**
 * Feeds one byte. Returns true when a line is complete: *line / *len point into the reader (no "\n") and stay
 * valid until the next call.
 */
bool cf_line_reader_push(cf_line_reader_t *r, uint8_t byte, const char **line, size_t *len);

#ifdef __cplusplus
}
#endif
