#include "cf_core/cf_msg.h"

#include <string.h>

#include "cf_core/cf_bytes.h"

/* ─── Bounds-checked reader and writer ──────────────────────────────────── */

typedef struct {
    const uint8_t *p;
    size_t len;
    size_t off;
    bool ok;
} reader_t;

static reader_t reader(const uint8_t *p, size_t len)
{
    reader_t r = {p, len, 0, p != NULL || len == 0};
    return r;
}

/* Copies n bytes to dst (or zeros when short); a short read turns r->ok false for good. */
static void take(reader_t *r, void *dst, size_t n)
{
    if (!r->ok || n > r->len - r->off) {
        r->ok = false;
        if (dst != NULL && n > 0) {
            memset(dst, 0, n);
        }
        return;
    }
    if (dst != NULL && n > 0) {
        memcpy(dst, r->p + r->off, n);
    }
    r->off += n;
}

static uint8_t read_u8(reader_t *r)
{
    uint8_t b[1];
    take(r, b, 1);
    return b[0];
}

static uint16_t read_u16(reader_t *r)
{
    uint8_t b[2];
    take(r, b, 2);
    return cf_get_u16(b);
}

static uint32_t read_u32(reader_t *r)
{
    uint8_t b[4];
    take(r, b, 4);
    return cf_get_u32(b);
}

static uint64_t read_u64(reader_t *r)
{
    uint8_t b[8];
    take(r, b, 8);
    return cf_get_u64(b);
}

/* length u8 (min..max) then that many label characters into dst (NUL-terminated). */
static bool read_label(reader_t *r, size_t min, size_t max, char *dst)
{
    const size_t n = read_u8(r);
    if (!r->ok || n < min || n > max) {
        r->ok = false;
        dst[0] = '\0';
        return false;
    }
    take(r, dst, n);
    dst[r->ok ? n : 0] = '\0';
    return r->ok && cf_label_ok(dst, n);
}

static bool fully_read(const reader_t *r)
{
    return r->ok && r->off == r->len;
}

typedef struct {
    uint8_t *p;
    size_t cap;
    size_t off;
    bool ok;
} writer_t;

static writer_t writer(uint8_t *p, size_t cap)
{
    writer_t w = {p, cap, 0, p != NULL || cap == 0};
    return w;
}

static void put(writer_t *w, const void *src, size_t n)
{
    if (!w->ok || n > w->cap - w->off) {
        w->ok = false;
        return;
    }
    if (n > 0) {
        memcpy(w->p + w->off, src, n);
    }
    w->off += n;
}

static void put_u8(writer_t *w, uint8_t v)
{
    put(w, &v, 1);
}

static void put_u16(writer_t *w, uint16_t v)
{
    uint8_t b[2];
    cf_put_u16(b, v);
    put(w, b, 2);
}

static void put_u32(writer_t *w, uint32_t v)
{
    uint8_t b[4];
    cf_put_u32(b, v);
    put(w, b, 4);
}

static void put_u64(writer_t *w, uint64_t v)
{
    uint8_t b[8];
    cf_put_u64(b, v);
    put(w, b, 8);
}

/* length u8 then the text; the text must be a label of min..max characters. */
static void put_label(writer_t *w, const char *text, size_t min, size_t max)
{
    const size_t n = strnlen(text, max + 1);
    if (n < min || n > max || !cf_label_ok(text, n)) {
        w->ok = false;
        return;
    }
    put_u8(w, (uint8_t)n);
    put(w, text, n);
}

static bool finish(const writer_t *w, size_t *len)
{
    if (!w->ok) {
        return false;
    }
    if (len != NULL) {
        *len = w->off;
    }
    return true;
}

/* ─── Text rules ────────────────────────────────────────────────────────── */

bool cf_label_ok(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        const char c = s[i];
        const bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == ' ' ||
                        c == '.' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool cf_printable_ok(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c > 0x7E) {
            return false;
        }
    }
    return true;
}

/* ─── HELLO / STATUS ────────────────────────────────────────────────────── */

bool cf_nonce_msg_decode(const uint8_t *p, size_t len, uint8_t nonce[CF_NONCE_LEN])
{
    reader_t r = reader(p, len);
    take(&r, nonce, CF_NONCE_LEN);
    return fully_read(&r);
}

bool cf_nonce_msg_encode(const uint8_t nonce[CF_NONCE_LEN], uint8_t *out, size_t cap, size_t *len)
{
    writer_t w = writer(out, cap);
    put(&w, nonce, CF_NONCE_LEN);
    return finish(&w, len);
}

/* ─── INFO ──────────────────────────────────────────────────────────────── */

bool cf_info_encode(const cf_info_t *m, uint8_t *out, size_t cap, size_t *len)
{
    writer_t w = writer(out, cap);
    put_u8(&w, m->protocol);
    put_u8(&w, m->chip);
    put_u16(&w, m->chip_revision);
    put(&w, m->mac, CF_MAC_LEN);
    put(&w, m->device_public_key, CF_X25519_KEY_LEN);
    put(&w, m->device_nonce, CF_NONCE_LEN);
    put(&w, m->host_nonce, CF_NONCE_LEN);
    put_u8(&w, m->flags);
    put_u32(&w, m->bus_id);
    put_u32(&w, m->key_version);
    put_u64(&w, m->time_ms);
    put_label(&w, m->firmware_version, 1, CF_MAX_FIRMWARE_LEN);
    put_label(&w, m->bus_number, 0, CF_MAX_BUS_NUMBER_LEN);
    return finish(&w, len);
}

bool cf_info_decode(const uint8_t *p, size_t len, cf_info_t *m)
{
    reader_t r = reader(p, len);
    m->protocol = read_u8(&r);
    m->chip = read_u8(&r);
    m->chip_revision = read_u16(&r);
    take(&r, m->mac, CF_MAC_LEN);
    take(&r, m->device_public_key, CF_X25519_KEY_LEN);
    take(&r, m->device_nonce, CF_NONCE_LEN);
    take(&r, m->host_nonce, CF_NONCE_LEN);
    m->flags = read_u8(&r);
    m->bus_id = read_u32(&r);
    m->key_version = read_u32(&r);
    m->time_ms = read_u64(&r);
    const bool fw_ok = read_label(&r, 1, CF_MAX_FIRMWARE_LEN, m->firmware_version);
    const bool bus_ok = fw_ok && read_label(&r, 0, CF_MAX_BUS_NUMBER_LEN, m->bus_number);
    if (!fw_ok) {
        m->bus_number[0] = '\0';
    }
    return fw_ok && bus_ok && fully_read(&r);
}

/* ─── PROVISION ─────────────────────────────────────────────────────────── */

bool cf_provision_decode(const uint8_t *p, size_t len, cf_provision_t *m)
{
    reader_t r = reader(p, len);
    m->elapsed_ms = read_u16(&r);
    const size_t env_len = read_u16(&r);
    m->envelope = NULL;
    m->envelope_len = 0;
    if (!r.ok || env_len != r.len - r.off) {
        return false;
    }
    m->envelope = p + r.off;
    m->envelope_len = env_len;
    return true;
}

bool cf_provision_encode(uint16_t elapsed_ms, const uint8_t *envelope, size_t envelope_len, uint8_t *out, size_t cap,
                         size_t *len)
{
    if (envelope_len > 0xFFFFu || (envelope_len > 0 && envelope == NULL)) {
        return false;
    }
    writer_t w = writer(out, cap);
    put_u16(&w, elapsed_ms);
    put_u16(&w, (uint16_t)envelope_len);
    put(&w, envelope, envelope_len);
    return finish(&w, len);
}

/* ─── PROVISIONED ───────────────────────────────────────────────────────── */

bool cf_provisioned_encode(const cf_provisioned_t *m, uint8_t *out, size_t cap, size_t *len)
{
    writer_t w = writer(out, cap);
    put(&w, m->provision_id, CF_PROVISION_ID_LEN);
    put_u32(&w, m->bus_id);
    put_u32(&w, m->key_version);
    put(&w, m->proof, CF_PROOF_LEN);
    put_u64(&w, m->time_ms);
    put_u8(&w, m->flags);
    put(&w, m->device_nonce, CF_NONCE_LEN);
    return finish(&w, len);
}

bool cf_provisioned_decode(const uint8_t *p, size_t len, cf_provisioned_t *m)
{
    reader_t r = reader(p, len);
    take(&r, m->provision_id, CF_PROVISION_ID_LEN);
    m->bus_id = read_u32(&r);
    m->key_version = read_u32(&r);
    take(&r, m->proof, CF_PROOF_LEN);
    m->time_ms = read_u64(&r);
    m->flags = read_u8(&r);
    take(&r, m->device_nonce, CF_NONCE_LEN);
    return fully_read(&r);
}

/* ─── STATUS_REPLY ──────────────────────────────────────────────────────── */

bool cf_status_reply_encode(const cf_status_reply_t *m, uint8_t *out, size_t cap, size_t *len)
{
    const size_t n = strnlen(m->code, CF_MAX_CODE_LEN + 1);
    if (n > CF_MAX_CODE_LEN || !cf_printable_ok(m->code, n)) {
        return false;
    }
    writer_t w = writer(out, cap);
    put(&w, m->host_nonce, CF_NONCE_LEN);
    put_u8(&w, m->flags);
    put_u32(&w, m->bus_id);
    put_u32(&w, m->key_version);
    put_u64(&w, m->time_ms);
    put_u16(&w, (uint16_t)m->temperature_cx100);
    put_u8(&w, (uint8_t)n);
    put(&w, m->code, n);
    return finish(&w, len);
}

bool cf_status_reply_decode(const uint8_t *p, size_t len, cf_status_reply_t *m)
{
    reader_t r = reader(p, len);
    take(&r, m->host_nonce, CF_NONCE_LEN);
    m->flags = read_u8(&r);
    m->bus_id = read_u32(&r);
    m->key_version = read_u32(&r);
    m->time_ms = read_u64(&r);
    const uint16_t t = read_u16(&r);
    m->temperature_cx100 = (int16_t)(t >= 0x8000u ? (int32_t)t - 0x10000 : (int32_t)t);
    const size_t n = read_u8(&r);
    m->code[0] = '\0';
    if (!r.ok || n > CF_MAX_CODE_LEN) {
        return false;
    }
    take(&r, m->code, n);
    if (!r.ok) {
        m->code[0] = '\0';
        return false;
    }
    m->code[n] = '\0';
    return fully_read(&r) && cf_printable_ok(m->code, n);
}

/* ─── ERROR ─────────────────────────────────────────────────────────────── */

bool cf_error_encode(uint8_t request_type, uint8_t code, const char *message, uint8_t *out, size_t cap, size_t *len)
{
    size_t n = message != NULL ? strnlen(message, CF_MAX_ERROR_MESSAGE_LEN) : 0;
    if (!cf_printable_ok(message, n)) {
        n = 0;
    }
    writer_t w = writer(out, cap);
    put_u8(&w, request_type);
    put_u8(&w, code);
    put_u8(&w, (uint8_t)n);
    put(&w, message, n);
    return finish(&w, len);
}

bool cf_error_decode(const uint8_t *p, size_t len, cf_error_t *m)
{
    reader_t r = reader(p, len);
    m->request_type = read_u8(&r);
    m->code = read_u8(&r);
    const size_t n = read_u8(&r);
    m->message[0] = '\0';
    if (!r.ok || n > CF_MAX_ERROR_MESSAGE_LEN) {
        return false;
    }
    take(&r, m->message, n);
    if (!r.ok) {
        m->message[0] = '\0';
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        const unsigned char c = (unsigned char)m->message[i];
        if (c < 0x20 || c > 0x7E) {
            m->message[i] = '?';
        }
    }
    m->message[n] = '\0';
    return fully_read(&r);
}

/* ─── Envelope plaintext ────────────────────────────────────────────────── */

bool cf_envelope_content_decode(const uint8_t *p, size_t len, cf_envelope_content_t *m)
{
    reader_t r = reader(p, len);
    const uint8_t format = read_u8(&r);
    take(&r, m->provision_id, CF_PROVISION_ID_LEN);
    take(&r, m->device_nonce, CF_NONCE_LEN);
    m->bus_id = read_u32(&r);
    m->key_version = read_u32(&r);
    take(&r, m->bus_key, CF_BUS_KEY_LEN);
    m->server_time_ms = read_u64(&r);
    m->step_seconds = read_u8(&r);
    const bool bus_ok = read_label(&r, 1, CF_MAX_BUS_NUMBER_LEN, m->bus_number);
    return format == CF_ENVELOPE_FORMAT && bus_ok && fully_read(&r) && m->key_version >= 1;
}

bool cf_envelope_content_encode(const cf_envelope_content_t *m, uint8_t *out, size_t cap, size_t *len)
{
    if (m->key_version < 1) {
        return false;
    }
    writer_t w = writer(out, cap);
    put_u8(&w, CF_ENVELOPE_FORMAT);
    put(&w, m->provision_id, CF_PROVISION_ID_LEN);
    put(&w, m->device_nonce, CF_NONCE_LEN);
    put_u32(&w, m->bus_id);
    put_u32(&w, m->key_version);
    put(&w, m->bus_key, CF_BUS_KEY_LEN);
    put_u64(&w, m->server_time_ms);
    put_u8(&w, m->step_seconds);
    put_label(&w, m->bus_number, 1, CF_MAX_BUS_NUMBER_LEN);
    return finish(&w, len);
}
