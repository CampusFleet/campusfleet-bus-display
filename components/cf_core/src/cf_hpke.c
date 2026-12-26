#include "cf_core/cf_hpke.h"

#include <string.h>

#include "cf_core/cf_bytes.h"
#include "mbedtls/ecdh.h"
#include "mbedtls/ecp.h"
#include "mbedtls/gcm.h"
#include "mbedtls/md.h"

/* RFC 9180 suite ids: KEM 0x0020, KDF 0x0001, AEAD 0x0001. */
static const uint8_t KEM_SUITE[5] = {'K', 'E', 'M', 0x00, 0x20};
static const uint8_t HPKE_SUITE[10] = {'H', 'P', 'K', 'E', 0x00, 0x20, 0x00, 0x01, 0x00, 0x01};
static const uint8_t HPKE_V1[7] = {'H', 'P', 'K', 'E', '-', 'v', '1'};
static const uint8_t ZERO_SALT[CF_HPKE_NH] = {0};

typedef struct {
    const uint8_t *p;
    size_t n;
} part_t;

#define PART(ptr, len) ((part_t){(const uint8_t *)(ptr), (len)})
#define TEXT(s) PART((s), sizeof(s) - 1)

/* HMAC-SHA256(key, parts[0] || parts[1] || ...). */
static bool hmac_parts(const uint8_t *key, size_t key_len, const part_t *parts, size_t count, uint8_t out[32])
{
    const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (md == NULL) {
        return false;
    }
    mbedtls_md_context_t ctx;
    mbedtls_md_init(&ctx);
    int ret = mbedtls_md_setup(&ctx, md, 1);
    if (ret == 0) {
        ret = mbedtls_md_hmac_starts(&ctx, key, key_len);
    }
    for (size_t i = 0; ret == 0 && i < count; i++) {
        if (parts[i].n > 0) {
            ret = mbedtls_md_hmac_update(&ctx, parts[i].p, parts[i].n);
        }
    }
    if (ret == 0) {
        ret = mbedtls_md_hmac_finish(&ctx, out);
    }
    mbedtls_md_free(&ctx);
    if (ret != 0) {
        cf_wipe(out, 32);
    }
    return ret == 0;
}

static bool extract_parts(const uint8_t *salt, size_t salt_len, const part_t *ikm, size_t count, uint8_t prk[32])
{
    if (salt_len == 0) {
        salt = ZERO_SALT;
        salt_len = sizeof ZERO_SALT;
    }
    return hmac_parts(salt, salt_len, ikm, count, prk);
}

/* HKDF-Expand with info = info[0] || info[1] || ... (at most 6 parts). */
static bool expand_parts(const uint8_t prk[32], const part_t *info, size_t count, uint8_t *out, size_t len)
{
    if (len > 255u * CF_HPKE_NH || count > 6) {
        return false;
    }
    uint8_t t[CF_HPKE_NH];
    size_t t_len = 0;
    size_t done = 0;
    bool ok = true;
    for (uint8_t i = 1; ok && done < len; i++) {
        part_t parts[8];
        size_t n = 0;
        parts[n++] = PART(t, t_len);
        for (size_t k = 0; k < count; k++) {
            parts[n++] = info[k];
        }
        parts[n++] = PART(&i, 1);
        ok = hmac_parts(prk, CF_HPKE_NH, parts, n, t);
        t_len = CF_HPKE_NH;
        const size_t chunk = (len - done) < CF_HPKE_NH ? (len - done) : CF_HPKE_NH;
        if (ok) {
            memcpy(out + done, t, chunk);
        }
        done += chunk;
    }
    cf_wipe(t, sizeof t);
    if (!ok) {
        cf_wipe(out, len);
    }
    return ok;
}

bool cf_hkdf_extract(const uint8_t *salt, size_t salt_len, const uint8_t *ikm, size_t ikm_len, uint8_t prk[32])
{
    const part_t parts[1] = {PART(ikm, ikm_len)};
    return extract_parts(salt, salt_len, parts, 1, prk);
}

bool cf_hkdf_expand(const uint8_t prk[32], const uint8_t *info, size_t info_len, uint8_t *out, size_t len)
{
    const part_t parts[1] = {PART(info, info_len)};
    return expand_parts(prk, parts, 1, out, len);
}

/* LabeledExtract(salt, label, ikm) = Extract(salt, "HPKE-v1" || suite || label || ikm) */
static bool labeled_extract(const uint8_t *suite, size_t suite_len, const uint8_t *salt, size_t salt_len,
                            part_t label, part_t ikm, uint8_t prk[32])
{
    const part_t parts[4] = {PART(HPKE_V1, sizeof HPKE_V1), PART(suite, suite_len), label, ikm};
    return extract_parts(salt, salt_len, parts, 4, prk);
}

/* LabeledExpand(prk, label, info, L) = Expand(prk, I2OSP(L, 2) || "HPKE-v1" || suite || label || info, L) */
static bool labeled_expand(const uint8_t *suite, size_t suite_len, const uint8_t prk[32], part_t label, part_t info,
                           uint8_t *out, size_t len)
{
    if (len > 0xFFFFu) {
        return false;
    }
    const uint8_t l2[2] = {(uint8_t)(len >> 8), (uint8_t)len};
    const part_t parts[5] = {PART(l2, 2), PART(HPKE_V1, sizeof HPKE_V1), PART(suite, suite_len), label, info};
    return expand_parts(prk, parts, 5, out, len);
}

/* ─── X25519 (RFC 7748) through mbedtls ─────────────────────────────────── */

bool cf_x25519_public(const uint8_t sk[32], uint8_t pk[32], cf_rng_fn rng, void *rng_ctx)
{
    mbedtls_ecp_keypair kp;
    mbedtls_ecp_keypair_init(&kp);
    size_t olen = 0;
    int ret = mbedtls_ecp_read_key(MBEDTLS_ECP_DP_CURVE25519, &kp, sk, 32);
    if (ret == 0) {
        ret = mbedtls_ecp_keypair_calc_public(&kp, rng, rng_ctx);
    }
    if (ret == 0) {
        ret = mbedtls_ecp_write_public_key(&kp, MBEDTLS_ECP_PF_UNCOMPRESSED, &olen, pk, 32);
    }
    mbedtls_ecp_keypair_free(&kp);
    if (ret != 0 || olen != 32) {
        cf_wipe(pk, 32);
        return false;
    }
    return true;
}

bool cf_x25519(const uint8_t sk[32], const uint8_t pk[32], uint8_t out[32], cf_rng_fn rng, void *rng_ctx)
{
    mbedtls_ecp_keypair kp;
    mbedtls_ecp_group grp;
    mbedtls_mpi d;
    mbedtls_mpi z;
    mbedtls_ecp_point q_own;
    mbedtls_ecp_point q_peer;
    mbedtls_ecp_keypair_init(&kp);
    mbedtls_ecp_group_init(&grp);
    mbedtls_mpi_init(&d);
    mbedtls_mpi_init(&z);
    mbedtls_ecp_point_init(&q_own);
    mbedtls_ecp_point_init(&q_peer);

    /* read_key loads Curve25519 and clamps the scalar (RFC 7748 §5). */
    int ret = mbedtls_ecp_read_key(MBEDTLS_ECP_DP_CURVE25519, &kp, sk, 32);
    if (ret == 0) {
        ret = mbedtls_ecp_export(&kp, &grp, &d, &q_own);
    }
    /* Little-endian u-coordinate; the top bit is masked (RFC 7748 §5). */
    if (ret == 0) {
        ret = mbedtls_ecp_point_read_binary(&grp, &q_peer, pk, 32);
    }
    /* Rejects small-order points and a zero result (RFC 9180 §7.1.4). */
    if (ret == 0) {
        ret = mbedtls_ecdh_compute_shared(&grp, &z, &q_peer, &d, rng, rng_ctx);
    }
    if (ret == 0) {
        ret = mbedtls_mpi_write_binary_le(&z, out, 32);
    }

    mbedtls_ecp_point_free(&q_peer);
    mbedtls_ecp_point_free(&q_own);
    mbedtls_mpi_free(&z);
    mbedtls_mpi_free(&d);
    mbedtls_ecp_group_free(&grp);
    mbedtls_ecp_keypair_free(&kp);

    if (ret == 0) {
        uint8_t any = 0;
        for (size_t i = 0; i < 32; i++) {
            any |= out[i];
        }
        if (any == 0) {
            ret = -1;
        }
    }
    if (ret != 0) {
        cf_wipe(out, 32);
        return false;
    }
    return true;
}

bool cf_hpke_derive_keypair(const uint8_t *ikm, size_t ikm_len, uint8_t sk[32], uint8_t pk[32], cf_rng_fn rng,
                            void *rng_ctx)
{
    uint8_t dkp_prk[CF_HPKE_NH];
    bool ok = labeled_extract(KEM_SUITE, sizeof KEM_SUITE, NULL, 0, TEXT("dkp_prk"), PART(ikm, ikm_len), dkp_prk) &&
              labeled_expand(KEM_SUITE, sizeof KEM_SUITE, dkp_prk, TEXT("sk"), PART(NULL, 0), sk, CF_HPKE_NSK) &&
              cf_x25519_public(sk, pk, rng, rng_ctx);
    cf_wipe(dkp_prk, sizeof dkp_prk);
    if (!ok) {
        cf_wipe(sk, CF_HPKE_NSK);
        cf_wipe(pk, CF_HPKE_NPK);
    }
    return ok;
}

/* ─── KEM and key schedule ──────────────────────────────────────────────── */

/* ExtractAndExpand(dh, kem_context) with kem_context = enc || pkR || pkS. */
static bool extract_and_expand(const uint8_t dh[64], const uint8_t enc[32], const uint8_t pkR[32],
                               const uint8_t pkS[32], uint8_t shared_secret[32])
{
    uint8_t eae_prk[CF_HPKE_NH];
    uint8_t kem_context[3 * CF_HPKE_NPK];
    memcpy(kem_context, enc, 32);
    memcpy(kem_context + 32, pkR, 32);
    memcpy(kem_context + 64, pkS, 32);
    const bool ok =
        labeled_extract(KEM_SUITE, sizeof KEM_SUITE, NULL, 0, TEXT("eae_prk"), PART(dh, 64), eae_prk) &&
        labeled_expand(KEM_SUITE, sizeof KEM_SUITE, eae_prk, TEXT("shared_secret"), PART(kem_context, sizeof kem_context),
                       shared_secret, CF_HPKE_NH);
    cf_wipe(eae_prk, sizeof eae_prk);
    return ok;
}

/* KeySchedule(mode, shared_secret, info, psk = "", psk_id = ""). */
static bool key_schedule(uint8_t mode, const uint8_t *info, size_t info_len, cf_hpke_context_t *ctx)
{
    uint8_t ks_context[1 + 2 * CF_HPKE_NH];
    uint8_t secret[CF_HPKE_NH];
    ks_context[0] = mode;
    bool ok = labeled_extract(HPKE_SUITE, sizeof HPKE_SUITE, NULL, 0, TEXT("psk_id_hash"), PART(NULL, 0),
                              ks_context + 1) &&
              labeled_extract(HPKE_SUITE, sizeof HPKE_SUITE, NULL, 0, TEXT("info_hash"), PART(info, info_len),
                              ks_context + 1 + CF_HPKE_NH) &&
              labeled_extract(HPKE_SUITE, sizeof HPKE_SUITE, ctx->shared_secret, CF_HPKE_NH, TEXT("secret"),
                              PART(NULL, 0), secret);
    const part_t kc = PART(ks_context, sizeof ks_context);
    ok = ok && labeled_expand(HPKE_SUITE, sizeof HPKE_SUITE, secret, TEXT("key"), kc, ctx->key, CF_HPKE_NK) &&
         labeled_expand(HPKE_SUITE, sizeof HPKE_SUITE, secret, TEXT("base_nonce"), kc, ctx->base_nonce, CF_HPKE_NN) &&
         labeled_expand(HPKE_SUITE, sizeof HPKE_SUITE, secret, TEXT("exp"), kc, ctx->exporter_secret, CF_HPKE_NH);
    cf_wipe(secret, sizeof secret);
    return ok;
}

bool cf_hpke_setup_auth_receiver(const uint8_t enc[CF_HPKE_NPK], const uint8_t skR[32], const uint8_t *pkR,
                                 const uint8_t pkS[32], const uint8_t *info, size_t info_len, cf_hpke_context_t *ctx,
                                 cf_rng_fn rng, void *rng_ctx)
{
    uint8_t dh[2 * CF_HPKE_NPK];
    uint8_t own_pk[CF_HPKE_NPK];
    bool ok = true;
    if (pkR != NULL) {
        memcpy(own_pk, pkR, sizeof own_pk);
    } else {
        ok = cf_x25519_public(skR, own_pk, rng, rng_ctx);
    }
    ok = ok && cf_x25519(skR, enc, dh, rng, rng_ctx) && cf_x25519(skR, pkS, dh + 32, rng, rng_ctx) &&
         extract_and_expand(dh, enc, own_pk, pkS, ctx->shared_secret) &&
         key_schedule(CF_HPKE_MODE_AUTH, info, info_len, ctx);
    cf_wipe(dh, sizeof dh);
    if (!ok) {
        cf_wipe(ctx, sizeof *ctx);
    }
    return ok;
}

bool cf_hpke_setup_auth_sender(const uint8_t pkR[32], const uint8_t skS[32], const uint8_t *info, size_t info_len,
                               const uint8_t *ikmE, size_t ikmE_len, uint8_t enc[CF_HPKE_NPK], cf_hpke_context_t *ctx,
                               cf_rng_fn rng, void *rng_ctx)
{
    uint8_t skE[CF_HPKE_NSK];
    uint8_t pkS[CF_HPKE_NPK];
    uint8_t dh[2 * CF_HPKE_NPK];
    bool ok = cf_hpke_derive_keypair(ikmE, ikmE_len, skE, enc, rng, rng_ctx) &&
              cf_x25519_public(skS, pkS, rng, rng_ctx) && cf_x25519(skE, pkR, dh, rng, rng_ctx) &&
              cf_x25519(skS, pkR, dh + 32, rng, rng_ctx) && extract_and_expand(dh, enc, pkR, pkS, ctx->shared_secret) &&
              key_schedule(CF_HPKE_MODE_AUTH, info, info_len, ctx);
    cf_wipe(skE, sizeof skE);
    cf_wipe(dh, sizeof dh);
    if (!ok) {
        cf_wipe(ctx, sizeof *ctx);
    }
    return ok;
}

/* ─── Single-shot open / seal (sequence 0: nonce = base_nonce) ──────────── */

bool cf_hpke_open_auth(const uint8_t *envelope, size_t envelope_len, const uint8_t skR[32], const uint8_t *pkR,
                       const uint8_t pkS[32], const uint8_t *info, size_t info_len, const uint8_t *aad, size_t aad_len,
                       uint8_t *pt, size_t pt_cap, size_t *pt_len, cf_rng_fn rng, void *rng_ctx)
{
    if (envelope == NULL || envelope_len < CF_HPKE_NPK + CF_HPKE_NT) {
        return false;
    }
    const size_t m_len = envelope_len - CF_HPKE_NPK - CF_HPKE_NT;
    if (m_len > pt_cap || (m_len > 0 && pt == NULL)) {
        return false;
    }
    cf_hpke_context_t ctx;
    if (!cf_hpke_setup_auth_receiver(envelope, skR, pkR, pkS, info, info_len, &ctx, rng, rng_ctx)) {
        return false;
    }
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    int ret = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, ctx.key, 8 * CF_HPKE_NK);
    if (ret == 0) {
        /* Tag check in constant time; on failure mbedtls zeroes the output. */
        ret = mbedtls_gcm_auth_decrypt(&gcm, m_len, ctx.base_nonce, CF_HPKE_NN, aad, aad_len,
                                       envelope + CF_HPKE_NPK + m_len, CF_HPKE_NT, envelope + CF_HPKE_NPK, pt);
    }
    mbedtls_gcm_free(&gcm);
    cf_wipe(&ctx, sizeof ctx);
    if (ret != 0) {
        if (m_len > 0) {
            cf_wipe(pt, m_len);
        }
        return false;
    }
    if (pt_len != NULL) {
        *pt_len = m_len;
    }
    return true;
}

bool cf_hpke_seal_auth(const uint8_t pkR[32], const uint8_t skS[32], const uint8_t *info, size_t info_len,
                       const uint8_t *aad, size_t aad_len, const uint8_t *pt, size_t pt_len, const uint8_t *ikmE,
                       size_t ikmE_len, uint8_t *out, size_t out_cap, size_t *out_len, cf_rng_fn rng, void *rng_ctx)
{
    if (out == NULL || pt_len > out_cap || out_cap - pt_len < CF_HPKE_NPK + CF_HPKE_NT) {
        return false;
    }
    cf_hpke_context_t ctx;
    if (!cf_hpke_setup_auth_sender(pkR, skS, info, info_len, ikmE, ikmE_len, out, &ctx, rng, rng_ctx)) {
        return false;
    }
    mbedtls_gcm_context gcm;
    mbedtls_gcm_init(&gcm);
    int ret = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, ctx.key, 8 * CF_HPKE_NK);
    if (ret == 0) {
        ret = mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, pt_len, ctx.base_nonce, CF_HPKE_NN, aad, aad_len, pt,
                                        out + CF_HPKE_NPK, CF_HPKE_NT, out + CF_HPKE_NPK + pt_len);
    }
    mbedtls_gcm_free(&gcm);
    cf_wipe(&ctx, sizeof ctx);
    if (ret != 0) {
        return false;
    }
    if (out_len != NULL) {
        *out_len = CF_HPKE_NPK + pt_len + CF_HPKE_NT;
    }
    return true;
}
