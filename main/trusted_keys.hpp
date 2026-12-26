// The server seal public keys this firmware accepts envelopes from (Kconfig CF_SERVER_SEAL_PUBKEY[_2]).
// Both are checked at compile time: a build with a malformed key fails.
#pragma once

#include "cf_core/cf_provision.h"

namespace trusted_keys {

/** Decodes the Kconfig keys. Call once at boot. */
void init();

/** One or two 32-byte X25519 public keys. */
const cf_trusted_keys_t &get();

/** True when the public development key is trusted: the screen then shows "DEV BUILD". */
bool dev_build();

}  // namespace trusted_keys
