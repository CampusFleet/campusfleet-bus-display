#include "cf_core/cf_frame.h"

#include <string.h>

#include "cf_core/cf_bytes.h"

bool cf_frame_decode_line(const char *line, size_t len, cf_frame_t *out)
{
    out->err = CF_FRAME_OK;
    out->type = -1;
    out->payload_len = 0;

    if (len > 0 && line[len - 1] == '\r') {
        len--;
    }
    if (len < CF_FRAME_PREFIX_LEN || memcmp(line, CF_FRAME_PREFIX, CF_FRAME_PREFIX_LEN) != 0) {
        return false;
    }
    if (len > CF_MAX_LINE_CHARS) {
        out->err = CF_FRAME_ERR_TOO_LONG;
        return true;
    }

    uint8_t bytes[CF_MAX_FRAME_BYTES];
    size_t n = 0;
    if (!cf_b64url_decode(line + CF_FRAME_PREFIX_LEN, len - CF_FRAME_PREFIX_LEN, bytes, sizeof bytes, &n)) {
        out->err = CF_FRAME_ERR_BASE64;
        return true;
    }
    if (n < CF_FRAME_OVERHEAD) {
        out->err = CF_FRAME_ERR_LENGTH;
        out->type = n > 0 ? bytes[0] : -1;
        return true;
    }
    out->type = bytes[0];
    const size_t plen = cf_get_u16(bytes + 1);
    if (plen > CF_MAX_PAYLOAD || n != 3 + plen + 4) {
        out->err = CF_FRAME_ERR_LENGTH;
        return true;
    }
    if (cf_get_u32(bytes + 3 + plen) != cf_crc32(bytes, 3 + plen)) {
        out->err = CF_FRAME_ERR_CRC;
        return true;
    }
    memcpy(out->payload, bytes + 3, plen);
    out->payload_len = plen;
    return true;
}

bool cf_frame_encode_line(uint8_t type, const uint8_t *payload, size_t len, char *out, size_t out_cap, size_t *out_len)
{
    if (len > CF_MAX_PAYLOAD || (len > 0 && payload == NULL)) {
        return false;
    }
    uint8_t raw[CF_MAX_PAYLOAD + CF_FRAME_OVERHEAD];
    raw[0] = type;
    cf_put_u16(raw + 1, (uint16_t)len);
    if (len > 0) {
        memcpy(raw + 3, payload, len);
    }
    cf_put_u32(raw + 3 + len, cf_crc32(raw, 3 + len));
    const size_t raw_len = 3 + len + 4;
    const size_t b64_len = cf_b64url_encoded_len(raw_len);
    const size_t total = CF_FRAME_PREFIX_LEN + b64_len + 1;
    if (total > out_cap) {
        return false;
    }
    memcpy(out, CF_FRAME_PREFIX, CF_FRAME_PREFIX_LEN);
    if (!cf_b64url_encode(raw, raw_len, out + CF_FRAME_PREFIX_LEN, out_cap - CF_FRAME_PREFIX_LEN, NULL)) {
        return false;
    }
    out[CF_FRAME_PREFIX_LEN + b64_len] = '\n';
    if (out_len != NULL) {
        *out_len = total;
    }
    return true;
}

void cf_line_reader_init(cf_line_reader_t *r)
{
    r->len = 0;
    r->dropping = false;
    r->ready = false;
}

bool cf_line_reader_push(cf_line_reader_t *r, uint8_t byte, const char **line, size_t *len)
{
    if (r->ready) {
        r->ready = false;
        r->len = 0;
    }
    if (byte == '\n') {
        const bool dropped = r->dropping;
        r->dropping = false;
        if (dropped) {
            r->len = 0;
            return false;
        }
        r->ready = true;
        *line = r->buf;
        *len = r->len;
        return true;
    }
    if (r->dropping) {
        return false;
    }
    if (r->len >= sizeof r->buf) {
        r->dropping = true;
        r->len = 0;
        return false;
    }
    r->buf[r->len++] = (char)byte;
    return false;
}
