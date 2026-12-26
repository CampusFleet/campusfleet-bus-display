#include "timekeeper.hpp"

#include <sys/time.h>

#include "board.hpp"
#include "cf_core/cf_msg.h"
#include "cf_core/cf_time.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "rtc_ds3231.hpp"

namespace timekeeper {
namespace {

constexpr const char *TAG = "cf_clock";

// A module showing a time outside this window was never set (fresh DS3231s start in 2000).
constexpr int64_t kMinPlausibleUnix = 1735689600;  // 2025-01-01
constexpr int64_t kMaxPlausibleUnix = 4102444799;  // 2099-12-31
constexpr int64_t kResyncUs = 10LL * 60 * 1000 * 1000;
constexpr TickType_t kCheckTicks = pdMS_TO_TICKS(5000);
constexpr TickType_t kRetryTicks = pdMS_TO_TICKS(2000);
constexpr int64_t kEdgeTimeoutUs = 1200 * 1000;
constexpr int kMaxFailures = 3;

SemaphoreHandle_t s_mutex;  // one clock operation at a time (sync, set, checks)
StaticSemaphore_t s_mutex_buf;
bool s_found;
bool s_valid;
int s_failures;
int64_t s_last_sync_us;  // esp_timer time of the last sync or set; 0 = never

class Lock {
public:
    Lock() { xSemaphoreTake(s_mutex, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(s_mutex); }
    Lock(const Lock &) = delete;
    Lock &operator=(const Lock &) = delete;
};

void publish()
{
    board::set_clock(s_found, s_valid);
}

void set_system_time(int64_t unix_s, int64_t extra_us)
{
    timeval tv = {};
    tv.tv_sec = static_cast<time_t>(unix_s + extra_us / 1000000);
    tv.tv_usec = static_cast<suseconds_t>(extra_us % 1000000);
    settimeofday(&tv, nullptr);
}

void note_failure()
{
    if (++s_failures >= kMaxFailures && s_found) {
        ESP_LOGW(TAG, "clock module stopped answering");
        s_found = false;
        s_valid = false;
    }
}

/*
 * Waits until the seconds register changes and sets the system time to that second.
 * Returns true when the attempt is complete (synced, or the module's time is simply not set); false when it
 * should be retried at the next check (no answer, or the seconds did not move).
 */
bool sync_from_module()
{
    uint8_t regs[CF_DS3231_TIME_REGS];
    if (!ds3231::read_time_regs(regs)) {
        note_failure();
        return false;
    }
    const uint8_t first = regs[0];
    const int64_t deadline = esp_timer_get_time() + kEdgeTimeoutUs;
    while (esp_timer_get_time() < deadline) {
        vTaskDelay(1);  // 1 ms with CONFIG_FREERTOS_HZ=1000
        const int64_t before = esp_timer_get_time();
        if (!ds3231::read_time_regs(regs)) {
            note_failure();
            return false;
        }
        if (regs[0] == first) continue;
        int64_t t = 0;
        if (!cf_ds3231_decode(regs, &t) || t < kMinPlausibleUnix || t > kMaxPlausibleUnix) {
            ESP_LOGW(TAG, "clock module time is not set");
            s_valid = false;
            return true;  // the module answers; its time is just not usable
        }
        // The second started between the previous read and this one; count from the start of this read.
        set_system_time(t, esp_timer_get_time() - before);
        s_valid = true;
        s_failures = 0;
        return true;
    }
    ESP_LOGW(TAG, "clock module seconds do not advance");
    s_valid = false;
    return false;
}

/* One pass of the clock task. */
void check()
{
    Lock lock;
    if (!s_found) {
        if (!ds3231::probe()) {
            s_valid = false;
            publish();
            return;
        }
        s_found = true;
        s_failures = 0;
        s_last_sync_us = 0;
    }
    uint8_t status = 0;
    if (!ds3231::read_status(&status)) {
        note_failure();
        publish();
        return;
    }
    s_failures = 0;
    if (status & ds3231::kStatusOsf) {
        if (s_valid) ESP_LOGW(TAG, "clock module oscillator stopped: set the display up again");
        s_valid = false;
        s_last_sync_us = 0;
        publish();
        return;
    }
    const int64_t now = esp_timer_get_time();
    if (s_last_sync_us == 0 || now - s_last_sync_us >= kResyncUs) {
        if (sync_from_module()) s_last_sync_us = esp_timer_get_time();
    }
    publish();
}

void task(void *)
{
    for (;;) {
        check();
        vTaskDelay(s_found ? kCheckTicks : kRetryTicks);
    }
}

/* Sleeps until esp_timer reaches `at_us`, the last 2 ms busy-waiting for sub-millisecond accuracy. */
void sleep_until(int64_t at_us)
{
    for (;;) {
        const int64_t left = at_us - esp_timer_get_time();
        if (left <= 0) return;
        if (left > 3000) {
            const TickType_t ticks = pdMS_TO_TICKS((left - 2000) / 1000);
            vTaskDelay(ticks > 0 ? ticks : 1);
        } else {
            while (esp_timer_get_time() < at_us) {
            }
            return;
        }
    }
}

}  // namespace

void init()
{
    s_mutex = xSemaphoreCreateMutexStatic(&s_mutex_buf);
    Lock lock;
    if (ds3231::init()) {
        s_found = ds3231::probe();
    }
    s_valid = false;
    uint8_t status = 0;
    uint8_t regs[CF_DS3231_TIME_REGS];
    int64_t t = 0;
    if (s_found && ds3231::read_status(&status)) {
        if (status & ds3231::kStatusOsf) {
            ESP_LOGW(TAG, "clock module lost its time (oscillator-stop flag)");
        } else if (ds3231::read_time_regs(regs) && cf_ds3231_decode(regs, &t) && t >= kMinPlausibleUnix &&
                   t <= kMaxPlausibleUnix) {
            // Coarse start (within half a second) so the screen shows a code at once; the clock task
            // replaces it with the exact second boundary within about a second.
            set_system_time(t, 500000);
            s_valid = true;
        }
    }
    s_last_sync_us = 0;  // the clock task syncs on its first pass
    publish();
}

void start()
{
    xTaskCreatePinnedToCore(task, "cf_clock", 4096, nullptr, 6, nullptr, 0);
}

int64_t now_ms()
{
    timeval tv = {};
    gettimeofday(&tv, nullptr);
    return static_cast<int64_t>(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}

bool plausible_unix_ms(uint64_t unix_ms)
{
    return unix_ms >= static_cast<uint64_t>(kMinPlausibleUnix) * 1000 &&
           unix_ms <= static_cast<uint64_t>(kMaxPlausibleUnix) * 1000;
}

SetResult set_from_server(uint64_t server_ms, uint32_t elapsed_ms, int64_t received_us)
{
    Lock lock;
    if (!ds3231::probe()) {
        s_found = false;
        s_valid = false;
        publish();
        return SetResult::NoModule;
    }
    s_found = true;

    // True time at `received_us`, then the next whole second after now.
    const int64_t base_ms = static_cast<int64_t>(server_ms) + elapsed_ms;
    const int64_t now_ms_true = base_ms + (esp_timer_get_time() - received_us) / 1000;
    const int64_t next_s = now_ms_true / 1000 + 1;
    const int64_t at_us = received_us + (next_s * 1000 - base_ms) * 1000;
    uint8_t regs[CF_DS3231_TIME_REGS];
    if (!cf_ds3231_encode(next_s, regs)) return SetResult::Failed;

    sleep_until(at_us);
    // The DS3231 starts second `next_s` when the seconds register is written: follow it from that moment.
    const int64_t write_start_us = esp_timer_get_time();
    if (!ds3231::write_time_regs(regs)) {
        // The module may hold a half-written time now.
        s_valid = false;
        publish();
        return SetResult::Failed;
    }
    set_system_time(next_s, esp_timer_get_time() - write_start_us);

    uint8_t back[CF_DS3231_TIME_REGS];
    int64_t t = 0;
    const bool ok = ds3231::clear_osf() && ds3231::read_time_regs(back) && cf_ds3231_decode(back, &t) &&
                    (t == next_s || t == next_s + 1);
    s_valid = ok;
    s_failures = 0;
    s_last_sync_us = esp_timer_get_time();
    publish();
    return ok ? SetResult::Ok : SetResult::Failed;
}

int16_t temperature_cx100()
{
    int16_t t = CF_TEMPERATURE_UNKNOWN;
    if (!board::snapshot().clock_found || !ds3231::read_temperature(&t)) return CF_TEMPERATURE_UNKNOWN;
    return t;
}

}  // namespace timekeeper
