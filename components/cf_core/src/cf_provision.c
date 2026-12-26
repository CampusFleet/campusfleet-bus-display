#include "cf_core/cf_provision.h"

#include <string.h>

#include "cf_core/cf_bytes.h"

/* Envelope plaintext offsets (docs/PROTOCOL.md "Envelope"). */
#define PT_FORMAT 0
#define PT_DEVICE_NONCE 17

cf_open_result_t cf_open_provision_envelope(const uint8_t *envelope, size_t envelope_len, const uint8_t device_sk[32],
                                            const uint8_t device_pk[32], const cf_trusted_keys_t *trusted,
                                            const uint8_t current_nonce[CF_NONCE_LEN], cf_envelope_content_t *out,
                                            size_t *key_index, cf_rng_fn rng, void *rng_ctx)
{
    static const char INFO[] = CF_HPKE_INFO;
    /* Anything larger than a PROVISION payload cannot be a real envelope. */
    uint8_t pt[300];
    size_t pt_len = 0;
    size_t opened_with = 0;
    bool opened = false;
    cf_open_result_t result = CF_OPEN_SEAL_INVALID;

    memset(out, 0, sizeof *out);
    if (trusted != NULL && trusted->keys != NULL) {
        for (size_t i = 0; i < trusted->count && !opened; i++) {
            opened = cf_hpke_open_auth(envelope, envelope_len, device_sk, device_pk, trusted->keys + 32 * i,
                                       (const uint8_t *)INFO, sizeof INFO - 1, NULL, 0, pt, sizeof pt, &pt_len, rng,
                                       rng_ctx);
            opened_with = i;
        }
    }

    if (opened) {
        if (pt_len < PT_DEVICE_NONCE + CF_NONCE_LEN || pt[PT_FORMAT] != CF_ENVELOPE_FORMAT) {
            result = CF_OPEN_BAD_PAYLOAD; /* format */
        } else if (!cf_ct_equal(pt + PT_DEVICE_NONCE, current_nonce, CF_NONCE_LEN)) {
            result = CF_OPEN_NONCE_MISMATCH;
        } else if (!cf_envelope_content_decode(pt, pt_len, out) || out->bus_id == 0 ||
                   out->step_seconds != CF_STEP_SECONDS) {
            result = CF_OPEN_BAD_PAYLOAD; /* lengths and fields */
        } else {
            result = CF_OPEN_OK;
        }
    }

    cf_wipe(pt, sizeof pt);
    if (result != CF_OPEN_OK) {
        cf_wipe(out, sizeof *out);
    } else if (key_index != NULL) {
        *key_index = opened_with;
    }
    return result;
}
