#include "board.hpp"

#include <cstring>

#include "cf_core/cf_bytes.h"
#include "cf_core/cf_code.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace board {
namespace {

SemaphoreHandle_t s_mutex;
StaticSemaphore_t s_mutex_buf;

struct State {
    bool set_up;
    cf_bus_config_t config;
    bool clock_found;
    bool clock_valid;
    bool screen_started;
    bool saving;
    uint8_t nonce[CF_NONCE_LEN];
} s_state;

class Lock {
public:
    Lock() { xSemaphoreTake(s_mutex, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(s_mutex); }
    Lock(const Lock &) = delete;
    Lock &operator=(const Lock &) = delete;
};

uint8_t flags_locked()
{
    uint8_t f = 0;
    if (s_state.set_up) f |= CF_FLAG_SET_UP;
    if (s_state.clock_found) f |= CF_FLAG_CLOCK_FOUND;
    if (s_state.clock_valid) f |= CF_FLAG_CLOCK_VALID;
    if (s_state.screen_started) f |= CF_FLAG_SCREEN;
    return f;
}

}  // namespace

void init(const cf_bus_config_t *config)
{
    s_mutex = xSemaphoreCreateMutexStatic(&s_mutex_buf);
    std::memset(&s_state, 0, sizeof s_state);
    if (config != nullptr && cf_bus_config_valid(config)) {
        s_state.config = *config;
        s_state.set_up = true;
    }
}

Snapshot snapshot()
{
    Lock lock;
    Snapshot s = {};
    s.set_up = s_state.set_up;
    if (s_state.set_up) {
        s.bus_id = s_state.config.bus_id;
        s.key_version = s_state.config.key_version;
        s.step_seconds = s_state.config.step_seconds;
        std::memcpy(s.bus_number, s_state.config.bus_number, sizeof s.bus_number);
    }
    s.clock_found = s_state.clock_found;
    s.clock_valid = s_state.clock_valid;
    s.screen_started = s_state.screen_started;
    s.saving = s_state.saving;
    s.flags = flags_locked();
    return s;
}

uint8_t flags()
{
    Lock lock;
    return flags_locked();
}

void set_bus_config(const cf_bus_config_t &config)
{
    Lock lock;
    cf_wipe(&s_state.config, sizeof s_state.config);
    s_state.config = config;
    s_state.set_up = cf_bus_config_valid(&config);
}

void set_clock(bool found, bool valid)
{
    Lock lock;
    s_state.clock_found = found;
    s_state.clock_valid = found && valid;
}

void set_screen_started(bool started)
{
    Lock lock;
    s_state.screen_started = started;
}

void set_saving(bool saving)
{
    Lock lock;
    s_state.saving = saving;
}

void device_nonce(uint8_t out[CF_NONCE_LEN])
{
    Lock lock;
    std::memcpy(out, s_state.nonce, CF_NONCE_LEN);
}

void set_device_nonce(const uint8_t nonce[CF_NONCE_LEN])
{
    Lock lock;
    std::memcpy(s_state.nonce, nonce, CF_NONCE_LEN);
}

bool code_at(uint64_t unix_ms, char *out, size_t cap, uint64_t *block)
{
    Lock lock;
    if (!s_state.set_up) {
        if (cap > 0) out[0] = '\0';
        return false;
    }
    const cf_bus_config_t &c = s_state.config;
    if (block != nullptr) *block = cf_block_at(unix_ms, c.step_seconds);
    return cf_display_code_at(c.bus_key, c.bus_id, unix_ms, c.step_seconds, out, cap, nullptr);
}

}  // namespace board
