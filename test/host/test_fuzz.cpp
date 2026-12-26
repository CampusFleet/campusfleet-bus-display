// Robustness: 200,000 random and mutated inputs into every decoder and the line reader (run under ASan + UBSan).
// Every input sits in a heap block of exactly its size, so any read past the end is reported. Whatever a decoder
// accepts must also re-encode to the same bytes (no lenient parsing).
#include <cstdlib>
#include <string>

#include "cf_core/cf_bytes.h"
#include "cf_core/cf_frame.h"
#include "cf_core/cf_hpke.h"
#include "cf_core/cf_msg.h"
#include "cf_core/cf_provision.h"
#include "cf_core/cf_record.h"
#include "cf_core/cf_time.h"
#include "test_util.hpp"
#include "vectors.h"

namespace {

constexpr int ITERATIONS = 200000;
constexpr int HPKE_ITERATIONS = 1500;

/* A heap copy of exactly n bytes (malloc(0) for empty input, so even one read is caught). */
class Exact {
public:
    explicit Exact(const std::vector<uint8_t> &v) : n_(v.size()), p_(static_cast<uint8_t *>(std::malloc(v.size())))
    {
        if (n_ > 0) std::memcpy(p_, v.data(), n_);
    }
    ~Exact() { std::free(p_); }
    Exact(const Exact &) = delete;
    Exact &operator=(const Exact &) = delete;
    const uint8_t *data() const { return p_; }
    const char *text() const { return reinterpret_cast<const char *>(p_); }
    size_t size() const { return n_; }

private:
    size_t n_;
    uint8_t *p_;
};

std::vector<uint8_t> bytes_of(const std::string &s)
{
    return std::vector<uint8_t>(s.begin(), s.end());
}

std::vector<uint8_t> mutate(t::Rng &r, std::vector<uint8_t> v)
{
    static const uint8_t interesting[] = {0x00, 0x01, 0x02, 0x0F, 0x10, 0x11, 0x1F, 0x20, 0x2C, 0x60,
                                          0x61, 0x7E, 0x7F, 0x80, 0xFF, '\r', '\n', '=', '+', '/'};
    const uint32_t ops = 1 + r.below(4);
    for (uint32_t k = 0; k < ops; k++) {
        const uint32_t pos = r.below(static_cast<uint32_t>(v.size() + 1));
        switch (r.below(8)) {
        case 0:
            if (!v.empty()) v[r.below(static_cast<uint32_t>(v.size()))] ^= static_cast<uint8_t>(1u << r.below(8));
            break;
        case 1:
            if (!v.empty()) v[r.below(static_cast<uint32_t>(v.size()))] = r.byte();
            break;
        case 2:
            v.insert(v.begin() + pos, r.byte());
            break;
        case 3:
            if (pos < v.size()) v.erase(v.begin() + pos);
            break;
        case 4:
            v.resize(r.below(static_cast<uint32_t>(v.size() + 1)));
            break;
        case 5:
            for (uint32_t i = r.below(17); i > 0; i--) v.push_back(r.byte());
            break;
        case 6:
            if (!v.empty()) v[r.below(static_cast<uint32_t>(v.size()))] = interesting[r.below(sizeof interesting)];
            break;
        default:
            if (!v.empty()) {
                const uint32_t start = r.below(static_cast<uint32_t>(v.size()));
                const uint32_t len = r.below(static_cast<uint32_t>(v.size() - start) + 1);
                std::vector<uint8_t> slice(v.begin() + start, v.begin() + start + len);
                v.insert(v.begin() + pos, slice.begin(), slice.end());
            }
            break;
        }
    }
    if (v.size() > 1100) v.resize(1100);
    return v;
}

std::vector<uint8_t> random_bytes(t::Rng &r, uint32_t max)
{
    std::vector<uint8_t> v(r.below(max + 1));
    for (auto &b : v) b = r.byte();
    return v;
}

std::vector<uint8_t> random_b64_line(t::Rng &r)
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::vector<uint8_t> v;
    if (r.below(4) != 0) v = bytes_of("CF1:");
    for (uint32_t i = r.below(560); i > 0; i--) v.push_back(static_cast<uint8_t>(alphabet[r.below(64)]));
    return v;
}

std::string encode_line(uint8_t type, const uint8_t *p, size_t n)
{
    char buf[CF_MAX_ENCODED_LINE];
    size_t len = 0;
    if (!cf_frame_encode_line(type, p, n, buf, sizeof buf, &len)) return std::string();
    return std::string(buf, len);
}

struct Stats {
    long inputs = 0;
    long frames_ok = 0;
    long accepted[10] = {0};
    long lines = 0;
};

bool same_bytes(const uint8_t *a, size_t an, const uint8_t *b, size_t bn)
{
    return an == bn && (an == 0 || std::memcmp(a, b, an) == 0);
}

/* Every payload decoder on one input; accepted inputs must re-encode to themselves. */
void payload_decoders(const Exact &in, Stats &st)
{
    const uint8_t *p = in.data();
    const size_t n = in.size();
    uint8_t out[512];
    size_t len = 0;

    uint8_t nonce[16];
    if (cf_nonce_msg_decode(p, n, nonce)) {
        st.accepted[0]++;
        CHECK(n == 16 && cf_nonce_msg_encode(nonce, out, sizeof out, &len) && same_bytes(out, len, p, n));
    }
    cf_info_t info;
    if (cf_info_decode(p, n, &info)) {
        st.accepted[1]++;
        CHECK(cf_info_encode(&info, out, sizeof out, &len) && same_bytes(out, len, p, n));
    }
    cf_provision_t prov;
    if (cf_provision_decode(p, n, &prov)) {
        st.accepted[2]++;
        CHECK(prov.envelope >= p && prov.envelope + prov.envelope_len == p + n);
        CHECK(cf_provision_encode(prov.elapsed_ms, prov.envelope, prov.envelope_len, out, sizeof out, &len) &&
              same_bytes(out, len, p, n));
    }
    cf_provisioned_t pd;
    if (cf_provisioned_decode(p, n, &pd)) {
        st.accepted[3]++;
        CHECK(cf_provisioned_encode(&pd, out, sizeof out, &len) && same_bytes(out, len, p, n));
    }
    cf_status_reply_t sr;
    if (cf_status_reply_decode(p, n, &sr)) {
        st.accepted[4]++;
        CHECK(cf_status_reply_encode(&sr, out, sizeof out, &len) && same_bytes(out, len, p, n));
    }
    cf_error_t er;
    if (cf_error_decode(p, n, &er)) {
        st.accepted[5]++;
        if (cf_printable_ok(reinterpret_cast<const char *>(p + 3), n - 3)) {
            CHECK(cf_error_encode(er.request_type, er.code, er.message, out, sizeof out, &len) &&
                  same_bytes(out, len, p, n));
        }
    }
    cf_envelope_content_t ec;
    if (cf_envelope_content_decode(p, n, &ec)) {
        st.accepted[6]++;
        CHECK(cf_envelope_content_encode(&ec, out, sizeof out, &len) && same_bytes(out, len, p, n));
    }
    cf_bus_config_t rc;
    if (cf_record_decode(p, n, &rc)) {
        st.accepted[7]++;
        CHECK(cf_record_encode(&rc, out, sizeof out, &len) && same_bytes(out, len, p, n));
    }
    if (n >= CF_DS3231_TIME_REGS) {
        const Exact regs(std::vector<uint8_t>(p, p + CF_DS3231_TIME_REGS));
        int64_t ts = 0;
        if (cf_ds3231_decode(regs.data(), &ts)) {
            st.accepted[8]++;
            uint8_t again[CF_DS3231_TIME_REGS];
            int64_t ts2 = -1;
            CHECK(cf_ds3231_encode(ts, again) && cf_ds3231_decode(again, &ts2) && ts2 == ts);
        }
        (void)cf_ds3231_temperature_cx100(p[0], p[1]);
    }
}

void text_decoders(const Exact &in, Stats &st)
{
    uint8_t out[1200];
    size_t len = 0;
    if (cf_b64url_decode(in.text(), in.size(), out, sizeof out, &len)) {
        st.accepted[9]++;
        char text[1700];
        size_t tl = 0;
        CHECK(cf_b64url_encode(out, len, text, sizeof text, &tl) && same_bytes(reinterpret_cast<uint8_t *>(text), tl,
                                                                              in.data(), in.size()));
    }
    cf_frame_t f;
    if (cf_frame_decode_line(in.text(), in.size(), &f)) {
        CHECK(f.payload_len <= CF_MAX_PAYLOAD);
        CHECK(f.type >= -1 && f.type <= 255);
        if (f.err == CF_FRAME_OK) {
            st.frames_ok++;
            std::string line = encode_line(static_cast<uint8_t>(f.type), f.payload, f.payload_len);
            line.pop_back();
            std::string original(in.text(), in.size());
            if (!original.empty() && original.back() == '\r') original.pop_back();
            CHECK(line == original);
            payload_decoders(Exact(std::vector<uint8_t>(f.payload, f.payload + f.payload_len)), st);
        }
    }
}

void line_reader_stream(cf_line_reader_t &reader, const Exact &in, Stats &st)
{
    for (size_t i = 0; i < in.size(); i++) {
        const char *line = nullptr;
        size_t len = 0;
        if (cf_line_reader_push(&reader, in.data()[i], &line, &len)) {
            st.lines++;
            CHECK(len <= CF_MAX_LINE_CHARS + 1);
            CHECK(std::memchr(line, '\n', len) == nullptr);
            const Exact copy(std::vector<uint8_t>(line, line + len));
            text_decoders(copy, st);
        }
    }
}

std::vector<std::vector<uint8_t>> payload_seeds()
{
    std::vector<std::vector<uint8_t>> seeds;
    const char *lines[] = {V_FRAME_HELLO,       V_FRAME_STATUS,        V_FRAME_PROVISION_ELAPSED_1234,
                           V_FRAME_INFO_NOT_SET_UP, V_FRAME_PROVISIONED, V_FRAME_STATUS_REPLY,
                           V_FRAME_ERROR_SEAL_INVALID};
    for (const char *l : lines) {
        std::string s(l);
        s.pop_back();
        cf_frame_t f;
        if (cf_frame_decode_line(s.data(), s.size(), &f) && f.err == CF_FRAME_OK) {
            seeds.emplace_back(f.payload, f.payload + f.payload_len);
        }
    }
    seeds.push_back(t::hex(V_PROVISION_PLAINTEXT));
    cf_bus_config_t c = {};
    c.bus_id = 37;
    c.key_version = 3;
    c.step_seconds = 2;
    std::strcpy(c.bus_number, "37");
    uint8_t rec[CF_RECORD_MAX_LEN];
    size_t n = 0;
    if (cf_record_encode(&c, rec, sizeof rec, &n)) seeds.emplace_back(rec, rec + n);
    uint8_t regs[CF_DS3231_TIME_REGS];
    if (cf_ds3231_encode(1795000000, regs)) seeds.emplace_back(regs, regs + sizeof regs);
    return seeds;
}

void decoders()
{
    t::Rng r(20261226);
    const auto payloads = payload_seeds();
    std::vector<std::vector<uint8_t>> lines;
    for (const char *l : {V_FRAME_HELLO, V_FRAME_STATUS, V_FRAME_PROVISION_ELAPSED_1234, V_FRAME_INFO_NOT_SET_UP,
                          V_FRAME_PROVISIONED, V_FRAME_STATUS_REPLY, V_FRAME_ERROR_SEAL_INVALID}) {
        lines.push_back(bytes_of(l));
    }
    Stats st;
    cf_line_reader_t reader;
    cf_line_reader_init(&reader);

    for (int i = 0; i < ITERATIONS; i++) {
        std::vector<uint8_t> input;
        switch (r.below(5)) {
        case 0:
            input = random_bytes(r, 640);
            break;
        case 1:
            input = mutate(r, payloads[r.below(static_cast<uint32_t>(payloads.size()))]);
            break;
        case 2:
            input = mutate(r, lines[r.below(static_cast<uint32_t>(lines.size()))]);
            break;
        case 3:
            input = random_b64_line(r);
            break;
        default: {
            // A well-formed frame around a random or mutated payload, then maybe damaged.
            std::vector<uint8_t> payload = r.below(2) ? random_bytes(r, CF_MAX_PAYLOAD)
                                                      : mutate(r, payloads[r.below(static_cast<uint32_t>(payloads.size()))]);
            if (payload.size() > CF_MAX_PAYLOAD) payload.resize(CF_MAX_PAYLOAD);
            static const uint8_t types[] = {0x01, 0x02, 0x03, 0x7F, 0x81, 0x82, 0x83, 0x00, 0xFF};
            input = bytes_of(encode_line(types[r.below(sizeof types)], payload.data(), payload.size()));
            if (r.below(3) == 0) input = mutate(r, input);
            break;
        }
        }
        st.inputs++;
        const Exact in(input);
        payload_decoders(in, st);
        // Lines are fed without their newline to the text decoders, and with it to the line reader.
        std::vector<uint8_t> no_nl = input;
        if (!no_nl.empty() && no_nl.back() == '\n') no_nl.pop_back();
        text_decoders(Exact(no_nl), st);
        line_reader_stream(reader, in, st);
    }
    std::printf("  %ld inputs, %ld good frames, %ld lines from the reader\n", st.inputs, st.frames_ok, st.lines);
    std::printf("  accepted: hello/status %ld, info %ld, provision %ld, provisioned %ld, status_reply %ld, error %ld,\n"
                "            envelope %ld, record %ld, ds3231 %ld, base64url %ld\n",
                st.accepted[0], st.accepted[1], st.accepted[2], st.accepted[3], st.accepted[4], st.accepted[5],
                st.accepted[6], st.accepted[7], st.accepted[8], st.accepted[9]);
    // The mutations must reach the accept paths too, or the round-trip checks above prove nothing.
    for (long a : st.accepted) CHECK(a > 0);
}

void envelopes()
{
    t::Rng r(9180);
    const auto env = t::hex(V_PROVISION_ENVELOPE);
    const auto board_sk = t::hex(V_KEYS_BOARD_SK), board_pk = t::hex(V_KEYS_BOARD_PK);
    const auto seal_pk = t::hex(V_KEYS_SEAL_PK);
    const auto nonce = t::hex(V_PROVISION_DEVICE_NONCE);
    const cf_trusted_keys_t trusted = {seal_pk.data(), 1};
    long opened = 0;
    for (int i = 0; i < HPKE_ITERATIONS; i++) {
        const auto input = r.below(5) == 0 ? random_bytes(r, 300) : mutate(r, env);
        const Exact in(input);
        cf_envelope_content_t out;
        const cf_open_result_t res = cf_open_provision_envelope(in.data(), in.size(), board_sk.data(), board_pk.data(),
                                                                &trusted, nonce.data(), &out, nullptr, t::test_rng,
                                                                nullptr);
        if (res == CF_OPEN_OK) {
            opened++;
            CHECK(input == env);  // only the untouched envelope opens
        } else {
            CHECK(res == CF_OPEN_SEAL_INVALID);
        }
    }
    // Raw X25519 with random public keys never yields an all-zero secret.
    for (int i = 0; i < 300; i++) {
        std::vector<uint8_t> pk(32);
        for (auto &b : pk) b = r.byte();
        if (r.below(4) == 0) {
            std::fill(pk.begin(), pk.end(), 0);  // 0 or 1: small order
            pk[0] = static_cast<uint8_t>(r.below(2));
        }
        const Exact in(pk);
        uint8_t shared[32];
        if (cf_x25519(board_sk.data(), in.data(), shared, t::test_rng, nullptr)) {
            uint8_t any = 0;
            for (uint8_t b : shared) any |= b;
            CHECK(any != 0);
        }
    }
    std::printf("  %d envelopes (%ld opened: the original only)\n", HPKE_ITERATIONS, opened);
}

}  // namespace

void test_fuzz()
{
    decoders();
    envelopes();
}
