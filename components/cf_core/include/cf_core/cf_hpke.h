/*
 * HPKE (RFC 9180), the one suite the door display uses:
 *   mode Auth (0x02), DHKEM(X25519, HKDF-SHA256) (0x0020), HKDF-SHA256 (0x0001), AES-128-GCM (0x0001), single shot.
 * mbedtls only (Curve25519 via mbedtls_ecp / mbedtls_ecdh, HKDF via mbedtls_md_hmac, AES-GCM via mbedtls_gcm).
 * The board only opens; seal and the sender setup exist for host tests.
 *
 * `rng` feeds mbedtls' scalar blinding (required by mbedtls 3); results do not depend on it.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CF_HPKE_NPK 32 /* X25519 public key and enc */
#define CF_HPKE_NSK 32
#define CF_HPKE_NK 16
#define CF_HPKE_NN 12
#define CF_HPKE_NT 16
#define CF_HPKE_NH 32
#define CF_HPKE_MODE_AUTH 0x02

typedef int (*cf_rng_fn)(void *ctx, unsigned char *out, size_t len);

typedef struct {
    uint8_t shared_secret[CF_HPKE_NH];
    uint8_t key[CF_HPKE_NK];
    uint8_t base_nonce[CF_HPKE_NN];
    uint8_t exporter_secret[CF_HPKE_NH];
} cf_hpke_context_t;

/** HKDF-Extract (RFC 5869). An empty salt means HashLen zero bytes. */
bool cf_hkdf_extract(const uint8_t *salt, size_t salt_len, const uint8_t *ikm, size_t ikm_len, uint8_t prk[32]);

/** HKDF-Expand (RFC 5869), len <= 255 * 32. */
bool cf_hkdf_expand(const uint8_t prk[32], const uint8_t *info, size_t info_len, uint8_t *out, size_t len);

/** X25519(sk, 9): the public key for a 32-byte private key (RFC 7748, little-endian). */
bool cf_x25519_public(const uint8_t sk[32], uint8_t pk[32], cf_rng_fn rng, void *rng_ctx);

/** X25519(sk, pk). Fails for an invalid or small-order public key and for an all-zero result. */
bool cf_x25519(const uint8_t sk[32], const uint8_t pk[32], uint8_t out[32], cf_rng_fn rng, void *rng_ctx);

/** RFC 9180 §7.1.3 DeriveKeyPair for X25519. */
bool cf_hpke_derive_keypair(const uint8_t *ikm, size_t ikm_len, uint8_t sk[32], uint8_t pk[32], cf_rng_fn rng,
                            void *rng_ctx);

/**
 * AuthDecap + KeySchedule (receiver). `pkR` is the receiver's public key when the caller already has it, else NULL
 * (it is then computed from skR).
 */
bool cf_hpke_setup_auth_receiver(const uint8_t enc[CF_HPKE_NPK], const uint8_t skR[32], const uint8_t *pkR,
                                 const uint8_t pkS[32], const uint8_t *info, size_t info_len, cf_hpke_context_t *ctx,
                                 cf_rng_fn rng, void *rng_ctx);

/** AuthEncap + KeySchedule (sender) with the ephemeral key from DeriveKeyPair(ikmE). Tests only. */
bool cf_hpke_setup_auth_sender(const uint8_t pkR[32], const uint8_t skS[32], const uint8_t *info, size_t info_len,
                               const uint8_t *ikmE, size_t ikmE_len, uint8_t enc[CF_HPKE_NPK], cf_hpke_context_t *ctx,
                               cf_rng_fn rng, void *rng_ctx);

/**
 * Single-shot Auth-mode open of `envelope` = enc[32] || ciphertext (with its 16-byte tag).
 * Writes envelope_len - 48 bytes to `pt`. False when it does not authenticate (pt is then zeroed).
 */
bool cf_hpke_open_auth(const uint8_t *envelope, size_t envelope_len, const uint8_t skR[32], const uint8_t *pkR,
                       const uint8_t pkS[32], const uint8_t *info, size_t info_len, const uint8_t *aad, size_t aad_len,
                       uint8_t *pt, size_t pt_cap, size_t *pt_len, cf_rng_fn rng, void *rng_ctx);

/** Single-shot Auth-mode seal; writes enc || ciphertext || tag. Tests only (`ikmE` fixes the ephemeral key). */
bool cf_hpke_seal_auth(const uint8_t pkR[32], const uint8_t skS[32], const uint8_t *info, size_t info_len,
                       const uint8_t *aad, size_t aad_len, const uint8_t *pt, size_t pt_len, const uint8_t *ikmE,
                       size_t ikmE_len, uint8_t *out, size_t out_cap, size_t *out_len, cf_rng_fn rng, void *rng_ctx);

#ifdef __cplusplus
}
#endif
