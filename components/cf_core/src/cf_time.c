#include "cf_core/cf_time.h"

#include <stddef.h>

/* Days since 1970-01-01 for a proleptic Gregorian date (H. Hinnant, "chrono-Compatible Low-Level Date Algorithms"). */
static int64_t days_from_civil(int64_t y, int m, int d)
{
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const int64_t yoe = y - era * 400;
    const int64_t mp = m > 2 ? m - 3 : m + 9;
    const int64_t doy = (153 * mp + 2) / 5 + d - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static void civil_from_days(int64_t z, int *y, int *m, int *d)
{
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const int64_t doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const int64_t mp = (5 * doy + 2) / 153;
    const int64_t day = doy - (153 * mp + 2) / 5 + 1;
    const int64_t month = mp < 10 ? mp + 3 : mp - 9;
    *y = (int)(yoe + era * 400 + (month <= 2));
    *m = (int)month;
    *d = (int)day;
}

static int64_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) {
        q--;
    }
    return q;
}

static bool is_leap(int y)
{
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

static int days_in_month(int y, int m)
{
    static const int DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return (m == 2 && is_leap(y)) ? 29 : DAYS[m - 1];
}

void cf_datetime_from_unix(int64_t t, cf_datetime_t *out)
{
    const int64_t days = floor_div(t, 86400);
    const int64_t secs = t - days * 86400;
    civil_from_days(days, &out->year, &out->month, &out->day);
    out->hour = (int)(secs / 3600);
    out->minute = (int)((secs % 3600) / 60);
    out->second = (int)(secs % 60);
    /* 1970-01-01 was a Thursday (ISO weekday 4). */
    const int64_t wd = (days % 7 + 7 + 3) % 7; /* 0 = Monday */
    out->weekday = (int)wd + 1;
}

int64_t cf_unix_from_datetime(const cf_datetime_t *dt)
{
    return days_from_civil(dt->year, dt->month, dt->day) * 86400 + (int64_t)dt->hour * 3600 + dt->minute * 60 +
           dt->second;
}

static uint8_t to_bcd(int v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

/* BCD byte to 0..99, or -1 when a digit is above 9. */
static int from_bcd(uint8_t b)
{
    const int hi = b >> 4;
    const int lo = b & 0x0F;
    if (hi > 9 || lo > 9) {
        return -1;
    }
    return hi * 10 + lo;
}

bool cf_ds3231_encode(int64_t t, uint8_t regs[CF_DS3231_TIME_REGS])
{
    if (t < CF_DS3231_MIN_UNIX || t > CF_DS3231_MAX_UNIX) {
        return false;
    }
    cf_datetime_t dt;
    cf_datetime_from_unix(t, &dt);
    regs[0] = to_bcd(dt.second);
    regs[1] = to_bcd(dt.minute);
    regs[2] = to_bcd(dt.hour); /* bit 6 clear: 24-hour mode */
    regs[3] = (uint8_t)dt.weekday;
    regs[4] = to_bcd(dt.day);
    regs[5] = (uint8_t)(to_bcd(dt.month) | (dt.year >= 2100 ? 0x80 : 0x00));
    regs[6] = to_bcd(dt.year % 100);
    return true;
}

bool cf_ds3231_decode(const uint8_t regs[CF_DS3231_TIME_REGS], int64_t *unix_seconds)
{
    const int sec = from_bcd(regs[0] & 0x7F);
    const int min = from_bcd(regs[1] & 0x7F);
    int hour;
    if (regs[2] & 0x40) {
        /* 12-hour mode (never written by this firmware, but another tool may have set it). */
        const int h12 = from_bcd(regs[2] & 0x1F);
        if (h12 < 1 || h12 > 12) {
            return false;
        }
        hour = (h12 % 12) + ((regs[2] & 0x20) ? 12 : 0);
    } else {
        hour = from_bcd(regs[2] & 0x3F);
    }
    const int day = from_bcd(regs[4] & 0x3F);
    const int month = from_bcd(regs[5] & 0x1F);
    const int yy = from_bcd(regs[6]);
    if (sec < 0 || sec > 59 || min < 0 || min > 59 || hour < 0 || hour > 23 || month < 1 || month > 12 || yy < 0) {
        return false;
    }
    const int year = 2000 + yy + ((regs[5] & 0x80) ? 100 : 0);
    if (day < 1 || day > days_in_month(year, month)) {
        return false;
    }
    const cf_datetime_t dt = {year, month, day, hour, min, sec, 0};
    *unix_seconds = cf_unix_from_datetime(&dt);
    return true;
}

int16_t cf_ds3231_temperature_cx100(uint8_t msb, uint8_t lsb)
{
    /* 10-bit two's complement, 0.25 °C per step: MSB holds the integer part, LSB bits 7..6 the quarters. */
    int32_t raw = ((int32_t)msb << 2) | (lsb >> 6);
    if (raw & 0x200) {
        raw -= 0x400;
    }
    return (int16_t)(raw * 25);
}
