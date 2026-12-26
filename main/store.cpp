#include "store.hpp"

#include "cf_core/cf_bytes.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace store {
namespace {

constexpr const char *TAG = "cf_store";
constexpr const char *kNamespace = "cfdisp";
constexpr const char *kDeviceKey = "dev_sk";
constexpr const char *kBusConfig = "bus";

class Handle {
public:
    explicit Handle(nvs_open_mode_t mode) { err_ = nvs_open(kNamespace, mode, &h_); }
    ~Handle()
    {
        if (err_ == ESP_OK) nvs_close(h_);
    }
    Handle(const Handle &) = delete;
    Handle &operator=(const Handle &) = delete;
    bool ok() const { return err_ == ESP_OK; }
    esp_err_t err() const { return err_; }
    nvs_handle_t get() const { return h_; }

private:
    nvs_handle_t h_ = 0;
    esp_err_t err_;
};

}  // namespace

bool init()
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // Happens on the first start after another firmware used this flash. Nothing of ours is lost in practice.
        ESP_LOGW(TAG, "NVS unusable (%s), erasing it", esp_err_to_name(err));
        if (nvs_flash_erase() != ESP_OK) return false;
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

Load load_device_key(uint8_t sk[32])
{
    Handle h(NVS_READONLY);
    if (h.err() == ESP_ERR_NVS_NOT_FOUND) return Load::Missing;  // namespace not created yet
    if (!h.ok()) return Load::Error;
    size_t len = 32;
    const esp_err_t err = nvs_get_blob(h.get(), kDeviceKey, sk, &len);
    if (err == ESP_ERR_NVS_NOT_FOUND) return Load::Missing;
    if (err == ESP_ERR_NVS_INVALID_LENGTH || (err == ESP_OK && len != 32)) {
        cf_wipe(sk, 32);
        return Load::Corrupt;
    }
    if (err != ESP_OK) {
        cf_wipe(sk, 32);
        return Load::Error;
    }
    return Load::Ok;
}

bool save_device_key(const uint8_t sk[32])
{
    Handle h(NVS_READWRITE);
    if (!h.ok()) return false;
    return nvs_set_blob(h.get(), kDeviceKey, sk, 32) == ESP_OK && nvs_commit(h.get()) == ESP_OK;
}

bool load_bus_config(cf_bus_config_t *out)
{
    Handle h(NVS_READONLY);
    if (!h.ok()) return false;
    uint8_t buf[CF_RECORD_MAX_LEN];
    size_t len = sizeof buf;
    const esp_err_t err = nvs_get_blob(h.get(), kBusConfig, buf, &len);
    bool ok = err == ESP_OK && cf_record_decode(buf, len, out);
    if (err == ESP_OK && !ok) ESP_LOGW(TAG, "stored bus setup is not valid; showing \"not set up\"");
    cf_wipe(buf, sizeof buf);
    return ok;
}

bool save_bus_config(const cf_bus_config_t &config)
{
    uint8_t buf[CF_RECORD_MAX_LEN];
    size_t len = 0;
    if (!cf_record_encode(&config, buf, sizeof buf, &len)) return false;
    bool ok = false;
    {
        Handle h(NVS_READWRITE);
        ok = h.ok() && nvs_set_blob(h.get(), kBusConfig, buf, len) == ESP_OK && nvs_commit(h.get()) == ESP_OK;
    }
    cf_wipe(buf, sizeof buf);
    if (ok) {
        // Read it back: the key is only reported as stored when it really is.
        cf_bus_config_t check;
        ok = load_bus_config(&check) && check.bus_id == config.bus_id && check.key_version == config.key_version &&
             cf_ct_equal(check.bus_key, config.bus_key, sizeof check.bus_key);
        cf_wipe(&check, sizeof check);
    }
    return ok;
}

}  // namespace store
