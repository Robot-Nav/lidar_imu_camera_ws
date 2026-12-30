#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifndef SYNC_CAM_HZ
#define SYNC_CAM_HZ 20
#endif
#if SYNC_CAM_HZ != 10 && SYNC_CAM_HZ != 20
#error "SYNC_CAM_HZ must be 10 or 20"
#endif

enum {
    PPS_US = 1000000,
    PPS_HIGH_US = 100000,
    CAM_US = PPS_US / SYNC_CAM_HZ,
    CAM_HIGH_US = 1000,   // J2.2 stays high for 1 ms at either rate
    TRAIN_PULSES = 120,
    TRIM_LIMIT_PPB = 500000,
    ADVANCE_LIMIT_US = 30000,
    RMC_DELAY_US = 120000,
    RMC_LATEST_US = 400000,
    RMC_FINISH_US = 500000,
    RMC_BUFFER = 83,
    VIO_MIN_MV = 3000,
    VIO_MAX_MV = 3600,
    VIO_STABLE_SAMPLES = 50,
    UTC_MIN_SEC = 946684800,   // 2000-01-01, inclusive
    UTC_END_SEC = 2145916800,  // 2038-01-01, exclusive
};

_Static_assert(PPS_US % CAM_US == 0, "Camera pulses must align at every PPS");
_Static_assert(ADVANCE_LIMIT_US < CAM_US, "Advance must be shorter than one frame");
_Static_assert(CAM_HIGH_US >= 3 && CAM_HIGH_US <= CAM_US - 3, "Invalid camera pulse");
_Static_assert(PPS_HIGH_US >= 3 && PPS_HIGH_US <= PPS_US - 3, "Invalid PPS pulse");

typedef enum { IDLE, POWER, WAIT, RUN, FAULT, TRAIN } state_t;

typedef struct {
    uint32_t epoch;
    uint64_t target_us;
} start_t;

typedef struct {
    int32_t ppb;          // Positive when the Pico clock runs fast
    uint32_t advance_us;  // CAM lead relative to PPS in nominal UTC us
} trim_t;

typedef struct {
    uint32_t ticks_per_us;  // clk_sys ticks per *board* timer microsecond
    uint32_t cam_ticks, pps_ticks;
    uint32_t cam_high_ticks, pps_high_ticks, advance_ticks;
} timing_t;

typedef struct {
    uint32_t mv;
    unsigned consecutive;
} supply_t;

bool parse_start(const char *line, uint64_t now_us, start_t *start);
bool parse_trim(const char *line, trim_t *trim);
timing_t pulse_timing(uint32_t sys_hz, trim_t trim);
uint64_t edge_offset_us(const volatile timing_t *timing, bool pps, uint32_t index);
uint64_t edge_utc_us(uint32_t epoch, uint32_t advance_us, bool pps, uint32_t index);
uint64_t nominal_interval_us(const volatile timing_t *timing, uint64_t board_us);
bool status_led_on(state_t state, uint64_t now_us, uint64_t pps_us, bool cycle_ok);
bool supply_sample(volatile supply_t *supply, uint16_t adc);
unsigned format_rmc(char out[RMC_BUFFER], uint32_t epoch);
