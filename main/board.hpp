// Shared state of the door display (bus setup, clock and screen flags, device nonce), behind one mutex.
// The bus key never leaves board.cpp: callers get the code it makes, not the key.
#pragma once

#include <cstddef>
#include <cstdint>

#include "cf_core/cf_msg.h"
#include "cf_core/cf_record.h"

namespace board {

struct Snapshot {
    bool set_up;
    uint32_t bus_id;      // 0 when not set up
    uint32_t key_version; // 0 when not set up
    uint8_t step_seconds;
    char bus_number[CF_MAX_BUS_NUMBER_LEN + 1];
    bool clock_found;
    bool clock_valid;
    bool screen_started;
    bool saving;  // a PROVISION is running
    uint8_t flags;
};

/** Call once before any other function. `config` may be null (not set up). */
void init(const cf_bus_config_t *config);

Snapshot snapshot();
uint8_t flags();

void set_bus_config(const cf_bus_config_t &config);
void set_clock(bool found, bool valid);
void set_screen_started(bool started);
void set_saving(bool saving);

void device_nonce(uint8_t out[CF_NONCE_LEN]);
void set_device_nonce(const uint8_t nonce[CF_NONCE_LEN]);

/**
 * The QR text for `unix_ms` ("cf://b/<busId>?t=<block>&k=<token>"), and its block. False (and "") when the display
 * is not set up. Does not look at the clock flags: callers decide whether the time is valid.
 */
bool code_at(uint64_t unix_ms, char *out, size_t cap, uint64_t *block);

}  // namespace board
