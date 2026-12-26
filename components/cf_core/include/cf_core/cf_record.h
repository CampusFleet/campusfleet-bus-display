/*
 * The board's bus setup as one NVS blob, written in a single nvs_set_blob + nvs_commit so a power cut leaves either
 * the old or the new setup, never a mix:
 *   version u8 (1) · busId u32 · keyVersion u32 · busKey[16] · stepSeconds u8 · busNumberLen u8 · busNumber
 * Integers big-endian. Pure C.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cf_core/cf_msg.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CF_RECORD_VERSION 1
#define CF_RECORD_MAX_LEN (27 + CF_MAX_BUS_NUMBER_LEN)

typedef struct {
    uint32_t bus_id;
    uint32_t key_version;
    uint8_t bus_key[CF_BUS_KEY_LEN];
    uint8_t step_seconds;
    char bus_number[CF_MAX_BUS_NUMBER_LEN + 1];
} cf_bus_config_t;

/** True for a setup the board can use: busId >= 1, keyVersion >= 1, step 2 s, bus number 1..15 label chars. */
bool cf_bus_config_valid(const cf_bus_config_t *c);

bool cf_record_encode(const cf_bus_config_t *c, uint8_t *out, size_t cap, size_t *len);
bool cf_record_decode(const uint8_t *p, size_t len, cf_bus_config_t *c);

#ifdef __cplusplus
}
#endif
