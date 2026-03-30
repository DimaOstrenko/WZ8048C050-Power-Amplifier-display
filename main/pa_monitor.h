#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── Band table ───────────────────────────────────────────── */
#define PA_BAND_COUNT  9

extern const int    pa_band_freq_mhz[PA_BAND_COUNT]; /* {1,3,7,10,14,18,21,24,28}  */
extern const char  *pa_band_names[PA_BAND_COUNT];    /* {"1.8","3.5","7",...}       */

/* ── Live data snapshot ───────────────────────────────────── */
typedef struct {
    float fwd_power_w;    /* Forward power,    W   */
    float ref_power_w;    /* Reflected power,  W   */
    float swr;            /* SWR ratio (1.0 ..)    */
    float temperature_c;  /* Heatsink temp,    °C  */
    float voltage_v;      /* Supply voltage,   V   */
    float current_a;      /* Drain current,    A   */
    bool  swr_alarm;      /* SWR > setpoint        */
} pa_data_t;

/* ── Persistent configuration ─────────────────────────────── */
typedef struct {
    int   band_idx;         /* 0-8 index into band tables  */
    bool  auto_band;        /* true = auto band detection  */
    float swr_setpoint;     /* Alarm threshold, default 2.5*/
    float max_power_w;      /* Full-scale for power bar    */
    float max_current_a;    /* Full-scale for current bar  */
} pa_config_t;

/* ── API ──────────────────────────────────────────────────── */
void         pa_monitor_init(void);
void         pa_monitor_update(void);
void         pa_monitor_get_data(pa_data_t *out);
pa_config_t *pa_config_get(void);
void         pa_config_set_band(int band_idx);
void         pa_config_set_auto_band(bool auto_mode);
void         pa_config_set_swr_setpoint(float sp);

#ifdef __cplusplus
}
#endif
