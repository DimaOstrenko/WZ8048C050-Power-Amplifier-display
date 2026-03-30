#include "ui_main.h"
#include "ui_setup.h"
#include <stdio.h>

/* ── Colour palette ───────────────────────────────────────── */
#define C_BG        0x0d1117
#define C_PANEL     0x161b22
#define C_BORDER    0x30363d
#define C_HDR       0x21262d
#define C_TEXT      0xe6edf3
#define C_TEXT2     0x8b949e
#define C_GREEN     0x3fb950
#define C_YELLOW    0xd29922
#define C_RED       0xf85149
#define C_BLUE      0x58a6ff
#define C_ALARM_HI  0xcc0000  /* flash ON  */
#define C_ALARM_LO  0x0d1117  /* flash OFF */

/* ── Widget handles ───────────────────────────────────────── */
static lv_obj_t *scr;
static lv_obj_t *lbl_band, *lbl_mode;
static lv_obj_t *bar_fwd,   *lbl_fwd;
static lv_obj_t *bar_ref,   *lbl_ref;
static lv_obj_t *arc_swr,   *lbl_swr, *lbl_swr_warn;
static lv_obj_t *bar_curr,  *lbl_curr;
static lv_obj_t *lbl_temp,  *lbl_volt;

static lv_timer_t *flash_timer   = NULL;
static bool        alarm_active  = false;
static bool        flash_state   = false;

/* ── Helpers ──────────────────────────────────────────────── */
static lv_obj_t *make_panel(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_set_pos(p, x, y);
    lv_obj_set_size(p, w, h);
    lv_obj_set_style_bg_color(p, lv_color_hex(C_PANEL), LV_PART_MAIN);
    lv_obj_set_style_border_color(p, lv_color_hex(C_BORDER), LV_PART_MAIN);
    lv_obj_set_style_border_width(p, 1, LV_PART_MAIN);
    lv_obj_set_style_radius(p, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_all(p, 10, LV_PART_MAIN);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    return p;
}

static lv_obj_t *make_label(lv_obj_t *parent, const char *txt,
                             const lv_font_t *font, lv_color_t col,
                             int x, int y)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, txt);
    lv_obj_set_style_text_font(l, font, LV_PART_MAIN);
    lv_obj_set_style_text_color(l, col, LV_PART_MAIN);
    lv_obj_set_pos(l, x, y);
    return l;
}

static lv_obj_t *make_bar(lv_obj_t *parent, int x, int y, int w, int h,
                           int min, int max)
{
    lv_obj_t *b = lv_bar_create(parent);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_bar_set_range(b, min, max);
    lv_bar_set_value(b, min, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_BORDER), LV_PART_MAIN);
    lv_obj_set_style_radius(b, 4, LV_PART_MAIN);
    lv_obj_set_style_radius(b, 4, LV_PART_INDICATOR);
    return b;
}

static void bar_set_color(lv_obj_t *bar, int pct)
{
    lv_color_t col;
    if      (pct < 60) col = lv_color_hex(C_GREEN);
    else if (pct < 85) col = lv_color_hex(C_YELLOW);
    else               col = lv_color_hex(C_RED);
    lv_obj_set_style_bg_color(bar, col, LV_PART_INDICATOR);
}

/* Map SWR 1.0-10.0 → arc value 0-100 */
static int32_t swr_to_arc(float swr)
{
    if (swr <= 1.0f) return 0;
    if (swr >= 10.0f) return 100;
    return (int32_t)((swr - 1.0f) / 9.0f * 100.0f);
}

static lv_color_t swr_color(float swr)
{
    if (swr < 2.0f) return lv_color_hex(C_GREEN);
    if (swr < 3.0f) return lv_color_hex(C_YELLOW);
    return lv_color_hex(C_RED);
}

/* ── Flash timer ──────────────────────────────────────────── */
static void flash_timer_cb(lv_timer_t *t)
{
    if (!alarm_active) {
        lv_obj_set_style_bg_color(scr, lv_color_hex(C_BG), LV_PART_MAIN);
        flash_state = false;
        return;
    }
    flash_state = !flash_state;
    lv_obj_set_style_bg_color(scr,
        lv_color_hex(flash_state ? C_ALARM_HI : C_ALARM_LO), LV_PART_MAIN);
}

/* ── Setup button callback ────────────────────────────────── */
static void setup_btn_cb(lv_event_t *e)
{
    ui_setup_sync(pa_config_get());
    lv_scr_load_anim(ui_setup_get_screen(), LV_SCR_LOAD_ANIM_MOVE_LEFT, 250, 0, false);
}

/* ═══════════════════════════════════════════════════════════
 *  Build main screen
 * ═══════════════════════════════════════════════════════════ */
void ui_main_create(void)
{
    scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_hex(C_BG), LV_PART_MAIN);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    /* ── Header (0,0,800,52) ──────────────────────────────── */
    lv_obj_t *hdr = lv_obj_create(scr);
    lv_obj_set_pos(hdr, 0, 0);
    lv_obj_set_size(hdr, 800, 52);
    lv_obj_set_style_bg_color(hdr, lv_color_hex(C_HDR), LV_PART_MAIN);
    lv_obj_set_style_border_width(hdr, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(hdr, 0, LV_PART_MAIN);
    lv_obj_clear_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);

    /* Title */
    make_label(hdr, "PA MONITOR", &lv_font_montserrat_20,
               lv_color_hex(C_BLUE), 14, 14);

    /* Band + mode */
    lbl_band = make_label(hdr, "14 MHz", &lv_font_montserrat_20,
                          lv_color_hex(C_TEXT), 280, 14);
    lbl_mode = make_label(hdr, "[MAN]", &lv_font_montserrat_14,
                          lv_color_hex(C_TEXT2), 380, 18);

    /* Temp + Voltage in header */
    lbl_temp = make_label(hdr, "TEMP: --.-\xc2\xb0""C", &lv_font_montserrat_14,
                          lv_color_hex(C_TEXT2), 490, 18);
    lbl_volt = make_label(hdr, "VOLT: --.- V", &lv_font_montserrat_14,
                          lv_color_hex(C_TEXT2), 615, 18);

    /* SETUP button */
    lv_obj_t *btn = lv_btn_create(hdr);
    lv_obj_set_pos(btn, 718, 8);
    lv_obj_set_size(btn, 72, 36);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x0f3460), LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 6, LV_PART_MAIN);
    lv_obj_t *btn_lbl = lv_label_create(btn);
    lv_label_set_text(btn_lbl, LV_SYMBOL_SETTINGS " SET");
    lv_obj_set_style_text_font(btn_lbl, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_center(btn_lbl);
    lv_obj_add_event_cb(btn, setup_btn_cb, LV_EVENT_CLICKED, NULL);

    /* ── Left panel — Power (5,57,258,418) ───────────────── */
    lv_obj_t *pl = make_panel(scr, 5, 57, 258, 418);

    make_label(pl, "FORWARD POWER", &lv_font_montserrat_14,
               lv_color_hex(C_TEXT2), 0, 4);
    bar_fwd = make_bar(pl, 0, 26, 232, 28, 0, 1000);
    lbl_fwd = make_label(pl, "--- W", &lv_font_montserrat_28,
                         lv_color_hex(C_GREEN), 0, 62);

    lv_obj_t *div1 = lv_obj_create(pl);
    lv_obj_set_pos(div1, 0, 116);
    lv_obj_set_size(div1, 232, 1);
    lv_obj_set_style_bg_color(div1, lv_color_hex(C_BORDER), LV_PART_MAIN);
    lv_obj_set_style_border_width(div1, 0, LV_PART_MAIN);

    make_label(pl, "REFLECTED POWER", &lv_font_montserrat_14,
               lv_color_hex(C_TEXT2), 0, 128);
    bar_ref = make_bar(pl, 0, 150, 232, 28, 0, 200);
    lv_obj_set_style_bg_color(bar_ref, lv_color_hex(C_YELLOW),
                              LV_PART_INDICATOR);
    lbl_ref = make_label(pl, "--- W", &lv_font_montserrat_28,
                         lv_color_hex(C_YELLOW), 0, 186);

    /* ── Center panel — SWR (268,57,264,418) ─────────────── */
    lv_obj_t *pc = make_panel(scr, 268, 57, 264, 418);

    make_label(pc, "SWR", &lv_font_montserrat_20,
               lv_color_hex(C_TEXT), 95, 4);

    arc_swr = lv_arc_create(pc);
    lv_obj_set_pos(arc_swr, 12, 34);
    lv_obj_set_size(arc_swr, 214, 214);
    lv_arc_set_rotation(arc_swr, 135);
    lv_arc_set_bg_angles(arc_swr, 0, 270);
    lv_arc_set_range(arc_swr, 0, 100);
    lv_arc_set_value(arc_swr, 0);
    lv_obj_remove_style(arc_swr, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(arc_swr, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_color(arc_swr, lv_color_hex(C_BORDER), LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc_swr, 18, LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc_swr, lv_color_hex(C_GREEN), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(arc_swr, 18, LV_PART_INDICATOR);

    /* SWR scale labels around arc */
    make_label(pc, "1.0", &lv_font_montserrat_14, lv_color_hex(C_TEXT2),  14, 230);
    make_label(pc, "2.0", &lv_font_montserrat_14, lv_color_hex(C_TEXT2),   2, 128);
    make_label(pc, "3.0", &lv_font_montserrat_14, lv_color_hex(C_TEXT2),  68,  42);
    make_label(pc, "5.0", &lv_font_montserrat_14, lv_color_hex(C_TEXT2), 166,  42);
    make_label(pc, "10",  &lv_font_montserrat_14, lv_color_hex(C_TEXT2), 228, 128);

    lbl_swr = make_label(pc, "1.00", &lv_font_montserrat_28,
                         lv_color_hex(C_GREEN), 88, 258);

    lbl_swr_warn = lv_label_create(pc);
    lv_label_set_text(lbl_swr_warn, "");
    lv_obj_set_style_text_font(lbl_swr_warn, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl_swr_warn, lv_color_hex(C_RED), LV_PART_MAIN);
    lv_obj_set_pos(lbl_swr_warn, 50, 300);

    make_label(pc, "Setpt:", &lv_font_montserrat_14,
               lv_color_hex(C_TEXT2), 14, 350);
    /* setpoint value — updated via ui_main_update */
    lv_obj_t *lbl_sp = make_label(pc, "2.5", &lv_font_montserrat_14,
                                   lv_color_hex(C_TEXT2), 80, 350);
    /* Store for later updates */
    lv_obj_set_user_data(pc, lbl_sp);

    /* ── Right panel — Telemetry (537,57,258,418) ─────────── */
    lv_obj_t *pr = make_panel(scr, 537, 57, 258, 418);

    make_label(pr, "CURRENT", &lv_font_montserrat_14,
               lv_color_hex(C_TEXT2), 0, 4);
    bar_curr = make_bar(pr, 0, 26, 232, 32, 0, 1000);
    lv_obj_set_style_bg_color(bar_curr, lv_color_hex(C_BLUE), LV_PART_INDICATOR);
    lbl_curr = make_label(pr, "--.- A", &lv_font_montserrat_28,
                          lv_color_hex(C_BLUE), 0, 66);

    lv_obj_t *div2 = lv_obj_create(pr);
    lv_obj_set_pos(div2, 0, 120);
    lv_obj_set_size(div2, 232, 1);
    lv_obj_set_style_bg_color(div2, lv_color_hex(C_BORDER), LV_PART_MAIN);
    lv_obj_set_style_border_width(div2, 0, LV_PART_MAIN);

    make_label(pr, "TEMPERATURE", &lv_font_montserrat_14,
               lv_color_hex(C_TEXT2), 0, 132);
    /* reuse lbl_temp pointer to show value here */
    lbl_temp = make_label(pr, "--.- \xc2\xb0""C", &lv_font_montserrat_20,
                          lv_color_hex(C_TEXT), 0, 158);

    lv_obj_t *div3 = lv_obj_create(pr);
    lv_obj_set_pos(div3, 0, 198);
    lv_obj_set_size(div3, 232, 1);
    lv_obj_set_style_bg_color(div3, lv_color_hex(C_BORDER), LV_PART_MAIN);
    lv_obj_set_style_border_width(div3, 0, LV_PART_MAIN);

    make_label(pr, "SUPPLY VOLTAGE", &lv_font_montserrat_14,
               lv_color_hex(C_TEXT2), 0, 210);
    lbl_volt = make_label(pr, "--.- V", &lv_font_montserrat_20,
                          lv_color_hex(C_TEXT), 0, 236);

    /* ── Flash timer (500 ms) ─────────────────────────────── */
    flash_timer = lv_timer_create(flash_timer_cb, 500, NULL);
}

/* ═══════════════════════════════════════════════════════════
 *  Update — called from FreeRTOS task under LVGL mutex
 * ═══════════════════════════════════════════════════════════ */
void ui_main_update(const pa_data_t *d, const pa_config_t *cfg)
{
    char buf[32];

    /* ── Band / mode ─────────────────────────────────────── */
    snprintf(buf, sizeof(buf), "%s MHz", pa_band_names[cfg->band_idx]);
    lv_label_set_text(lbl_band, buf);
    lv_label_set_text(lbl_mode, cfg->auto_band ? "[AUTO]" : "[MAN]");

    /* ── Forward power ───────────────────────────────────── */
    int fwd_pct = (int)((d->fwd_power_w / cfg->max_power_w) * 1000.0f);
    if (fwd_pct > 1000) fwd_pct = 1000;
    lv_bar_set_value(bar_fwd, fwd_pct, LV_ANIM_OFF);
    bar_set_color(bar_fwd, fwd_pct / 10);
    snprintf(buf, sizeof(buf), "%.0f W", d->fwd_power_w);
    lv_label_set_text(lbl_fwd, buf);
    lv_obj_set_style_text_color(lbl_fwd,
        fwd_pct < 600 ? lv_color_hex(C_GREEN) :
        fwd_pct < 850 ? lv_color_hex(C_YELLOW) : lv_color_hex(C_RED),
        LV_PART_MAIN);

    /* ── Reflected power ─────────────────────────────────── */
    int ref_pct = (int)((d->ref_power_w / (cfg->max_power_w * 0.2f)) * 1000.0f);
    if (ref_pct > 1000) ref_pct = 1000;
    lv_bar_set_value(bar_ref, ref_pct, LV_ANIM_OFF);
    snprintf(buf, sizeof(buf), "%.1f W", d->ref_power_w);
    lv_label_set_text(lbl_ref, buf);

    /* ── SWR ─────────────────────────────────────────────── */
    lv_arc_set_value(arc_swr, swr_to_arc(d->swr));
    lv_color_t sc = swr_color(d->swr);
    lv_obj_set_style_arc_color(arc_swr, sc, LV_PART_INDICATOR);
    if (d->swr >= 10.0f)
        snprintf(buf, sizeof(buf), "HI");
    else
        snprintf(buf, sizeof(buf), "%.2f", d->swr);
    lv_label_set_text(lbl_swr, buf);
    lv_obj_set_style_text_color(lbl_swr, sc, LV_PART_MAIN);

    /* SWR setpoint display */
    lv_obj_t *pc = lv_obj_get_parent(arc_swr);
    lv_obj_t *lbl_sp = (lv_obj_t *)lv_obj_get_user_data(pc);
    if (lbl_sp) {
        snprintf(buf, sizeof(buf), "%.1f", cfg->swr_setpoint);
        lv_label_set_text(lbl_sp, buf);
    }

    /* SWR alarm warning label */
    lv_label_set_text(lbl_swr_warn, d->swr_alarm ? "!! HIGH SWR !!" : "");

    /* ── Current ─────────────────────────────────────────── */
    int curr_pct = (int)((d->current_a / cfg->max_current_a) * 1000.0f);
    if (curr_pct > 1000) curr_pct = 1000;
    lv_bar_set_value(bar_curr, curr_pct, LV_ANIM_OFF);
    snprintf(buf, sizeof(buf), "%.1f A", d->current_a);
    lv_label_set_text(lbl_curr, buf);

    /* ── Temperature ─────────────────────────────────────── */
    snprintf(buf, sizeof(buf), "%.1f \xc2\xb0""C", d->temperature_c);
    lv_label_set_text(lbl_temp, buf);
    lv_obj_set_style_text_color(lbl_temp,
        d->temperature_c < 50.0f ? lv_color_hex(C_TEXT) :
        d->temperature_c < 70.0f ? lv_color_hex(C_YELLOW) : lv_color_hex(C_RED),
        LV_PART_MAIN);

    /* ── Voltage ─────────────────────────────────────────── */
    snprintf(buf, sizeof(buf), "%.1f V", d->voltage_v);
    lv_label_set_text(lbl_volt, buf);

    /* ── SWR alarm flash ─────────────────────────────────── */
    alarm_active = d->swr_alarm;
    if (!alarm_active) {
        lv_obj_set_style_bg_color(scr, lv_color_hex(C_BG), LV_PART_MAIN);
        flash_state = false;
    }
}

lv_obj_t *ui_main_get_screen(void) { return scr; }
