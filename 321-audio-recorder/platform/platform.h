#pragma once

#include <stdbool.h>
#include <stdint.h>

// USB standard I/O and hardware pins are configured here.
void platform_init(void);
void platform_led_set(bool on);
bool platform_button_read(void);

// Напряжение на входе GP26 в вольтах.
float platform_voltage_read(void);

// Температура кристалла RP2040 по встроенному датчику, градусы Цельсия.
float platform_temp_read(void);

// Включить / выключить заряд RC-цепи через GP22.
void platform_charge_set(bool on);

// Timer-driven recording indicator; no dependency on superloop timing.
// Period is the interval between LED toggles (10..60000 ms).
bool platform_blink_start(uint32_t period_ms);
// Stop indicator, turn LED off and return toggles since last start.
uint32_t platform_blink_stop(void);

// ADC capture via hardware alarm (RP2040 repeating timer).
#define PLATFORM_CAPTURE_MAX 2000
bool platform_adc_busy(void);
bool platform_capture_start(uint32_t count, uint32_t period_us);
bool platform_capture_done(void);
typedef struct {
    const uint16_t *samples;
    uint32_t count;
    uint32_t period_us;
    uint32_t min_interval_us;
    uint32_t max_interval_us;
    float handler_percent;
} platform_capture_t;
void platform_capture_get(platform_capture_t *capture);

// Block sampling at 44.1 kHz: ADC FIFO is serviced by DMA, not the CPU.
#define PLATFORM_SAMPLE_RATE_HZ 44100
#define PLATFORM_BLOCK_MAX 8192
bool platform_block_start(uint32_t count);
bool platform_block_done(void);
const uint16_t *platform_block_samples(void);
uint32_t platform_block_time_us(void);

// Double-buffered ADC streaming. Each buffer contains 1024 bytes.
#define PLATFORM_STREAM_BYTES 1024
bool platform_stream_start(uint8_t bits);
void platform_stream_stop(void);
const uint8_t *platform_stream_next(uint32_t *samples);
void platform_stream_release(void);
uint32_t platform_stream_overruns(void);
void platform_write(const void *data, uint32_t bytes);

// GP20 PWM square-wave test signal. 0 turns it off; 20..20000 Hz allowed.
bool platform_tone_set(uint32_t freq_hz);

// Watchdog (RP2040), timeout must be 1..8388 ms.
bool platform_watchdog_enable(uint32_t timeout_ms);
void platform_watchdog_feed(void);
// Last reboot cause and consecutive watchdog restarts.
bool platform_watchdog_caused_reset(uint32_t *restarts);

// 3.2.7 - convert a (possibly fractional) ADC code to volts.
float platform_adc_volts(float code);
