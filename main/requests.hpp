// Answers HELLO, PROVISION and STATUS (docs/PROTOCOL.md). Runs in the serial task, one request at a time.
#pragma once

#include <cstddef>
#include <cstdint>

namespace requests {

/** One line from the serial port (without "\n"); `received_us` is the esp_timer time it arrived. */
void on_line(const char *line, size_t len, int64_t received_us);

}  // namespace requests
