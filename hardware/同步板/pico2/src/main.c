#include <stdio.h>
#include <string.h>
#if !PICO_NO_HARDWARE
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/sync.h"
#include "hardware/uart.h"
#include "hardware/watchdog.h"
#include "pico/binary_info.h"
#include "pico/stdlib.h"
#include "pico/stdio_usb.h"
#endif
#include "pulse.pio.h"
#include "sync_core.h"

// GPIO numbers, not header positions. See Altium/同步板.PcbDoc.
enum {
    TX = 0, PPS = 2, CAM = 3, J2_3_UNUSED = 4, TIMER_OUT = 5, AUX_OUT = 6,
    AUX_IN = 7, VIO_EN = 9, SENSE = 28, LED = PICO_DEFAULT_LED_PIN,
    SM_PPS = 0, SM_CAM = 1, SM_MASK = (1u << SM_PPS) | (1u << SM_CAM),
    EDGE_MASK = (1u << PPS) | (1u << CAM) | (1u << AUX_IN),
    EDGE_TOLERANCE_US = 2000, QUEUE_SIZE = 128
};
bi_decl(bi_1pin_with_name(TX, "J1.2 MID-360 GPRMC UART0 TX"));
bi_decl(bi_1pin_with_name(PPS, "J1.1 MID-360 PPS"));
bi_decl(bi_1pin_with_name(CAM, "J2.2 Gemini VSYNC_IN"));
bi_decl(bi_1pin_with_name(AUX_IN, "J3.2 auxiliary edge input"));
bi_decl(bi_1pin_with_name(VIO_EN, "J2.1 VIO enable"));
bi_decl(bi_1pin_with_name(SENSE, "J2.1 VIO / 2"));
bi_decl(bi_1pin_with_name(LED, "Pico 2 status LED"));

typedef enum { EV_PPS, EV_CAM, EV_AUX, EV_RMC, EVENT_COUNT } kind_t;
static const char *const states[] = {"IDLE", "POWER", "WAIT", "RUN", "FAULT", "TRAIN"};
static const char *const kinds[] = {"PPS", "CAM", "AUX", "RMC"};
static const uint pins[] = {[EV_PPS] = PPS, [EV_CAM] = CAM, [EV_AUX] = AUX_IN};
typedef struct {
    kind_t kind;
    uint32_t seq;
    uint64_t board_us;
    uint64_t unix_us;
} event_t;

// One core. Alarm, GPIO and timer callbacks run at equal IRQ priority.
// Foreground changes and multiword snapshots use short IRQ-off sections.
typedef struct {
    state_t state;
    supply_t vio;
    start_t start;
    trim_t trim;
    timing_t timing;
    uint64_t powered_us;
    uint64_t first_us;
    uint64_t pps_us;
    uint32_t count[EVENT_COUNT], dropped;
    bool cam_seen;
    const char *reason;
    bool notify;
} session_t;
static volatile session_t session = {.state = IDLE, .reason = "none"};
static volatile event_t events[QUEUE_SIZE];
static volatile unsigned head, tail;
static uint alarm_num, offset;
static char sentence[RMC_BUFFER];
static unsigned sent, length;

static void output_low(uint pin) {
    gpio_init(pin);
    gpio_put(pin, false);
    gpio_set_dir(pin, GPIO_OUT);
}

static void prepare_pulse(uint sm, uint pin, uint period, uint high, uint delay, bool train) {
    pio_sm_config cfg = pulse_program_get_default_config(offset);
    sm_config_set_set_pins(&cfg, pin, 1);
    sm_config_set_clkdiv_int_frac(&cfg, 1, 0);
    if (train) sm_config_set_wrap(&cfg, offset + pulse_wrap_target, offset + pulse_offset_park);
    pio_sm_init(pio0, sm, offset, &cfg);
    pio_sm_exec(pio0, sm, pio_encode_set(pio_pins, 0));
    pio_sm_exec(pio0, sm, pio_encode_set(pio_pindirs, 1));
    pio_sm_put(pio0, sm, high - 3);
    pio_sm_exec(pio0, sm, pio_encode_pull(false, true));
    pio_sm_exec(pio0, sm, pio_encode_mov(pio_isr, pio_osr));
    // TRAIN counts complete pulses in Y. Delayed PPS instead starts in
    // the final JMP X--, so only the first rise is offset relative to CAM.
    if (train || delay) {
        pio_sm_put(pio0, sm, train ? TRAIN_PULSES - 1u : delay - 1u);
        pio_sm_exec(pio0, sm, pio_encode_pull(false, true));
        pio_sm_exec(pio0, sm, pio_encode_mov(train ? pio_y : pio_x, pio_osr));
    }
    pio_sm_put(pio0, sm, period - high - (train ? 4u : 3u));
    pio_sm_exec(pio0, sm, pio_encode_pull(false, true));
    if (delay) pio_sm_exec(pio0, sm, pio_encode_jmp(offset + pulse_offset_low));
    pio_gpio_init(pio0, pin);
}

// Called in IRQ context or with interrupts disabled. Disconnect the UART
// even if a previous sentence was in flight. uart_init resets it on rearm.
static void halt(const char *reason) {
    pio_set_sm_mask_enabled(pio0, SM_MASK, false);
    gpio_set_function(CAM, GPIO_FUNC_SIO);  // SIO output latches stay low
    gpio_set_function(PPS, GPIO_FUNC_SIO);
    gpio_set_function(TX, GPIO_FUNC_SIO);   // input, high impedance
    gpio_put(VIO_EN, false);
    hardware_alarm_cancel(alarm_num);
    for (unsigned i = 0; i < count_of(pins); ++i)
        gpio_set_irq_enabled(pins[i], GPIO_IRQ_EDGE_RISE, false);
    session.state = reason ? FAULT : IDLE;
    session.reason = reason ? reason : "none";
    session.notify = reason != NULL;
    session.vio.consecutive = 0;
    session.trim = (trim_t){0};
    head = tail = 0;
}

static void clear_events(void) {
    head = tail = 0;
    for (unsigned i = 0; i < EVENT_COUNT; ++i) session.count[i] = 0;
    session.dropped = 0;
    session.pps_us = 0;
    session.cam_seen = false;
}

static void record(kind_t kind, uint64_t now, uint64_t utc) {
    uint32_t seq = ++session.count[kind];
    unsigned next = (head + 1) % QUEUE_SIZE;
    if (next == tail) {
        session.dropped++;
        return;
    }
    events[head] = (event_t){kind, seq, now, utc};
    head = next;
}

// Read back actual pad edges. One timer sample for simultaneous PPS/CAM.
// Output UTC follows the PIO cycle, not ISR latency or USB receive time.
static void edges(void) {
    // Snapshot GP0..7 together so later edges get a fresh timestamp.
    uint32_t pending = get_core_irq_ctrl(get_core_num())->ints[0];
    uint64_t now = time_us_64();
    for (unsigned i = 0; i < count_of(pins); ++i) {
        uint pin = pins[i];
        if (!(pending & ((uint32_t)GPIO_IRQ_EDGE_RISE << (4u * pin)))) continue;
        gpio_acknowledge_irq(pin, GPIO_IRQ_EDGE_RISE);
        bool training = session.state == TRAIN;
        if (session.state != RUN && !(training && pin == CAM)) continue;
        uint64_t utc;
        if (pin == PPS || pin == CAM) {
            uint32_t index = session.count[i];
            uint64_t expected = session.first_us + edge_offset_us(&session.timing, pin == PPS, index);
            if (now + EDGE_TOLERANCE_US < expected || now > expected + EDGE_TOLERANCE_US) {
                halt("EDGE_TIMING");
                return;
            }
            if (training) {
                record(EV_CAM, now, 0);
                continue;
            }
            if (pin == PPS) {
                if (session.start.epoch + index >= UTC_END_SEC) {
                    halt("UTC_RANGE");
                    return;
                }
                session.pps_us = now;
                session.cam_seen = false;
            } else {
                session.cam_seen = true;
            }
            utc = edge_utc_us(session.start.epoch, session.trim.advance_us, pin == PPS, index);
        } else {
            // AUX may arrive after the first CAM but before the first PPS.
            uint32_t pps = session.count[EV_PPS];
            uint64_t origin = pps ? session.pps_us : session.first_us;
            utc = edge_utc_us(session.start.epoch, session.trim.advance_us, pps != 0, pps ? pps - 1 : 0)
                  + nominal_interval_us(&session.timing, now - origin);
        }
        record((kind_t)i, now, utc);
    }
}

static uint64_t launch_target(void) {
    // START always specifies the first PPS. CAM begins up to 30 ms earlier.
    return session.start.target_us - edge_offset_us(&session.timing, true, 0);
}

static void launch(uint alarm) {
    (void)alarm;
    if (session.state != WAIT) return;
    if (!supply_sample(&session.vio, adc_read())) {
        halt("VIO");
        return;
    }
    if (time_us_64() > launch_target() + EDGE_TOLERANCE_US) {
        halt("START_LATE");
        return;
    }
    for (unsigned i = 0; i < count_of(pins); ++i)
        gpio_set_irq_enabled(pins[i], GPIO_IRQ_EDGE_RISE, true);
    session.state = RUN;
    session.first_us = time_us_64();
    pio_enable_sm_mask_in_sync(pio0, SM_MASK);
}

static void supervise_train(uint64_t now) {
    uint64_t elapsed = now - session.first_us;
    if (session.count[EV_CAM] < TRAIN_PULSES) {
        if (elapsed > (uint64_t)session.count[EV_CAM] * CAM_US + EDGE_TOLERANCE_US)
            halt("MISSING_EDGE");
        return;
    }
    const uint32_t last_fall_us = (TRAIN_PULSES - 1u) * CAM_US + CAM_HIGH_US;
    if (elapsed < last_fall_us) return;
    if (gpio_get(CAM)) {
        if (elapsed > last_fall_us + EDGE_TOLERANCE_US) halt("TRAIN_HIGH");
        return;
    }
    pio_set_sm_mask_enabled(pio0, SM_MASK, false);
    gpio_set_function(CAM, GPIO_FUNC_SIO);
    gpio_set_irq_enabled(CAM, GPIO_IRQ_EDGE_RISE, false);
    session.powered_us = now;
    session.state = POWER;  // Keep VIO on and let USB drain the last CAM event.
}

static bool supervise(repeating_timer_t *timer) {
    (void)timer;
    uint64_t now = time_us_64();
    // Only acknowledge CAM readback and UART completion for this PPS interval.
    bool cycle_ok = session.cam_seen && session.count[EV_RMC] == session.count[EV_PPS];
    uint64_t since_pps = 0;
    if (session.state == RUN && session.count[EV_PPS])
        since_pps = nominal_interval_us(&session.timing, now - session.pps_us);
    uint64_t led_now = session.state == RUN ? session.pps_us + since_pps : now;
    gpio_put(LED, status_led_on(session.state, led_now, session.pps_us, cycle_ok));
    if (session.state == IDLE || session.state == FAULT) {
        session.vio.mv = (adc_read() * 6600u + 2048u) / 4096u;
        return true;
    }
    bool stable = session.vio.consecutive == VIO_STABLE_SAMPLES;
    if (!supply_sample(&session.vio, adc_read()) &&
        (stable || now - session.powered_us >= 500000u || session.vio.mv > VIO_MAX_MV)) {
        halt("VIO");
    } else if (session.state == POWER && now - session.powered_us > 15000000u) {
        halt("START_TIMEOUT");
    } else if (session.state == TRAIN) {
        supervise_train(now);
    } else if (session.state == RUN) {
        uint64_t elapsed = now - session.first_us;
        if (elapsed > edge_offset_us(&session.timing, true, session.count[EV_PPS]) + EDGE_TOLERANCE_US ||
            elapsed > edge_offset_us(&session.timing, false, session.count[EV_CAM]) + EDGE_TOLERANCE_US)
            halt("MISSING_EDGE");
        else if (session.count[EV_PPS] != session.count[EV_RMC] && since_pps > RMC_FINISH_US)
            halt("RMC_TIMEOUT");
    }
    return true;
}

// Never block on the UART FIFO. Keep the RMC date/time tied to the PPS
// sequence even when USB is busy, including over a UTC day boundary.
static void service_uart(void) {
    if (session.state != RUN) return;
    uint32_t save = save_and_disable_interrupts();
    uint32_t pps = session.count[EV_PPS];
    uint64_t pps_us = session.pps_us;
    restore_interrupts(save);
    if (pps == session.count[EV_RMC] ||
        nominal_interval_us(&session.timing, time_us_64() - pps_us) < RMC_DELAY_US) return;
    uint32_t epoch = session.start.epoch + pps - 1;
    if (!length) {
        length = format_rmc(sentence, epoch);
        sent = 0;
        if (!length || nominal_interval_us(&session.timing, time_us_64() - pps_us) > RMC_LATEST_US) {
            save = save_and_disable_interrupts();
            if (session.state == RUN) halt("RMC");
            restore_interrupts(save);
            return;
        }
    }
    while (session.state == RUN && sent < length && uart_is_writable(uart0))
        uart_putc_raw(uart0, sentence[sent++]);
    // BUSY also accounts for the shift register, including the last stop bit.
    if (sent == length && !(uart_get_hw(uart0)->fr & UART_UARTFR_BUSY_BITS)) {
        save = save_and_disable_interrupts();
        if (session.state == RUN) record(EV_RMC, time_us_64(), epoch * 1000000ull);
        length = 0;
        restore_interrupts(save);
    }
}

static void print_status(void) {
    uint32_t save = save_and_disable_interrupts();
    session_t s = session;
    restore_interrupts(save);
    printf("OK STATUS state=%s vio_mv=%u ready=%u valid=%u pps=%u cam=%u "
           "aux=%u rmc=%u dropped=%u fault=%s cam_hz=%u cam_high_us=%u "
           "cal_ver=1 trim_ppb=%d advance_us=%u\n",
           states[s.state], (unsigned)s.vio.mv, s.vio.consecutive == VIO_STABLE_SAMPLES,
           s.state == RUN && s.count[EV_RMC] > 0, (unsigned)s.count[EV_PPS], (unsigned)s.count[EV_CAM],
           (unsigned)s.count[EV_AUX], (unsigned)s.count[EV_RMC],
           (unsigned)s.dropped, s.reason, 1000000u / CAM_US, (unsigned)CAM_HIGH_US,
           (int)s.trim.ppb, (unsigned)s.trim.advance_us);
}

static bool power_ready(void) {
    return session.state == POWER && session.vio.consecutive == VIO_STABLE_SAMPLES;
}

static void command(const char *line) {
    if (!strcmp(line, "STATUS")) {
        print_status();
    } else if (!strcmp(line, "CLOCK")) {
        printf("OK CLOCK %llu\n", (unsigned long long)time_us_64());
    } else if (!strcmp(line, "STOP")) {
        uint32_t save = save_and_disable_interrupts();
        halt(NULL);
        restore_interrupts(save);
        puts("OK STOP");
    } else if (!strcmp(line, "POWER")) {
        if (session.state != IDLE) {
            puts("ERR BUSY");
            return;
        }
        uint32_t save = save_and_disable_interrupts();
        if (adc_read() > 248) {  // ~400 mV with the VIO switch still off
            restore_interrupts(save);
            puts("ERR VIO_ALREADY_POWERED");
            return;
        }
        session = (session_t){.state = POWER, .powered_us = time_us_64(), .reason = "none"};
        gpio_put(VIO_EN, true);
        restore_interrupts(save);
        puts("OK POWER");
    } else if (!strncmp(line, "TRIM ", 5)) {
        trim_t trim;
        if (!parse_trim(line, &trim)) {
            puts("ERR TRIM");
            return;
        }
        uint32_t save = save_and_disable_interrupts();
        bool ready = power_ready();
        if (ready) session.trim = trim;
        restore_interrupts(save);
        puts(ready ? "OK TRIM" : "ERR NOT_READY");
    } else if (!strcmp(line, "TRAIN")) {
        uint32_t save = save_and_disable_interrupts();
        if (!power_ready()) {
            restore_interrupts(save);
            puts("ERR NOT_READY");
            return;
        }
        if (!supply_sample(&session.vio, adc_read())) {
            halt("VIO");
            restore_interrupts(save);
            puts("ERR VIO");
            return;
        }
        clear_events();
        session.timing = pulse_timing(clock_get_hz(clk_sys), (trim_t){0});
        prepare_pulse(SM_CAM, CAM, session.timing.cam_ticks, session.timing.cam_high_ticks, 0, true);
        gpio_set_irq_enabled(CAM, GPIO_IRQ_EDGE_RISE, true);
        session.state = TRAIN;
        session.first_us = time_us_64();
        pio_enable_sm_mask_in_sync(pio0, 1u << SM_CAM);
        restore_interrupts(save);
        puts("OK TRAIN");
    } else if (!strncmp(line, "START ", 6)) {
        start_t plan;
        if (!parse_start(line, time_us_64(), &plan)) {
            puts("ERR TIME");
            return;
        }
        uint32_t save = save_and_disable_interrupts();
        if (!power_ready()) {
            restore_interrupts(save);
            puts("ERR NOT_READY");
            return;
        }
        clear_events();
        sent = length = 0;
        uart_init(uart0, 9600);  // 8N1, FIFO enabled
        gpio_set_function(TX, GPIO_FUNC_UART);
        session.timing = pulse_timing(clock_get_hz(clk_sys), session.trim);
        prepare_pulse(SM_PPS, PPS, session.timing.pps_ticks, session.timing.pps_high_ticks,
                      session.timing.advance_ticks, false);
        prepare_pulse(SM_CAM, CAM, session.timing.cam_ticks, session.timing.cam_high_ticks, 0, false);
        session.start = plan;
        session.state = WAIT;
        bool missed = hardware_alarm_set_target(alarm_num, from_us_since_boot(launch_target()));
        if (missed) halt("START_LATE");
        restore_interrupts(save);
        puts(missed ? "ERR TIME" : "OK START");
    } else {
        puts("ERR COMMAND");
    }
}

static void service_usb(void) {
    static char line[80];
    static unsigned used;
    static bool invalid;
    bool connected = stdio_usb_connected();
    if (!connected) {
        used = 0;
        invalid = false;
    } else {
        for (unsigned i = 0; i < sizeof line; ++i) {
            int ch = getchar_timeout_us(0);
            if (ch < 0) break;
            if (ch == '\r') continue;
            if (ch == '\n') {
                line[used] = 0;
                if (invalid) puts("ERR LINE");
                else if (used) command(line);
                used = 0;
                invalid = false;
                break;
            }
            if (ch < 32 || ch > 126 || used >= sizeof line - 1) invalid = true;
            else line[used++] = (char)ch;
        }
    }
    if (head == tail && !session.notify) return;
    uint32_t save = save_and_disable_interrupts();
    const char *fault = session.notify ? session.reason : NULL;
    session.notify = false;
    bool have_event = tail != head;
    event_t e = {0};
    if (have_event) {
        e = events[tail];
        tail = (tail + 1) % QUEUE_SIZE;
    }
    restore_interrupts(save);
    if (!connected) return;
    if (fault) printf("FAULT %s\n", fault);
    if (have_event)
        printf("EV %s %u %llu %llu\n", kinds[e.kind], (unsigned)e.seq,
               (unsigned long long)e.board_us, (unsigned long long)e.unix_us);
}

int main(void) {
    output_low(VIO_EN);
    gpio_set_drive_strength(VIO_EN, GPIO_DRIVE_STRENGTH_12MA);
    output_low(PPS);
    output_low(CAM);
    gpio_set_drive_strength(CAM, GPIO_DRIVE_STRENGTH_8MA);
    gpio_set_drive_strength(PPS, GPIO_DRIVE_STRENGTH_8MA);
    gpio_set_slew_rate(PPS, GPIO_SLEW_RATE_FAST);
    output_low(LED);
    // J2.3 is open on the three-wire camera harness. Leave GP4 undriven.
    gpio_init(J2_3_UNUSED);
    gpio_disable_pulls(J2_3_UNUSED);
    gpio_set_input_enabled(J2_3_UNUSED, false);
    const uint inputs[] = {TX, AUX_IN, TIMER_OUT, AUX_OUT};
    for (unsigned i = 0; i < count_of(inputs); ++i) {
        gpio_init(inputs[i]);
        gpio_disable_pulls(inputs[i]);
        gpio_set_input_hysteresis_enabled(inputs[i], true);
    }
    adc_init();
    adc_gpio_init(SENSE);
    adc_select_input(2);
    adc_read();
    if (clock_get_hz(clk_sys) % 1000000u) panic("Non-integer PIO divider");
    pio_claim_sm_mask(pio0, SM_MASK);
    offset = pio_add_program(pio0, &pulse_program);
    alarm_num = hardware_alarm_claim_unused(true);
    hardware_alarm_set_callback(alarm_num, launch);
    gpio_add_raw_irq_handler_masked(EDGE_MASK, edges);
    irq_set_enabled(IO_IRQ_BANK0, true);
    repeating_timer_t monitor;
    if (!add_repeating_timer_us(-1000, supervise, NULL, &monitor)) panic("No supervision timer");
    stdio_init_all();
    watchdog_enable(250, false);
    for (;;) {
        watchdog_update();
        service_uart();
        service_usb();
        tight_loop_contents();
    }
}
