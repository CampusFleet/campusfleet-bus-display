#include "rtc_ds3231.hpp"

#include "cf_core/cf_time.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "sdkconfig.h"

namespace ds3231 {
namespace {

constexpr const char *TAG = "cf_rtc";
constexpr uint16_t kAddress = 0x68;
constexpr int kTimeoutMs = 25;

constexpr uint8_t kRegSeconds = 0x00;
constexpr uint8_t kRegControl = 0x0E;
constexpr uint8_t kRegStatus = 0x0F;
constexpr uint8_t kRegTempMsb = 0x11;
constexpr uint8_t kControlEosc = 0x80;

i2c_master_bus_handle_t s_bus;
i2c_master_dev_handle_t s_dev;

bool read(uint8_t reg, uint8_t *out, size_t n)
{
    return s_dev != nullptr && i2c_master_transmit_receive(s_dev, &reg, 1, out, n, kTimeoutMs) == ESP_OK;
}

bool write(const uint8_t *data, size_t n)
{
    return s_dev != nullptr && i2c_master_transmit(s_dev, data, n, kTimeoutMs) == ESP_OK;
}

}  // namespace

bool init()
{
    i2c_master_bus_config_t bus = {};
    bus.i2c_port = I2C_NUM_0;
    bus.sda_io_num = static_cast<gpio_num_t>(CONFIG_CF_PIN_I2C_SDA);
    bus.scl_io_num = static_cast<gpio_num_t>(CONFIG_CF_PIN_I2C_SCL);
    bus.clk_source = I2C_CLK_SRC_DEFAULT;
    bus.glitch_ignore_cnt = 7;
    bus.flags.enable_internal_pullup = true;  // modules have 4.7 kΩ pull-ups; these only help bare chips
    esp_err_t err = i2c_new_master_bus(&bus, &s_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C bus: %s", esp_err_to_name(err));
        return false;
    }
    i2c_device_config_t dev = {};
    dev.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev.device_address = kAddress;
    dev.scl_speed_hz = CONFIG_CF_I2C_FREQ_HZ;
    err = i2c_master_bus_add_device(s_bus, &dev, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C device: %s", esp_err_to_name(err));
        s_dev = nullptr;
        return false;
    }
    return true;
}

bool probe()
{
    return s_bus != nullptr && i2c_master_probe(s_bus, kAddress, kTimeoutMs) == ESP_OK;
}

bool read_time_regs(uint8_t regs[7])
{
    return read(kRegSeconds, regs, CF_DS3231_TIME_REGS);
}

bool write_time_regs(const uint8_t regs[7])
{
    uint8_t buf[1 + CF_DS3231_TIME_REGS] = {kRegSeconds};
    for (int i = 0; i < CF_DS3231_TIME_REGS; i++) buf[1 + i] = regs[i];
    return write(buf, sizeof buf);
}

bool read_status(uint8_t *status)
{
    return read(kRegStatus, status, 1);
}

bool clear_osf()
{
    uint8_t control = 0;
    uint8_t status = 0;
    if (!read(kRegControl, &control, 1) || !read(kRegStatus, &status, 1)) return false;
    if (control & kControlEosc) {
        const uint8_t w[2] = {kRegControl, static_cast<uint8_t>(control & ~kControlEosc)};
        if (!write(w, sizeof w)) return false;
    }
    const uint8_t w[2] = {kRegStatus, static_cast<uint8_t>(status & ~kStatusOsf)};
    if (!write(w, sizeof w)) return false;
    return read(kRegStatus, &status, 1) && (status & kStatusOsf) == 0;
}

bool read_temperature(int16_t *cx100)
{
    uint8_t t[2];
    if (!read(kRegTempMsb, t, sizeof t)) return false;
    *cx100 = cf_ds3231_temperature_cx100(t[0], t[1]);
    return true;
}

}  // namespace ds3231
