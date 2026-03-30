#include "pa_monitor.h"
#include <math.h>
#include <string.h>
#include "esp_log.h"

static const char *TAG = "pa_monitor";

/* ── Band tables ──────────────────────────────────────────── */
const int    pa_band_freq_mhz[PA_BAND_COUNT] = {1, 3, 7, 10, 14, 18, 21, 24, 28};
const char  *pa_band_names[PA_BAND_COUNT]    = {"1.8","3.5","7","10","14","18","21","24","28"};

/* ── State ────────────────────────────────────────────────── */
static pa_data_t   s_data   = {.swr = 1.0f, .voltage_v = 13.8f};
static pa_config_t s_config = {
    .band_idx      = 4,      /* 14 MHz default */
    .auto_band     = false,
    .swr_setpoint  = 2.5f,
    .max_power_w   = 200.0f,
    .max_current_a = 20.0f,
};

/* ═══════════════════════════════════════════════════════════
 *  ADC reading stubs
 *  Replace each stub with a real ADC call, e.g.:
 *    esp_adc_cal_raw_to_voltage(adc1_get_raw(ADC1_CHANNEL_X), &chars)
 *  then convert the millivolt reading using your coupler/divider ratios.
 * ═══════════════════════════════════════════════════════════ */

/* Forward power in Watts — connect directional coupler detector to ADC */
static float adc_read_fwd_w(void)
{
    /* TODO: ADC1 channel (GPIO pin not used by display, e.g. external ADC via I2C) */
    static float t = 0;
    t += 0.04f;
    return 80.0f + 70.0f * sinf(t);      /* 10..150 W demo sweep  */
}

/* Reflected power in Watts */
static float adc_read_ref_w(void)
{
    /* TODO: ADC1 channel for reflected port */
    static float t = 0.4f;
    t += 0.04f;
    return 3.0f + 2.5f * fabsf(sinf(t * 1.3f));  /* 0.5..5.5 W demo     */
}

/* Heatsink temperature in °C — NTC thermistor or I2C sensor */
static float adc_read_temp_c(void)
{
    /* TODO: replace with real sensor read */
    static float t = 0;
    t += 0.008f;
    return 38.0f + 7.0f * sinf(t);
}

/* Supply voltage in V — voltage divider on ADC */
static float adc_read_voltage_v(void)
{
    /* TODO: replace with real ADC + divider calculation */
    static float t = 0;
    t += 0.005f;
    return 13.6f + 0.4f * sinf(t);
}

/* Drain current in A — shunt + ACS712 or similar */
static float adc_read_current_a(void)
{
    /* TODO: replace with real ADC + shunt calculation */
    static float t = 0.2f;
    t += 0.04f;
    return 8.0f + 5.0f * fabsf(sinf(t));
}

/* ── SWR calculation ──────────────────────────────────────── */
static float calc_swr(float fwd_w, float ref_w)
{
    if (fwd_w < 0.1f)  return 1.0f;
    if (ref_w >= fwd_w) return 99.9f;
    float gamma = sqrtf(ref_w / fwd_w);
    float swr   = (1.0f + gamma) / (1.0f - gamma);
    if (swr > 99.9f) swr = 99.9f;
    return swr;
}

/* ═══════════════════════════════════════════════════════════
 *  Public API
 * ═══════════════════════════════════════════════════════════ */
void pa_monitor_init(void)
{
    /* TODO: call adc_oneshot_new_unit / adc_cali_create_scheme here */
    ESP_LOGI(TAG, "PA monitor init (demo mode) — replace ADC stubs for real hardware");
}

void pa_monitor_update(void)
{
    s_data.fwd_power_w   = adc_read_fwd_w();
    s_data.ref_power_w   = adc_read_ref_w();
    s_data.swr           = calc_swr(s_data.fwd_power_w, s_data.ref_power_w);
    s_data.temperature_c = adc_read_temp_c();
    s_data.voltage_v     = adc_read_voltage_v();
    s_data.current_a     = adc_read_current_a();
    s_data.swr_alarm     = (s_data.swr > s_config.swr_setpoint);
}

void pa_monitor_get_data(pa_data_t *out)
{
    memcpy(out, &s_data, sizeof(pa_data_t));
}

pa_config_t *pa_config_get(void)
{
    return &s_config;
}

void pa_config_set_band(int band_idx)
{
    if (band_idx >= 0 && band_idx < PA_BAND_COUNT) {
        s_config.band_idx = band_idx;
        ESP_LOGI(TAG, "Band set to %s MHz", pa_band_names[band_idx]);
        /* TODO: assert band-select GPIO lines for LPF switching */
    }
}

void pa_config_set_auto_band(bool auto_mode)
{
    s_config.auto_band = auto_mode;
    ESP_LOGI(TAG, "Band mode: %s", auto_mode ? "AUTO" : "MANUAL");
}

void pa_config_set_swr_setpoint(float sp)
{
    if (sp >= 1.1f && sp <= 9.9f) {
        s_config.swr_setpoint = sp;
        ESP_LOGI(TAG, "SWR setpoint: %.1f", sp);
    }
}
