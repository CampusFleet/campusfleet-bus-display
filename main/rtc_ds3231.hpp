// DS3231 real-time clock on I2C (driver/i2c_master.h), address 0x68. Register access only; timekeeper.cpp holds
// the clock rules. Every call is one I2C transaction (thread-safe through the I2C driver).
#pragma once

#include <cstdint>

namespace ds3231 {

constexpr uint8_t kStatusOsf = 0x80;  // oscillator stopped since the flag was last cleared

/** Creates the I2C bus and the device handle. False only when the bus cannot be set up. */
bool init();

/** The DS3231 acknowledges its address. */
bool probe();

/** Registers 0x00..0x06 (seconds .. year). */
bool read_time_regs(uint8_t regs[7]);

/** Writes registers 0x00..0x06 in one transaction (the DS3231 restarts its second when 0x00 is written). */
bool write_time_regs(const uint8_t regs[7]);

bool read_status(uint8_t *status);

/** Clears the oscillator-stop flag and makes sure the oscillator keeps running on the coin cell (EOSC = 0). */
bool clear_osf();

/** Temperature in hundredths of a degree C. */
bool read_temperature(int16_t *cx100);

}  // namespace ds3231
