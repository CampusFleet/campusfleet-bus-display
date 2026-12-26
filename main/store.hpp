// NVS storage, namespace "cfdisp": the device private key ("dev_sk") and the bus setup ("bus", one blob).
// The NVS partition (0x9000) is outside the images the setup screen writes, so both survive firmware updates.
#pragma once

#include <cstdint>

#include "cf_core/cf_record.h"

namespace store {

/** Missing: never stored. Corrupt: stored but not 32 bytes. Error: NVS could not be read. */
enum class Load { Ok, Missing, Corrupt, Error };

/** nvs_flash_init; erases and starts again only when NVS is full or from a newer NVS version. */
bool init();

Load load_device_key(uint8_t sk[32]);
bool save_device_key(const uint8_t sk[32]);

/** False when there is no setup or it does not decode (the display is then "not set up"). */
bool load_bus_config(cf_bus_config_t *out);

/** busId, keyVersion, bus key, bus number and step in one blob, then one nvs_commit. */
bool save_bus_config(const cf_bus_config_t &config);

}  // namespace store
