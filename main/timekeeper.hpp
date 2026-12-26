// Clock rules (docs/PROTOCOL.md "Clock"): the DS3231 keeps whole seconds; the system clock follows it.
//  - At boot and every 10 minutes: wait until the seconds register changes, set the system time to that second.
//  - Setting: wait for the next whole second and write that second (the DS3231 restarts its count on the write).
//  - Oscillator-stop flag set: time not valid until the next PROVISION (which clears it).
//  - Module missing: detection is retried every 2 s; three failed reads in a row mean "missing".
#pragma once

#include <cstdint>

namespace timekeeper {

/** I2C and the first detection (no waiting). Call before the serial link starts answering. */
void init();

/** Starts the clock task: first sync (about 1 s), then checks every 5 s and a resync every 10 minutes. */
void start();

/** Unix time in milliseconds from the system clock (meaningful only while the clock is valid). */
int64_t now_ms();

/** Same plausibility window the firmware uses for the module and for server times. */
bool plausible_unix_ms(uint64_t unix_ms);

enum class SetResult { Ok, NoModule, Failed };

/**
 * PROVISION: sets the DS3231 and the system clock to server_ms + elapsed_ms + the time since `received_us`
 * (esp_timer time when the frame arrived). NoModule changes nothing.
 */
SetResult set_from_server(uint64_t server_ms, uint32_t elapsed_ms, int64_t received_us);

/** DS3231 temperature in hundredths of a degree C, or CF_TEMPERATURE_UNKNOWN. */
int16_t temperature_cx100();

}  // namespace timekeeper
