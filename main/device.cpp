#include "device.hpp"

#include <cstdio>
#include <cstring>

#include "bootloader_random.h"
#include "cf_core/cf_bytes.h"
#include "cf_core/cf_hpke.h"
#include "cf_core/cf_msg.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "store.hpp"
#include "trusted_keys.hpp"

namespace device {
namespace {

constexpr const char *TAG = "cf_device";

uint8_t s_sk[32];
uint8_t s_pk[32];
esp_chip_info_t s_chip;
uint8_t s_mac[6];
char s_mac_text[18];
char s_firmware[CF_MAX_FIRMWARE_LEN + 1];

SemaphoreHandle_t s_rng_mutex;
StaticSemaphore_t s_rng_mutex_buf;

void load_identity()
{
    esp_chip_info(&s_chip);
    if (esp_efuse_mac_get_default(s_mac) != ESP_OK) {
        std::memset(s_mac, 0, sizeof s_mac);
    }
    std::snprintf(s_mac_text, sizeof s_mac_text, "%02X:%02X:%02X:%02X:%02X:%02X", s_mac[0], s_mac[1], s_mac[2],
                  s_mac[3], s_mac[4], s_mac[5]);

    // INFO carries the version as a label (1..31 of [0-9A-Za-z .-]); anything else is replaced, never dropped.
    const char *v = esp_app_get_description()->version;
    size_t n = 0;
    for (; v[n] != '\0' && n < CF_MAX_FIRMWARE_LEN; n++) {
        s_firmware[n] = cf_label_ok(&v[n], 1) ? v[n] : '-';
    }
    if (n == 0) s_firmware[n++] = '0';
    s_firmware[n] = '\0';
}

}  // namespace

void true_random(void *buf, size_t len)
{
    xSemaphoreTake(s_rng_mutex, portMAX_DELAY);
    bootloader_random_enable();
    esp_fill_random(buf, len);
    bootloader_random_disable();
    xSemaphoreGive(s_rng_mutex);
}

int mbedtls_rng(void *ctx, unsigned char *out, size_t len)
{
    (void)ctx;
    esp_fill_random(out, len);
    return 0;
}

bool init()
{
    s_rng_mutex = xSemaphoreCreateMutexStatic(&s_rng_mutex_buf);
    load_identity();

    const store::Load loaded = store::load_device_key(s_sk);
    if (loaded == store::Load::Error) {
        // NVS did not answer: do not overwrite a key that may still be there. This start uses a key kept in RAM
        // only, so a setup made now has to be repeated after the next restart.
        ESP_LOGE(TAG, "could not read the device key; using a temporary one");
        true_random(s_sk, sizeof s_sk);
    } else if (loaded != store::Load::Ok) {
        // First start (or a damaged entry): make the key once and keep it for good.
        if (loaded == store::Load::Corrupt) ESP_LOGW(TAG, "stored device key damaged; making a new one");
        true_random(s_sk, sizeof s_sk);
        if (!store::save_device_key(s_sk)) ESP_LOGE(TAG, "could not save the device key");
    }
    if (!cf_x25519_public(s_sk, s_pk, mbedtls_rng, nullptr)) {
        ESP_LOGE(TAG, "device key invalid");
        return false;
    }
    return true;
}

const uint8_t *public_key()
{
    return s_pk;
}

cf_open_result_t open_provision(const uint8_t *envelope, size_t len, const uint8_t nonce[CF_NONCE_LEN],
                                cf_envelope_content_t *out)
{
    return cf_open_provision_envelope(envelope, len, s_sk, s_pk, &trusted_keys::get(), nonce, out, nullptr,
                                      mbedtls_rng, nullptr);
}

uint8_t chip_model()
{
    return static_cast<uint8_t>(s_chip.model);
}

uint16_t chip_revision()
{
    return s_chip.revision;
}

const uint8_t *mac()
{
    return s_mac;
}

const char *mac_text()
{
    return s_mac_text;
}

const char *firmware_version()
{
    return s_firmware;
}

}  // namespace device
