// The board's identity: X25519 device key (made once from the hardware RNG, kept in NVS), chip and MAC, firmware
// version. The private key stays in device.cpp and is only used to open setup envelopes.
#pragma once

#include <cstddef>
#include <cstdint>

#include "cf_core/cf_provision.h"

namespace device {

/** Loads the device key from NVS, or makes and saves one on the first start. False when there is no key. */
bool init();

const uint8_t *public_key();  // 32 bytes, RFC 7748 encoding

/** True random bytes: the SAR ADC entropy source is on while reading the RNG (no Wi-Fi or Bluetooth here). */
void true_random(void *buf, size_t len);

/** cf_open_provision_envelope with the device key and the trusted server keys. */
cf_open_result_t open_provision(const uint8_t *envelope, size_t len, const uint8_t nonce[CF_NONCE_LEN],
                                cf_envelope_content_t *out);

/** RNG for mbedtls blinding (cf_rng_fn). */
int mbedtls_rng(void *ctx, unsigned char *out, size_t len);

uint8_t chip_model();
uint16_t chip_revision();  // major * 100 + minor
const uint8_t *mac();      // base MAC from eFuse, 6 bytes
const char *mac_text();    // "24:6F:28:AA:BB:CC"
const char *firmware_version();

}  // namespace device
