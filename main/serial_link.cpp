#include "serial_link.hpp"

#include "cf_core/cf_frame.h"
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "requests.hpp"

namespace serial_link {
namespace {

constexpr const char *TAG = "cf_serial";
constexpr uart_port_t kPort = UART_NUM_0;
constexpr int kBaud = 115200;
constexpr int kRxBuffer = 2048;
constexpr int kTxBuffer = 2048;

QueueHandle_t s_events;
SemaphoreHandle_t s_tx_mutex;
StaticSemaphore_t s_tx_mutex_buf;
char s_tx[1 + CF_MAX_ENCODED_LINE];
cf_line_reader_t s_reader;

void reader_task(void *)
{
    static uint8_t chunk[256];
    uart_event_t event;
    for (;;) {
        if (xQueueReceive(s_events, &event, portMAX_DELAY) != pdTRUE) continue;
        if (event.type == UART_FIFO_OVF || event.type == UART_BUFFER_FULL) {
            // Bytes were lost: drop what is buffered, and the line in progress with it.
            uart_flush_input(kPort);
            xQueueReset(s_events);
            cf_line_reader_init(&s_reader);
            s_reader.dropping = true;
            continue;
        }
        if (event.type != UART_DATA) continue;
        for (;;) {
            const int n = uart_read_bytes(kPort, chunk, sizeof chunk, 0);  // what is buffered, no waiting
            if (n <= 0) break;
            // When this chunk arrived (the UART driver reports data within about 1 ms of the last byte).
            const int64_t received_us = esp_timer_get_time();
            for (int i = 0; i < n; i++) {
                const char *line = nullptr;
                size_t len = 0;
                if (cf_line_reader_push(&s_reader, chunk[i], &line, &len)) {
                    requests::on_line(line, len, received_us);
                }
            }
        }
    }
}

}  // namespace

void start()
{
    s_tx_mutex = xSemaphoreCreateMutexStatic(&s_tx_mutex_buf);
    cf_line_reader_init(&s_reader);

    uart_config_t cfg = {};
    cfg.baud_rate = kBaud;
    cfg.data_bits = UART_DATA_8_BITS;
    cfg.parity = UART_PARITY_DISABLE;
    cfg.stop_bits = UART_STOP_BITS_1;
    cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    cfg.source_clk = UART_SCLK_DEFAULT;
    ESP_ERROR_CHECK(uart_driver_install(kPort, kRxBuffer, kTxBuffer, 16, &s_events, 0));
    ESP_ERROR_CHECK(uart_param_config(kPort, &cfg));
    // Console output (logs) goes through the same driver from now on, so it can never land inside a frame.
    uart_vfs_dev_use_driver(kPort);

    if (xTaskCreatePinnedToCore(reader_task, "cf_serial", 8192, nullptr, 5, nullptr, 0) != pdPASS) {
        ESP_LOGE(TAG, "could not start the serial task");
    }
}

void send(uint8_t type, const uint8_t *payload, size_t len)
{
    xSemaphoreTake(s_tx_mutex, portMAX_DELAY);
    size_t n = 0;
    s_tx[0] = '\n';
    if (cf_frame_encode_line(type, payload, len, s_tx + 1, sizeof s_tx - 1, &n)) {
        uart_write_bytes(kPort, s_tx, n + 1);
    } else {
        ESP_LOGE(TAG, "frame 0x%02x not sent (%u bytes)", type, static_cast<unsigned>(len));
    }
    xSemaphoreGive(s_tx_mutex);
}

}  // namespace serial_link
