// CampusFleet bus door display: shows the bus's rolling check-in QR code, set up over USB from CampusFleet.
// No Wi-Fi, no Bluetooth, no secret in the firmware image (docs/PROTOCOL.md).
#include "board.hpp"
#include "cf_core/cf_bytes.h"
#include "cf_core/cf_record.h"
#include "device.hpp"
#include "display.hpp"
#include "esp_log.h"
#include "serial_link.hpp"
#include "store.hpp"
#include "timekeeper.hpp"
#include "trusted_keys.hpp"

namespace {
constexpr const char *TAG = "cf_app";
}

extern "C" void app_main(void)
{
    trusted_keys::init();

    const bool nvs_ok = store::init();
    cf_bus_config_t config = {};
    const bool set_up = nvs_ok && store::load_bus_config(&config);
    board::init(set_up ? &config : nullptr);
    cf_wipe(&config, sizeof config);

    // Without NVS, device::init() falls back to a key kept in RAM for this start only.
    if (!device::init()) ESP_LOGE(TAG, "no device key: this board cannot be set up");
    uint8_t nonce[CF_NONCE_LEN];
    device::true_random(nonce, sizeof nonce);  // a new nonce at every start
    board::set_device_nonce(nonce);

    // Find the clock module before answering HELLO, so the first INFO already reports it.
    timekeeper::init();
    serial_link::start();

    board::set_screen_started(display::start());
    timekeeper::start();
}
