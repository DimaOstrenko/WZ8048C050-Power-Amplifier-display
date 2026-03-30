#pragma once
#include "lvgl.h"
#include "pa_monitor.h"

#ifdef __cplusplus
extern "C" {
#endif

void       ui_main_create(void);
lv_obj_t  *ui_main_get_screen(void);
void       ui_main_update(const pa_data_t *data, const pa_config_t *cfg);

#ifdef __cplusplus
}
#endif
