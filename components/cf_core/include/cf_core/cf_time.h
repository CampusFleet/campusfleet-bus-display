/*
 * UTC calendar conversion and the DS3231 time registers (0x00..0x06, BCD). Pure C, no time zone, no libc time.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int year;    /* e.g. 2026 */
    int month;   /* 1..12 */
    int day;     /* 1..31 */
    int hour;    /* 0..23 */
    int minute;  /* 0..59 */
    int second;  /* 0..59 */
    int weekday; /* ISO: 1 = Monday .. 7 = Sunday */
} cf_datetime_t;

/** Unix seconds (UTC) to calendar time. */
void cf_datetime_from_unix(int64_t unix_seconds, cf_datetime_t *out);

/** Calendar time (UTC) to unix seconds. Fields must be in range (weekday is ignored). */
int64_t cf_unix_from_datetime(const cf_datetime_t *dt);

#define CF_DS3231_TIME_REGS 7
/** First and last instant the DS3231 registers can hold (2000-01-01 .. 2199-12-31). */
#define CF_DS3231_MIN_UNIX 946684800LL
#define CF_DS3231_MAX_UNIX 7258118399LL

/** Unix seconds to DS3231 registers 0x00..0x06 (24-hour mode, century bit for 2100..2199). */
bool cf_ds3231_encode(int64_t unix_seconds, uint8_t regs[CF_DS3231_TIME_REGS]);

/** DS3231 registers 0x00..0x06 to unix seconds. Fails on bad BCD or an impossible date (12-hour mode is read). */
bool cf_ds3231_decode(const uint8_t regs[CF_DS3231_TIME_REGS], int64_t *unix_seconds);

/** Temperature registers 0x11 (MSB) and 0x12 (LSB) in hundredths of a degree C (0.25 °C steps). */
int16_t cf_ds3231_temperature_cx100(uint8_t msb, uint8_t lsb);

#ifdef __cplusplus
}
#endif
