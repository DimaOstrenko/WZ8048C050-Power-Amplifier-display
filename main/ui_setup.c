#include "ui_setup.h"
#include "ui_main.h"
#include <stdio.h>

/* ── Colour palette (same as ui_main) ────────────────────── */
#define C_BG       0x0d1117
#define C_PANEL    0x161b22
#define C_BORDER   0x30363d
#define C_HDR      0x21262d
#define C_TEXT     0xe6edf3
#define C_TEXT2    0x8b949e
#define C_GREEN    0x3fb950
#define C_YELLOW   0xd29922
#define C_RED      0xf85149
#define C_BLUE     0x58a6ff
#define C_SEL      0x0f3460   /* selected button bg */
#define C_UNSEL    0x21262d   /* unselected button bg */

/* ── Widget handles ───────────────────────────────────────── */
static lv_obj_t *scr_setup;
static lv_obj_t *btn_manual_mode, *btn_auto_mode;
static lv_obj_t *cont_bands;
static lv_obj_t *band_btns[PA_BAND_COUNT];
static lv_obj_t *slider_swr;
static lv_obj_t *lbl_swr_val;

/* ── Helpers ──────────────────────────────────────────────── */
static void set_mode_btns(bool auto_mode)
{
    lv_obj_set_style_bg_color(btn_auto_mode,
        lv_color_hex(auto_mode ? C_SEL : C_UNSEL), LV_PART_MAIN);
    lv_obj_set_style_bg_color(btn_manual_mode,
        lv_color_hex(auto_mode ? C_UNSEL : C_SEL), LV_PART_MAIN);

    if (auto_mode)
        lv_obj_add_flag(cont_bands, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_clear_flag(cont_bands, LV_OBJ_FLAG_HIDDEN);
}

static void highlight_band(int idx)
{
    for (int i = 0; i < PA_BAND_COUNT; i++) {
        lv_obj_set_style_bg_color(band_btns[i],
            lv_color_hex(i == idx ? C_SEL : C_UNSEL), LV_PART_MAIN);
    }
}

/* ── Callbacks ────────────────────────────────────────────── */
static void auto_mode_cb(lv_event_t *e)
{
    pa_config_set_auto_band(true);
    set_mode_btns(true);
}

static void manual_mode_cb(lv_event_t *e)
{
    pa_config_set_auto_band(false);
    set_mode_btns(false);
}

static void band_btn_cb(lv_event_t *e)
{
    lv_obj_t *btn = lv_event_get_target(e);
    int idx = (int)(intptr_t)lv_obj_get_user_data(btn);
    pa_config_set_band(idx);
    highlight_band(idx);
}

static void swr_slider_cb(lv_event_t *e)
{
    int raw = lv_slider_get_value(slider_swr);   /* 15-50 → 1.5-5.0 */
    float sp = raw / 10.0f;
    pa_config_set_swr_setpoint(sp);
    char buf[16];
    snprintf(buf, sizeof(buf), "%.1f", sp);
    lv_label_set_text(lbl_swr_val, buf);
}

static void back_btn_cb(lv_event_t *e)
{
    lv_scr_load_anim(ui_main_get_screen(),
                     LV_SCR_LOAD_ANIM_MOVE_RIGHT, 250, 0, false);
}

/* ── Make a labelled button ───────────────────────────────── */
static lv_obj_t *make_btn(lv_obj_t *parent, const char *txt,
                           int x, int y, int w, int h,
                           lv_event_cb_t cb, void *user)
{
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_bg_color(btn, lv_color_hex(C_UNSEL), LV_PART_MAIN);
    lv_obj_set_style_radius(btn, 6, LV_PART_MAIN);
    lv_obj_set_style_border_color(btn, lv_color_hex(C_BORDER), LV_PART_MAIN);
    lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN);
    lv_obj_t *lbl = lv_label_create(btn);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl, lv_color_hex(C_TEXT), LV_PART_MAIN);
    lv_obj_center(lbl);
    if (cb)  lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, NULL);
    if (user) lv_obj_set_user_data(btn, user);
    return btn;
}

/* ═══════════════════════════════════════════════════════════
 *  Build setup screen
 * ═══════════════════════════════════════════════════════════ */
void ui_setup_create(void)
{
    scr_setup = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr_setup, lv_color_hex(C_BG), LV_PART_MAIN);
    lv_obj_clear_flag(scr_setup, LV_OBJ_FLAG_SCROLLABLE);

    /* ── Header ─────────────────────────────────────────── */
    lv_obj_t *hdr = lv_obj_create(scr_setup);
    lv_obj_set_pos(hdr, 0, 0);
    lv_obj_set_size(hdr, 800, 52);
    lv_obj_set_style_bg_color(hdr, lv_color_hex(C_HDR), LV_PART_MAIN);
    lv_obj_set_style_border_width(hdr, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(hdr, 0, LV_PART_MAIN);
    lv_obj_clear_flag(hdr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *hdr_lbl = lv_label_create(hdr);
    lv_label_set_text(hdr_lbl, LV_SYMBOL_SETTINGS "  SETUP");
    lv_obj_set_style_text_font(hdr_lbl, &lv_font_montserrat_20, LV_PART_MAIN);
    lv_obj_set_style_text_color(hdr_lbl, lv_color_hex(C_BLUE), LV_PART_MAIN);
    lv_obj_set_pos(hdr_lbl, 14, 14);

    /* ── Content panel ───────────────────────────────────── */
    lv_obj_t *body = lv_obj_create(scr_setup);
    lv_obj_set_pos(body, 10, 60);
    lv_obj_set_size(body, 780, 410);
    lv_obj_set_style_bg_color(body, lv_color_hex(C_PANEL), LV_PART_MAIN);
    lv_obj_set_style_border_color(body, lv_color_hex(C_BORDER), LV_PART_MAIN);
    lv_obj_set_style_border_width(body, 1, LV_PART_MAIN);
    lv_obj_set_style_radius(body, 8, LV_PART_MAIN);
    lv_obj_set_style_pad_all(body, 16, LV_PART_MAIN);
    lv_obj_clear_flag(body, LV_OBJ_FLAG_SCROLLABLE);

    /* ── Band mode section ───────────────────────────────── */
    lv_obj_t *sec1 = lv_label_create(body);
    lv_label_set_text(sec1, "BAND MODE");
    lv_obj_set_style_text_font(sec1, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(sec1, lv_color_hex(C_TEXT2), LV_PART_MAIN);
    lv_obj_set_pos(sec1, 0, 0);

    btn_manual_mode = make_btn(body, "MANUAL", 0,  22, 130, 42, manual_mode_cb, NULL);
    btn_auto_mode   = make_btn(body, "AUTO",  140, 22, 130, 42, auto_mode_cb,   NULL);

    /* ── Band selection section ──────────────────────────── */
    cont_bands = lv_obj_create(body);
    lv_obj_set_pos(cont_bands, 0, 80);
    lv_obj_set_size(cont_bands, 748, 130);
    lv_obj_set_style_bg_opa(cont_bands, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(cont_bands, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(cont_bands, 0, LV_PART_MAIN);
    lv_obj_clear_flag(cont_bands, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *sec2 = lv_label_create(cont_bands);
    lv_label_set_text(sec2, "SELECT BAND");
    lv_obj_set_style_text_font(sec2, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(sec2, lv_color_hex(C_TEXT2), LV_PART_MAIN);
    lv_obj_set_pos(sec2, 0, 0);

    /* 9 band buttons in two rows: 5 + 4 */
    char band_lbl[16];
    for (int i = 0; i < PA_BAND_COUNT; i++) {
        snprintf(band_lbl, sizeof(band_lbl), "%s\nMHz", pa_band_names[i]);
        int col = i % 5;
        int row = i / 5;
        int bx  = col * 148;
        int by  = 24 + row * 52;
        band_btns[i] = make_btn(cont_bands, band_lbl, bx, by, 138, 44,
                                band_btn_cb, (void *)(intptr_t)i);
    }

    /* ── SWR setpoint section ────────────────────────────── */
    lv_obj_t *sec3 = lv_label_create(body);
    lv_label_set_text(sec3, "SWR ALARM SETPOINT");
    lv_obj_set_style_text_font(sec3, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(sec3, lv_color_hex(C_TEXT2), LV_PART_MAIN);
    lv_obj_set_pos(sec3, 0, 224);

    slider_swr = lv_slider_create(body);
    lv_obj_set_pos(slider_swr, 0, 248);
    lv_obj_set_size(slider_swr, 600, 20);
    lv_slider_set_range(slider_swr, 11, 50);   /* 1.1 – 5.0 */
    lv_slider_set_value(slider_swr, 25, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(slider_swr, lv_color_hex(C_BLUE),
                              LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(slider_swr, lv_color_hex(C_BORDER),
                              LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider_swr, lv_color_hex(C_TEXT),
                              LV_PART_KNOB);
    lv_obj_add_event_cb(slider_swr, swr_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);

    /* Min/max labels */
    lv_obj_t *sp_min = lv_label_create(body);
    lv_label_set_text(sp_min, "1.1");
    lv_obj_set_style_text_font(sp_min, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(sp_min, lv_color_hex(C_TEXT2), LV_PART_MAIN);
    lv_obj_set_pos(sp_min, 0, 274);

    lv_obj_t *sp_max = lv_label_create(body);
    lv_label_set_text(sp_max, "5.0");
    lv_obj_set_style_text_font(sp_max, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(sp_max, lv_color_hex(C_TEXT2), LV_PART_MAIN);
    lv_obj_set_pos(sp_max, 580, 274);

    lv_obj_t *sp_lbl = lv_label_create(body);
    lv_label_set_text(sp_lbl, "Setpoint:");
    lv_obj_set_style_text_font(sp_lbl, &lv_font_montserrat_14, LV_PART_MAIN);
    lv_obj_set_style_text_color(sp_lbl, lv_color_hex(C_TEXT2), LV_PART_MAIN);
    lv_obj_set_pos(sp_lbl, 0, 298);

    lbl_swr_val = lv_label_create(body);
    lv_label_set_text(lbl_swr_val, "2.5");
    lv_obj_set_style_text_font(lbl_swr_val, &lv_font_montserrat_20, LV_PART_MAIN);
    lv_obj_set_style_text_color(lbl_swr_val, lv_color_hex(C_YELLOW), LV_PART_MAIN);
    lv_obj_set_pos(lbl_swr_val, 90, 294);

    /* ── BACK button ─────────────────────────────────────── */
    lv_obj_t *back = make_btn(body, LV_SYMBOL_LEFT " BACK",
                              590, 348, 140, 44, back_btn_cb, NULL);
    lv_obj_set_style_bg_color(back, lv_color_hex(C_SEL), LV_PART_MAIN);
}

/* ═══════════════════════════════════════════════════════════
 *  Sync controls to current config when entering setup
 * ═══════════════════════════════════════════════════════════ */
void ui_setup_sync(const pa_config_t *cfg)
{
    set_mode_btns(cfg->auto_band);
    highlight_band(cfg->band_idx);
    lv_slider_set_value(slider_swr, (int)(cfg->swr_setpoint * 10), LV_ANIM_OFF);
    char buf[8];
    snprintf(buf, sizeof(buf), "%.1f", cfg->swr_setpoint);
    lv_label_set_text(lbl_swr_val, buf);
}

lv_obj_t *ui_setup_get_screen(void) { return scr_setup; }
