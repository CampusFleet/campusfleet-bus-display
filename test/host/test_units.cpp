// Unit checks beyond the shared vectors: frame errors, line splitting, clock maths, NVS record, envelope rules.
#include <string>

#include "cf_core/cf_bytes.h"
#include "cf_core/cf_code.h"
#include "cf_core/cf_frame.h"
#include "cf_core/cf_hpke.h"
#include "cf_core/cf_msg.h"
#include "cf_core/cf_provision.h"
#include "cf_core/cf_record.h"
#include "cf_core/cf_time.h"
#include "test_util.hpp"
#include "vectors.h"

namespace {

std::string line_of(uint8_t type, const std::vector<uint8_t> &payload)
{
    char buf[CF_MAX_ENCODED_LINE];
    size_t n = 0;
    CHECK(cf_frame_encode_line(type, payload.data(), payload.size(), buf, sizeof buf, &n));
    return std::string(buf, n - 1);  // without "\n"
}

/* "CF1:" + base64url(raw) for hand-made (possibly broken) frames. */
std::string raw_line(const std::vector<uint8_t> &raw)
{
    char buf[1024];
    size_t n = 0;
    CHECK(cf_b64url_encode(raw.data(), raw.size(), buf, sizeof buf, &n));
    return "CF1:" + std::string(buf, n);
}

cf_frame_t parse(const std::string &line, bool *is_frame = nullptr)
{
    cf_frame_t f;
    const bool fr = cf_frame_decode_line(line.data(), line.size(), &f);
    if (is_frame) *is_frame = fr;
    return f;
}

void frame_errors()
{
    bool fr = true;
    parse("", &fr);
    CHECK(!fr);
    parse("I (812) cf_app: boot", &fr);
    CHECK(!fr);
    parse("CF1", &fr);
    CHECK(!fr);
    parse("cf1:AQAQ", &fr);
    CHECK(!fr);

    const std::vector<uint8_t> nonce(16, 0xAB);
    const std::string good = line_of(CF_MSG_HELLO, nonce);
    cf_frame_t f = parse(good, &fr);
    CHECK(fr && f.err == CF_FRAME_OK && f.type == CF_MSG_HELLO && f.payload_len == 16);
    f = parse(good + "\r", &fr);
    CHECK(fr && f.err == CF_FRAME_OK);
    f = parse(good + "\r\r", &fr);
    CHECK(fr && f.err == CF_FRAME_ERR_BASE64 && f.type == -1);

    f = parse("CF1:", &fr);
    CHECK(fr && f.err == CF_FRAME_ERR_LENGTH && f.type == -1);
    f = parse("CF1:AQ", &fr);  // one byte: the type is readable
    CHECK(fr && f.err == CF_FRAME_ERR_LENGTH && f.type == 1);
    f = parse("CF1:AQ=", &fr);
    CHECK(fr && f.err == CF_FRAME_ERR_BASE64 && f.type == -1);
    f = parse(good.substr(0, good.size() - 2), &fr);  // truncated: bad length or bad base64
    CHECK(fr && f.err != CF_FRAME_OK);

    // CRC mismatch keeps the type.
    std::vector<uint8_t> raw = {0x03, 0x00, 0x10};
    raw.insert(raw.end(), nonce.begin(), nonce.end());
    const uint32_t crc = cf_crc32(raw.data(), raw.size());
    auto with_crc = [&](uint32_t c) {
        auto r = raw;
        r.push_back(static_cast<uint8_t>(c >> 24));
        r.push_back(static_cast<uint8_t>(c >> 16));
        r.push_back(static_cast<uint8_t>(c >> 8));
        r.push_back(static_cast<uint8_t>(c));
        return r;
    };
    f = parse(raw_line(with_crc(crc)), &fr);
    CHECK(fr && f.err == CF_FRAME_OK && f.type == CF_MSG_STATUS);
    f = parse(raw_line(with_crc(crc ^ 1)), &fr);
    CHECK(fr && f.err == CF_FRAME_ERR_CRC && f.type == CF_MSG_STATUS);

    // Declared length does not match.
    auto r2 = with_crc(crc);
    r2[2] = 0x11;
    f = parse(raw_line(r2), &fr);
    CHECK(fr && f.err == CF_FRAME_ERR_LENGTH && f.type == CF_MSG_STATUS);

    // Payload over 300 bytes, even with a matching length and CRC.
    std::vector<uint8_t> big = {0x02, 0x01, 0x2D};  // 301
    big.resize(3 + 301, 0x55);
    const uint32_t big_crc = cf_crc32(big.data(), big.size());
    big.push_back(static_cast<uint8_t>(big_crc >> 24));
    big.push_back(static_cast<uint8_t>(big_crc >> 16));
    big.push_back(static_cast<uint8_t>(big_crc >> 8));
    big.push_back(static_cast<uint8_t>(big_crc));
    f = parse(raw_line(big), &fr);
    CHECK(fr && f.err == CF_FRAME_ERR_LENGTH && f.type == 0x02);

    // Longest payload encodes into a line under the limit and decodes back.
    const std::vector<uint8_t> max(CF_MAX_PAYLOAD, 0xFF);
    const std::string max_line = line_of(CF_MSG_PROVISION, max);
    CHECK(max_line.size() + 1 == CF_MAX_ENCODED_LINE);
    f = parse(max_line, &fr);
    CHECK(fr && f.err == CF_FRAME_OK && f.payload_len == CF_MAX_PAYLOAD);
    char small[CF_MAX_ENCODED_LINE - 1];
    size_t n = 0;
    CHECK(!cf_frame_encode_line(CF_MSG_PROVISION, max.data(), max.size(), small, sizeof small, &n));
    std::vector<uint8_t> over(CF_MAX_PAYLOAD + 1, 0);
    char buf[1024];
    CHECK(!cf_frame_encode_line(CF_MSG_PROVISION, over.data(), over.size(), buf, sizeof buf, &n));

    // Lines over 512 characters are refused before decoding.
    std::string long_line = "CF1:" + std::string(509, 'A');
    f = parse(long_line, &fr);
    CHECK(fr && f.err == CF_FRAME_ERR_TOO_LONG && f.type == -1);
    f = parse(long_line + "\r", &fr);
    CHECK(fr && f.err == CF_FRAME_ERR_TOO_LONG);
    long_line.pop_back();  // exactly 512: decoded (and fails later on length)
    f = parse(long_line, &fr);
    CHECK(fr && f.err != CF_FRAME_ERR_TOO_LONG);
}

void line_reader()
{
    cf_line_reader_t r;
    cf_line_reader_init(&r);
    std::vector<std::string> lines;
    auto feed = [&](const std::string &s) {
        for (char c : s) {
            const char *line = nullptr;
            size_t len = 0;
            if (cf_line_reader_push(&r, static_cast<uint8_t>(c), &line, &len)) {
                lines.emplace_back(line, len);
            }
        }
    };
    feed("boot\nCF1:AB");
    feed("CD\r\n\n");
    CHECK(lines.size() == 3);
    CHECK(lines[0] == "boot");
    CHECK(lines[1] == "CF1:ABCD\r");
    CHECK(lines[2].empty());

    lines.clear();
    feed(std::string(513, 'x') + "\n");  // 512 + "\r" room: kept
    CHECK(lines.size() == 1 && lines[0].size() == 513);
    lines.clear();
    feed(std::string(514, 'y') + "\nnext\n");  // too long: dropped up to the newline
    CHECK(lines.size() == 1 && lines[0] == "next");
    lines.clear();
    feed(std::string(5000, 'z'));
    feed("\nafter\n");
    CHECK(lines.size() == 1 && lines[0] == "after");
}

void base64_round_trip()
{
    t::Rng rng(7);
    for (int i = 0; i < 2000; i++) {
        std::vector<uint8_t> data(rng.below(400));
        for (auto &b : data) b = rng.byte();
        char text[600];
        size_t tl = 0;
        CHECK(cf_b64url_encode(data.data(), data.size(), text, sizeof text, &tl));
        CHECK(tl == cf_b64url_encoded_len(data.size()));
        uint8_t back[400];
        size_t bl = 0;
        CHECK(cf_b64url_decode(text, tl, back, sizeof back, &bl));
        CHECK(t::same(back, data, bl));
        if (!data.empty()) {
            CHECK(!cf_b64url_decode(text, tl, back, data.size() - 1, &bl));  // one byte short
        }
    }
    uint8_t out[4];
    size_t n = 0;
    CHECK(!cf_b64url_decode("AAAA", 4, out, 2, &n));  // short output buffer
    CHECK(cf_b64url_decode("", 0, nullptr, 0, &n) && n == 0);
}

void numbers_and_labels()
{
    char dec[21];
    CHECK(cf_u64_to_dec(0, dec) == 1 && std::string(dec) == "0");
    CHECK(cf_u64_to_dec(18446744073709551615ull, dec) == 20 && std::string(dec) == "18446744073709551615");
    CHECK(cf_label_ok("Bus 37-A.1", 10));
    CHECK(!cf_label_ok("37/A", 4));
    CHECK(!cf_label_ok("37\0", 3));
    CHECK(cf_printable_ok("cf://b/37?t=1&k=AB", 18));
    CHECK(!cf_printable_ok("\x7f", 1));
    uint8_t b[4];
    size_t n = 0;
    CHECK(cf_hex_decode("0aFf", 4, b, sizeof b, &n) && n == 2 && b[0] == 0x0A && b[1] == 0xFF);
    CHECK(!cf_hex_decode("0g", 2, b, sizeof b, &n));
    CHECK(!cf_hex_decode("abc", 3, b, sizeof b, &n));
    CHECK(cf_ct_equal("abc", "abc", 3) && !cf_ct_equal("abc", "abd", 3));
}

void error_messages()
{
    uint8_t buf[CF_ERROR_MAX_LEN];
    size_t n = 0;
    const std::string long_msg(120, 'm');
    CHECK(cf_error_encode(1, 2, long_msg.c_str(), buf, sizeof buf, &n) && n == 3 + 80 && buf[2] == 80);
    CHECK(cf_error_encode(1, 2, "tab\there", buf, sizeof buf, &n) && n == 3 && buf[2] == 0);
    CHECK(cf_error_encode(1, 2, nullptr, buf, sizeof buf, &n) && n == 3);
    const uint8_t weird[] = {1, 2, 3, 'a', 0x01, 'b'};
    cf_error_t e;
    CHECK(cf_error_decode(weird, sizeof weird, &e) && std::string(e.message) == "a?b");
    const uint8_t too_long[] = {1, 2, 81};
    CHECK(!cf_error_decode(too_long, sizeof too_long, &e));
}

void status_reply_rules()
{
    cf_status_reply_t s = {};
    s.temperature_cx100 = CF_TEMPERATURE_UNKNOWN;
    uint8_t buf[CF_STATUS_REPLY_MAX_LEN];
    size_t n = 0;
    CHECK(cf_status_reply_encode(&s, buf, sizeof buf, &n) && n == 36);
    CHECK(buf[33] == 0x80 && buf[34] == 0x00);
    cf_status_reply_t back;
    CHECK(cf_status_reply_decode(buf, n, &back) && back.temperature_cx100 == CF_TEMPERATURE_UNKNOWN);
    s.temperature_cx100 = -25;
    CHECK(cf_status_reply_encode(&s, buf, sizeof buf, &n));
    CHECK(cf_status_reply_decode(buf, n, &back) && back.temperature_cx100 == -25);
    std::strcpy(s.code, "bad\x01");
    CHECK(!cf_status_reply_encode(&s, buf, sizeof buf, &n));
}

void info_rules()
{
    cf_info_t m = {};
    uint8_t buf[CF_INFO_MAX_LEN];
    size_t n = 0;
    CHECK(!cf_info_encode(&m, buf, sizeof buf, &n));  // firmware version is required
    std::strcpy(m.firmware_version, "1.0.0");
    std::strcpy(m.bus_number, "UP-16 CF.42");
    CHECK(cf_info_encode(&m, buf, sizeof buf, &n) && n == 92 + 5 + 1 + 11);
    cf_info_t back;
    CHECK(cf_info_decode(buf, n, &back) && std::string(back.bus_number) == "UP-16 CF.42");
    CHECK(!cf_info_decode(buf, n - 1, &back));
    std::strcpy(m.bus_number, "37/1");
    CHECK(!cf_info_encode(&m, buf, sizeof buf, &n));
    std::memcpy(m.bus_number, "1234567890123456", 16);  // 16 characters, no terminator
    CHECK(!cf_info_encode(&m, buf, sizeof buf, &n));
}

void clock_maths()
{
    cf_datetime_t dt;
    cf_datetime_from_unix(0, &dt);
    CHECK(dt.year == 1970 && dt.month == 1 && dt.day == 1 && dt.hour == 0 && dt.weekday == 4);
    cf_datetime_from_unix(1795000000, &dt);  // 2026-11-18 11:06:40 UTC, a Wednesday
    CHECK(dt.year == 2026 && dt.month == 11 && dt.day == 18 && dt.hour == 11 && dt.minute == 6 && dt.second == 40);
    CHECK(dt.weekday == 3);
    cf_datetime_from_unix(951782400, &dt);  // 2000-02-29
    CHECK(dt.year == 2000 && dt.month == 2 && dt.day == 29);
    cf_datetime_from_unix(-1, &dt);
    CHECK(dt.year == 1969 && dt.month == 12 && dt.day == 31 && dt.hour == 23 && dt.second == 59 && dt.weekday == 3);

    uint8_t regs[7];
    CHECK(cf_ds3231_encode(1795000000, regs));
    const uint8_t expect[7] = {0x40, 0x06, 0x11, 0x03, 0x18, 0x11, 0x26};
    CHECK(std::memcmp(regs, expect, 7) == 0);
    int64_t back = 0;
    CHECK(cf_ds3231_decode(regs, &back) && back == 1795000000);

    CHECK(!cf_ds3231_encode(CF_DS3231_MIN_UNIX - 1, regs));
    CHECK(cf_ds3231_encode(CF_DS3231_MIN_UNIX, regs) && cf_ds3231_decode(regs, &back) && back == CF_DS3231_MIN_UNIX);
    CHECK(cf_ds3231_encode(CF_DS3231_MAX_UNIX, regs) && (regs[5] & 0x80) && cf_ds3231_decode(regs, &back) &&
          back == CF_DS3231_MAX_UNIX);
    CHECK(!cf_ds3231_encode(CF_DS3231_MAX_UNIX + 1, regs));

    t::Rng rng(11);
    for (int i = 0; i < 20000; i++) {
        const int64_t ts = CF_DS3231_MIN_UNIX + static_cast<int64_t>(rng.next() % (CF_DS3231_MAX_UNIX - CF_DS3231_MIN_UNIX));
        CHECK(cf_ds3231_encode(ts, regs) && cf_ds3231_decode(regs, &back) && back == ts);
    }

    const uint8_t bad_bcd[7] = {0x5A, 0x00, 0x00, 0x01, 0x01, 0x01, 0x26};
    CHECK(!cf_ds3231_decode(bad_bcd, &back));
    const uint8_t feb30[7] = {0x00, 0x00, 0x00, 0x01, 0x30, 0x02, 0x26};
    CHECK(!cf_ds3231_decode(feb30, &back));
    const uint8_t hour24[7] = {0x00, 0x00, 0x24, 0x01, 0x01, 0x01, 0x26};
    CHECK(!cf_ds3231_decode(hour24, &back));
    // 12-hour mode: 11 PM.
    const uint8_t pm11[7] = {0x40, 0x06, 0x40 | 0x20 | 0x11, 0x03, 0x18, 0x11, 0x26};
    CHECK(cf_ds3231_decode(pm11, &back) && back == 1795000000 + 12 * 3600);
    const uint8_t am12[7] = {0x40, 0x06, 0x40 | 0x12, 0x03, 0x18, 0x11, 0x26};  // 12 AM = 00 h
    CHECK(cf_ds3231_decode(am12, &back) && back == 1795000000 - 11 * 3600);

    CHECK(cf_ds3231_temperature_cx100(0x18, 0x80) == 2450);
    CHECK(cf_ds3231_temperature_cx100(0x19, 0x40) == 2525);
    CHECK(cf_ds3231_temperature_cx100(0xFF, 0xC0) == -25);
    CHECK(cf_ds3231_temperature_cx100(0xE7, 0x00) == -2500);
    CHECK(cf_ds3231_temperature_cx100(0x80, 0x00) == -12800);
    CHECK(cf_block_at(1795000000123ull, 2) == 897500000ull);
    CHECK(cf_block_at(1795000001999ull, 2) == 897500000ull);
    CHECK(cf_block_at(1795000002000ull, 2) == 897500001ull);
    CHECK(cf_block_at(5000, 0) == 2);
}

void record()
{
    cf_bus_config_t c = {};
    c.bus_id = 37;
    c.key_version = 3;
    for (int i = 0; i < 16; i++) c.bus_key[i] = static_cast<uint8_t>(i * 17);
    c.step_seconds = 2;
    std::strcpy(c.bus_number, "37");
    uint8_t buf[CF_RECORD_MAX_LEN];
    size_t n = 0;
    CHECK(cf_record_encode(&c, buf, sizeof buf, &n) && n == 29);
    cf_bus_config_t back;
    CHECK(cf_record_decode(buf, n, &back));
    CHECK(back.bus_id == 37 && back.key_version == 3 && back.step_seconds == 2);
    CHECK(std::memcmp(back.bus_key, c.bus_key, 16) == 0 && std::string(back.bus_number) == "37");
    CHECK(!cf_record_decode(buf, n - 1, &back));
    buf[0] = 2;
    CHECK(!cf_record_decode(buf, n, &back));
    buf[0] = 1;
    buf[25] = 3;  // step
    CHECK(!cf_record_decode(buf, n, &back));
    buf[25] = 2;
    buf[27] = '/';
    CHECK(!cf_record_decode(buf, n, &back));
    c.key_version = 0;
    CHECK(!cf_record_encode(&c, buf, sizeof buf, &n));
    c.key_version = 1;
    c.bus_id = 0;
    CHECK(!cf_record_encode(&c, buf, sizeof buf, &n));
}

/* Seals a hand-made plaintext to the vector board and runs the board-side decision on it. */
cf_open_result_t open_plaintext(const std::vector<uint8_t> &plaintext, const std::vector<uint8_t> &nonce)
{
    const auto board_sk = t::hex(V_KEYS_BOARD_SK), board_pk = t::hex(V_KEYS_BOARD_PK);
    const auto seal_sk = t::hex(V_KEYS_SEAL_SK), seal_pk = t::hex(V_KEYS_SEAL_PK);
    const auto ikm_e = t::hex(V_PROVISION_IKM_E);
    uint8_t env[512];
    size_t env_len = 0;
    CHECK(cf_hpke_seal_auth(board_pk.data(), seal_sk.data(), reinterpret_cast<const uint8_t *>(CF_HPKE_INFO),
                            std::strlen(CF_HPKE_INFO), nullptr, 0, plaintext.data(), plaintext.size(), ikm_e.data(),
                            ikm_e.size(), env, sizeof env, &env_len, t::test_rng, nullptr));
    const cf_trusted_keys_t trusted = {seal_pk.data(), 1};
    cf_envelope_content_t out;
    return cf_open_provision_envelope(env, env_len, board_sk.data(), board_pk.data(), &trusted, nonce.data(), &out,
                                      nullptr, t::test_rng, nullptr);
}

void envelope_rules()
{
    const auto good = t::hex(V_PROVISION_PLAINTEXT);
    const auto nonce = t::hex(V_PROVISION_DEVICE_NONCE);
    CHECK(open_plaintext(good, nonce) == CF_OPEN_OK);

    auto p = good;
    p[0] = 2;  // format
    CHECK(open_plaintext(p, nonce) == CF_OPEN_BAD_PAYLOAD);
    auto other_nonce = nonce;
    other_nonce[0] ^= 0x80;
    CHECK(open_plaintext(good, other_nonce) == CF_OPEN_NONCE_MISMATCH);
    p = good;
    p.push_back('7');  // length does not match busNumberLen
    CHECK(open_plaintext(p, nonce) == CF_OPEN_BAD_PAYLOAD);
    p = good;
    p.pop_back();
    CHECK(open_plaintext(p, nonce) == CF_OPEN_BAD_PAYLOAD);
    p = good;
    p[p.size() - 1] = '/';  // not a label character
    CHECK(open_plaintext(p, nonce) == CF_OPEN_BAD_PAYLOAD);
    p = good;
    p[37] = p[38] = p[39] = p[40] = 0;  // keyVersion 0
    CHECK(open_plaintext(p, nonce) == CF_OPEN_BAD_PAYLOAD);
    p = good;
    p[33] = p[34] = p[35] = p[36] = 0;  // busId 0
    CHECK(open_plaintext(p, nonce) == CF_OPEN_BAD_PAYLOAD);
    p = good;
    p[65] = 3;  // stepSeconds
    CHECK(open_plaintext(p, nonce) == CF_OPEN_BAD_PAYLOAD);
    p = good;
    p[66] = 0;  // busNumberLen 0
    p.resize(67);
    CHECK(open_plaintext(p, nonce) == CF_OPEN_BAD_PAYLOAD);
    CHECK(open_plaintext(std::vector<uint8_t>(good.begin(), good.begin() + 20), nonce) == CF_OPEN_BAD_PAYLOAD);
    CHECK(open_plaintext({}, nonce) == CF_OPEN_BAD_PAYLOAD);

    // Nothing opens without a trusted key, or with a short envelope.
    const auto env = t::hex(V_PROVISION_ENVELOPE);
    const auto board_sk = t::hex(V_KEYS_BOARD_SK), board_pk = t::hex(V_KEYS_BOARD_PK);
    cf_envelope_content_t out;
    const cf_trusted_keys_t none = {nullptr, 0};
    CHECK(cf_open_provision_envelope(env.data(), env.size(), board_sk.data(), board_pk.data(), &none, nonce.data(),
                                     &out, nullptr, t::test_rng, nullptr) == CF_OPEN_SEAL_INVALID);
    const auto seal_pk = t::hex(V_KEYS_SEAL_PK);
    const cf_trusted_keys_t one = {seal_pk.data(), 1};
    CHECK(cf_open_provision_envelope(env.data(), 47, board_sk.data(), board_pk.data(), &one, nonce.data(), &out,
                                     nullptr, t::test_rng, nullptr) == CF_OPEN_SEAL_INVALID);
}

void provision_payload()
{
    cf_provision_t m;
    const uint8_t ok[] = {0x00, 0x10, 0x00, 0x02, 0xAA, 0xBB};
    CHECK(cf_provision_decode(ok, sizeof ok, &m) && m.elapsed_ms == 16 && m.envelope_len == 2 && m.envelope == ok + 4);
    CHECK(!cf_provision_decode(ok, 5, &m));
    CHECK(!cf_provision_decode(ok, 3, &m));
    const uint8_t empty[] = {0x00, 0x00, 0x00, 0x00};
    CHECK(cf_provision_decode(empty, sizeof empty, &m) && m.envelope_len == 0);
    uint8_t nonce[16];
    CHECK(!cf_nonce_msg_decode(ok, sizeof ok, nonce));
}

}  // namespace

void test_units()
{
    frame_errors();
    line_reader();
    base64_round_trip();
    numbers_and_labels();
    error_messages();
    status_reply_rules();
    info_rules();
    clock_maths();
    record();
    envelope_rules();
    provision_payload();
}
