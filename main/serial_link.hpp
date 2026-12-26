// UART0 (the board's USB chip), 115200 8N1, through the UART driver. Incoming bytes are split into lines and
// handed to requests::on_line; outgoing frames are written with one uart_write_bytes call each, under a mutex,
// with a "\n" in front so a frame always starts on its own line even after a half-written log line.
#pragma once

#include <cstddef>
#include <cstdint>

namespace serial_link {

void start();

/** Sends one frame ("\nCF1:...\n"). */
void send(uint8_t type, const uint8_t *payload, size_t len);

}  // namespace serial_link
