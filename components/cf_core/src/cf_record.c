#include "cf_core/cf_record.h"

#include <string.h>

#include "cf_core/cf_bytes.h"

bool cf_bus_config_valid(const cf_bus_config_t *c)
{
    const size_t n = strnlen(c->bus_number, sizeof c->bus_number);
    return c->bus_id >= 1 && c->key_version >= 1 && c->step_seconds == CF_STEP_SECONDS && n >= 1 &&
           n <= CF_MAX_BUS_NUMBER_LEN && cf_label_ok(c->bus_number, n);
}

bool cf_record_encode(const cf_bus_config_t *c, uint8_t *out, size_t cap, size_t *len)
{
    if (!cf_bus_config_valid(c)) {
        return false;
    }
    const size_t n = strlen(c->bus_number);
    const size_t total = 27 + n;
    if (total > cap) {
        return false;
    }
    out[0] = CF_RECORD_VERSION;
    cf_put_u32(out + 1, c->bus_id);
    cf_put_u32(out + 5, c->key_version);
    memcpy(out + 9, c->bus_key, CF_BUS_KEY_LEN);
    out[25] = c->step_seconds;
    out[26] = (uint8_t)n;
    memcpy(out + 27, c->bus_number, n);
    if (len != NULL) {
        *len = total;
    }
    return true;
}

bool cf_record_decode(const uint8_t *p, size_t len, cf_bus_config_t *c)
{
    memset(c, 0, sizeof *c);
    if (p == NULL || len < 28 || len > CF_RECORD_MAX_LEN || p[0] != CF_RECORD_VERSION) {
        return false;
    }
    const size_t n = p[26];
    if (len != 27 + n) {
        return false;
    }
    c->bus_id = cf_get_u32(p + 1);
    c->key_version = cf_get_u32(p + 5);
    memcpy(c->bus_key, p + 9, CF_BUS_KEY_LEN);
    c->step_seconds = p[25];
    memcpy(c->bus_number, p + 27, n);
    c->bus_number[n] = '\0';
    if (!cf_bus_config_valid(c) || strlen(c->bus_number) != n) {
        cf_wipe(c, sizeof *c);
        return false;
    }
    return true;
}
