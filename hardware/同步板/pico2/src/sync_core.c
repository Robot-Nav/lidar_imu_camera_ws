#include "sync_core.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

bool status_led_on(state_t state, uint64_t now_us, uint64_t pps_us, bool cycle_ok) {
    switch (state) {
        case IDLE:
            return now_us % 2000000u < 200000u;
        case POWER:
        case WAIT:
        case TRAIN:
            return true;
        case RUN: {
            if (!pps_us || now_us < pps_us) return false;
            uint64_t elapsed = now_us - pps_us;
            return elapsed < PPS_HIGH_US ||
                   (cycle_ok && elapsed >= 300000u && elapsed < 400000u);
        }
        case FAULT:
            return now_us % 250000u < 125000u;
    }
    return false;
}

static bool decimal(const char **cursor, uint64_t *value) {
    const char *p = *cursor;
    uint64_t n = 0;
    while (*p >= '0' && *p <= '9') {
        unsigned digit = *p++ - '0';
        if (n > (UINT64_MAX - digit) / 10) return false;
        n = n * 10 + digit;
    }
    if (p == *cursor) return false;
    *cursor = p;
    *value = n;
    return true;
}

bool parse_start(const char *line, uint64_t now_us, start_t *start) {
    if (strncmp(line, "START ", 6) != 0) return false;
    const char *p = line + 6;
    uint64_t epoch, target;
    if (!decimal(&p, &epoch) || *p++ != ' ' || !decimal(&p, &target) || *p)
        return false;
    if (epoch < UTC_MIN_SEC || epoch >= UTC_END_SEC || target < now_us ||
        target - now_us < 100000 || target - now_us > 5000000)
        return false;
    *start = (start_t){(uint32_t)epoch, target};
    return true;
}

bool parse_trim(const char *line, trim_t *trim) {
    if (strncmp(line, "TRIM ", 5) != 0) return false;
    const char *p = line + 5;
    bool negative = *p == '-';
    if (negative || *p == '+') ++p;
    uint64_t magnitude, advance;
    if (!decimal(&p, &magnitude) || *p++ != ' ' || !decimal(&p, &advance) || *p ||
        magnitude > TRIM_LIMIT_PPB || advance > ADVANCE_LIMIT_US)
        return false;
    *trim = (trim_t){
        .ppb = negative ? -(int32_t)magnitude : (int32_t)magnitude,
        .advance_us = (uint32_t)advance
    };
    return true;
}

static uint32_t ticks_for_us(uint32_t pps_ticks, uint32_t us) {
    return (uint32_t)(((uint64_t)pps_ticks * us + PPS_US / 2) / PPS_US);
}

timing_t pulse_timing(uint32_t sys_hz, trim_t trim) {
    // Round just once per camera cycle. The two state machines then
    // stay phase locked even when the requested trim isn't representable.
    const uint32_t frames = PPS_US / CAM_US;
    const uint64_t divisor = 1000000000ull * frames;
    uint64_t scaled = (uint64_t)sys_hz * (1000000000 + trim.ppb);
    uint32_t cam = (uint32_t)((scaled + divisor / 2) / divisor);
    uint32_t pps = cam * frames;
    return (timing_t){
        .ticks_per_us = sys_hz / PPS_US,
        .cam_ticks = cam,
        .pps_ticks = pps,
        .cam_high_ticks = ticks_for_us(pps, CAM_HIGH_US),
        .pps_high_ticks = ticks_for_us(pps, PPS_HIGH_US),
        .advance_ticks = ticks_for_us(pps, trim.advance_us)
    };
}

// Board timer offset from launch, rounded only after accumulating the full
// tick count so fractional microseconds never build up a watchdog error.
uint64_t edge_offset_us(const volatile timing_t *t, bool pps, uint32_t index) {
    uint64_t ticks = (uint64_t)index * (pps ? t->pps_ticks : t->cam_ticks);
    if (pps) ticks += t->advance_ticks;
    return (ticks + t->ticks_per_us / 2) / t->ticks_per_us;
}

uint64_t edge_utc_us(uint32_t epoch, uint32_t advance_us, bool pps, uint32_t index) {
    uint64_t base = (uint64_t)epoch * PPS_US;
    return pps ? base + (uint64_t)index * PPS_US
               : base + (uint64_t)index * CAM_US - advance_us;
}

// Convert a short interval (up to the next PPS) from board time to UTC.
uint64_t nominal_interval_us(const volatile timing_t *t, uint64_t board_us) {
    return (board_us * t->ticks_per_us * PPS_US + t->pps_ticks / 2) / t->pps_ticks;
}

// R5 = R6 = 2.2 kOhm. This estimates VIO relative to nominal ADC_AVDD.
bool supply_sample(volatile supply_t *s, uint16_t adc) {
    s->mv = (adc * 6600u + 2048u) / 4096u;
    if (s->mv < VIO_MIN_MV || s->mv > VIO_MAX_MV) {
        s->consecutive = 0;
        return false;
    }
    if (s->consecutive < VIO_STABLE_SAMPLES) ++s->consecutive;
    return true;
}

// This UART is dedicated to the LiDAR time receiver. Zero coordinates
// are placeholders, never use this sentence as a navigation solution.
unsigned format_rmc(char out[RMC_BUFFER], uint32_t epoch) {
    if (epoch < UTC_MIN_SEC || epoch >= UTC_END_SEC) return 0;
    time_t t = (time_t)epoch;
    struct tm utc;
    if (!gmtime_r(&t, &utc)) return 0;
    int n = snprintf(out, RMC_BUFFER,
        "$GPRMC,%02d%02d%02d.000,A,0000.0000,N,00000.0000,E,0.0,0.0,%02d%02d%02d,,,A",
        utc.tm_hour, utc.tm_min, utc.tm_sec,
        utc.tm_mday, utc.tm_mon + 1, utc.tm_year % 100);
    if (n <= 0 || n > RMC_BUFFER - 6) return 0;
    unsigned checksum = 0;
    for (int i = 1; i < n; ++i) checksum ^= (unsigned char)out[i];
    if (snprintf(out + n, RMC_BUFFER - n, "*%02X\r\n", checksum) != 5) return 0;
    return (unsigned)n + 5;
}
