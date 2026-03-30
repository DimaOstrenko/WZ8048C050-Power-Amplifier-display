#pragma once
#include "lvgl.h"
#include "pa_monitor.h"

#ifdef __cplusplus
extern "C" {
#endif

void       ui_setup_create(void);
lv_obj_t  *ui_setup_get_screen(void);
void       ui_setup_sync(const pa_config_t *cfg);   /* sync controls to current config */

#ifdef __cplusplus
}
#endif
