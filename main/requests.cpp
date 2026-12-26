#include "requests.hpp"

#include <cstring>

#include "board.hpp"
#include "cf_core/cf_bytes.h"
#include "cf_core/cf_code.h"
#include "cf_core/cf_frame.h"
#include "cf_core/cf_msg.h"
#include "cf_core/cf_record.h"
#include "device.hpp"
#include "esp_log.h"
#include "serial_link.hpp"
#include "store.hpp"
#include "timekeeper.hpp"

namespace requests {
namespace {

constexpr const char *TAG = "cf_req";
constexpr uint32_t kMaxElapsedMs = 10000;

/* Zeroes a buffer when it goes out of scope (bus key material on every return path). */
class Wipe {
public:
    Wipe(void *p, size_t n) : p_(p), n_(n) {}
    ~Wipe() { cf_wipe(p_, n_); }
    Wipe(const Wipe &) = delete;
    Wipe &operator=(const Wipe &) = delete;

private:
    void *p_;
    size_t n_;
};

/* "Saving the key…" on the screen while a PROVISION runs. */
class SavingScreen {
public:
    SavingScreen() { board::set_saving(true); }
    ~SavingScreen() { board::set_saving(false); }
    SavingScreen(const SavingScreen &) = delete;
    SavingScreen &operator=(const SavingScreen &) = delete;
};

void send_error(uint8_t request_type, uint8_t code, const char *message)
{
    uint8_t p[CF_ERROR_MAX_LEN];
    size_t n = 0;
    if (cf_error_encode(request_type, code, message, p, sizeof p, &n)) serial_link::send(CF_MSG_ERROR, p, n);
}

void on_hello(const cf_frame_t &f)
{
    cf_info_t info = {};
    if (!cf_nonce_msg_decode(f.payload, f.payload_len, info.host_nonce)) {
        send_error(CF_MSG_HELLO, CF_ERR_BAD_PAYLOAD, "HELLO needs a 16-byte nonce");
        return;
    }
    const board::Snapshot s = board::snapshot();
    info.protocol = CF_PROTOCOL_VERSION;
    info.chip = device::chip_model();
    info.chip_revision = device::chip_revision();
    std::memcpy(info.mac, device::mac(), CF_MAC_LEN);
    std::memcpy(info.device_public_key, device::public_key(), CF_X25519_KEY_LEN);
    board::device_nonce(info.device_nonce);
    info.flags = s.flags;
    info.bus_id = s.bus_id;
    info.key_version = s.key_version;
    info.time_ms = s.clock_valid ? static_cast<uint64_t>(timekeeper::now_ms()) : 0;
    std::strncpy(info.firmware_version, device::firmware_version(), CF_MAX_FIRMWARE_LEN);
    std::memcpy(info.bus_number, s.bus_number, sizeof info.bus_number);

    uint8_t p[CF_INFO_MAX_LEN];
    size_t n = 0;
    if (cf_info_encode(&info, p, sizeof p, &n)) serial_link::send(CF_MSG_INFO, p, n);
}

void on_status(const cf_frame_t &f)
{
    cf_status_reply_t r = {};
    if (!cf_nonce_msg_decode(f.payload, f.payload_len, r.host_nonce)) {
        send_error(CF_MSG_STATUS, CF_ERR_BAD_PAYLOAD, "STATUS needs a 16-byte nonce");
        return;
    }
    r.temperature_cx100 = timekeeper::temperature_cx100();
    const board::Snapshot s = board::snapshot();
    r.flags = s.flags;
    r.bus_id = s.bus_id;
    r.key_version = s.key_version;
    if (s.clock_valid) {
        // timeMs and the code come from the same instant: the code is the one on the screen now.
        const int64_t now = timekeeper::now_ms();
        r.time_ms = static_cast<uint64_t>(now);
        if (s.set_up) board::code_at(static_cast<uint64_t>(now), r.code, sizeof r.code, nullptr);
    }
    uint8_t p[CF_STATUS_REPLY_MAX_LEN];
    size_t n = 0;
    if (cf_status_reply_encode(&r, p, sizeof p, &n)) serial_link::send(CF_MSG_STATUS_REPLY, p, n);
}

void on_provision(const cf_frame_t &f, int64_t received_us)
{
    cf_provision_t req;
    if (!cf_provision_decode(f.payload, f.payload_len, &req)) {
        send_error(CF_MSG_PROVISION, CF_ERR_BAD_PAYLOAD, "Envelope length does not match");
        return;
    }
    SavingScreen saving;

    uint8_t nonce[CF_NONCE_LEN];
    board::device_nonce(nonce);
    cf_envelope_content_t c;
    Wipe wipe_content(&c, sizeof c);
    switch (device::open_provision(req.envelope, req.envelope_len, nonce, &c)) {
    case CF_OPEN_OK:
        break;
    case CF_OPEN_NONCE_MISMATCH:
        send_error(CF_MSG_PROVISION, CF_ERR_NONCE_MISMATCH, "Made for an earlier connection");
        return;
    case CF_OPEN_BAD_PAYLOAD:
        send_error(CF_MSG_PROVISION, CF_ERR_BAD_PAYLOAD, "Envelope content not valid");
        return;
    case CF_OPEN_SEAL_INVALID:
    default:
        send_error(CF_MSG_PROVISION, CF_ERR_SEAL_INVALID, "Not sealed by CampusFleet for this board");
        return;
    }
    if (!timekeeper::plausible_unix_ms(c.server_time_ms)) {
        send_error(CF_MSG_PROVISION, CF_ERR_BAD_PAYLOAD, "Server time out of range");
        return;
    }

    // The proof first: if it cannot be made, nothing has been changed yet.
    cf_provisioned_t out = {};
    char key_hex[CF_KEY_HEX_LEN + 1];
    Wipe wipe_hex(key_hex, sizeof key_hex);
    cf_bus_key_hex(c.bus_key, key_hex);
    if (!cf_setup_proof(key_hex, c.provision_id, c.bus_id, c.key_version, out.proof)) {
        send_error(CF_MSG_PROVISION, CF_ERR_BUSY, "Out of memory");
        return;
    }

    const uint32_t elapsed = req.elapsed_ms < kMaxElapsedMs ? req.elapsed_ms : kMaxElapsedMs;
    switch (timekeeper::set_from_server(c.server_time_ms, elapsed, received_us)) {
    case timekeeper::SetResult::Ok:
        break;
    case timekeeper::SetResult::NoModule:
        send_error(CF_MSG_PROVISION, CF_ERR_CLOCK, "Clock module not found");
        return;
    case timekeeper::SetResult::Failed:
    default:
        send_error(CF_MSG_PROVISION, CF_ERR_CLOCK, "Clock module not writable");
        return;
    }

    cf_bus_config_t config = {};
    Wipe wipe_config(&config, sizeof config);
    config.bus_id = c.bus_id;
    config.key_version = c.key_version;
    std::memcpy(config.bus_key, c.bus_key, sizeof config.bus_key);
    config.step_seconds = c.step_seconds;
    std::memcpy(config.bus_number, c.bus_number, sizeof config.bus_number);
    if (!store::save_bus_config(config)) {
        send_error(CF_MSG_PROVISION, CF_ERR_STORAGE, "Could not save the key");
        return;
    }
    board::set_bus_config(config);

    uint8_t next_nonce[CF_NONCE_LEN];
    device::true_random(next_nonce, sizeof next_nonce);
    board::set_device_nonce(next_nonce);

    std::memcpy(out.provision_id, c.provision_id, CF_PROVISION_ID_LEN);
    out.bus_id = c.bus_id;
    out.key_version = c.key_version;
    out.time_ms = static_cast<uint64_t>(timekeeper::now_ms());
    out.flags = board::flags();
    std::memcpy(out.device_nonce, next_nonce, CF_NONCE_LEN);
    uint8_t p[CF_PROVISIONED_LEN];
    size_t n = 0;
    if (cf_provisioned_encode(&out, p, sizeof p, &n)) serial_link::send(CF_MSG_PROVISIONED, p, n);
    ESP_LOGI(TAG, "set up for bus %s (key version %u)", c.bus_number, static_cast<unsigned>(c.key_version));
}

cf_frame_t s_frame;  // only the serial task uses it

}  // namespace

void on_line(const char *line, size_t len, int64_t received_us)
{
    cf_frame_t &f = s_frame;
    if (!cf_frame_decode_line(line, len, &f)) return;  // boot or log text
    if (f.type < 0) return;                             // type not readable: ignored
    // Board -> host types (0x7F..0xFF) are never answered, so two boards wired together cannot ping-pong.
    if (f.type >= CF_MSG_ERROR) return;
    if (f.err != CF_FRAME_OK) {
        send_error(static_cast<uint8_t>(f.type), CF_ERR_BAD_FRAME, "Bad frame");
        return;
    }
    switch (f.type) {
    case CF_MSG_HELLO:
        on_hello(f);
        break;
    case CF_MSG_STATUS:
        on_status(f);
        break;
    case CF_MSG_PROVISION:
        on_provision(f, received_us);
        break;
    default:
        send_error(static_cast<uint8_t>(f.type), CF_ERR_UNSUPPORTED, "Unknown message");
        break;
    }
}

}  // namespace requests
