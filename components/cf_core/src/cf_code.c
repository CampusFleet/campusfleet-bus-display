#include "cf_core/cf_code.h"

#include <string.h>

#include "cf_core/cf_bytes.h"
#include "cf_core/cf_msg.h"
#include "mbedtls/md.h"

static bool hmac_sha256(const char key_hex[CF_KEY_HEX_LEN], const char *msg, size_t msg_len, uint8_t out[32])
{
    const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (md == NULL) {
        return false;
    }
    return mbedtls_md_hmac(md, (const unsigned char *)key_hex, CF_KEY_HEX_LEN, (const unsigned char *)msg, msg_len,
                           out) == 0;
}

/* Appends text to buf[*n]; false when it does not fit (one byte is kept for the NUL). */
static bool append(char *buf, size_t cap, size_t *n, const char *text, size_t len)
{
    if (len >= cap - *n) {
        return false;
    }
    memcpy(buf + *n, text, len);
    *n += len;
    buf[*n] = '\0';
    return true;
}

static bool append_dec(char *buf, size_t cap, size_t *n, uint64_t v)
{
    char dec[21];
    const size_t len = cf_u64_to_dec(v, dec);
    return append(buf, cap, n, dec, len);
}

void cf_bus_key_hex(const uint8_t bus_key[16], char out[CF_KEY_HEX_LEN + 1])
{
    cf_hex_lower(bus_key, 16, out);
}

bool cf_rolling_token(const char key_hex[CF_KEY_HEX_LEN], uint32_t bus_id, uint64_t block, char out[CF_TOKEN_LEN + 1])
{
    char msg[48];
    size_t n = 0;
    uint8_t mac[32];
    const bool ok = append(msg, sizeof msg, &n, "CFLEET:", 7) && append_dec(msg, sizeof msg, &n, bus_id) &&
                    append(msg, sizeof msg, &n, ":", 1) && append_dec(msg, sizeof msg, &n, block) &&
                    hmac_sha256(key_hex, msg, n, mac);
    if (ok) {
        cf_hex_upper(mac, 8, out);
    } else {
        out[0] = '\0';
    }
    cf_wipe(mac, sizeof mac);
    return ok;
}

bool cf_display_code_text(uint32_t bus_id, uint64_t block, const char token[CF_TOKEN_LEN], char *out, size_t cap,
                          size_t *len)
{
    size_t n = 0;
    if (cap == 0) {
        return false;
    }
    out[0] = '\0';
    const bool ok = append(out, cap, &n, "cf://b/", 7) && append_dec(out, cap, &n, bus_id) &&
                    append(out, cap, &n, "?t=", 3) && append_dec(out, cap, &n, block) &&
                    append(out, cap, &n, "&k=", 3) && append(out, cap, &n, token, CF_TOKEN_LEN);
    if (!ok) {
        out[0] = '\0';
        return false;
    }
    if (len != NULL) {
        *len = n;
    }
    return true;
}

uint64_t cf_block_at(uint64_t unix_ms, uint8_t step_seconds)
{
    /* A zero step never comes from a valid setup; fall back to the protocol's 2 s instead of dividing by zero. */
    const uint64_t step_ms = 1000u * (uint64_t)(step_seconds != 0 ? step_seconds : CF_STEP_SECONDS);
    return unix_ms / step_ms;
}

bool cf_display_code_at(const uint8_t bus_key[16], uint32_t bus_id, uint64_t unix_ms, uint8_t step_seconds, char *out,
                        size_t cap, size_t *len)
{
    char key_hex[CF_KEY_HEX_LEN + 1];
    char token[CF_TOKEN_LEN + 1];
    const uint64_t block = cf_block_at(unix_ms, step_seconds);
    cf_bus_key_hex(bus_key, key_hex);
    const bool ok =
        cf_rolling_token(key_hex, bus_id, block, token) && cf_display_code_text(bus_id, block, token, out, cap, len);
    cf_wipe(key_hex, sizeof key_hex);
    return ok;
}

bool cf_setup_proof(const char key_hex[CF_KEY_HEX_LEN], const uint8_t provision_id[16], uint32_t bus_id,
                    uint32_t key_version, uint8_t out[16])
{
    char msg[80];
    char id_hex[33];
    size_t n = 0;
    uint8_t mac[32];
    cf_hex_lower(provision_id, 16, id_hex);
    const bool ok = append(msg, sizeof msg, &n, "CFLEET-ACK:", 11) && append(msg, sizeof msg, &n, id_hex, 32) &&
                    append(msg, sizeof msg, &n, ":", 1) && append_dec(msg, sizeof msg, &n, bus_id) &&
                    append(msg, sizeof msg, &n, ":", 1) && append_dec(msg, sizeof msg, &n, key_version) &&
                    hmac_sha256(key_hex, msg, n, mac);
    if (ok) {
        memcpy(out, mac, 16);
    } else {
        cf_wipe(out, 16);
    }
    cf_wipe(mac, sizeof mac);
    return ok;
}
