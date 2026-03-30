/*
 * WZ8048C050 — Band button test
 * Blue background, 9 band buttons in bottom 10% of screen.
 * Pressing a button highlights it green.
 *
 * LCD: num_fbs=1 + bounce_buffer
 *   - Single FB → no double-buffer flicker
 *   - Bounce buffer (PSRAM→SRAM→LCD) isolates LCD DMA from
 *     Flash cache stalls caused by FreeRTOS task switches
 * LVGL render buffer: internal SRAM (no PSRAM write contention)
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_panel_ops.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "lvgl.h"

static const char *TAG = "btn_test";

/* ── Pin map ──────────────────────────────────────────────── */
#define LCD_H_RES   800
#define LCD_V_RES   480
#define LCD_PIN_BL  2
#define LCD_PIN_PCLK    0
#define LCD_PIN_HSYNC   39
#define LCD_PIN_VSYNC   41
#define LCD_PIN_DE      40
#define LCD_PIN_R0  45
#define LCD_PIN_R1  48
#define LCD_PIN_R2  47
#define LCD_PIN_R3  21
#define LCD_PIN_R4  14
#define LCD_PIN_G0  5
#define LCD_PIN_G1  6
#define LCD_PIN_G2  7
#define LCD_PIN_G3  15
#define LCD_PIN_G4  16
#define LCD_PIN_G5  4
#define LCD_PIN_B0  8
#define LCD_PIN_B1  3
#define LCD_PIN_B2  46
#define LCD_PIN_B3  9
#define LCD_PIN_B4  1

/* ── Timing ───────────────────────────────────────────────── */
#define LCD_PCLK_HZ  (15*1000*1000)
#define LCD_HSYNC_BP  43
#define LCD_HSYNC_FP  8
#define LCD_HSYNC_PW  4
#define LCD_VSYNC_BP  12
#define LCD_VSYNC_FP  8
#define LCD_VSYNC_PW  4

/* ── Touch (GT911) ────────────────────────────────────────── */
#define TOUCH_I2C_PORT   I2C_NUM_0
#define TOUCH_I2C_SDA    19
#define TOUCH_I2C_SCL    20
#define TOUCH_I2C_FREQ   400000
#define GT911_ADDR       0x5D
#define GT911_STATUS_REG 0x814E
#define GT911_POINT1_REG 0x8150

/* Calibration from measured corners + button presses:
 *   Screen top-left  → GT911 (13,  13)
 *   Screen top-right → GT911 (791, 22)
 *   Button row (display y≈454, gt911_y≈275):
 *     1.8 MHz (disp x=47)  → gt911_x≈209
 *     28 MHz  (disp x=743) → gt911_x≈721
 * The panel has a shear: x_min/x_range shift linearly with Y.
 */
#define CAL_Y_TOP         17   /* GT911 y at display top edge              */
#define CAL_Y_SPAN       273   /* GT911 y_bottom(290) - y_top(17)          */
#define CAL_X_TOP_MIN     13   /* GT911 x at display x=0,  top row         */
#define CAL_X_TOP_RANGE  778   /* GT911 x span at top  row (791-13)        */
#define CAL_X_BOT_MIN    174   /* GT911 x at display x=0,  bottom calib    */
#define CAL_X_BOT_RANGE  589   /* GT911 x span at bottom   (763-174)       */
#define CAL_X_Y_SPAN     258   /* y_span at which bottom calib was derived */

/* ── LVGL ─────────────────────────────────────────────────── */
#define LVGL_TICK_MS    2
#define LVGL_BUF_LINES  20   /* 32 KB in internal SRAM */

static SemaphoreHandle_t      lvgl_mux = NULL;
static esp_lcd_panel_handle_t panel    = NULL;
static lv_disp_draw_buf_t     disp_buf;
static lv_color_t            *lvgl_buf = NULL;
static lv_disp_drv_t          disp_drv;
static lv_indev_drv_t         indev_drv;

/* ── Band list ────────────────────────────────────────────── */
static const char *band_labels[] = {
    "1.8","3.5","7.0","10","14","18","21","24","28"
};
#define BAND_COUNT 9
static int        band_idx = 0;          /* currently selected band */
static lv_obj_t  *band_display_lbl;      /* large centre label      */

/* ── Power bars ───────────────────────────────────────────── */
static lv_obj_t  *fwd_bar;
static lv_obj_t  *fwd_val_lbl;
static lv_obj_t  *rev_bar;
static lv_obj_t  *rev_val_lbl;

/* ═══════════════════════════════════════════════════════════
 *  GT911 touch — raw I2C read
 * ═══════════════════════════════════════════════════════════ */
static uint8_t  s_touch_addr  = GT911_ADDR;  /* may be updated by scan */

static esp_err_t gt911_read_reg(uint16_t reg, uint8_t *data, size_t len)
{
    uint8_t reg_buf[2] = { reg >> 8, reg & 0xFF };
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (s_touch_addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write(cmd, reg_buf, 2, true);
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (s_touch_addr << 1) | I2C_MASTER_READ, true);
    i2c_master_read(cmd, data, len, I2C_MASTER_LAST_NACK);
    i2c_master_stop(cmd);
    esp_err_t ret = i2c_master_cmd_begin(TOUCH_I2C_PORT, cmd, pdMS_TO_TICKS(20));
    i2c_cmd_link_delete(cmd);
    return ret;
}

static esp_err_t gt911_write_reg(uint16_t reg, uint8_t val)
{
    uint8_t buf[3] = { reg >> 8, reg & 0xFF, val };
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (s_touch_addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write(cmd, buf, 3, true);
    i2c_master_stop(cmd);
    esp_err_t ret = i2c_master_cmd_begin(TOUCH_I2C_PORT, cmd, pdMS_TO_TICKS(20));
    i2c_cmd_link_delete(cmd);
    return ret;
}

/* Scan I2C bus and log found devices; set s_touch_addr if GT911 found */
static void i2c_scan(void)
{
    ESP_LOGI(TAG, "I2C scan:");
    for (uint8_t addr = 0x08; addr < 0x78; addr++) {
        i2c_cmd_handle_t cmd = i2c_cmd_link_create();
        i2c_master_start(cmd);
        i2c_master_write_byte(cmd, (addr << 1) | I2C_MASTER_WRITE, true);
        i2c_master_stop(cmd);
        esp_err_t ret = i2c_master_cmd_begin(TOUCH_I2C_PORT, cmd, pdMS_TO_TICKS(10));
        i2c_cmd_link_delete(cmd);
        if (ret == ESP_OK) {
            ESP_LOGI(TAG, "  found device at 0x%02X", addr);
            if (addr == 0x5D || addr == 0x14) {
                s_touch_addr = addr;
                ESP_LOGI(TAG, "  -> GT911 touch at 0x%02X", addr);
            }
        }
    }
}

/* ── LVGL input driver read callback ─────────────────────── */
static void touch_read_cb(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    data->state = LV_INDEV_STATE_RELEASED;

    uint8_t status = 0;
    esp_err_t ret = gt911_read_reg(GT911_STATUS_REG, &status, 1);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "touch status read fail: %d", ret);
        return;
    }

    uint8_t count = status & 0x0F;

    /* Log whenever buffer-ready is set so we can see what GT911 reports */
    if (status & 0x80) {
        ESP_LOGI(TAG, "GT911 status=0x%02X count=%d", status, count);
    }

    if (!(status & 0x80) || count == 0 || count > 5) {
        if (status & 0x80) gt911_write_reg(GT911_STATUS_REG, 0);
        return;
    }

    uint8_t pt[6];
    if (gt911_read_reg(GT911_POINT1_REG, pt, 6) != ESP_OK) {
        gt911_write_reg(GT911_STATUS_REG, 0);
        return;
    }

    /* GT911 format: pt[1]=X_HIGH_NIBBLE, pt[2]=X_LOW_BYTE,
     *               pt[3]=Y_HIGH_NIBBLE, pt[4]=Y_LOW_BYTE  */
    uint16_t x = pt[2] | ((uint16_t)(pt[1] & 0x0F) << 8);
    uint16_t y = pt[4] | ((uint16_t)(pt[3] & 0x0F) << 8);

    /* ── Bilinear calibrated mapping ──────────────────────────
     * Y: linear with offset  (panel y=17 → display 0, y=290 → display 480)
     * X: shear correction    (x_min and x_range shift linearly with Y)
     */
    int32_t ys = (int32_t)y - CAL_Y_TOP;
    if (ys < 0) ys = 0;
    if (ys > CAL_Y_SPAN) ys = CAL_Y_SPAN;

    uint16_t sy = (uint32_t)ys * LCD_V_RES / CAL_Y_SPAN;

    int32_t x_min_i   = CAL_X_TOP_MIN   + ys * (CAL_X_BOT_MIN   - CAL_X_TOP_MIN)   / CAL_X_Y_SPAN;
    int32_t x_range_i = CAL_X_TOP_RANGE + ys * (CAL_X_BOT_RANGE - CAL_X_TOP_RANGE) / CAL_X_Y_SPAN;

    int32_t xa = (int32_t)x - x_min_i;
    if (xa < 0) xa = 0;
    if (xa > x_range_i) xa = x_range_i;

    uint16_t sx = (uint32_t)xa * LCD_H_RES / (uint32_t)x_range_i;

    ESP_LOGI(TAG, "GT911 raw x=%d y=%d → disp x=%d y=%d", x, y, sx, sy);

    if (sx < LCD_H_RES && sy < LCD_V_RES) {
        data->point.x = sx;
        data->point.y = sy;
        data->state = LV_INDEV_STATE_PRESSED;
    }
    gt911_write_reg(GT911_STATUS_REG, 0);
}

/* ═══════════════════════════════════════════════════════════
 *  LVGL flush
 * ═══════════════════════════════════════════════════════════ */
static uint32_t s_flush_count = 0;

static void lvgl_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_map)
{
    s_flush_count++;
    esp_lcd_panel_draw_bitmap(panel,
                              area->x1, area->y1,
                              area->x2 + 1, area->y2 + 1,
                              color_map);
    lv_disp_flush_ready(drv);
}

static void lvgl_task(void *arg)
{
    uint32_t hb = 0;
    while (1) {
        if (xSemaphoreTake(lvgl_mux, portMAX_DELAY)) {
            lv_tick_inc(30);
            lv_timer_handler();          /* process input, animations, timers */
            xSemaphoreGive(lvgl_mux);
        }
        vTaskDelay(pdMS_TO_TICKS(30));   /* ~33 fps max */
        if (++hb >= 100) {               /* heartbeat every ~3 s */
            hb = 0;
            ESP_LOGI(TAG, "alive heap=%lu PSRAM=%lu flushes=%lu",
                     (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                     (unsigned long)s_flush_count);
            s_flush_count = 0;
        }
    }
}

/* ═══════════════════════════════════════════════════════════
 *  Button callbacks — ◄ PREV / NEXT ►
 * ═══════════════════════════════════════════════════════════ */
static void update_band_display(void)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%s MHz", band_labels[band_idx]);
    lv_label_set_text(band_display_lbl, buf);
    ESP_LOGI(TAG, "Band: %s MHz", band_labels[band_idx]);
}

static void prev_cb(lv_event_t *e)
{
    (void)e;
    band_idx = (band_idx + BAND_COUNT - 1) % BAND_COUNT;
    update_band_display();
}

static void next_cb(lv_event_t *e)
{
    (void)e;
    band_idx = (band_idx + 1) % BAND_COUNT;
    update_band_display();
}

/* ── Power bar update helper ─────────────────────────────── */
static void power_bar_set(lv_obj_t *bar, lv_obj_t *lbl, int val)
{
    if (val < 0)   val = 0;
    if (val > 100) val = 100;
    lv_bar_set_value(bar, val, LV_ANIM_OFF);
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", val);
    lv_label_set_text(lbl, buf);
}

/* ═══════════════════════════════════════════════════════════
 *  Build UI — PREV / NEXT buttons + large band display
 *
 *  Touch zones (left ≈ display x=47, right ≈ display x=743):
 *    Left button  (x=4,  w=260) → PREV  ◄
 *    Right button (x=536,w=260) → NEXT  ►
 *  Middle zone touch (x≈396) falls in the gap — ignored.
 * ═══════════════════════════════════════════════════════════ */
static void build_ui(void)
{
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0a2a6e), LV_PART_MAIN);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* ── Power bars ─────────────────────────────────────────
     * Bar width = 65 % of LCD_H_RES = 520 px
     * Layout per row:  [label 130px] [bar 520px] [value ~110px]
     * Two rows vertically centred in the space above the buttons.
     * ─────────────────────────────────────────────────────── */
    {
        const int BAR_W  = LCD_H_RES * 65 / 100;   /* 520 */
        const int BAR_H  = 50;
        const int LBL_X  = 10;
        const int LBL_W  = 130;
        const int BAR_X  = LBL_X + LBL_W + 10;     /* 150 */
        const int VAL_X  = BAR_X + BAR_W + 10;     /* 680 */
        /* Centre two rows in y = 0 … 415 (above the buttons) */
        const int ROW1_Y = (415 - 2 * BAR_H - 50) / 2;   /* ≈ 132 */
        const int ROW2_Y = ROW1_Y + BAR_H + 50;

        typedef struct { lv_obj_t **bar; lv_obj_t **val;
                         const char *name; uint32_t col; int y; } Row;
        Row rows[2] = {
            { &fwd_bar, &fwd_val_lbl, "Fwd Power", 0x3fb950, ROW1_Y },
            { &rev_bar, &rev_val_lbl, "Rev Power", 0xe3b341, ROW2_Y },
        };
        for (int r = 0; r < 2; r++) {
            int y = rows[r].y;

            lv_obj_t *name_lbl = lv_label_create(scr);
            lv_label_set_text(name_lbl, rows[r].name);
            lv_obj_set_style_text_font(name_lbl, &lv_font_montserrat_20, LV_PART_MAIN);
            lv_obj_set_style_text_color(name_lbl, lv_color_hex(0xe6edf3), LV_PART_MAIN);
            lv_obj_set_pos(name_lbl, LBL_X, y + (BAR_H - 20) / 2);

            lv_obj_t *bar = lv_bar_create(scr);
            lv_obj_set_size(bar, BAR_W, BAR_H);
            lv_obj_set_pos(bar, BAR_X, y);
            lv_bar_set_range(bar, 0, 100);
            lv_bar_set_value(bar, r == 0 ? 75 : 5, LV_ANIM_OFF);
            lv_obj_set_style_bg_color(bar, lv_color_hex(0x0d1f3c), LV_PART_MAIN);
            lv_obj_set_style_bg_color(bar, lv_color_hex(rows[r].col), LV_PART_INDICATOR);
            lv_obj_set_style_radius(bar, 4, LV_PART_MAIN);
            lv_obj_set_style_radius(bar, 4, LV_PART_INDICATOR);
            lv_obj_set_style_border_width(bar, 1, LV_PART_MAIN);
            lv_obj_set_style_border_color(bar, lv_color_hex(0x58a6ff), LV_PART_MAIN);
            lv_obj_set_style_pad_all(bar, 3, LV_PART_MAIN);
            *rows[r].bar = bar;

            lv_obj_t *val = lv_label_create(scr);
            lv_label_set_text(val, r == 0 ? "75" : "5");
            lv_obj_set_style_text_font(val, &lv_font_montserrat_20, LV_PART_MAIN);
            lv_obj_set_style_text_color(val, lv_color_hex(rows[r].col), LV_PART_MAIN);
            lv_obj_set_pos(val, VAL_X, y + (BAR_H - 20) / 2);
            *rows[r].val = val;
        }
    }

    /* ── Prev / Next buttons at bottom ──────────────────── */
    int btn_w = 260;
    int btn_h = 60;
    int btn_y = LCD_V_RES - btn_h - 4;

    /* PREV — left touch zone (x=4…264, zone centroid x≈47) */
    lv_obj_t *btn_prev = lv_btn_create(scr);
    lv_obj_set_pos(btn_prev, 4, btn_y);
    lv_obj_set_size(btn_prev, btn_w, btn_h);
    lv_obj_set_style_bg_color(btn_prev, lv_color_hex(0x1a3a5c), LV_PART_MAIN);
    lv_obj_set_style_radius(btn_prev, 6, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn_prev, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn_prev, lv_color_hex(0x58a6ff), LV_PART_MAIN);
    lv_obj_t *lbl_prev = lv_label_create(btn_prev);
    lv_label_set_text(lbl_prev, "Band Down");
    lv_obj_set_style_text_font(lbl_prev, &lv_font_montserrat_20, LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl_prev, lv_color_hex(0xe6edf3), LV_PART_MAIN);
    lv_obj_center(lbl_prev);
    lv_obj_add_event_cb(btn_prev, prev_cb, LV_EVENT_CLICKED, NULL);

    /* NEXT — right touch zone (x=536…796, zone centroid x≈743) */
    lv_obj_t *btn_next = lv_btn_create(scr);
    lv_obj_set_pos(btn_next, LCD_H_RES - btn_w - 4, btn_y);
    lv_obj_set_size(btn_next, btn_w, btn_h);
    lv_obj_set_style_bg_color(btn_next, lv_color_hex(0x1a3a5c), LV_PART_MAIN);
    lv_obj_set_style_radius(btn_next, 6, LV_PART_MAIN);
    lv_obj_set_style_border_width(btn_next, 1, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn_next, lv_color_hex(0x58a6ff), LV_PART_MAIN);
    lv_obj_t *lbl_next = lv_label_create(btn_next);
    lv_label_set_text(lbl_next, "Band Up");
    lv_obj_set_style_text_font(lbl_next, &lv_font_montserrat_20, LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl_next, lv_color_hex(0xe6edf3), LV_PART_MAIN);
    lv_obj_center(lbl_next);
    lv_obj_add_event_cb(btn_next, next_cb, LV_EVENT_CLICKED, NULL);

    /* ── Band indicator — centred in the gap between the buttons ── */
    band_display_lbl = lv_label_create(scr);
    lv_label_set_text(band_display_lbl, "1.8 MHz");
    lv_obj_set_style_text_font(band_display_lbl, &lv_font_montserrat_28, LV_PART_MAIN);
    lv_obj_set_style_text_color(band_display_lbl, lv_color_hex(0x3fb950), LV_PART_MAIN);
    /* Vertically centred with buttons, horizontally centred on screen
     * (gap centre = (264+536)/2 = 400 = screen centre, so x offset = 0) */
    lv_obj_align(band_display_lbl, LV_ALIGN_BOTTOM_MID, 0, -(4 + btn_h / 2));
}

/* ═══════════════════════════════════════════════════════════
 *  app_main
 * ═══════════════════════════════════════════════════════════ */
void app_main(void)
{
    ESP_LOGI(TAG, "Starting");

    /* Backlight */
    gpio_config_t bl = { .pin_bit_mask = BIT64(LCD_PIN_BL), .mode = GPIO_MODE_OUTPUT };
    gpio_config(&bl);
    gpio_set_level(LCD_PIN_BL, 1);

    /* I2C for touch */
    i2c_config_t i2c_cfg = {
        .mode             = I2C_MODE_MASTER,
        .sda_io_num       = TOUCH_I2C_SDA,
        .scl_io_num       = TOUCH_I2C_SCL,
        .sda_pullup_en    = GPIO_PULLUP_ENABLE,
        .scl_pullup_en    = GPIO_PULLUP_ENABLE,
        .master.clk_speed = TOUCH_I2C_FREQ,
    };
    i2c_param_config(TOUCH_I2C_PORT, &i2c_cfg);
    i2c_driver_install(TOUCH_I2C_PORT, I2C_MODE_MASTER, 0, 0, 0);
    i2c_scan();

    /* LCD — num_fbs=1 + bounce buffer */
    esp_lcd_rgb_panel_config_t lcd_cfg = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .timings = {
            .pclk_hz           = LCD_PCLK_HZ,
            .h_res             = LCD_H_RES,
            .v_res             = LCD_V_RES,
            .hsync_pulse_width = LCD_HSYNC_PW,
            .hsync_back_porch  = LCD_HSYNC_BP,
            .hsync_front_porch = LCD_HSYNC_FP,
            .vsync_pulse_width = LCD_VSYNC_PW,
            .vsync_back_porch  = LCD_VSYNC_BP,
            .vsync_front_porch = LCD_VSYNC_FP,
            .flags.pclk_active_neg = false,
        },
        .data_width            = 16,
        .in_color_format       = LCD_COLOR_FMT_RGB565,
        .out_color_format      = LCD_COLOR_FMT_RGB565,
        .num_fbs               = 1,
        .bounce_buffer_size_px = LCD_H_RES * 10,
        .dma_burst_size        = 64,
        .hsync_gpio_num        = LCD_PIN_HSYNC,
        .vsync_gpio_num        = LCD_PIN_VSYNC,
        .de_gpio_num           = LCD_PIN_DE,
        .pclk_gpio_num         = LCD_PIN_PCLK,
        .disp_gpio_num         = GPIO_NUM_NC,
        .data_gpio_nums = {
            LCD_PIN_B0, LCD_PIN_B1, LCD_PIN_B2, LCD_PIN_B3, LCD_PIN_B4,
            LCD_PIN_G0, LCD_PIN_G1, LCD_PIN_G2, LCD_PIN_G3, LCD_PIN_G4, LCD_PIN_G5,
            LCD_PIN_R0, LCD_PIN_R1, LCD_PIN_R2, LCD_PIN_R3, LCD_PIN_R4,
        },
        .flags.fb_in_psram = true,
    };
    ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&lcd_cfg, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));

    /* LVGL */
    lv_init();
    lvgl_buf = heap_caps_malloc(LCD_H_RES * LVGL_BUF_LINES * sizeof(lv_color_t),
                                MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    assert(lvgl_buf);
    lv_disp_draw_buf_init(&disp_buf, lvgl_buf, NULL, LCD_H_RES * LVGL_BUF_LINES);

    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res   = LCD_H_RES;
    disp_drv.ver_res   = LCD_V_RES;
    disp_drv.flush_cb  = lvgl_flush_cb;
    disp_drv.draw_buf  = &disp_buf;
    disp_drv.user_data = panel;
    lv_disp_drv_register(&disp_drv);

    /* Touch input driver */
    lv_indev_drv_init(&indev_drv);
    indev_drv.type    = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb = touch_read_cb;
    lv_indev_drv_register(&indev_drv);

    lvgl_mux = xSemaphoreCreateMutex();
    xTaskCreate(lvgl_task, "lvgl", 8192, NULL, 2, NULL);

    xSemaphoreTake(lvgl_mux, portMAX_DELAY);
    build_ui();
    lv_obj_invalidate(lv_scr_act());   /* kick off initial render */
    xSemaphoreGive(lvgl_mux);

    ESP_LOGI(TAG, "Running");

    /* Must not return — disp_drv/indev_drv are static globals now,
     * but the LVGL task also needs this task to stay alive for heap
     * integrity. Idle here forever. */
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
