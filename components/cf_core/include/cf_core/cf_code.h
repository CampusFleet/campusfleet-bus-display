/*
 * Rolling door code and setup proof (docs/PROTOCOL.md "Rolling code", "Envelope"). Pure C + mbedtls HMAC.
 *   keyHex = lowercase hex of the 16-byte bus key (32 ASCII characters, used as the HMAC key bytes)
 *   token  = uppercase hex of HMAC-SHA256(keyHex, "CFLEET:<busId>:<block>")[0..8]
 *   code   = "cf://b/<busId>?t=<block>&k=<token>"
 *   proof  = HMAC-SHA256(keyHex, "CFLEET-ACK:" + hex(provisionId) + ":" + busId + ":" + keyVersion)[0..16]
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CF_KEY_HEX_LEN 32
#define CF_TOKEN_LEN 16
/** Longest code: "cf://b/" + 10 + "?t=" + 20 + "&k=" + 16. */
#define CF_CODE_MAX_LEN 59

/** 32 lowercase hex characters and a NUL. */
void cf_bus_key_hex(const uint8_t bus_key[16], char out[CF_KEY_HEX_LEN + 1]);

/** 16 uppercase hex characters and a NUL. */
bool cf_rolling_token(const char key_hex[CF_KEY_HEX_LEN], uint32_t bus_id, uint64_t block,
                      char out[CF_TOKEN_LEN + 1]);

/** "cf://b/<busId>?t=<block>&k=<token>" with a NUL. */
bool cf_display_code_text(uint32_t bus_id, uint64_t block, const char token[CF_TOKEN_LEN], char *out, size_t cap,
                          size_t *len);

/** block = floor(unix_ms / (1000 * step_seconds)). */
uint64_t cf_block_at(uint64_t unix_ms, uint8_t step_seconds);

/** The code a display with this bus key shows at `unix_ms`. */
bool cf_display_code_at(const uint8_t bus_key[16], uint32_t bus_id, uint64_t unix_ms, uint8_t step_seconds, char *out,
                        size_t cap, size_t *len);

/** PROVISIONED.proof. */
bool cf_setup_proof(const char key_hex[CF_KEY_HEX_LEN], const uint8_t provision_id[16], uint32_t bus_id,
                    uint32_t key_version, uint8_t out[16]);

#ifdef __cplusplus
}
#endif
