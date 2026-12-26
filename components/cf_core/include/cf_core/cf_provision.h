/*
 * The board side of PROVISION up to the point where it changes anything: open the envelope with each trusted server
 * key, then check the plaintext in the order docs/PROTOCOL.md gives (format, nonce, lengths). The clock and NVS steps
 * stay in the firmware. Pure C + mbedtls.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cf_core/cf_hpke.h"
#include "cf_core/cf_msg.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CF_OPEN_OK = 0,
    CF_OPEN_SEAL_INVALID,   /* no trusted key opens it (other server, other board, damaged) -> ERROR SEAL_INVALID */
    CF_OPEN_BAD_PAYLOAD,    /* authentic, but not a v1 plaintext the board accepts -> ERROR BAD_PAYLOAD */
    CF_OPEN_NONCE_MISMATCH, /* authentic, made for an earlier connection -> ERROR NONCE_MISMATCH */
} cf_open_result_t;

typedef struct {
    const uint8_t *keys; /* n x 32-byte X25519 public keys */
    size_t count;
} cf_trusted_keys_t;

/**
 * Opens and checks one envelope. On CF_OPEN_OK, `out` holds the content (with the bus key: wipe it after use) and
 * `*key_index` (if not NULL) the trusted key that opened it. On any other result `out` is zeroed.
 */
cf_open_result_t cf_open_provision_envelope(const uint8_t *envelope, size_t envelope_len, const uint8_t device_sk[32],
                                            const uint8_t device_pk[32], const cf_trusted_keys_t *trusted,
                                            const uint8_t current_nonce[CF_NONCE_LEN], cf_envelope_content_t *out,
                                            size_t *key_index, cf_rng_fn rng, void *rng_ctx);

#ifdef __cplusplus
}
#endif
