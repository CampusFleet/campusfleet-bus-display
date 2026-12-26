/*
 * Byte helpers for the door display protocol: strict base64url, CRC-32, hex, big-endian integers.
 * Pure C (no ESP-IDF). Same encodings as the platform's shared/bytes.ts (docs/PROTOCOL.md).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Characters needed for `n` bytes in base64url without padding. */
size_t cf_b64url_encoded_len(size_t n);

/** base64url without padding (RFC 4648 §5). Writes cf_b64url_encoded_len(n) characters, no NUL. */
bool cf_b64url_encode(const uint8_t *in, size_t n, char *out, size_t out_cap, size_t *out_len);

/**
 * Strict base64url decode: url alphabet only, no padding, no whitespace, canonical trailing bits.
 * Accepts exactly the strings the platform's fromBase64Url accepts. `out` may be partly written on failure.
 */
bool cf_b64url_decode(const char *text, size_t len, uint8_t *out, size_t out_cap, size_t *out_len);

/** CRC-32 (zlib / IEEE 802.3, reflected polynomial 0xEDB88320). */
uint32_t cf_crc32(const uint8_t *data, size_t len);

/** Lowercase hex; writes 2n characters and a NUL. */
void cf_hex_lower(const uint8_t *in, size_t n, char *out);

/** Uppercase hex; writes 2n characters and a NUL. */
void cf_hex_upper(const uint8_t *in, size_t n, char *out);

/** Hex (either case) to bytes. Fails on odd length, a non-hex character or a short buffer. */
bool cf_hex_decode(const char *hex, size_t len, uint8_t *out, size_t out_cap, size_t *out_len);

/** Unsigned decimal, no leading zeros; writes a NUL. Returns the length (1..20). `out` needs 21 bytes. */
size_t cf_u64_to_dec(uint64_t v, char *out);

/** Constant-time comparison of two equal-length buffers. */
bool cf_ct_equal(const void *a, const void *b, size_t n);

/** Overwrites memory with zeros in a way the compiler does not remove. */
void cf_wipe(void *p, size_t n);

static inline uint16_t cf_get_u16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static inline uint32_t cf_get_u32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static inline uint64_t cf_get_u64(const uint8_t *p)
{
    return ((uint64_t)cf_get_u32(p) << 32) | cf_get_u32(p + 4);
}

static inline void cf_put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static inline void cf_put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static inline void cf_put_u64(uint8_t *p, uint64_t v)
{
    cf_put_u32(p, (uint32_t)(v >> 32));
    cf_put_u32(p + 4, (uint32_t)v);
}

#ifdef __cplusplus
}
#endif
