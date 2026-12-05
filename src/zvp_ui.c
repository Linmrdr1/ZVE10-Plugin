#include "zvp_runtime.h"
#include "zvp_i18n.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>

/* 在 src/zvp_font_zh24.c / zh20.c / zh18.c 中导出的全字符集抗锯齿中文字体及 LUT 图标字体 */
extern const lv_font_t zvp_font_zh24;
extern const lv_font_t zvp_font_zh20;
extern const lv_font_t zvp_font_zh18;
extern const lv_font_t zvp_font_lut_icons;
extern const lv_font_t zvp_font_lut_top_icons;

/* 单色极简高透明浮窗视觉常量 */
#define ZVP_COLOR_BG_BLACK     lv_color_hex(0x000000)
#define ZVP_COLOR_WHITE        lv_color_hex(0xFFFFFF)
#define ZVP_COLOR_TEXT_SUB     lv_color_hex(0xDCDCDC)
#define ZVP_OPA_PANEL_BG       122 /* rgba(0,0,0,0.48) */
#define ZVP_OPA_CARD_BG        86  /* rgba(0,0,0,0.34) */
#define ZVP_OPA_BTN_ACTIVE     88
#define ZVP_OPA_BTN_IDLE       36
#define ZVP_OPA_BORDER_NORM    110
#define ZVP_OPA_BORDER_FOCUS   255

static void style_glass_panel(lv_obj_t *obj, int32_t radius)
{
    lv_obj_set_style_bg_color(obj, ZVP_COLOR_BG_BLACK, 0);
    lv_obj_set_style_bg_opa(obj, ZVP_OPA_PANEL_BG, 0);
    lv_obj_set_style_border_color(obj, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_opa(obj, ZVP_OPA_BORDER_NORM, 0);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_set_style_shadow_width(obj, 0, 0);
}

static void style_mono_btn(lv_obj_t *btn)
{
    lv_obj_set_style_bg_color(btn, ZVP_COLOR_WHITE, LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(btn, ZVP_OPA_BTN_IDLE, LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(btn, ZVP_COLOR_WHITE, LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(btn, 1, LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(btn, ZVP_OPA_BORDER_NORM, LV_STATE_DEFAULT);
    lv_obj_set_style_radius(btn, 8, LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(btn, 0, LV_STATE_DEFAULT);

    /* 按下瞬时反馈（防止 theme_simple 残留灰色覆盖） */
    lv_obj_set_style_bg_color(btn, ZVP_COLOR_WHITE, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, ZVP_OPA_BTN_ACTIVE, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(btn, ZVP_COLOR_WHITE, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(btn, 2, LV_STATE_PRESSED);

    /* 焦点高对比纯白 3px 粗框（不改动背景透明度，消除先灰后白误解） */
    lv_obj_set_style_border_color(btn, ZVP_COLOR_WHITE, LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(btn, 3, LV_STATE_FOCUSED);
    lv_obj_set_style_border_opa(btn, ZVP_OPA_BORDER_FOCUS, LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(btn, ZVP_COLOR_WHITE, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_border_width(btn, 3, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_border_opa(btn, ZVP_OPA_BORDER_FOCUS, LV_STATE_FOCUS_KEY);

    /* 激活/选中反色高对比 */
    lv_obj_set_style_bg_color(btn, ZVP_COLOR_WHITE, LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_set_style_text_color(btn, ZVP_COLOR_BG_BLACK, LV_STATE_CHECKED);
}

static void style_action_card(lv_obj_t *card)
{
    lv_obj_set_style_bg_color(card, ZVP_COLOR_BG_BLACK, LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(card, ZVP_OPA_CARD_BG, LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(card, ZVP_COLOR_WHITE, LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(card, 1, LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(card, 90, LV_STATE_DEFAULT);
    lv_obj_set_style_radius(card, 8, LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(card, 0, LV_STATE_DEFAULT);
    lv_obj_set_style_pad_hor(card, 14, LV_STATE_DEFAULT);
    lv_obj_set_style_pad_ver(card, 10, LV_STATE_DEFAULT);

    lv_obj_set_style_bg_color(card, ZVP_COLOR_BG_BLACK, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(card, 128, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(card, ZVP_COLOR_WHITE, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(card, 2, LV_STATE_PRESSED);

    /* 焦点仅保留纯白 3px 边框 */
    lv_obj_set_style_border_color(card, ZVP_COLOR_WHITE, LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(card, 3, LV_STATE_FOCUSED);
    lv_obj_set_style_border_opa(card, ZVP_OPA_BORDER_FOCUS, LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(card, ZVP_COLOR_WHITE, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_border_width(card, 3, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_border_opa(card, ZVP_OPA_BORDER_FOCUS, LV_STATE_FOCUS_KEY);
}

static void style_fine_tile(lv_obj_t *obj)
{
    /* 独立浮块内部采用一/二级面板(48%黑)+按钮(14%白)复合等价背景 rgba(65,65,65,0.55)，无整体大外框 */
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x414141), LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(obj, 141, LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(obj, ZVP_COLOR_WHITE, LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(obj, 1, LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(obj, ZVP_OPA_BORDER_NORM, LV_STATE_DEFAULT);
    lv_obj_set_style_radius(obj, 6, LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(obj, 0, LV_STATE_DEFAULT);

    lv_obj_set_style_bg_color(obj, ZVP_COLOR_WHITE, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(obj, ZVP_OPA_BTN_ACTIVE, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(obj, ZVP_COLOR_WHITE, LV_STATE_PRESSED);
    lv_obj_set_style_border_width(obj, 2, LV_STATE_PRESSED);

    lv_obj_set_style_border_color(obj, ZVP_COLOR_WHITE, LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(obj, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_border_opa(obj, ZVP_OPA_BORDER_FOCUS, LV_STATE_FOCUSED);
    lv_obj_set_style_border_color(obj, ZVP_COLOR_WHITE, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_border_width(obj, 2, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_border_opa(obj, ZVP_OPA_BORDER_FOCUS, LV_STATE_FOCUS_KEY);
}

static lv_obj_t *create_card(lv_obj_t *parent, int32_t w, int32_t h)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, w, h);
    style_action_card(card);
    lv_obj_set_scrollbar_mode(card, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_CLICKABLE);
    return card;
}

static lv_obj_t *create_click_card(lv_obj_t *parent, int32_t w, int32_t h)
{
    lv_obj_t *card = lv_button_create(parent);
    lv_obj_set_size(card, w, h);
    style_action_card(card);
    lv_obj_set_scrollbar_mode(card, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    return card;
}

static lv_obj_t *make_label(lv_obj_t *parent, const char *txt, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *lbl = lv_label_create(parent);
    lv_label_set_text(lbl, txt);
    lv_obj_set_style_text_font(lbl, font, 0);
    lv_obj_set_style_text_color(lbl, color, 0);
    lv_obj_clear_flag(lbl, LV_OBJ_FLAG_CLICKABLE);
    return lbl;
}

static lv_obj_t *make_state_badge(lv_obj_t *parent, int32_t w, int32_t h, const char *init_txt, lv_obj_t **out_lbl)
{
    lv_obj_t *badge = lv_obj_create(parent);
    lv_obj_set_size(badge, w, h);
    style_mono_btn(badge);
    lv_obj_set_scrollbar_mode(badge, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(badge, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(badge, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *lbl = make_label(badge, init_txt, &zvp_font_zh24, ZVP_COLOR_WHITE);
    lv_obj_center(lbl);
    if (out_lbl) {
        *out_lbl = lbl;
    }
    return badge;
}

static void set_label_if_changed(lv_obj_t *lbl, const char *txt)
{
    if (!lbl || !txt) {
        return;
    }
    const char *cur = lv_label_get_text(lbl);
    if (cur && strcmp(cur, txt) == 0) {
        return;
    }
    lv_label_set_text(lbl, txt);
}

static void set_badge_checked(lv_obj_t *badge, lv_obj_t *lbl, bool checked, const char *txt)
{
    if (!badge || !lbl) {
        return;
    }
    bool was_checked = lv_obj_has_state(badge, LV_STATE_CHECKED);
    if (checked != was_checked) {
        if (checked) {
            lv_obj_add_state(badge, LV_STATE_CHECKED);
            lv_obj_set_style_text_color(lbl, ZVP_COLOR_BG_BLACK, 0);
        } else {
            lv_obj_clear_state(badge, LV_STATE_CHECKED);
            lv_obj_set_style_text_color(lbl, ZVP_COLOR_WHITE, 0);
        }
    }
    if (txt) {
        set_label_if_changed(lbl, txt);
    }
}

static void set_focus_obj(zvp_ui_t *ui, lv_obj_t *target)
{
    if (!ui || !ui->built) {
        return;
    }
    if (ui->focused_obj && ui->focused_obj != target) {
        lv_obj_clear_state(ui->focused_obj, LV_STATE_FOCUSED);
    }
    ui->focused_obj = target;
    if (target) {
        lv_obj_add_state(target, LV_STATE_FOCUSED);
        if (ui->nav_list && lv_obj_get_parent(target) == ui->nav_list) {
            lv_obj_scroll_to_view(target, LV_ANIM_OFF);
        }
        if (ui->lut_list && lv_obj_get_parent(target) == ui->lut_list) {
            lv_obj_scroll_to_view(target, LV_ANIM_OFF);
        }
        if (ui->zoom_drop_list && lv_obj_get_parent(target) == ui->zoom_drop_list) {
            lv_obj_scroll_to_view(target, LV_ANIM_OFF);
        }
        if (ui->pages[ZVP_PAGE_SETTINGS]) {
            if (lv_obj_get_parent(target) == ui->pages[ZVP_PAGE_SETTINGS]) {
                lv_obj_scroll_to_view(target, LV_ANIM_OFF);
            } else if (target == ui->btn_recovery && lv_obj_get_parent(target)) {
                lv_obj_scroll_to_view(lv_obj_get_parent(target), LV_ANIM_OFF);
            }
        }
        if (ui->input_group && lv_obj_get_group(target) == ui->input_group) {
            lv_group_focus_obj(target);
        }
    }
}

/* ============================================================================
 * UI 事件响应回调（触控与按键共用）
 * ========================================================================== */

static void trigger_wifi5g_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    bool next = !rt->wifi.enabled;
    int rc = zvp_wifi5g_set_enabled(&rt->wifi, next);
    zvp_runtime_save_prefs();
    zvp_logf("ui wifi5g toggle -> next=%d rc=%d state=%d src=%s (tp=(%d,%d) key=0x%x)",
             next ? 1 : 0, rc, (int)rt->wifi.state, src ? src : "?",
             (int)rt->diag_last_tp_x, (int)rt->diag_last_tp_y, (unsigned)rt->diag_last_key_w0);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_c1_mode_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    zvp_c1_mode_t next = (rt->input.c1_mode == ZVP_C1_MODE_LONG_PRESS)
        ? ZVP_C1_MODE_SHORT_EXCLUSIVE
        : ZVP_C1_MODE_LONG_PRESS;
    zvp_input_set_c1_mode(&rt->input, next);
    zvp_runtime_save_prefs();
    zvp_logf("ui c1 mode -> %d src=%s (tp=(%d,%d) key=0x%x)",
             (int)next, src ? src : "?",
             (int)rt->diag_last_tp_x, (int)rt->diag_last_tp_y, (unsigned)rt->diag_last_key_w0);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_auto_flip_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    zvp_input_set_auto_flip(&rt->input, !rt->input.auto_flip);
    zvp_runtime_save_prefs();
    zvp_logf("ui auto_flip -> %d src=%s (tp=(%d,%d) key=0x%x)",
             rt->input.auto_flip ? 1 : 0, src ? src : "?",
             (int)rt->diag_last_tp_x, (int)rt->diag_last_tp_y, (unsigned)rt->diag_last_key_w0);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_native_touch_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    bool next = !rt->native_menu_touch_enabled;
    rt->native_menu_touch_enabled = next;
    if (next) {
        zvp_menu_touch_stats_t st;
        zvp_menu_touch_get_stats(&st);
        if (!st.hooks_installed) {
            zvp_menu_touch_ops_t mops;
            if (zvp_bridge_init_menu_touch_ops(&mops) == 0) {
                (void)zvp_menu_touch_init(&mops);
            }
        }
    }
    zvp_menu_touch_set_enabled(next);
    zvp_runtime_save_prefs();
    zvp_logf("ui native_menu_touch -> %d src=%s", next ? 1 : 0, src ? src : "?");
    zvp_ui_refresh(&rt->ui);
}

static void trigger_recovery(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    zvp_recovery_phase_t ph = zvp_recovery_trigger(&rt->rec, &rt->wifi, zvp_monotonic_ms());
    zvp_logf("ui recovery -> phase=%d src=%s (tp=(%d,%d) key=0x%x)",
             (int)ph, src ? src : "?",
             (int)rt->diag_last_tp_x, (int)rt->diag_last_tp_y, (unsigned)rt->diag_last_key_w0);
    zvp_ui_sync_overlay(&rt->ui);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_shutter_sound_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    rt->shutter_sound_enabled = !rt->shutter_sound_enabled;
    if (rt->shutter_sound_enabled) {
        (void)zvp_sound_prepare_current(&rt->sound);
    }
    zvp_runtime_save_prefs();
    zvp_logf("ui shutter sound -> %d src=%s",
             rt->shutter_sound_enabled ? 1 : 0, src ? src : "?");
    zvp_ui_refresh(&rt->ui);
    zvp_ui_sync_overlay(&rt->ui);
}

static void trigger_mini_widget_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    rt->mini_widget_enabled = !rt->mini_widget_enabled;
    zvp_runtime_save_prefs();
    zvp_logf("ui mini widget -> %d src=%s",
             rt->mini_widget_enabled ? 1 : 0, src ? src : "?");
    zvp_ui_refresh(&rt->ui);
    zvp_ui_sync_overlay(&rt->ui);
}

static void trigger_sound_step(zvp_runtime_t *rt, int delta, const char *src)
{
    if (!rt) return;
    if (delta < 0) {
        zvp_sound_prev(&rt->sound);
    } else {
        zvp_sound_next(&rt->sound);
    }
    zvp_runtime_save_prefs();
    zvp_logf("ui sound select -> idx=%u name=%s rc=%d src=%s",
             (unsigned)rt->sound.selected_idx, rt->sound.selected_name,
             (int)rt->sound.last_error, src ? src : "?");
    zvp_ui_refresh(&rt->ui);
}

static void trigger_sound_play(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    bool ok = zvp_sound_play(&rt->sound, zvp_monotonic_ms());
    zvp_logf("ui sound play -> ok=%d slot=0x%02x bytes=%u cnt=%u err=%d src=%s",
             ok ? 1 : 0, (unsigned)rt->sound.active_slot,
             (unsigned)rt->sound.last_f0_bytes,
             (unsigned)rt->sound.play_count,
             (int)rt->sound.last_error,
             src ? src : "?");
    zvp_ui_refresh(&rt->ui);
}

static void trigger_aspect_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    zvp_aspect_set_enabled(&rt->aspect, !rt->aspect.enabled);
    zvp_aspect_recompute(&rt->aspect, zvp_input_is_ui_rotated_180(&rt->input));
    zvp_runtime_save_prefs();
    zvp_logf("ui aspect toggle -> en=%d preset=%s frame=(%d,%d,%d,%d) src=%s",
             rt->aspect.enabled ? 1 : 0,
             zvp_aspect_get_current_preset(&rt->aspect)->label,
             (int)rt->aspect.layout.frame_rect.x, (int)rt->aspect.layout.frame_rect.y,
             (int)rt->aspect.layout.frame_rect.w, (int)rt->aspect.layout.frame_rect.h,
             src ? src : "?");
    zvp_ui_refresh(&rt->ui);
    zvp_ui_sync_overlay(&rt->ui);
}

static void trigger_aspect_preset(zvp_runtime_t *rt, uint8_t idx, const char *src)
{
    if (!rt) return;
    if (!rt->aspect.enabled) {
        zvp_aspect_set_enabled(&rt->aspect, true);
    }
    zvp_aspect_select_preset(&rt->aspect, idx);
    zvp_aspect_recompute(&rt->aspect, zvp_input_is_ui_rotated_180(&rt->input));
    zvp_runtime_save_prefs();
    zvp_logf("ui aspect preset -> %s frame=(%d,%d,%d,%d) par=%u:%u src=%s",
             zvp_aspect_get_current_preset(&rt->aspect)->label,
             (int)rt->aspect.layout.frame_rect.x, (int)rt->aspect.layout.frame_rect.y,
             (int)rt->aspect.layout.frame_rect.w, (int)rt->aspect.layout.frame_rect.h,
             (unsigned)rt->aspect.layout.par_num, (unsigned)rt->aspect.layout.par_den,
             src ? src : "?");
    zvp_ui_refresh(&rt->ui);
    zvp_ui_sync_overlay(&rt->ui);
}

static void trigger_aspect_style_cycle(zvp_runtime_t *rt, int step, const char *src)
{
    if (!rt) return;
    zvp_aspect_cycle_style(&rt->aspect, step);
    zvp_runtime_save_prefs();
    zvp_logf("ui aspect style -> %s src=%s",
             zvp_aspect_style_name(rt->aspect.style), src ? src : "?");
    zvp_ui_refresh(&rt->ui);
    zvp_ui_sync_overlay(&rt->ui);
}

static void trigger_aspect_guide_cycle(zvp_runtime_t *rt, int step, const char *src)
{
    if (!rt) return;
    zvp_aspect_cycle_guide(&rt->aspect, step);
    zvp_runtime_save_prefs();
    zvp_logf("ui aspect guide -> %s src=%s",
             zvp_aspect_guide_name(rt->aspect.guide), src ? src : "?");
    zvp_ui_refresh(&rt->ui);
    zvp_ui_sync_overlay(&rt->ui);
}

static void trigger_aspect_par_cycle(zvp_runtime_t *rt, int step, const char *src)
{
    if (!rt) return;
    zvp_aspect_cycle_par_mode(&rt->aspect, step);
    zvp_aspect_recompute(&rt->aspect, zvp_input_is_ui_rotated_180(&rt->input));
    zvp_runtime_save_prefs();
    zvp_logf("ui aspect base -> %s view=(%d,%d,%d,%d) frame=(%d,%d,%d,%d) src=%s",
             zvp_aspect_par_mode_name(rt->aspect.par_mode),
             (int)rt->aspect.layout.view_rect.x, (int)rt->aspect.layout.view_rect.y,
             (int)rt->aspect.layout.view_rect.w, (int)rt->aspect.layout.view_rect.h,
             (int)rt->aspect.layout.frame_rect.x, (int)rt->aspect.layout.frame_rect.y,
             (int)rt->aspect.layout.frame_rect.w, (int)rt->aspect.layout.frame_rect.h,
             src ? src : "?");
    zvp_ui_refresh(&rt->ui);
    zvp_ui_sync_overlay(&rt->ui);
}

static void on_aspect_focus_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
}

static void on_aspect_badge_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_aspect_enable);
    trigger_aspect_toggle(rt, "touch_badge");
}

static void on_aspect_preset_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
    uintptr_t idx = (uintptr_t)lv_event_get_user_data(e);
    trigger_aspect_preset(rt, (uint8_t)idx, "touch");
}

static void on_aspect_style_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_aspect_style);
    trigger_aspect_style_cycle(rt, 1, "touch");
}

static void on_aspect_guide_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_aspect_guide);
    trigger_aspect_guide_cycle(rt, 1, "touch");
}

static void on_aspect_par_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_aspect_par);
    trigger_aspect_par_cycle(rt, 1, "touch");
}

/* ---------- 屏幕校色页事件回调 ---------- */
static void trigger_cal_toggle_enable(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    bool next = !rt->color_cal.enabled;
    int rc = zvp_color_cal_set_enabled(&rt->color_cal, next, true, zvp_monotonic_ms());
    zvp_logf("[cal] toggle(%s) -> en=%d rc=%d msg=%s",
             src ? src : "?", next ? 1 : 0, rc, rt->color_cal.last_msg);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_cal_toggle_compare(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    int rc = zvp_color_cal_toggle_compare(&rt->color_cal, zvp_monotonic_ms());
    zvp_logf("[cal] compare(%s) -> en=%d cmp=%d rc=%d",
             src ? src : "?",
             rt->color_cal.enabled ? 1 : 0,
             rt->color_cal.compare_original ? 1 : 0,
             rc);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_cal_cycle_preset(zvp_runtime_t *rt, int step, const char *src)
{
    if (!rt) return;
    int cnt = (int)ZVP_CAL_PRESET_COUNT;
    int cur = (int)rt->color_cal.preset_idx;
    int next = ((cur + step) % cnt + cnt) % cnt;
    int rc = zvp_color_cal_select_preset(&rt->color_cal, (uint8_t)next, true, zvp_monotonic_ms());
    zvp_logf("[cal] preset(%s) -> idx=%d (%s) rc=%d",
             src ? src : "?", next, zvp_cal_get_preset((uint8_t)next)->name, rc);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_cal_step_param(zvp_runtime_t *rt, int delta, const char *src)
{
    if (!rt) return;
    if ((uint32_t)rt->ui.cal_sel_param >= ZVP_CAL_PARAM_COUNT) {
        rt->ui.cal_sel_param = ZVP_CAL_PARAM_TEMP;
    }
    int rc = zvp_color_cal_step_param(&rt->color_cal, rt->ui.cal_sel_param, delta, zvp_monotonic_ms());
    zvp_logf("[cal] step(%s) p=%u delta=%d val=%d rc=%d",
             src ? src : "?",
             (unsigned)rt->ui.cal_sel_param, delta,
             (int)rt->color_cal.params.vals[rt->ui.cal_sel_param], rc);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_cal_cycle_bright(zvp_runtime_t *rt, int step, const char *src)
{
    if (!rt) return;
    int rc = zvp_color_cal_step_bright(&rt->color_cal, step, true, zvp_monotonic_ms());
    zvp_logf("[cal] bright(%s) step=%d -> lvl=%u (%s) rc=%d",
             src ? src : "?", step,
             (unsigned)rt->color_cal.active_bright,
             zvp_cal_bright_label(rt->color_cal.active_bright, true),
             rc);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_cal_reset(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    int rc = zvp_color_cal_reset_params(&rt->color_cal, true, zvp_monotonic_ms());
    zvp_logf("[cal] reset(%s) rc=%d", src ? src : "?", rc);
    zvp_ui_refresh(&rt->ui);
}

static void on_cal_enable_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_cal_enable);
    trigger_cal_toggle_enable(rt, "touch");
}

static void on_cal_bright_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_cal_bright);
    trigger_cal_cycle_bright(rt, 1, "touch");
}

static void on_cal_compare_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_cal_compare);
    trigger_cal_toggle_compare(rt, "touch");
}

static void on_cal_preset_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_cal_preset);
    trigger_cal_cycle_preset(rt, 1, "touch");
}

static void on_cal_reset_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_cal_reset);
    trigger_cal_reset(rt, "touch");
}

static void on_cal_minus_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    trigger_cal_step_param(rt, -1, "touch_minus");
}

static void on_cal_plus_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    trigger_cal_step_param(rt, 1, "touch_plus");
}

static void on_cal_param_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    uint32_t idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (idx >= ZVP_CAL_PARAM_COUNT) return;
    rt->ui.cal_sel_param = (zvp_cal_param_t)idx;
    if (rt->ui.cal_param_btns[idx]) {
        set_focus_obj(&rt->ui, rt->ui.cal_param_btns[idx]);
    }
    zvp_ui_refresh(&rt->ui);
}

static void on_cal_fine_reset_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    if (rt->ui.btn_cal_fine_reset) {
        set_focus_obj(&rt->ui, rt->ui.btn_cal_fine_reset);
    }
    trigger_cal_reset(rt, "touch_fine_reset");
}

static uint8_t lut_slot_category(const zvp_lut_ctx_t *lut, uint32_t slot)
{
    if (!lut || slot == 0u || slot >= lut->num_slots) {
        return ZVP_LUT_CAT_SONY;
    }
    const char *id = lut->look_ids[slot];
    if (strncmp(id, "fuji-", 5) == 0) {
        return ZVP_LUT_CAT_FUJI;
    }
    if (strncmp(id, "hassel", 6) == 0 || strncmp(id, "hn-", 3) == 0) {
        return ZVP_LUT_CAT_HASSEL;
    }
    if (strncmp(id, "ricoh-", 6) == 0) {
        return ZVP_LUT_CAT_RICOH;
    }
    if (strncmp(id, "g9m2-", 5) == 0 || strncmp(id, "lumix-", 6) == 0 || strncmp(id, "pana-", 5) == 0) {
        return ZVP_LUT_CAT_LUMIX;
    }
    if (strncmp(id, "arri-", 5) == 0 || strncmp(id, "slog3-", 6) == 0) {
        return ZVP_LUT_CAT_ARRI;
    }
    if (strncmp(id, "zv1m2-", 6) == 0 || strncmp(id, "sony-", 5) == 0) {
        return ZVP_LUT_CAT_SONY;
    }
    return ZVP_LUT_CAT_OTHER;
}

static void lut_rebuild_visible_rows(zvp_ui_t *ui, const zvp_lut_ctx_t *lut)
{
    if (!ui || !lut) return;
    uint32_t nslots = (lut->num_slots > 0u && lut->num_slots <= ZVP_LUT_NUM_SLOTS)
                          ? lut->num_slots
                          : 1u;
    if (ui->lut_cat >= ZVP_LUT_CAT_COUNT) {
        ui->lut_cat = ZVP_LUT_CAT_SONY;
    }
    uint8_t cnt = 0u;
    if (ui->lut_cat == ZVP_LUT_CAT_FAV) {
        for (uint32_t s = 1u; s < nslots && cnt < ZVP_LUT_NUM_SLOTS; s++) {
            if (zvp_lut_is_favorite(lut, s)) {
                ui->lut_row_slots[cnt++] = (uint8_t)s;
            }
        }
        if (cnt == 0u) {
            ui->lut_row_slots[cnt++] = 0xFFu; /* 空收藏提示占位行 */
        }
        ui->lut_visible_count = cnt;
        return;
    }
    for (uint32_t s = 1u; s < nslots && cnt < ZVP_LUT_NUM_SLOTS; s++) {
        if (lut_slot_category(lut, s) == ui->lut_cat) {
            ui->lut_row_slots[cnt++] = (uint8_t)s;
        }
    }
    /* 若当前品牌分类暂无条目（如后续自定义包），兜底展示全部可用 LUT 槽位 */
    if (cnt == 0u) {
        for (uint32_t s = 1u; s < nslots && cnt < ZVP_LUT_NUM_SLOTS; s++) {
            ui->lut_row_slots[cnt++] = (uint8_t)s;
        }
    }
    ui->lut_visible_count = cnt;
}

static int lut_find_row_for_slot(const zvp_ui_t *ui, uint32_t slot)
{
    if (!ui || slot == 0u) return -1;
    for (uint32_t r = 0u; r < ui->lut_visible_count; r++) {
        if (ui->lut_row_slots[r] == slot) {
            return (int)r;
        }
    }
    return -1;
}

static void lut_focus_slot_or_cat(zvp_ui_t *ui, const zvp_lut_ctx_t *lut)
{
    if (!ui || !lut) return;
    if (lut->active_sel > 0u && lut->active_sel < lut->num_slots) {
        if (!(ui->lut_cat == ZVP_LUT_CAT_FAV && zvp_lut_is_favorite(lut, lut->active_sel))) {
            ui->lut_cat = lut_slot_category(lut, lut->active_sel);
        }
        lut_rebuild_visible_rows(ui, lut);
        int row = lut_find_row_for_slot(ui, lut->active_sel);
        if (row >= 0 && ui->lut_row_btns[row]) {
            set_focus_obj(ui, ui->lut_row_btns[row]);
            return;
        }
    } else if (ui->lut_cat == ZVP_LUT_CAT_FAV && zvp_lut_favorite_count(lut) == 0u) {
        ui->lut_cat = ZVP_LUT_CAT_SONY;
    }
    lut_rebuild_visible_rows(ui, lut);
    if (ui->lut_cat_btns[ui->lut_cat]) {
        set_focus_obj(ui, ui->lut_cat_btns[ui->lut_cat]);
    }
}

static void trigger_lut_preview_slot(zvp_runtime_t *rt, uint32_t sel, bool flush_now, const char *src)
{
    if (!rt || sel >= rt->lut.num_slots) return;
    int rc = 0;
    if (!zvp_palette_is_neutral(&rt->palette)) {
        /* 调色盘非中性时单次直达合成下发，避免先恢复 18 槽再立即覆盖的冗余双提交 */
        uint32_t prev_sel = rt->lut.active_sel;
        rt->lut.active_sel = sel;
        zvp_palette_mark_dirty(&rt->palette);
        rc = zvp_runtime_sync_palette(zvp_monotonic_ms(), true);
        if (rc != 0) {
            rt->lut.active_sel = prev_sel;
        } else {
            rt->lut.cfg_dirty = true;
            if (flush_now) {
                (void)zvp_lut_flush_pending_cfg(&rt->lut);
            }
        }
    } else {
        rc = zvp_lut_select_slot(&rt->lut, sel, flush_now, true);
    }
    if (rc == 0 && sel > 0u) {
        rt->lut_last_nonzero_sel = sel;
    }
    rt->lut_cfg_dirty_ms = (rc == 0 && !flush_now) ? zvp_monotonic_ms() : 0u;
    zvp_logf("[lut] ui preview slot=%u (%s) rc=%d hook=%d view=%d flush=%d src=%s",
             (unsigned)sel, rt->lut.look_names[sel], rc,
             rt->lut.hook_installed ? 1 : 0, rt->lut.last_preview.rc,
             flush_now ? 1 : 0, src ? src : "?");
    zvp_ui_sync_overlay(&rt->ui);
}

static void trigger_lut_fine_step(zvp_runtime_t *rt, int delta, const char *src)
{
    if (!rt || rt->lut.active_sel == 0u || rt->lut.active_sel >= rt->lut.num_slots) return;
    int rc = zvp_lut_adjust_param_step(&rt->lut, rt->ui.lut_fine_param, delta);
    rt->lut_cfg_dirty_ms = zvp_monotonic_ms();
    rt->lut.cfg_dirty = true;
    zvp_logf("[lut] fine step slot=%u param=%d delta=%d rc=%d view=%d src=%s",
             (unsigned)rt->lut.active_sel, (int)rt->ui.lut_fine_param, delta, rc,
             rt->lut.last_preview.rc, src ? src : "?");
    zvp_ui_refresh(&rt->ui);
}

static void trigger_lut_fine_reset(zvp_runtime_t *rt, const char *src)
{
    if (!rt || rt->lut.active_sel == 0u || rt->lut.active_sel >= rt->lut.num_slots) return;
    int rc = zvp_lut_reset_current_adjust(&rt->lut, true);
    rt->lut_cfg_dirty_ms = 0u;
    zvp_logf("[lut] fine reset slot=%u rc=%d src=%s", (unsigned)rt->lut.active_sel, rc, src ? src : "?");
    zvp_ui_refresh(&rt->ui);
}

static void trigger_lut_favorite_toggle(zvp_runtime_t *rt, uint32_t slot, const char *src)
{
    if (!rt || slot == 0u || slot >= rt->lut.num_slots) return;
    bool fav = false;
    int rc = zvp_lut_toggle_favorite(&rt->lut, slot, &fav);
    zvp_logf("[lut] fav toggle(%s) slot=%u -> fav=%d rc=%d total=%u",
             src ? src : "?", (unsigned)slot, fav ? 1 : 0, rc,
             (unsigned)zvp_lut_favorite_count(&rt->lut));
    if (rt->ui.lut_cat == ZVP_LUT_CAT_FAV) {
        lut_rebuild_visible_rows(&rt->ui, &rt->lut);
        if (!fav && rt->ui.lut_row_slots[0] == 0xFFu &&
            rt->ui.focused_obj && lv_obj_get_parent(rt->ui.focused_obj) == rt->ui.lut_list) {
            set_focus_obj(&rt->ui, rt->ui.lut_cat_btns[ZVP_LUT_CAT_FAV]);
        }
    }
    zvp_ui_refresh(&rt->ui);
}

static uint32_t lut_sd_visible_rows(const zvp_ui_t *ui)
{
    if (!ui || !ui->lut_sd_mode) return 0u;
    if (!ui->lut_sd_has_card_files) {
        return (ui->lut_sd_count > 0u) ? (uint32_t)(ui->lut_sd_count + 1u) : 1u;
    }
    return ui->lut_sd_count;
}

static void trigger_lut_enter_sd_mode(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    zvp_ui_t *ui = &rt->ui;
    uint32_t cnt = 0u;
    int rc = zvp_lut_scan_sd_bundles(&rt->lut, ui->lut_sd_items, ZVP_LUT_SD_MAX_ITEMS, &cnt);
    ui->lut_sd_count = (uint8_t)((cnt <= ZVP_LUT_SD_MAX_ITEMS) ? cnt : ZVP_LUT_SD_MAX_ITEMS);
    ui->lut_sd_has_card_files = false;
    for (uint32_t i = 0u; i < ui->lut_sd_count; i++) {
        if (!ui->lut_sd_items[i].is_embedded) {
            ui->lut_sd_has_card_files = true;
            break;
        }
    }
    ui->lut_sd_mode = true;
    zvp_logf("[lut] 进入SD导入模式 src=%s rc=%d total=%u has_sd=%d",
             src ? src : "?", rc, (unsigned)ui->lut_sd_count, ui->lut_sd_has_card_files ? 1 : 0);
    zvp_ui_sync_overlay(ui);
    if (lut_sd_visible_rows(ui) > 0u && ui->lut_row_btns[0]) {
        set_focus_obj(ui, ui->lut_row_btns[0]);
    }
}

static void trigger_lut_sd_row_activate(zvp_runtime_t *rt, uint32_t row_idx, const char *src)
{
    if (!rt) return;
    zvp_ui_t *ui = &rt->ui;
    if (!ui->lut_sd_has_card_files && row_idx == 0u) {
        trigger_lut_enter_sd_mode(rt, "rescan");
        return;
    }
    uint32_t item_idx = ui->lut_sd_has_card_files ? row_idx : (row_idx - 1u);
    if (item_idx >= ui->lut_sd_count) return;
    const zvp_lut_sd_item_t *it = &ui->lut_sd_items[item_idx];
    int rc = zvp_lut_hot_import_item(&rt->lut, it);
    zvp_logf("[lut] 热导入(%s, emb=%d) src=%s -> rc=%d msg=%s",
             it->name, it->is_embedded ? 1 : 0, src ? src : "?", rc, rt->lut.last_msg);
    if (rc == 0) {
        ui->lut_sd_mode = false;
        lut_focus_slot_or_cat(ui, &rt->lut);
        zvp_ui_sync_overlay(ui);
    } else {
        zvp_ui_refresh(ui);
    }
}

static void on_lut_off_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    rt->ui.lut_sd_mode = false;
    set_focus_obj(&rt->ui, rt->ui.btn_lut_off);
    trigger_lut_preview_slot(rt, 0u, true, "touch_off");
    zvp_ui_refresh(&rt->ui);
}

static void on_lut_cat_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    uint32_t c = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (c >= ZVP_LUT_CAT_COUNT) return;
    rt->ui.lut_sd_mode = false;
    rt->ui.lut_cat = (uint8_t)c;
    lut_rebuild_visible_rows(&rt->ui, &rt->lut);
    set_focus_obj(&rt->ui, rt->ui.lut_cat_btns[c]);
    zvp_ui_sync_overlay(&rt->ui);
}

static void on_lut_row_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    lv_event_code_t code = lv_event_get_code(e);
    uint32_t row_idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);

    if (code == LV_EVENT_LONG_PRESSED) {
        if (!rt->ui.lut_sd_mode && row_idx < rt->ui.lut_visible_count) {
            uint32_t sel = rt->ui.lut_row_slots[row_idx];
            if (sel > 0u && sel < rt->lut.num_slots) {
                rt->ui.lut_row_long_skip_idx = row_idx;
                rt->ui.lut_row_long_skip_valid = true;
                trigger_lut_favorite_toggle(rt, sel, "long_press");
            }
        }
        return;
    }
    if (code != LV_EVENT_CLICKED) {
        return;
    }
    if (rt->ui.lut_row_long_skip_valid && rt->ui.lut_row_long_skip_idx == row_idx) {
        rt->ui.lut_row_long_skip_valid = false;
        return;
    }
    rt->ui.lut_row_long_skip_valid = false;

    if (rt->ui.lut_sd_mode) {
        if (row_idx < lut_sd_visible_rows(&rt->ui)) {
            set_focus_obj(&rt->ui, rt->ui.lut_row_btns[row_idx]);
            trigger_lut_sd_row_activate(rt, row_idx, "touch_sd");
        }
        return;
    }
    if (row_idx >= rt->ui.lut_visible_count) return;
    uint32_t sel = rt->ui.lut_row_slots[row_idx];
    if (sel == 0u || sel == 0xFFu || sel >= rt->lut.num_slots) return;
    set_focus_obj(&rt->ui, rt->ui.lut_row_btns[row_idx]);
    if (rt->lut.active_sel == sel && rt->lut.hook_installed && rt->lut.last_apply_rc == 0) {
        /* 已高亮当前 LUT 且内核正常时再点，直接聚焦到右下微调第一项 */
        if ((uint32_t)rt->ui.lut_fine_param >= ZVP_LUT_PARAM_COUNT) {
            rt->ui.lut_fine_param = ZVP_LUT_PARAM_STRENGTH;
        }
        set_focus_obj(&rt->ui, rt->ui.lut_param_btns[rt->ui.lut_fine_param]);
        zvp_ui_refresh(&rt->ui);
    } else {
        trigger_lut_preview_slot(rt, sel, true, "touch_row");
    }
}

static void on_lut_sd_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_lut_sd);
    trigger_lut_enter_sd_mode(rt, "touch_sd_btn");
}

static void on_lut_param_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    zvp_lut_param_t p = (zvp_lut_param_t)(uintptr_t)lv_event_get_user_data(e);
    if (p >= ZVP_LUT_PARAM_COUNT) return;

    lv_obj_t *tile = rt->ui.lut_param_btns[p];
    bool was_focused = (rt->ui.focused_obj == tile);
    rt->ui.lut_fine_param = p;
    set_focus_obj(&rt->ui, tile);

    if (was_focused && tile) {
        /* 单行极简触控：已聚焦参数再点上半区 +1，点下半区 -1 */
        lv_indev_t *indev = lv_indev_active();
        if (indev) {
            lv_point_t pt;
            lv_area_t area;
            lv_indev_get_point(indev, &pt);
            lv_obj_get_coords(tile, &area);
            int32_t mid_y = (area.y1 + area.y2) / 2;
            trigger_lut_fine_step(rt, (pt.y <= mid_y) ? 1 : -1, "touch_tile");
            return;
        }
    }
    zvp_ui_refresh(&rt->ui);
}

static void on_lut_fine_reset_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_lut_fine_reset);
    trigger_lut_fine_reset(rt, "touch_reset");
}

static void on_lut_fine_fav_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || rt->lut.active_sel == 0u) return;
    set_focus_obj(&rt->ui, rt->ui.btn_lut_fine_fav);
    trigger_lut_favorite_toggle(rt, rt->lut.active_sel, "touch_fine_fav");
}

enum {
    ZVP_LUT_VS_TRACK_H   = 210,
    ZVP_LUT_VS_TOP_PAD   = 12,
    ZVP_LUT_VS_SPAN      = 186, /* 12 .. 198 */
    ZVP_LUT_VS_THUMB_H   = 12,
};

static void update_lut_fine_visual(zvp_ui_t *ui, const zvp_runtime_t *rt)
{
    if (!ui || !rt || !ui->lut_fine_layer || !ui->lut_fine_visible ||
        rt->lut.active_sel == 0u || rt->lut.active_sel >= rt->lut.num_slots) {
        return;
    }

    uint32_t fsel = rt->lut.active_sel;
    const zvp_lut_adjust_t *adj = &rt->lut.adjust[fsel];
    int8_t sh = rt->lut.sharpness[fsel];
    uint8_t grain = rt->lut.grain[fsel];
    uint8_t soft = rt->lut.soft[fsel];
    char vbufs[ZVP_LUT_PARAM_COUNT][16];
    snprintf(vbufs[ZVP_LUT_PARAM_STRENGTH],   16, "%u",  (unsigned)adj->strength10 * 10u);
    snprintf(vbufs[ZVP_LUT_PARAM_CONTRAST],   16, "%+d", (int)adj->contrast);
    snprintf(vbufs[ZVP_LUT_PARAM_HIGHLIGHTS], 16, "%+d", (int)adj->highlights);
    snprintf(vbufs[ZVP_LUT_PARAM_SHADOWS],    16, "%+d", (int)adj->shadows);
    snprintf(vbufs[ZVP_LUT_PARAM_FADE],       16, "%u",  (unsigned)adj->fade);
    snprintf(vbufs[ZVP_LUT_PARAM_SATURATION], 16, "%+d", (int)adj->saturation);
    if (sh == ZVP_LUT_SHARPNESS_NATIVE) {
        snprintf(vbufs[ZVP_LUT_PARAM_SHARPNESS], 16, "%s", ZVP_TR("原生", "Orig", "Gốc"));
    } else {
        snprintf(vbufs[ZVP_LUT_PARAM_SHARPNESS], 16, "%+d", (int)sh);
    }
    snprintf(vbufs[ZVP_LUT_PARAM_GRAIN], 16, "%u", (unsigned)grain);
    if (soft == 1u) {
        snprintf(vbufs[ZVP_LUT_PARAM_SOFT], 16, "%s", ZVP_TR("柔边", "Soft", "Mềm"));
    } else if (soft == 2u) {
        snprintf(vbufs[ZVP_LUT_PARAM_SOFT], 16, "%s", ZVP_TR("黑柔", "Mist", "Sương"));
    } else {
        snprintf(vbufs[ZVP_LUT_PARAM_SOFT], 16, "%s", ZVP_TR("原生", "Orig", "Gốc"));
    }

    for (uint32_t p = 0u; p < ZVP_LUT_PARAM_COUNT; p++) {
        if (ui->lut_param_vals[p]) {
            set_label_if_changed(ui->lut_param_vals[p], vbufs[p]);
        }
    }

    if (ui->lut_vslider_layer) {
        static const char *const k_param_names[ZVP_LUT_PARAM_COUNT] = {
            ZVP_TR("强度", "Str", "Mức"),
            ZVP_TR("对比", "Con", "TP"),
            ZVP_TR("高光", "Hi", "Sáng"),
            ZVP_TR("阴影", "Shd", "Tối"),
            ZVP_TR("褪色", "Fade", "Phai"),
            ZVP_TR("饱和", "Sat", "BH"),
            ZVP_TR("锐度", "Shp", "Nét"),
            ZVP_TR("颗粒", "Grn", "Hạt"),
            ZVP_TR("黑柔", "Mist", "Sương"),
        };
        zvp_lut_param_t ap = ((uint32_t)ui->lut_fine_param < ZVP_LUT_PARAM_COUNT)
                                 ? ui->lut_fine_param
                                 : ZVP_LUT_PARAM_STRENGTH;
        set_label_if_changed(ui->lut_vs_lbl_name, k_param_names[ap]);
        set_label_if_changed(ui->lut_vs_lbl_val, vbufs[ap]);

        int cur = 0, lo = 0, hi = 1, zero = 0;
        bool bipolar = false;
        if (zvp_lut_get_param_bounds(&rt->lut, ap, &cur, &lo, &hi, &zero, &bipolar) == 0 && hi > lo) {
            int32_t y_bot = ZVP_LUT_VS_TOP_PAD + ZVP_LUT_VS_SPAN;
            int32_t range = hi - lo;
            int32_t val_y = y_bot - ((int32_t)(cur - lo) * ZVP_LUT_VS_SPAN + (range / 2)) / range;
            int32_t zero_y = y_bot - ((int32_t)(zero - lo) * ZVP_LUT_VS_SPAN + (range / 2)) / range;

            lv_obj_set_y(ui->lut_vs_thumb, val_y - (ZVP_LUT_VS_THUMB_H / 2));
            if (bipolar) {
                lv_obj_clear_flag(ui->lut_vs_zero_tick, LV_OBJ_FLAG_HIDDEN);
                lv_obj_set_y(ui->lut_vs_zero_tick, zero_y - 1);
                int32_t fy1 = (val_y < zero_y) ? val_y : zero_y;
                int32_t fy2 = (val_y > zero_y) ? val_y : zero_y;
                int32_t fh = fy2 - fy1;
                if (fh < 2) {
                    lv_obj_add_flag(ui->lut_vs_fill, LV_OBJ_FLAG_HIDDEN);
                } else {
                    lv_obj_clear_flag(ui->lut_vs_fill, LV_OBJ_FLAG_HIDDEN);
                    lv_obj_set_y(ui->lut_vs_fill, fy1);
                    lv_obj_set_height(ui->lut_vs_fill, fh);
                }
            } else {
                lv_obj_add_flag(ui->lut_vs_zero_tick, LV_OBJ_FLAG_HIDDEN);
                int32_t fh = y_bot - val_y;
                if (fh < 2) fh = 2;
                lv_obj_clear_flag(ui->lut_vs_fill, LV_OBJ_FLAG_HIDDEN);
                lv_obj_set_y(ui->lut_vs_fill, val_y);
                lv_obj_set_height(ui->lut_vs_fill, fh);
            }
        }
    }

    if (ui->btn_lut_fine_fav) {
        bool is_fav = zvp_lut_is_favorite(&rt->lut, fsel);
        set_badge_checked(ui->btn_lut_fine_fav, ui->lbl_lut_fine_fav_txt, is_fav,
                          is_fav ? ZVP_TR("已藏", "Fav", "Đã lưu") : ZVP_TR("收藏", "Fav", "Lưu"));
        if (ui->lbl_lut_fine_fav_ico) {
            lv_obj_set_style_text_color(ui->lbl_lut_fine_fav_ico,
                                        is_fav ? ZVP_COLOR_BG_BLACK : ZVP_COLOR_WHITE, 0);
        }
    }
}

static void on_lut_vs_step_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || rt->lut.active_sel == 0u) return;
    int delta = (int)(intptr_t)lv_event_get_user_data(e);
    if ((uint32_t)rt->ui.lut_fine_param >= ZVP_LUT_PARAM_COUNT) {
        rt->ui.lut_fine_param = ZVP_LUT_PARAM_STRENGTH;
    }
    set_focus_obj(&rt->ui, rt->ui.lut_param_btns[rt->ui.lut_fine_param]);
    trigger_lut_fine_step(rt, delta, delta > 0 ? "vslider_inc" : "vslider_dec");
}

static void on_lut_vs_track_event(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || !rt->ui.lut_vs_track_area || rt->lut.active_sel == 0u ||
        rt->lut.active_sel >= rt->lut.num_slots) {
        return;
    }

    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        zvp_ui_refresh(&rt->ui);
        return;
    }
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING) {
        return;
    }

    zvp_lut_param_t p = rt->ui.lut_fine_param;
    if ((uint32_t)p >= ZVP_LUT_PARAM_COUNT) {
        p = ZVP_LUT_PARAM_STRENGTH;
        rt->ui.lut_fine_param = p;
    }
    if (code == LV_EVENT_PRESSED) {
        set_focus_obj(&rt->ui, rt->ui.lut_param_btns[p]);
    }

    int cur = 0, lo = 0, hi = 0, zero = 0;
    bool bipolar = false;
    if (zvp_lut_get_param_bounds(&rt->lut, p, &cur, &lo, &hi, &zero, &bipolar) != 0 || hi <= lo) {
        return;
    }

    lv_indev_t *indev = lv_indev_active();
    if (!indev) return;
    lv_point_t pt;
    lv_indev_get_point(indev, &pt);

    lv_area_t area;
    lv_obj_get_coords(rt->ui.lut_vs_track_area, &area);
    int32_t rel_y = pt.y - area.y1;
    int32_t y_top = ZVP_LUT_VS_TOP_PAD;
    int32_t y_bot = ZVP_LUT_VS_TOP_PAD + ZVP_LUT_VS_SPAN;
    if (rel_y < y_top) rel_y = y_top;
    if (rel_y > y_bot) rel_y = y_bot;

    int32_t dist_from_bot = y_bot - rel_y;
    int32_t range = hi - lo;
    int target = lo + (int)((dist_from_bot * range + (ZVP_LUT_VS_SPAN / 2)) / ZVP_LUT_VS_SPAN);
    if (target < lo) target = lo;
    if (target > hi) target = hi;

    static uint32_t s_vs_logs = 0u;
    if (code == LV_EVENT_PRESSED && s_vs_logs < 24u) {
        s_vs_logs++;
        zvp_logf("ui vslider down #%u p=%d cur=%d target=%d pt=(%d,%d) box=(%d,%d..%d,%d)",
                 (unsigned)s_vs_logs, (int)p, cur, target,
                 (int)pt.x, (int)pt.y,
                 (int)area.x1, (int)area.y1, (int)area.x2, (int)area.y2);
    }

    if (target != cur) {
        int rc = zvp_lut_set_param_value(&rt->lut, p, target);
        rt->lut_cfg_dirty_ms = zvp_monotonic_ms();
        update_lut_fine_visual(&rt->ui, rt);
        if (s_vs_logs < 24u) {
            s_vs_logs++;
            zvp_logf("ui vslider #%u p=%d %d->%d pt=(%d,%d) area_y=(%d..%d) rc=%d",
                     (unsigned)s_vs_logs, (int)p, cur, target,
                     (int)pt.x, (int)pt.y, (int)area.y1, (int)area.y2, rc);
        }
    }
}

static void on_shutter_focus_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
}

static void on_shutter_badge_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_shutter_enable);
    trigger_shutter_sound_toggle(rt, "touch_badge");
}

static void on_mini_focus_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
}

static void on_mini_badge_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_mini_enable);
    trigger_mini_widget_toggle(rt, "touch_badge");
}

static void on_sound_prev_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    if (rt->input.menu_visible) {
        set_focus_obj(&rt->ui, rt->ui.btn_sound_prev);
        trigger_sound_step(rt, -1, "touch_menu");
    } else {
        trigger_sound_step(rt, -1, "touch_mini");
    }
}

static void on_sound_next_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    if (rt->input.menu_visible) {
        set_focus_obj(&rt->ui, rt->ui.btn_sound_next);
        trigger_sound_step(rt, 1, "touch_menu");
    } else {
        trigger_sound_step(rt, 1, "touch_mini");
    }
}

static void on_sound_test_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    if (rt->input.menu_visible) {
        set_focus_obj(&rt->ui, rt->ui.btn_sound_test);
        trigger_sound_play(rt, "touch_menu");
    } else {
        trigger_sound_play(rt, "touch_mini");
    }
}

static void on_nav_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    uintptr_t idx = (uintptr_t)lv_event_get_user_data(e);
    zvp_logf("click nav -> page=%u (tp=(%d,%d))",
             (unsigned)idx, (int)rt->diag_last_tp_x, (int)rt->diag_last_tp_y);
    zvp_ui_switch_page(&rt->ui, (zvp_ui_page_t)idx);
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
}

static void on_wifi_card_focus_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
    zvp_logf("focus card -> wifi5g (tp=(%d,%d))",
             (int)rt->diag_last_tp_x, (int)rt->diag_last_tp_y);
}

static void on_wifi_badge_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_wifi_card);
    trigger_wifi5g_toggle(rt, "touch");
}

static void on_c1_mode_focus_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
    zvp_logf("focus card -> c1_mode (tp=(%d,%d))",
             (int)rt->diag_last_tp_x, (int)rt->diag_last_tp_y);
}

static void on_c1_badge_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_c1_mode);
    trigger_c1_mode_toggle(rt, "touch");
}

static void on_flip_card_focus_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
    zvp_logf("focus card -> auto_flip (tp=(%d,%d))",
             (int)rt->diag_last_tp_x, (int)rt->diag_last_tp_y);
}

static void on_flip_badge_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_flip_card);
    trigger_auto_flip_toggle(rt, "touch");
}

static void on_native_touch_card_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
    trigger_native_touch_toggle(rt, "touch_card");
}

static void on_native_touch_badge_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_native_touch);
    trigger_native_touch_toggle(rt, "touch_badge");
}

static const char *zoom_func_ui_label(zvp_zoom_func_t func)
{
    return zvp_zoom_func_label(func, ZVP_TR(ZVP_LABEL_ZH, ZVP_LABEL_EN, ZVP_LABEL_VI));
}

static void sync_zoom_drop_popup(zvp_ui_t *ui, const zvp_runtime_t *rt)
{
    if (!ui || !rt) return;
    bool open = ui->zoom_drop_open && (ui->active_page == ZVP_PAGE_ZOOM_LEVER);
    if (!ui->zoom_drop_open && open) {
        ui->zoom_drop_open = false;
    }
    if (ui->zoom_drop_backdrop) {
        if (open) {
            lv_obj_clear_flag(ui->zoom_drop_backdrop, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(ui->zoom_drop_backdrop, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (!open) return;

    bool is_w = (ui->zoom_drop_target == 0u);
    if (ui->lbl_zoom_drop_title) {
        lv_label_set_text(ui->lbl_zoom_drop_title,
                          is_w ? ZVP_TR("变焦拨杆 W 端功能", "Zoom Lever W Function", "Chức năng cần zoom W")
                               : ZVP_TR("变焦拨杆 T 端功能", "Zoom Lever T Function", "Chức năng cần zoom T"));
    }
    zvp_zoom_func_t cur_func = is_w ? rt->input.zoom_w_func : rt->input.zoom_t_func;
    for (uint32_t i = 0u; i < ZVP_ZOOM_FUNC_COUNT; i++) {
        lv_obj_t *btn = ui->zoom_drop_btns[i];
        if (!btn) continue;
        lv_obj_t *lbl = lv_obj_get_child(btn, 0);
        bool checked = ((zvp_zoom_func_t)i == cur_func);
        set_badge_checked(btn, lbl, checked, NULL);
    }
}

static void open_zoom_drop(zvp_runtime_t *rt, uint8_t target, const char *src)
{
    if (!rt) return;
    rt->ui.zoom_drop_target = target;
    rt->ui.zoom_drop_open = true;
    sync_zoom_drop_popup(&rt->ui, rt);
    zvp_zoom_func_t cur_func = (target == 0u) ? rt->input.zoom_w_func : rt->input.zoom_t_func;
    uint32_t sel_idx = ((uint32_t)cur_func < ZVP_ZOOM_FUNC_COUNT) ? (uint32_t)cur_func : 0u;
    if (rt->ui.zoom_drop_btns[sel_idx]) {
        set_focus_obj(&rt->ui, rt->ui.zoom_drop_btns[sel_idx]);
    }
    zvp_logf("ui zoom_drop open target=%u sel=%u src=%s",
             (unsigned)target, (unsigned)sel_idx, src ? src : "?");
}

static void close_zoom_drop(zvp_runtime_t *rt, bool restore_card_focus)
{
    if (!rt) return;
    uint8_t target = rt->ui.zoom_drop_target;
    rt->ui.zoom_drop_open = false;
    sync_zoom_drop_popup(&rt->ui, rt);
    if (restore_card_focus) {
        lv_obj_t *card = (target == 0u) ? rt->ui.btn_zoom_w_card : rt->ui.btn_zoom_t_card;
        if (card) {
            set_focus_obj(&rt->ui, card);
        }
    }
}

static void select_zoom_drop_item(zvp_runtime_t *rt, zvp_zoom_func_t func, const char *src)
{
    if (!rt || (uint32_t)func >= ZVP_ZOOM_FUNC_COUNT) return;
    zvp_zoom_func_t w = rt->input.zoom_w_func;
    zvp_zoom_func_t t = rt->input.zoom_t_func;
    if (rt->ui.zoom_drop_target == 0u) {
        w = func;
    } else {
        t = func;
    }
    zvp_input_set_zoom_map(&rt->input, w, t);
    (void)zvp_runtime_sync_zoom_backup();
    zvp_runtime_save_prefs();
    zvp_logf("ui zoom_remap -> w=%d t=%d src=%s",
             (int)w, (int)t, src ? src : "?");
    close_zoom_drop(rt, true);
    zvp_ui_refresh(&rt->ui);
}

static void on_zoom_w_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    open_zoom_drop(rt, 0u, "touch_w");
}

static void on_zoom_t_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    open_zoom_drop(rt, 1u, "touch_t");
}

static void on_zoom_drop_backdrop_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    if (lv_event_get_user_data(e) != NULL ||
        lv_event_get_target_obj(e) == rt->ui.zoom_drop_backdrop) {
        close_zoom_drop(rt, true);
    }
}

static void on_zoom_drop_item_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    uint32_t idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    select_zoom_drop_item(rt, (zvp_zoom_func_t)idx, "touch_item");
}

static void trigger_palette_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    bool next = !rt->palette.enabled;
    zvp_palette_set_enabled(&rt->palette, next);
    if (!next) {
        rt->ui.pal_picker_open = false;
    }
    zvp_runtime_save_prefs();
    zvp_logf("ui palette -> %d src=%s", next ? 1 : 0, src ? src : "?");
    zvp_ui_refresh(&rt->ui);
    zvp_ui_sync_overlay(&rt->ui);
}

void zvp_ui_toggle_palette(zvp_ui_t *ui, const char *src)
{
    (void)ui;
    trigger_palette_toggle(zvp_runtime_get(), src);
}

static void on_palette_card_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
    trigger_palette_toggle(rt, "touch_card");
}

static void on_palette_badge_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_palette_card);
    trigger_palette_toggle(rt, "touch_badge");
}

static void sync_pal_picker_popup_state(zvp_ui_t *ui, zvp_runtime_t *rt)
{
    if (!ui || !rt) return;
    if (ui->pal_picker_win) {
        if (ui->pal_picker_open) {
            lv_obj_clear_flag(ui->pal_picker_win, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(ui->pal_picker_win, LV_OBJ_FLAG_HIDDEN);
        }
    }
    zvp_input_set_extra_float(&rt->input, 1u, ui->pal_picker_open,
                              ZVP_PAL_PICKER_X, ZVP_PAL_PICKER_Y,
                              ZVP_PAL_PICKER_W, ZVP_PAL_PICKER_H);
}

static void update_palette_pad_visual(zvp_ui_t *ui, const zvp_runtime_t *rt)
{
    if (!ui || !rt || !ui->pal_box) return;

    bool is_wb = (rt->palette.mode == ZVP_PALETTE_MODE_WB);
    uint8_t mode_u8 = (uint8_t)rt->palette.mode;
    uint32_t sel = (rt->lut.active_sel < rt->lut.num_slots) ? rt->lut.active_sel : 0u;
    bool picker_open = ui->pal_picker_open;

    /* 仅当模式/选中滤镜/弹窗开关变化时更新按钮与象限底色，拖动期间零整块 invalidate */
    if (!ui->pal_vis_valid ||
        ui->pal_vis_mode != mode_u8 ||
        ui->pal_vis_sel != sel ||
        ui->pal_vis_picker_open != picker_open) {
        if (ui->btn_pal_mode && ui->lbl_pal_mode) {
            const char *mtxt = is_wb ? ZVP_TR("白平衡", "WB", "WB") : ZVP_TR("调色盘", "Style", "Tông");
            const char *cur_mtxt = lv_label_get_text(ui->lbl_pal_mode);
            if (!cur_mtxt || strcmp(cur_mtxt, mtxt) != 0) {
                lv_label_set_text(ui->lbl_pal_mode, mtxt);
            }
            set_badge_checked(ui->btn_pal_mode, ui->lbl_pal_mode, is_wb, NULL);
        }

        if (ui->btn_pal_filter && ui->lbl_pal_filter) {
            const char *fname = ZVP_TR("原厂", "Stock", "Gốc");
            if (sel > 0u) {
                fname = rt->lut.look_short_names[sel][0]
                            ? rt->lut.look_short_names[sel]
                            : zvp_lut_short_display_name(rt->lut.look_ids[sel],
                                                         rt->lut.look_names[sel]);
            }
            const char *cur_txt = lv_label_get_text(ui->lbl_pal_filter);
            if (!cur_txt || strcmp(cur_txt, fname) != 0) {
                lv_label_set_text(ui->lbl_pal_filter, fname);
            }
            set_badge_checked(ui->btn_pal_filter, ui->lbl_pal_filter, picker_open, NULL);
        }

        if (!ui->pal_vis_valid || ui->pal_vis_mode != mode_u8) {
            static const uint32_t k_style_colors[4] = { 0x58A6FFu, 0xFBBF24u, 0x1D4ED8u, 0xD97706u };
            static const uint32_t k_wb_colors[4]    = { 0x38BDF8u, 0xA3E635u, 0x818CF8u, 0xFB7185u };
            const uint32_t *qcols = is_wb ? k_wb_colors : k_style_colors;
            for (int i = 0; i < 4; i++) {
                if (ui->pal_quads[i]) {
                    lv_obj_set_style_bg_color(ui->pal_quads[i], lv_color_hex(qcols[i]), 0);
                }
            }

            const char *ax_txt[4] = {
                is_wb ? "G" : ZVP_TR("亮", "L", "S"),
                is_wb ? "M" : ZVP_TR("暗", "D", "T"),
                is_wb ? "B" : ZVP_TR("冷", "C", "L"),
                is_wb ? "A" : ZVP_TR("暖", "W", "Ấ")
            };
            for (int i = 0; i < 4; i++) {
                if (ui->pal_axis_lbls[i]) {
                    const char *cur = lv_label_get_text(ui->pal_axis_lbls[i]);
                    if (!cur || strcmp(cur, ax_txt[i]) != 0) {
                        lv_label_set_text(ui->pal_axis_lbls[i], ax_txt[i]);
                    }
                }
            }
        }

        ui->pal_vis_mode = mode_u8;
        ui->pal_vis_sel = sel;
        ui->pal_vis_picker_open = picker_open;
    }

    /* 根据当前激活模式坐标仅移动 16x16 白圆点（仅坐标变化时触发局部脏区重绘） */
    int16_t x10 = 0, y10 = 0;
    zvp_palette_get_active_coords(&rt->palette, &x10, &y10);
    int32_t inner = ZVP_PAL_PAD_SIZE - 2; /* 204 */
    int32_t half  = inner / 2;            /* 102 */
    int32_t span  = 92;                   /* 留 10px 边缘以容纳 16x16 圆点不溢出 */
    int32_t px = half + ((int32_t)x10 * span) / 90;
    int32_t py = half - ((int32_t)y10 * span) / 90;
    if (px < 9) px = 9;
    if (px > inner - 9) px = inner - 9;
    if (py < 9) py = 9;
    if (py > inner - 9) py = inner - 9;

    int16_t dot_x = (int16_t)(px - 8);
    int16_t dot_y = (int16_t)(py - 8);
    if (ui->pal_dot && (!ui->pal_vis_valid || ui->pal_vis_dot_x != dot_x || ui->pal_vis_dot_y != dot_y)) {
        lv_obj_set_pos(ui->pal_dot, dot_x, dot_y);
        ui->pal_vis_dot_x = dot_x;
        ui->pal_vis_dot_y = dot_y;
    }
    ui->pal_vis_valid = true;
}

static void on_pal_mode_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    rt->ui.pal_picker_open = false;
    zvp_palette_toggle_mode(&rt->palette);
    rt->pal_prefs_dirty_ms = zvp_monotonic_ms();
    zvp_logf("[pal_btn] mode -> %d tp=(%d,%d)",
             (int)rt->palette.mode,
             (int)rt->diag_last_tp_x, (int)rt->diag_last_tp_y);
    update_palette_pad_visual(&rt->ui, rt);
    sync_pal_picker_popup_state(&rt->ui, rt);
}

static void sync_pal_picker_list(zvp_ui_t *ui, const zvp_runtime_t *rt)
{
    if (!ui || !rt || !ui->pal_picker_win) return;
    uint32_t nslots = (rt->lut.num_slots > 0u && rt->lut.num_slots <= ZVP_LUT_NUM_SLOTS)
                          ? rt->lut.num_slots
                          : 1u;
    uint32_t cur_sel = (rt->lut.active_sel < nslots) ? rt->lut.active_sel : 0u;

    uint32_t cnt = 0u;
    ui->pal_picker_slots[cnt++] = 0u; /* 原厂 */
    for (uint32_t i = 1u; i < nslots && cnt < ZVP_LUT_NUM_SLOTS; i++) {
        if (zvp_lut_is_favorite(&rt->lut, i)) {
            ui->pal_picker_slots[cnt++] = (uint8_t)i;
        }
    }
    ui->pal_picker_count = (uint8_t)cnt;
    uint32_t display_rows = cnt;
    if (cnt == 1u && display_rows < ZVP_LUT_NUM_SLOTS) {
        ui->pal_picker_slots[display_rows++] = 0xFFu; /* 无收藏占位提示 */
    }

    for (uint32_t r = 0u; r < ZVP_LUT_NUM_SLOTS; r++) {
        lv_obj_t *pb = ui->pal_picker_btns[r];
        if (!pb) continue;
        if (r >= display_rows) {
            lv_obj_add_flag(pb, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(pb, LV_OBJ_FLAG_HIDDEN);
        uint32_t slot = ui->pal_picker_slots[r];
        lv_obj_t *pl = lv_obj_get_child(pb, 0);
        char pbuf[40];
        if (slot == 0u) {
            snprintf(pbuf, sizeof(pbuf), "%s", ZVP_TR("原厂", "Stock", "Gốc"));
        } else if (slot == 0xFFu) {
            snprintf(pbuf, sizeof(pbuf), "%s", ZVP_TR("暂无收藏", "No Favs", "Trống"));
        } else {
            const char *sn = rt->lut.look_short_names[slot][0]
                                 ? rt->lut.look_short_names[slot]
                                 : zvp_lut_short_display_name(rt->lut.look_ids[slot], rt->lut.look_names[slot]);
            snprintf(pbuf, sizeof(pbuf), "%s", sn);
        }
        if (pl) {
            const char *cur_txt = lv_label_get_text(pl);
            if (!cur_txt || strcmp(cur_txt, pbuf) != 0) {
                lv_label_set_text(pl, pbuf);
            }
        }
        if (slot == 0xFFu) {
            lv_obj_clear_state(pb, LV_STATE_CHECKED);
            if (pl) lv_obj_set_style_text_color(pl, ZVP_COLOR_TEXT_SUB, 0);
        } else {
            set_badge_checked(pb, pl, (slot == cur_sel), NULL);
        }
    }
}

static void on_pal_filter_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    rt->ui.pal_picker_open = !rt->ui.pal_picker_open;
    zvp_logf("[pal_btn] filter -> open=%d fav=%u tp=(%d,%d)",
             rt->ui.pal_picker_open ? 1 : 0,
             (unsigned)zvp_lut_favorite_count(&rt->lut),
             (int)rt->diag_last_tp_x, (int)rt->diag_last_tp_y);
    if (rt->ui.pal_picker_open) {
        sync_pal_picker_list(&rt->ui, rt);
    }
    update_palette_pad_visual(&rt->ui, rt);
    sync_pal_picker_popup_state(&rt->ui, rt);
    if (rt->ui.pal_picker_open && rt->ui.pal_picker_win) {
        lv_obj_update_layout(rt->ui.pal_picker_win);
        lv_obj_scroll_to_y(rt->ui.pal_picker_win, 0, LV_ANIM_OFF);
        for (uint32_t r = 0u; r < rt->ui.pal_picker_count; r++) {
            if (rt->ui.pal_picker_slots[r] == rt->lut.active_sel && rt->ui.pal_picker_btns[r]) {
                lv_obj_scroll_to_view(rt->ui.pal_picker_btns[r], LV_ANIM_OFF);
                break;
            }
        }
    }
}

static void on_pal_reset_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    rt->ui.pal_picker_open = false;
    zvp_palette_reset_active(&rt->palette);
    (void)zvp_runtime_sync_palette(zvp_monotonic_ms(), true);
    rt->pal_prefs_dirty_ms = zvp_monotonic_ms();
    zvp_logf("[pal_btn] reset mode=%d tp=(%d,%d)",
             (int)rt->palette.mode,
             (int)rt->diag_last_tp_x, (int)rt->diag_last_tp_y);
    update_palette_pad_visual(&rt->ui, rt);
    sync_pal_picker_popup_state(&rt->ui, rt);
}

static void on_pal_box_event(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || !rt->ui.pal_box) return;
    lv_event_code_t code = lv_event_get_code(e);

    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (rt->palette.dragging) {
            uint64_t dur = zvp_monotonic_ms() - rt->ui.pal_drag_start_ms;
            if (rt->ui.pal_pad_moved && dur > 0u) {
                zvp_logf("[pal_perf] dur=%llums tp=%u anim=%u sync=%u lut=%ums lvgl=%ums(blit=%ums spr=%ums px=%u)",
                         (unsigned long long)dur,
                         (unsigned)rt->ui.pal_drag_tp_cnt,
                         (unsigned)rt->ui.pal_drag_anim_cnt,
                         (unsigned)rt->ui.pal_drag_sync_cnt,
                         (unsigned)rt->ui.pal_drag_max_lut_ms,
                         (unsigned)rt->ui.pal_drag_max_lvgl_ms,
                         (unsigned)rt->ui.pal_drag_max_blit_ms,
                         (unsigned)rt->ui.pal_drag_max_spr_ms,
                         (unsigned)rt->ui.pal_drag_max_blit_px);
            }
        }
        rt->palette.dragging = false;
        if (rt->ui.pal_pad_moved) {
            rt->ui.pal_pad_tap_ms = 0u;
        }
        rt->palette.dirty = true;
        rt->palette.force_sync = true;
        rt->pal_prefs_dirty_ms = zvp_monotonic_ms();
        return;
    }

    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING) {
        return;
    }

    lv_indev_t *indev = lv_indev_active();
    if (!indev) return;
    lv_point_t pt;
    lv_indev_get_point(indev, &pt);

    lv_area_t area;
    lv_obj_get_coords(rt->ui.pal_box, &area);
    int32_t lx = pt.x - (area.x1 + 1);
    int32_t ly = pt.y - (area.y1 + 1);

    uint64_t now = zvp_monotonic_ms();
    if (code == LV_EVENT_PRESSED) {
        if (rt->ui.pal_picker_open) {
            rt->ui.pal_picker_open = false;
            sync_pal_picker_popup_state(&rt->ui, rt);
        }
        if (rt->ui.pal_pad_tap_ms != 0u && (now - rt->ui.pal_pad_tap_ms) <= 450u) {
            int32_t dx = lx - (int32_t)rt->ui.pal_pad_tap_x;
            int32_t dy = ly - (int32_t)rt->ui.pal_pad_tap_y;
            if (dx >= -14 && dx <= 14 && dy >= -14 && dy <= 14) {
                rt->ui.pal_pad_tap_ms = 0u;
                rt->palette.dragging = false;
                zvp_palette_reset_active(&rt->palette);
                rt->palette.force_sync = true;
                rt->pal_prefs_dirty_ms = now;
                update_palette_pad_visual(&rt->ui, rt);
                return;
            }
        }
        rt->ui.pal_pad_tap_ms = now;
        rt->ui.pal_pad_tap_x = (int16_t)lx;
        rt->ui.pal_pad_tap_y = (int16_t)ly;
        rt->ui.pal_pad_moved = false;
        rt->ui.pal_drag_start_ms = now;
        rt->ui.pal_drag_tp_cnt = 1u;
        rt->ui.pal_drag_anim_cnt = 0u;
        rt->ui.pal_drag_sync_cnt = 0u;
        rt->ui.pal_drag_max_lut_ms = 0u;
        rt->ui.pal_drag_max_lvgl_ms = 0u;
        rt->ui.pal_drag_max_blit_ms = 0u;
        rt->ui.pal_drag_max_spr_ms = 0u;
        rt->ui.pal_drag_max_blit_px = 0u;
        rt->palette.dragging = true;
    } else {
        int32_t dx = lx - (int32_t)rt->ui.pal_pad_tap_x;
        int32_t dy = ly - (int32_t)rt->ui.pal_pad_tap_y;
        if (dx < -4 || dx > 4 || dy < -4 || dy > 4) {
            rt->ui.pal_pad_moved = true;
        }
    }

    int32_t half = (ZVP_PAL_PAD_SIZE - 2) / 2; /* 102 */
    int32_t span = 92;
    int32_t rel_x = lx - half;
    int32_t rel_y = half - ly;
    int32_t x10 = (rel_x * 90 + (rel_x >= 0 ? (span / 2) : -(span / 2))) / span;
    int32_t y10 = (rel_y * 90 + (rel_y >= 0 ? (span / 2) : -(span / 2))) / span;
    zvp_palette_set_active_coords(&rt->palette, (int16_t)x10, (int16_t)y10);

    update_palette_pad_visual(&rt->ui, rt);
}

static void on_pal_picker_item_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    uint32_t row = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    rt->ui.pal_picker_open = false;
    uint32_t sel = (row < rt->ui.pal_picker_count) ? rt->ui.pal_picker_slots[row] : 0xFFu;
    if (sel < rt->lut.num_slots) {
        trigger_lut_preview_slot(rt, sel, true, "pal_picker");
    } else {
        update_palette_pad_visual(&rt->ui, rt);
        sync_pal_picker_popup_state(&rt->ui, rt);
        zvp_ui_sync_overlay(&rt->ui);
    }
}

static void trigger_craw_cycle_mode(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    zvp_logf("ui craw cycle begin: mode=%u src=%s",
             (unsigned)rt->craw.mode, src ? src : "?");
    int rc = zvp_craw_cycle_mode(&rt->craw);
    zvp_logf("ui craw cycle -> mode=%u rc=%d msg=%s src=%s",
             (unsigned)rt->craw.mode, rc, rt->craw.status_msg, src ? src : "?");
    zvp_ui_refresh(&rt->ui);
}

static void trigger_craw_pool_toggle(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    int rc = 0;
    if (rt->craw.pool_allocated) {
        if (rt->craw.mode == ZVP_CRAW_LIRO_ARM_2K || rt->craw.mode == ZVP_CRAW_LIRO_RAW_W0) {
            (void)zvp_craw_set_mode(&rt->craw, ZVP_CRAW_LIRO_SPY_ONLY);
        }
        zvp_craw_free_pool(&rt->craw);
    } else {
        rc = zvp_craw_alloc_pool(&rt->craw);
    }
    zvp_logf("ui craw pool -> alloc=%d rc=%d msg=%s src=%s",
             rt->craw.pool_allocated ? 1 : 0, rc, rt->craw.status_msg, src ? src : "?");
    zvp_ui_refresh(&rt->ui);
}

static void trigger_craw_snap(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    int rc = zvp_craw_dump_test_snapshot(&rt->craw);
    zvp_logf("ui craw snap -> rc=%d msg=%s src=%s",
             rc, rt->craw.status_msg, src ? src : "?");
    zvp_ui_refresh(&rt->ui);
}

static void trigger_craw_uninstall(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    (void)zvp_craw_shutdown(&rt->craw);
    zvp_logf("ui craw shutdown -> msg=%s src=%s", rt->craw.status_msg, src ? src : "?");
    zvp_ui_refresh(&rt->ui);
}

static void on_craw_mode_focus_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
}

static void on_craw_mode_badge_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, rt->ui.btn_craw_mode);
    trigger_craw_cycle_mode(rt, "touch_badge");
}

static void on_craw_pool_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
    trigger_craw_pool_toggle(rt, "touch");
}

static void on_craw_snap_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
    trigger_craw_snap(rt, "touch");
}

static void on_craw_uninstall_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
    trigger_craw_uninstall(rt, "touch");
}

static bool hires_unpack_mode(zvp_hires_mode_t mode, uint8_t *out_res, uint8_t *out_depth, uint8_t *out_fmt, uint8_t *out_rate)
{
    uint8_t r = 0u, d = 0u, f = 0u, rt = 2u;
    switch (mode) {
    case ZVP_HIRES_MODE_49K_100M:       r = 0u; d = 0u; f = 0u; rt = 1u; break;
    case ZVP_HIRES_MODE_49K_150M:       r = 0u; d = 0u; f = 0u; rt = 2u; break;
    case ZVP_HIRES_MODE_49K_200M:       r = 0u; d = 0u; f = 0u; rt = 3u; break;
    case ZVP_HIRES_MODE_49K_8B_100M:    r = 0u; d = 1u; f = 0u; rt = 1u; break;
    case ZVP_HIRES_MODE_49K_8B_150M:    r = 0u; d = 1u; f = 0u; rt = 2u; break;
    case ZVP_HIRES_MODE_49K_8B_200M:    r = 0u; d = 1u; f = 0u; rt = 3u; break;
    case ZVP_HIRES_MODE_49K_4K_150M:    r = 1u; d = 1u; f = 1u; rt = 2u; break;
    case ZVP_HIRES_MODE_HD_8B_420_100M: r = 2u; d = 1u; f = 1u; rt = 1u; break;
    case ZVP_HIRES_MODE_HD_8B_420_150M: r = 2u; d = 1u; f = 1u; rt = 2u; break;
    case ZVP_HIRES_MODE_HD_8B_420_200M: r = 2u; d = 1u; f = 1u; rt = 3u; break;
    case ZVP_HIRES_MODE_HD_8B_422_50M:  r = 2u; d = 1u; f = 0u; rt = 0u; break;
    case ZVP_HIRES_MODE_HD_8B_422_100M: r = 2u; d = 1u; f = 0u; rt = 1u; break;
    case ZVP_HIRES_MODE_HD_8B_422_150M: r = 2u; d = 1u; f = 0u; rt = 2u; break;
    case ZVP_HIRES_MODE_HD_8B_422_200M: r = 2u; d = 1u; f = 0u; rt = 3u; break;
    case ZVP_HIRES_MODE_HD_10B_422_50M: r = 2u; d = 0u; f = 0u; rt = 0u; break;
    case ZVP_HIRES_MODE_HD_10B_422_100M:r = 2u; d = 0u; f = 0u; rt = 1u; break;
    case ZVP_HIRES_MODE_HD_10B_422_150M:r = 2u; d = 0u; f = 0u; rt = 2u; break;
    case ZVP_HIRES_MODE_HD_10B_422_200M:r = 2u; d = 0u; f = 0u; rt = 3u; break;
    default: return false;
    }
    if (out_res) *out_res = r;
    if (out_depth) *out_depth = d;
    if (out_fmt) *out_fmt = f;
    if (out_rate) *out_rate = rt;
    return true;
}

static bool hires_binning_active(const zvp_runtime_t *rt)
{
    return rt && (rt->opengate.mode == ZVP_OPENGATE_MODE_BINNING_24P ||
                  rt->opengate.mode == ZVP_OPENGATE_MODE_BINNING_30P);
}

static zvp_hires_mode_t hires_resolve_mode(uint8_t res, uint8_t depth, uint8_t fmt, uint8_t rate)
{
    if (res == 0u) {
        if (fmt != 0u || rate < 1u || rate > 3u) return ZVP_HIRES_MODE_COUNT;
        if (depth == 0u) {
            return (zvp_hires_mode_t)((rate == 1u) ? ZVP_HIRES_MODE_49K_100M :
                                      (rate == 2u) ? ZVP_HIRES_MODE_49K_150M : ZVP_HIRES_MODE_49K_200M);
        }
        if (depth == 1u) {
            return (zvp_hires_mode_t)(ZVP_HIRES_MODE_49K_8B_100M + (rate - 1u));
        }
        return ZVP_HIRES_MODE_COUNT;
    }
    if (res == 1u) {
        return (depth == 1u && fmt == 1u && rate == 2u) ? ZVP_HIRES_MODE_49K_4K_150M : ZVP_HIRES_MODE_COUNT;
    }
    if (res == 2u) {
        if (rate > 3u) return ZVP_HIRES_MODE_COUNT;
        if (depth == 1u && fmt == 1u) {
            if (rate == 0u) return ZVP_HIRES_MODE_OFF; /* 原厂 50M 8bit 4:2:0 */
            return (zvp_hires_mode_t)(ZVP_HIRES_MODE_HD_8B_420_100M + (rate - 1u));
        }
        if (depth == 1u && fmt == 0u) {
            return (zvp_hires_mode_t)(ZVP_HIRES_MODE_HD_8B_422_50M + rate);
        }
        if (depth == 0u && fmt == 0u) {
            return (zvp_hires_mode_t)(ZVP_HIRES_MODE_HD_10B_422_50M + rate);
        }
    }
    return ZVP_HIRES_MODE_COUNT;
}

static bool hires_depth_supported(uint8_t res, uint8_t d)
{
    return (res == 0u || res == 2u) ? (d <= 1u) : (d == 1u);
}

static bool hires_fmt_supported(uint8_t res, uint8_t f)
{
    if (res == 0u) return f == 0u;
    if (res == 1u) return f == 1u;
    return f <= 1u; /* res == 2 全幅合并支持 422 与 420 */
}

static bool hires_rate_supported(uint8_t res, uint8_t r)
{
    if (res == 2u) return r <= 3u;
    if (res == 0u) return r >= 1u && r <= 3u;
    return r == 2u; /* res == 1 仅 150M */
}

static void hires_style_opt_btn(lv_obj_t *btn, lv_obj_t *lbl, bool supported, bool selected, const char *txt)
{
    if (!btn || !lbl) return;
    if (txt) set_label_if_changed(lbl, txt);
    if (!supported) {
        lv_obj_clear_state(btn, LV_STATE_CHECKED);
        lv_obj_set_style_bg_color(btn, ZVP_COLOR_BG_BLACK, LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(btn, 48, LV_STATE_DEFAULT);
        lv_obj_set_style_border_opa(btn, 60, LV_STATE_DEFAULT);
        lv_obj_set_style_text_color(lbl, lv_color_hex(0x787878), 0);
        return;
    }
    lv_obj_set_style_bg_color(btn, ZVP_COLOR_WHITE, LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(btn, ZVP_OPA_BTN_IDLE, LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(btn, ZVP_OPA_BORDER_NORM, LV_STATE_DEFAULT);
    if (selected) {
        lv_obj_add_state(btn, LV_STATE_CHECKED);
        lv_obj_set_style_text_color(lbl, ZVP_COLOR_BG_BLACK, 0);
    } else {
        lv_obj_clear_state(btn, LV_STATE_CHECKED);
        lv_obj_set_style_text_color(lbl, ZVP_COLOR_WHITE, 0);
    }
}

static void hires_sync_modal_popup(zvp_ui_t *ui, const zvp_runtime_t *rt, const char *override_hint)
{
    if (!ui || !rt) return;
    bool open = ui->hires_modal_open && (ui->active_page == ZVP_PAGE_1080P_OVERSAMPLE);
    if (!open && ui->hires_modal_open) {
        ui->hires_modal_open = false;
    }
    if (ui->hires_modal_backdrop) {
        if (open) lv_obj_clear_flag(ui->hires_modal_backdrop, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(ui->hires_modal_backdrop, LV_OBJ_FLAG_HIDDEN);
    }
    if (!open) return;

    uint8_t res = (ui->hires_modal_res <= 2u) ? ui->hires_modal_res : 0u;
    bool show_fps = (res == 2u);
    if (ui->lbl_hires_modal_title) {
        const char *ttl = (res == 0u) ? ZVP_TR("4.9K 超采 1080p", "4.9K -> 1080p", "4.9K -> 1080p")
                        : (res == 1u) ? ZVP_TR("4.9K 超采 4K", "4.9K -> 4K", "4.9K -> 4K")
                                      : ZVP_TR("全幅 合并采样 1080p", "Full-FOV Binning 1080p", "Gộp 3x3 1080p toàn khung");
        set_label_if_changed(ui->lbl_hires_modal_title, ttl);
    }
    if (ui->lbl_hires_fps_title) {
        if (show_fps) lv_obj_clear_flag(ui->lbl_hires_fps_title, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(ui->lbl_hires_fps_title, LV_OBJ_FLAG_HIDDEN);
    }
    if (ui->hires_fps_row) {
        if (show_fps) lv_obj_clear_flag(ui->hires_fps_row, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(ui->hires_fps_row, LV_OBJ_FLAG_HIDDEN);
    }
    if (ui->hires_modal_win) {
        lv_obj_set_y(ui->hires_modal_win, show_fps ? 14 : 34);
        lv_obj_set_height(ui->hires_modal_win, show_fps ? 452 : 412);
    }

    static const char *const k_fps_base[2] = { "24p", "25/30p" };
    for (uint8_t i = 0u; i < 2u; i++) {
        hires_style_opt_btn(ui->hires_fps_btns[i], ui->hires_fps_lbls[i], show_fps,
                            show_fps && (ui->hires_pick_fps == i), k_fps_base[i]);
    }

    static const char *const k_depth_base[2] = { "10bit", "8bit" };
    static const char *const k_depth_unsup[2] = {
        ZVP_TR("10bit (未支持)", "10bit (N/A)", "10bit (N/A)"),
        ZVP_TR("8bit (未支持)", "8bit (N/A)", "8bit (N/A)")
    };
    for (uint8_t i = 0u; i < 2u; i++) {
        bool sup = hires_depth_supported(res, i);
        hires_style_opt_btn(ui->hires_depth_btns[i], ui->hires_depth_lbls[i], sup,
                            sup && (ui->hires_pick_depth == i),
                            sup ? k_depth_base[i] : k_depth_unsup[i]);
    }

    static const char *const k_fmt_base[2] = { "422", "420" };
    static const char *const k_fmt_unsup[2] = {
        ZVP_TR("422 (未支持)", "422 (N/A)", "422 (N/A)"),
        ZVP_TR("420 (未支持)", "420 (N/A)", "420 (N/A)")
    };
    for (uint8_t i = 0u; i < 2u; i++) {
        bool sup = hires_fmt_supported(res, i);
        hires_style_opt_btn(ui->hires_fmt_btns[i], ui->hires_fmt_lbls[i], sup,
                            sup && (ui->hires_pick_fmt == i),
                            sup ? k_fmt_base[i] : k_fmt_unsup[i]);
    }

    static const char *const k_rate_base[4] = { "50M", "100M", "150M", "200M" };
    static const char *const k_rate_unsup[4] = { "50M N/A", "100M N/A", "150M N/A", "200M N/A" };
    for (uint8_t i = 0u; i < 4u; i++) {
        bool sup = hires_rate_supported(res, i);
        hires_style_opt_btn(ui->hires_rate_btns[i], ui->hires_rate_lbls[i], sup,
                            sup && (ui->hires_pick_rate == i),
                            sup ? k_rate_base[i] : k_rate_unsup[i]);
    }

    zvp_hires_mode_t pick_mode = hires_resolve_mode(res, ui->hires_pick_depth, ui->hires_pick_fmt, ui->hires_pick_rate);
    bool fps_match = true;
    if (res == 2u) {
        zvp_opengate_mode_t want_og = (ui->hires_pick_fps == 0u)
            ? ZVP_OPENGATE_MODE_BINNING_24P : ZVP_OPENGATE_MODE_BINNING_30P;
        fps_match = (rt->opengate.mode == want_og);
    } else if (hires_binning_active(rt)) {
        fps_match = false;
    }
    bool cur_active_match = (pick_mode != ZVP_HIRES_MODE_COUNT && rt->hires.mode == pick_mode && fps_match);
    if (ui->lbl_hires_modal_ok) {
        set_label_if_changed(ui->lbl_hires_modal_ok,
                             cur_active_match ? ZVP_TR("确定", "OK", "Xong") : ZVP_TR("启用", "Apply", "Bật"));
    }

    if (ui->lbl_hires_modal_hint) {
        if (override_hint && override_hint[0]) {
            set_label_if_changed(ui->lbl_hires_modal_hint, override_hint);
        } else if (pick_mode == ZVP_HIRES_MODE_COUNT) {
            set_label_if_changed(ui->lbl_hires_modal_hint,
                                 ZVP_TR("当前组合未支持，请切换选项 (注: 10bit 仅配 422)",
                                        "Unsupported combo (10bit requires 422)", "Tổ hợp chưa hỗ trợ"));
        } else {
            char hint[144];
            const char *pb = (ui->hires_pick_fmt == 1u)
                ? ZVP_TR("支持机内回放", "In-cam playback OK", "Phát trên máy OK")
                : ZVP_TR("需导出电脑回放", "PC playback only", "Xem trên PC");
            if (res == 2u) {
                snprintf(hint, sizeof(hint),
                         cur_active_match
                             ? ZVP_TR("已生效: 合并 %s %s %s %s · %s", "Active: Bin %s %s %s %s · %s", "Bật: Gộp %s %s %s %s · %s")
                             : ZVP_TR("合并: %s %s %s %s (%s) · 自动切HD", "Bin: %s %s %s %s (%s) · Auto HD", "Gộp: %s %s %s %s (%s) · HD"),
                         k_fps_base[ui->hires_pick_fps & 1u],
                         k_depth_base[ui->hires_pick_depth & 1u],
                         k_fmt_base[ui->hires_pick_fmt & 1u],
                         k_rate_base[ui->hires_pick_rate & 3u],
                         pb);
            } else {
                snprintf(hint, sizeof(hint),
                         cur_active_match
                             ? ZVP_TR("已生效: %s %s %s %s · %s", "Active: %s %s %s %s · %s", "Đang bật: %s %s %s %s · %s")
                             : ZVP_TR("预设: %s %s %s %s (%s) · 自动切4K", "Preset: %s %s %s %s (%s) · Auto 4K", "Chọn: %s %s %s %s (%s) · 4K"),
                         res == 0u ? "1080p" : "4K",
                         k_depth_base[ui->hires_pick_depth & 1u],
                         k_fmt_base[ui->hires_pick_fmt & 1u],
                         k_rate_base[ui->hires_pick_rate & 3u],
                         pb);
            }
            set_label_if_changed(ui->lbl_hires_modal_hint, hint);
        }
    }
}

static const char *ui_movie_sync_tag(int32_t sync_rc)
{
    if (sync_rc == -EBUSY) {
        return ZVP_TR(" [录影中未切菜单]", " [Rec: menu locked]", " [Đang quay]");
    }
    if (sync_rc < 0) {
        return ZVP_TR(" [菜单切换未就绪]", " [Menu sync err]", " [Lỗi đồng bộ]");
    }
    return "";
}

static void hires_sync_ui(zvp_ui_t *ui, const zvp_runtime_t *rt)
{
    if (!ui || !rt || !ui->hires_cat_btns[0]) {
        return;
    }
    uint8_t cur_res = 0u, cur_depth = 0u, cur_fmt = 0u, cur_rate = 2u;
    bool hires_on = hires_unpack_mode(rt->hires.mode, &cur_res, &cur_depth, &cur_fmt, &cur_rate);
    bool bin_on = hires_binning_active(rt);
    static const char *const k_d_txt[2] = { "10bit", "8bit" };
    static const char *const k_f_txt[2] = { "422", "420" };
    static const char *const k_r_txt[4] = { "50M", "100M", "150M", "200M" };

    /* Slot 0: 关闭增强 (全部恢复原厂) */
    bool is_off = (rt->hires.mode == ZVP_HIRES_MODE_OFF) && !bin_on;
    if (ui->hires_cat_lbls[0]) {
        set_label_if_changed(ui->hires_cat_lbls[0],
                             ZVP_TR("关闭增强 (恢复原厂 4K/1080p)", "OFF (Stock 4K/1080p)", "Tắt (4K/1080p gốc)"));
    }
    set_badge_checked(ui->hires_cat_badges[0], ui->hires_cat_badge_lbls[0], is_off,
                      is_off ? ZVP_TR("已选", "ON", "Bật") : ZVP_TR("未选", "--", "--"));

    /* Slot 1: 4.9K 超采 1080p */
    bool is_1080 = !bin_on && hires_on && (cur_res == 0u);
    if (ui->hires_cat_lbls[1]) {
        char buf[64];
        if (is_1080) {
            snprintf(buf, sizeof(buf), ZVP_TR("4.9K 1080p (%s %s %s)", "1080p (%s %s %s)", "1080p (%s %s %s)"),
                     k_d_txt[cur_depth & 1u], k_f_txt[cur_fmt & 1u], k_r_txt[cur_rate & 3u]);
            set_label_if_changed(ui->hires_cat_lbls[1], buf);
        } else {
            set_label_if_changed(ui->hires_cat_lbls[1], ZVP_TR("4.9K 超采 1080p", "4.9K -> 1080p", "4.9K -> 1080p"));
        }
    }
    set_badge_checked(ui->hires_cat_badges[1], ui->hires_cat_badge_lbls[1], is_1080,
                      is_1080 ? ZVP_TR("已选", "ON", "Bật") : ZVP_TR("设置", "Set", "Chọn"));

    /* Slot 2: 4.9K 超采 4K */
    bool is_4k = !bin_on && hires_on && (cur_res == 1u);
    if (ui->hires_cat_lbls[2]) {
        char buf[64];
        if (is_4k) {
            snprintf(buf, sizeof(buf), ZVP_TR("4.9K 4K (%s %s %s)", "4K (%s %s %s)", "4K (%s %s %s)"),
                     k_d_txt[cur_depth & 1u], k_f_txt[cur_fmt & 1u], k_r_txt[cur_rate & 3u]);
            set_label_if_changed(ui->hires_cat_lbls[2], buf);
        } else {
            set_label_if_changed(ui->hires_cat_lbls[2], ZVP_TR("4.9K 超采 4K", "4.9K -> 4K", "4.9K -> 4K"));
        }
    }
    set_badge_checked(ui->hires_cat_badges[2], ui->hires_cat_badge_lbls[2], is_4k,
                      is_4k ? ZVP_TR("已选", "ON", "Bật") : ZVP_TR("设置", "Set", "Chọn"));

    /* Slot 3: 全幅 合并采样 1080p (Mode 10 1.00x 全宽 + 帧率/比特/422·420/码率) */
    if (ui->hires_cat_lbls[3]) {
        if (bin_on) {
            const char *fps_s = (rt->opengate.mode == ZVP_OPENGATE_MODE_BINNING_24P) ? "24p" : "30p";
            uint8_t bd = (hires_on && cur_res == 2u) ? cur_depth : 1u;
            uint8_t bf = (hires_on && cur_res == 2u) ? cur_fmt : 1u;
            uint8_t br = (hires_on && cur_res == 2u) ? cur_rate : 0u;
            char buf[72];
            snprintf(buf, sizeof(buf),
                     ZVP_TR("全幅合并 1080p (%s %s %s %s)", "Bin 1080p (%s %s %s %s)", "Gộp 1080p (%s %s %s %s)"),
                     fps_s, k_d_txt[bd & 1u], k_f_txt[bf & 1u], k_r_txt[br & 3u]);
            set_label_if_changed(ui->hires_cat_lbls[3], buf);
        } else {
            set_label_if_changed(ui->hires_cat_lbls[3],
                                 ZVP_TR("全幅 合并采样 1080p", "Full-FOV Binning 1080p", "Gộp 3x3 1080p toàn khung"));
        }
    }
    set_badge_checked(ui->hires_cat_badges[3], ui->hires_cat_badge_lbls[3], bin_on,
                      bin_on ? ZVP_TR("已选", "ON", "Bật") : ZVP_TR("设置", "Set", "Chọn"));

    if (ui->lbl_hires_status) {
        char hst[224];
        const char *sync_tag = ui_movie_sync_tag(rt->movie_sync_rc);
        if (bin_on) {
            snprintf(hst, sizeof(hst), "%s | %s%s",
                     rt->opengate.status_msg[0] ? rt->opengate.status_msg : "Binning ON",
                     hires_on ? (rt->hires.status_msg[0] ? rt->hires.status_msg : "HD Boost")
                              : ZVP_TR("原厂 8bit 420 50M", "Stock 8b 420 50M", "8b 420 50M gốc"),
                     sync_tag);
        } else {
            snprintf(hst, sizeof(hst), ZVP_TR("状态: %s (切换:%u)%s", "Status: %s (cnt:%u)%s", "%s (đổi %u lần)%s"),
                     rt->hires.status_msg[0] ? rt->hires.status_msg : ZVP_TR("就绪", "Ready", "Sẵn sàng"),
                     (unsigned)rt->hires.apply_count,
                     sync_tag);
        }
        set_label_if_changed(ui->lbl_hires_status, hst);
    }

    hires_sync_modal_popup(ui, rt, NULL);
}

static void ui_sync_camera_movie_spec(zvp_runtime_t *rt)
{
    if (!rt) return;
    zvp_movie_spec_t want = zvp_hires_required_movie_spec((uint8_t)rt->hires.mode, (uint8_t)rt->opengate.mode);
    rt->movie_sync_rc = zvp_bridge_sync_movie_rec_preset(want);
}

static uint32_t hires_default_cat_slot(const zvp_runtime_t *rt)
{
    if (!rt) {
        return 0u;
    }
    if (hires_binning_active(rt)) {
        return 3u;
    }
    uint8_t res = 0u;
    if (!hires_unpack_mode(rt->hires.mode, &res, NULL, NULL, NULL)) {
        return 0u;
    }
    return (res == 1u) ? 2u : 1u;
}

static void trigger_hires_disable_all(zvp_runtime_t *rt, const char *src)
{
    if (!rt) return;
    zvp_hires_set_mode(&rt->hires, ZVP_HIRES_MODE_OFF);
    if (hires_binning_active(rt)) {
        zvp_opengate_set_mode(&rt->opengate, ZVP_OPENGATE_MODE_OFF);
    }
    ui_sync_camera_movie_spec(rt);
    zvp_runtime_save_prefs();
    zvp_logf("[hires] off(%s) -> hires=%u og=%u m_sync=%d", src ? src : "?",
             (unsigned)rt->hires.mode, (unsigned)rt->opengate.mode, (int)rt->movie_sync_rc);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_hires_select_mode(zvp_runtime_t *rt, zvp_hires_mode_t mode, const char *src)
{
    if (!rt || (uint32_t)mode >= ZVP_HIRES_MODE_COUNT) return;
    if (hires_binning_active(rt)) {
        (void)zvp_opengate_set_mode(&rt->opengate, ZVP_OPENGATE_MODE_OFF);
    }
    int rc = zvp_hires_set_mode(&rt->hires, mode);
    if (rc == 0) {
        ui_sync_camera_movie_spec(rt);
        zvp_runtime_save_prefs();
    }
    zvp_logf("[hires] select(%s) -> target=%u active=%u rc=%d m_sync=%d err=%u(%d) wr=%u msg=%s",
             src ? src : "?",
             (unsigned)mode,
             (unsigned)rt->hires.mode,
             rc,
             (int)rt->movie_sync_rc,
             (unsigned)rt->hires.last_err,
             (int)rt->hires.last_err_site,
             (unsigned)rt->hires.last_written,
             rt->hires.status_msg);
    zvp_ui_refresh(&rt->ui);
}

static void trigger_binning_combo_apply(zvp_runtime_t *rt,
                                        uint8_t fps,
                                        zvp_hires_mode_t target_hd,
                                        const char *src)
{
    if (!rt || (uint32_t)target_hd >= ZVP_HIRES_MODE_COUNT) return;
    zvp_hires_mode_t prev_hr = rt->hires.mode;
    zvp_opengate_mode_t og_target = (fps == 0u) ? ZVP_OPENGATE_MODE_BINNING_24P : ZVP_OPENGATE_MODE_BINNING_30P;

    int hrc = zvp_hires_set_mode(&rt->hires, target_hd);
    if (hrc != 0) {
        zvp_logf("[binning] hires fail(%s) target=%u rc=%d msg=%s",
                 src ? src : "?", (unsigned)target_hd, hrc, rt->hires.status_msg);
        zvp_ui_refresh(&rt->ui);
        return;
    }
    int ogrc = zvp_opengate_set_mode(&rt->opengate, og_target);
    if (ogrc != 0) {
        (void)zvp_hires_set_mode(&rt->hires, prev_hr);
        zvp_logf("[binning] opengate fail(%s) og=%u rc=%d msg=%s",
                 src ? src : "?", (unsigned)og_target, ogrc, rt->opengate.status_msg);
        zvp_ui_refresh(&rt->ui);
        return;
    }
    ui_sync_camera_movie_spec(rt);
    zvp_runtime_save_prefs();
    zvp_logf("[binning] select(%s) -> og=%u hires=%u m_sync=%d msg=%s",
             src ? src : "?", (unsigned)rt->opengate.mode, (unsigned)rt->hires.mode,
             (int)rt->movie_sync_rc, rt->hires.status_msg);
    zvp_ui_refresh(&rt->ui);
}

static void open_hires_modal(zvp_runtime_t *rt, uint8_t target_res, const char *src)
{
    if (!rt) return;
    if (target_res > 2u) target_res = 0u;
    rt->ui.hires_modal_res = target_res;

    uint8_t cur_res = 0u, cur_d = 0u, cur_f = 0u, cur_r = 2u;
    bool unpacked = hires_unpack_mode(rt->hires.mode, &cur_res, &cur_d, &cur_f, &cur_r);

    if (target_res == 2u) {
        rt->ui.hires_pick_fps = (rt->opengate.mode == ZVP_OPENGATE_MODE_BINNING_24P) ? 0u : 1u;
        if (unpacked && cur_res == 2u) {
            rt->ui.hires_pick_depth = cur_d;
            rt->ui.hires_pick_fmt = cur_f;
            rt->ui.hires_pick_rate = cur_r;
        } else if (hires_binning_active(rt) && rt->hires.mode == ZVP_HIRES_MODE_OFF) {
            rt->ui.hires_pick_depth = 1u; /* 8bit */
            rt->ui.hires_pick_fmt = 1u;   /* 420 */
            rt->ui.hires_pick_rate = 0u;  /* 50M */
        } else {
            rt->ui.hires_pick_depth = 1u; /* 8bit */
            rt->ui.hires_pick_fmt = 1u;   /* 420 (机内直接回放默认) */
            rt->ui.hires_pick_rate = 1u;  /* 100M */
        }
    } else if (unpacked && cur_res == target_res) {
        rt->ui.hires_pick_depth = cur_d;
        rt->ui.hires_pick_fmt = cur_f;
        rt->ui.hires_pick_rate = cur_r;
    } else if (target_res == 0u) {
        rt->ui.hires_pick_depth = 0u; /* 10bit */
        rt->ui.hires_pick_fmt = 0u;   /* 422 */
        rt->ui.hires_pick_rate = 2u;  /* 150M */
    } else {
        rt->ui.hires_pick_depth = 1u; /* 8bit */
        rt->ui.hires_pick_fmt = 1u;   /* 420 */
        rt->ui.hires_pick_rate = 2u;  /* 150M */
    }
    rt->ui.hires_modal_open = true;
    hires_sync_modal_popup(&rt->ui, rt, NULL);

    lv_obj_t *init_btn = (target_res == 2u)
        ? rt->ui.hires_fps_btns[rt->ui.hires_pick_fps & 1u]
        : rt->ui.hires_depth_btns[rt->ui.hires_pick_depth & 1u];
    if (init_btn) {
        set_focus_obj(&rt->ui, init_btn);
    }
    zvp_logf("[hires] modal open res=%u src=%s", (unsigned)target_res, src ? src : "?");
}

static void close_hires_modal(zvp_runtime_t *rt, bool restore_focus)
{
    if (!rt) return;
    uint8_t res = (rt->ui.hires_modal_res <= 2u) ? rt->ui.hires_modal_res : 0u;
    rt->ui.hires_modal_open = false;
    hires_sync_modal_popup(&rt->ui, rt, NULL);
    if (restore_focus) {
        uint32_t slot = (res == 0u) ? 1u : (res == 1u) ? 2u : 3u;
        if (rt->ui.hires_cat_btns[slot]) {
            set_focus_obj(&rt->ui, rt->ui.hires_cat_btns[slot]);
        }
    }
}

static void hires_pick_param(zvp_runtime_t *rt, uint8_t group, uint8_t idx, const char *src)
{
    if (!rt) return;
    uint8_t res = (rt->ui.hires_modal_res <= 2u) ? rt->ui.hires_modal_res : 0u;
    bool sup = false;
    if (group == 3u) sup = (res == 2u && idx <= 1u);
    else if (group == 0u) sup = hires_depth_supported(res, idx);
    else if (group == 1u) sup = hires_fmt_supported(res, idx);
    else if (group == 2u) sup = hires_rate_supported(res, idx);

    if (!sup) {
        const char *msg = (res == 0u)
            ? ZVP_TR("提示: 4.9K 1080p 仅支持 422 及 100/150/200M",
                     "Notice: 4.9K 1080p supports 422 & 100-200M", "4.9K 1080p chỉ hỗ trợ 422 100-200M")
            : ZVP_TR("提示: 4.9K 4K 目前仅支持 8bit 420 150M",
                     "Notice: 4K supports 8bit 420 150M only", "4K chỉ hỗ trợ 8bit 420 150M");
        hires_sync_modal_popup(&rt->ui, rt, msg);
        return;
    }

    const char *auto_msg = NULL;
    if (group == 3u) {
        rt->ui.hires_pick_fps = idx & 1u;
    } else if (group == 0u) {
        rt->ui.hires_pick_depth = idx & 1u;
        if (res == 2u && rt->ui.hires_pick_depth == 0u && rt->ui.hires_pick_fmt == 1u) {
            rt->ui.hires_pick_fmt = 0u;
            auto_msg = ZVP_TR("10bit 自动切为 422 (硬件不支持 10bit 420)",
                              "10bit auto-set 422 (10b 420 N/A)", "10bit tự chọn 422");
        }
    } else if (group == 1u) {
        rt->ui.hires_pick_fmt = idx & 1u;
        if (res == 2u && rt->ui.hires_pick_fmt == 1u && rt->ui.hires_pick_depth == 0u) {
            rt->ui.hires_pick_depth = 1u;
            auto_msg = ZVP_TR("420 自动切为 8bit (支持机内直接回放)",
                              "420 auto-set 8bit (In-cam playback OK)", "420 tự chọn 8bit");
        }
    } else if (group == 2u) {
        rt->ui.hires_pick_rate = (idx <= 3u) ? idx : 1u;
    }

    zvp_hires_mode_t target = hires_resolve_mode(res, rt->ui.hires_pick_depth, rt->ui.hires_pick_fmt, rt->ui.hires_pick_rate);
    if (target < ZVP_HIRES_MODE_COUNT) {
        if (res == 2u) {
            trigger_binning_combo_apply(rt, rt->ui.hires_pick_fps, target, src);
        } else {
            trigger_hires_select_mode(rt, target, src);
        }
        if (auto_msg) {
            hires_sync_modal_popup(&rt->ui, rt, auto_msg);
        }
    } else {
        hires_sync_modal_popup(&rt->ui, rt, auto_msg);
    }
}

static void trigger_opengate_select_mode(zvp_runtime_t *rt, zvp_opengate_mode_t mode, const char *src);

static void on_hires_cat_clicked(lv_event_t *e)
{
    uint32_t slot = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || slot >= 4u) return;
    set_focus_obj(&rt->ui, rt->ui.hires_cat_btns[slot]);
    if (slot == 0u) {
        trigger_hires_disable_all(rt, "touch");
    } else {
        uint8_t res = (slot == 1u) ? 0u : (slot == 2u) ? 1u : 2u;
        open_hires_modal(rt, res, "touch");
    }
}

static void on_hires_modal_backdrop_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    uint32_t force = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    if (force != 0u || lv_event_get_target_obj(e) == rt->ui.hires_modal_backdrop) {
        close_hires_modal(rt, true);
    }
}

static void on_hires_modal_opt_clicked(lv_event_t *e)
{
    uint32_t code = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    uint8_t group = (uint8_t)(code >> 8u);
    uint8_t idx = (uint8_t)(code & 0xFFu);
    lv_obj_t *btn = lv_event_get_target_obj(e);
    if (btn) set_focus_obj(&rt->ui, btn);
    hires_pick_param(rt, group, idx, "touch_modal");
}

static void on_hires_modal_ok_clicked(lv_event_t *e)
{
    (void)e;
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    uint8_t res = (rt->ui.hires_modal_res <= 2u) ? rt->ui.hires_modal_res : 0u;
    zvp_hires_mode_t target = hires_resolve_mode(res, rt->ui.hires_pick_depth, rt->ui.hires_pick_fmt, rt->ui.hires_pick_rate);
    if (target < ZVP_HIRES_MODE_COUNT) {
        if (res == 2u) {
            trigger_binning_combo_apply(rt, rt->ui.hires_pick_fps, target, "modal_ok");
        } else if (rt->hires.mode != target || hires_binning_active(rt)) {
            trigger_hires_select_mode(rt, target, "modal_ok");
        } else {
            ui_sync_camera_movie_spec(rt);
            zvp_ui_refresh(&rt->ui);
        }
    }
    close_hires_modal(rt, true);
}

static void trigger_opengate_select_mode(zvp_runtime_t *rt, zvp_opengate_mode_t mode, const char *src)
{
    if (!rt || (uint32_t)mode >= ZVP_OPENGATE_MODE_COUNT) return;
    int rc = zvp_opengate_set_mode(&rt->opengate, mode);
    if (rc == 0) {
        ui_sync_camera_movie_spec(rt);
        zvp_runtime_save_prefs();
    }
    zvp_logf("[opengate] select(%s) -> target=%u active=%u rc=%d m_sync=%d err=%u(%d) wr=%u msg=%s",
             src ? src : "?",
             (unsigned)mode,
             (unsigned)rt->opengate.mode,
             rc,
             (int)rt->movie_sync_rc,
             (unsigned)rt->opengate.last_err,
             (int)rt->opengate.last_err_site,
             (unsigned)rt->opengate.last_written,
             rt->opengate.status_msg);
    zvp_ui_refresh(&rt->ui);
}

static void on_opengate_opt_clicked(lv_event_t *e)
{
    uint32_t idx = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt || idx >= ZVP_OPENGATE_MODE_COUNT) return;
    set_focus_obj(&rt->ui, rt->ui.opengate_opt_btns[idx]);
    trigger_opengate_select_mode(rt, (zvp_opengate_mode_t)idx, "touch");
}

static void on_recovery_clicked(lv_event_t *e)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!rt) return;
    set_focus_obj(&rt->ui, lv_event_get_target_obj(e));
    trigger_recovery(rt, "touch");
}

/* ============================================================================
 * 界面构建：全透明底 + 左侧 164px 一级菜单 + 右侧 452px 大字大热区二级区
 * ========================================================================== */

static lv_obj_t *make_zoom_map_card(lv_obj_t *page,
                                    const char *title,
                                    lv_event_cb_t cb,
                                    lv_obj_t **out_badge,
                                    lv_obj_t **out_lbl)
{
    lv_obj_t *card = create_click_card(page, 430, 74);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(card, cb, LV_EVENT_CLICKED, NULL);
    make_label(card, title, &zvp_font_zh24, ZVP_COLOR_WHITE);

    lv_obj_t *badge = lv_obj_create(card);
    lv_obj_set_size(badge, 208, 44);
    style_mono_btn(badge);
    lv_obj_set_style_radius(badge, 6, 0);
    lv_obj_set_scrollbar_mode(badge, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(badge, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(badge, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(badge, cb, LV_EVENT_CLICKED, NULL);

    lv_obj_t *lbl = make_label(badge, "", &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_set_width(lbl, 192);
    lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(lbl);

    if (out_badge) *out_badge = badge;
    if (out_lbl) *out_lbl = lbl;
    return card;
}

static void build_zoom_lever_page(zvp_ui_t *ui, lv_obj_t *page)
{
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page, 12, 0);

    ui->btn_zoom_w_card = make_zoom_map_card(page,
                                             ZVP_TR("变焦拨杆 W 端", "Zoom Lever W", "Cần zoom W"),
                                             on_zoom_w_clicked,
                                             &ui->badge_zoom_w,
                                             &ui->lbl_zoom_w_badge);
    ui->btn_zoom_t_card = make_zoom_map_card(page,
                                             ZVP_TR("变焦拨杆 T 端", "Zoom Lever T", "Cần zoom T"),
                                             on_zoom_t_clicked,
                                             &ui->badge_zoom_t,
                                             &ui->lbl_zoom_t_badge);

    lv_obj_t *tip_card = create_card(page, 430, 108);
    lv_obj_set_flex_flow(tip_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(tip_card, 6, 0);
    make_label(tip_card,
               ZVP_TR("拍摄自定义键重映射说明", "Custom Lever Remap Notes", "Gán chức năng cho cần zoom"),
               &zvp_font_zh20, ZVP_COLOR_WHITE);
    lv_obj_t *lbl_tip = make_label(tip_card,
                                   ZVP_TR("拍摄态下按 W/T 拨杆将触发所选功能；\n回放界面默认保留原厂照片放大/缩略图（禁用除外）。",
                                          "Shooting remaps W/T to selected function;\nPlayback keeps native zoom unless Disabled.", "Khi chụp, W/T dùng chức năng đã chọn.\nKhi xem lại, W/T vẫn zoom trừ khi đã tắt cần."),
                                   &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    lv_obj_set_width(lbl_tip, 404);
}

static void build_settings_page(zvp_ui_t *ui, lv_obj_t *page)
{
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page, 8, 0);
    lv_obj_set_scrollbar_mode(page, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(page, LV_OBJ_FLAG_SCROLLABLE);

    /* 1. C1 唤醒按键切换整行可点大卡片 */
    ui->btn_c1_mode = create_click_card(page, 430, 78);
    lv_obj_set_flex_flow(ui->btn_c1_mode, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->btn_c1_mode, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(ui->btn_c1_mode, on_c1_mode_focus_clicked, LV_EVENT_CLICKED, NULL);
    make_label(ui->btn_c1_mode, ZVP_TR("C1 按键唤醒", "C1 Hotkey", "Phím C1"), &zvp_font_zh24, ZVP_COLOR_WHITE);

    ui->badge_c1_mode = make_state_badge(ui->btn_c1_mode, 162, 48, ZVP_TR("短按独占", "Short", "Nhấn ngắn"), &ui->lbl_c1_mode);
    lv_obj_add_flag(ui->badge_c1_mode, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->badge_c1_mode, on_c1_badge_clicked, LV_EVENT_CLICKED, NULL);

    /* 2. 屏幕翻转自适应整行可点大卡片 */
    ui->btn_flip_card = create_click_card(page, 430, 82);
    lv_obj_set_flex_flow(ui->btn_flip_card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->btn_flip_card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(ui->btn_flip_card, on_flip_card_focus_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *flip_txt = lv_obj_create(ui->btn_flip_card);
    lv_obj_remove_style_all(flip_txt);
    lv_obj_set_size(flip_txt, 274, 60);
    lv_obj_set_flex_flow(flip_txt, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(flip_txt, 2, 0);
    lv_obj_clear_flag(flip_txt, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(flip_txt, LV_OBJ_FLAG_SCROLLABLE);
    make_label(flip_txt, ZVP_TR("屏幕翻转自适应", "Auto Screen Flip", "Tự xoay màn hình"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    ui->lbl_flip_state = make_label(flip_txt, ZVP_TR("自动跟随 · 正向", "Auto · Normal", "Tự động · Bình thường"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);

    ui->badge_auto_flip = make_state_badge(ui->btn_flip_card, 114, 48, ZVP_TR("已开启", "ON", "Bật"), &ui->lbl_auto_flip_badge);
    lv_obj_add_flag(ui->badge_auto_flip, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->badge_auto_flip, on_flip_badge_clicked, LV_EVENT_CLICKED, NULL);

    /* 3. 原厂 MENU 主菜单与 Fn 菜单全界面触控 (MTF2) */
    ui->btn_native_touch = create_click_card(page, 430, 82);
    lv_obj_set_flex_flow(ui->btn_native_touch, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->btn_native_touch, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(ui->btn_native_touch, on_native_touch_card_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *mtf_txt = lv_obj_create(ui->btn_native_touch);
    lv_obj_remove_style_all(mtf_txt);
    lv_obj_set_size(mtf_txt, 274, 60);
    lv_obj_set_flex_flow(mtf_txt, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(mtf_txt, 2, 0);
    lv_obj_clear_flag(mtf_txt, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(mtf_txt, LV_OBJ_FLAG_SCROLLABLE);
    make_label(mtf_txt, ZVP_TR("原厂菜单/Fn触控", "Menu/Fn Touch", "Cảm ứng Menu/Fn"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    ui->lbl_native_touch_state = make_label(mtf_txt, ZVP_TR("主菜单·弹窗·Fn 全触控", "Menu · Popups · Fn Touch", "Chạm menu, danh sách và Fn"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);

    ui->badge_native_touch = make_state_badge(ui->btn_native_touch, 114, 48, ZVP_TR("已开启", "ON", "Bật"), &ui->lbl_native_touch_badge);
    lv_obj_add_flag(ui->badge_native_touch, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->badge_native_touch, on_native_touch_badge_clicked, LV_EVENT_CLICKED, NULL);

    /* 4. 取景调色盘悬浮窗总开关卡片 */
    ui->btn_palette_card = create_click_card(page, 430, 82);
    lv_obj_set_flex_flow(ui->btn_palette_card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->btn_palette_card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(ui->btn_palette_card, on_palette_card_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *pal_txt = lv_obj_create(ui->btn_palette_card);
    lv_obj_remove_style_all(pal_txt);
    lv_obj_set_size(pal_txt, 274, 60);
    lv_obj_set_flex_flow(pal_txt, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(pal_txt, 2, 0);
    lv_obj_clear_flag(pal_txt, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(pal_txt, LV_OBJ_FLAG_SCROLLABLE);
    make_label(pal_txt, ZVP_TR("取景调色盘悬浮窗", "Live Color Pad", "Bảng chỉnh màu"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    ui->lbl_palette_state = make_label(pal_txt, ZVP_TR("左下角常驻 · 调色盘/白平衡", "Bottom-left float · Style/WB", "Góc dưới trái · Tông/WB"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);

    ui->badge_palette = make_state_badge(ui->btn_palette_card, 114, 48, ZVP_TR("已关闭", "OFF", "Tắt"), &ui->lbl_palette_badge);
    lv_obj_add_flag(ui->badge_palette, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->badge_palette, on_palette_badge_clicked, LV_EVENT_CLICKED, NULL);

    /* 5. 5GHz Wi-Fi（固定中国地区 XR76/143）开关卡片 */
    ui->btn_wifi_card = create_click_card(page, 430, 82);
    lv_obj_set_flex_flow(ui->btn_wifi_card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->btn_wifi_card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(ui->btn_wifi_card, on_wifi_card_focus_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *wifi_txt = lv_obj_create(ui->btn_wifi_card);
    lv_obj_remove_style_all(wifi_txt);
    lv_obj_set_size(wifi_txt, 274, 60);
    lv_obj_set_flex_flow(wifi_txt, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(wifi_txt, 2, 0);
    lv_obj_clear_flag(wifi_txt, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(wifi_txt, LV_OBJ_FLAG_SCROLLABLE);
    make_label(wifi_txt, ZVP_TR("5GHz Wi-Fi (中国区)", "5GHz Wi-Fi (CN)", "Wi-Fi 5GHz (CN)"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    ui->lbl_wifi_status = make_label(wifi_txt, ZVP_TR("待机 (原厂 2.4GHz)", "Standby (Stock 2.4GHz)", "Chờ (2.4GHz gốc)"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);

    ui->badge_wifi5g = make_state_badge(ui->btn_wifi_card, 114, 48, ZVP_TR("已关闭", "OFF", "Tắt"), &ui->lbl_wifi5g_badge);
    lv_obj_add_flag(ui->badge_wifi5g, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->badge_wifi5g, on_wifi_badge_clicked, LV_EVENT_CLICKED, NULL);

    /* 6. 安全复位大卡片 */
    lv_obj_t *rec_card = create_card(page, 430, 116);
    lv_obj_set_flex_flow(rec_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(rec_card, 6, 0);

    ui->btn_recovery = lv_button_create(rec_card);
    lv_obj_set_size(ui->btn_recovery, 400, 62);
    style_mono_btn(ui->btn_recovery);
    lv_obj_add_event_cb(ui->btn_recovery, on_recovery_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *rec_btn_lbl = make_label(ui->btn_recovery, ZVP_TR("安全复位 (全量恢复默认)", "Safe Reset (Restore Defaults)", "Đặt lại về mặc định"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    lv_obj_center(rec_btn_lbl);

    ui->lbl_recovery = make_label(rec_card, ZVP_TR("就绪", "Ready", "Sẵn sàng"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);

    /* 5. 卡控熔断门禁简况与开源声明 */
    ui->lbl_gate_info = make_label(page, ZVP_TR("卡控: 已插卡激活 · B:/ZVP_OFF 可禁用", "SD Gate: Active · B:/ZVP_OFF disables", "Thẻ đang bật · B:/ZVP_OFF để tắt"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    make_label(page, ZVP_TR("免费开源 · 严禁倒卖", "Free & Open Source · Not for Resale", "Mã nguồn mở miễn phí · Cấm bán lại"), &zvp_font_zh18, ZVP_COLOR_WHITE);
}

static void build_custom_shutter_page(zvp_ui_t *ui, lv_obj_t *page)
{
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page, 10, 0);

    /* 1. 自定义快门音总开关 (430x88) */
    ui->btn_shutter_enable = create_click_card(page, 430, 88);
    lv_obj_set_flex_flow(ui->btn_shutter_enable, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->btn_shutter_enable, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(ui->btn_shutter_enable, on_shutter_focus_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *sh_txt = lv_obj_create(ui->btn_shutter_enable);
    lv_obj_remove_style_all(sh_txt);
    lv_obj_set_size(sh_txt, 274, 64);
    lv_obj_set_flex_flow(sh_txt, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(sh_txt, 4, 0);
    lv_obj_clear_flag(sh_txt, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(sh_txt, LV_OBJ_FLAG_SCROLLABLE);
    make_label(sh_txt, ZVP_TR("自定义快门音", "Shutter Sound", "Âm màn trập"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    ui->lbl_shutter_status = make_label(sh_txt, ZVP_TR("已关闭", "OFF", "Tắt"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);

    ui->badge_shutter_enable = make_state_badge(ui->btn_shutter_enable, 114, 52, ZVP_TR("已关闭", "OFF", "Tắt"), &ui->lbl_shutter_badge);
    lv_obj_add_flag(ui->badge_shutter_enable, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->badge_shutter_enable, on_shutter_badge_clicked, LV_EVENT_CLICKED, NULL);

    /* 2. 左上角小悬浮窗开关 (430x80) */
    ui->btn_mini_enable = create_click_card(page, 430, 80);
    lv_obj_set_flex_flow(ui->btn_mini_enable, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->btn_mini_enable, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(ui->btn_mini_enable, on_mini_focus_clicked, LV_EVENT_CLICKED, NULL);
    make_label(ui->btn_mini_enable, ZVP_TR("拍摄界面小悬浮窗", "Live View Mini Bar", "Thanh âm khi chụp"), &zvp_font_zh24, ZVP_COLOR_WHITE);

    ui->badge_mini_enable = make_state_badge(ui->btn_mini_enable, 114, 50, ZVP_TR("已关闭", "OFF", "Tắt"), &ui->lbl_mini_badge);
    lv_obj_add_flag(ui->badge_mini_enable, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->badge_mini_enable, on_mini_badge_clicked, LV_EVENT_CLICKED, NULL);

    /* 3. 快门音频选择卡片 (430x154) */
    ui->btn_sound_card = create_card(page, 430, 154);
    lv_obj_set_flex_flow(ui->btn_sound_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ui->btn_sound_card, 8, 0);

    make_label(ui->btn_sound_card, ZVP_TR("快门音频选择", "Select Sound", "Chọn âm"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    ui->lbl_sound_src = make_label(ui->btn_sound_card,
                                   ZVP_TR("内置预设 · SD卡目录: PRIVATE/M4ROOT/GENERAL/SOUNDS",
                                          "Built-in · SD: PRIVATE/M4ROOT/GENERAL/SOUNDS", "Có sẵn · SD: PRIVATE/M4ROOT/GENERAL/SOUNDS"),
                                   &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);

    lv_obj_t *sel_row = lv_obj_create(ui->btn_sound_card);
    lv_obj_remove_style_all(sel_row);
    lv_obj_set_size(sel_row, 400, 60);
    lv_obj_set_flex_flow(sel_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(sel_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(sel_row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(sel_row, LV_OBJ_FLAG_SCROLLABLE);

    ui->btn_sound_prev = lv_button_create(sel_row);
    lv_obj_set_size(ui->btn_sound_prev, 62, 54);
    style_mono_btn(ui->btn_sound_prev);
    lv_obj_add_event_cb(ui->btn_sound_prev, on_sound_prev_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lbl_prev = make_label(ui->btn_sound_prev, "<", &zvp_font_zh24, ZVP_COLOR_WHITE);
    lv_obj_center(lbl_prev);

    ui->lbl_sound_name = make_label(sel_row, ZVP_TR("内置: 苏哈", "Built-in: Suha", "Có sẵn: Suha"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    lv_obj_set_width(ui->lbl_sound_name, 260);
    lv_label_set_long_mode(ui->lbl_sound_name, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(ui->lbl_sound_name, LV_TEXT_ALIGN_CENTER, 0);

    ui->btn_sound_next = lv_button_create(sel_row);
    lv_obj_set_size(ui->btn_sound_next, 62, 54);
    style_mono_btn(ui->btn_sound_next);
    lv_obj_add_event_cb(ui->btn_sound_next, on_sound_next_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lbl_next = make_label(ui->btn_sound_next, ">", &zvp_font_zh24, ZVP_COLOR_WHITE);
    lv_obj_center(lbl_next);

    /* 4. 试听播放大按钮 (430x88) */
    ui->btn_sound_test = create_click_card(page, 430, 88);
    lv_obj_set_flex_flow(ui->btn_sound_test, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ui->btn_sound_test, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(ui->btn_sound_test, 4, 0);
    lv_obj_add_event_cb(ui->btn_sound_test, on_sound_test_clicked, LV_EVENT_CLICKED, NULL);
    make_label(ui->btn_sound_test, ZVP_TR("试听当前快门音", "Preview Sound", "Nghe thử"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    ui->lbl_sound_test = make_label(ui->btn_sound_test, ZVP_TR("点击或按 OK 立即播放", "Tap or press OK to play", "Chạm hoặc nhấn OK để nghe"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
}

static void build_mini_widget(zvp_ui_t *ui, lv_obj_t *parent)
{
    ui->mini_win = lv_obj_create(parent);
    lv_obj_set_pos(ui->mini_win, ZVP_MINI_WIDGET_X, ZVP_MINI_WIDGET_Y);
    lv_obj_set_size(ui->mini_win, ZVP_MINI_WIDGET_W, ZVP_MINI_WIDGET_H);
    lv_obj_set_style_bg_color(ui->mini_win, ZVP_COLOR_BG_BLACK, 0);
    lv_obj_set_style_bg_opa(ui->mini_win, 165, 0);
    lv_obj_set_style_border_color(ui->mini_win, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_border_width(ui->mini_win, 1, 0);
    lv_obj_set_style_border_opa(ui->mini_win, 180, 0);
    lv_obj_set_style_radius(ui->mini_win, 10, 0);
    lv_obj_set_style_shadow_width(ui->mini_win, 0, 0);
    lv_obj_set_style_pad_all(ui->mini_win, 4, 0);
    lv_obj_set_style_pad_column(ui->mini_win, 4, 0);
    lv_obj_set_flex_flow(ui->mini_win, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->mini_win, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollbar_mode(ui->mini_win, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(ui->mini_win, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(ui->mini_win, LV_OBJ_FLAG_CLICKABLE);

    ui->btn_mini_prev = lv_button_create(ui->mini_win);
    lv_obj_set_size(ui->btn_mini_prev, 38, 36);
    style_mono_btn(ui->btn_mini_prev);
    lv_obj_add_event_cb(ui->btn_mini_prev, on_sound_prev_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *mp_lbl = make_label(ui->btn_mini_prev, "<", &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_center(mp_lbl);

    ui->btn_mini_play = lv_button_create(ui->mini_win);
    lv_obj_set_size(ui->btn_mini_play, 154, 36);
    style_mono_btn(ui->btn_mini_play);
    lv_obj_set_style_pad_hor(ui->btn_mini_play, 4, 0);
    lv_obj_add_event_cb(ui->btn_mini_play, on_sound_test_clicked, LV_EVENT_CLICKED, NULL);
    ui->lbl_mini_play = make_label(ui->btn_mini_play, ZVP_TR("播放", "Play", "Phát"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_set_width(ui->lbl_mini_play, 144);
    lv_label_set_long_mode(ui->lbl_mini_play, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(ui->lbl_mini_play, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(ui->lbl_mini_play);

    ui->btn_mini_next = lv_button_create(ui->mini_win);
    lv_obj_set_size(ui->btn_mini_next, 38, 36);
    style_mono_btn(ui->btn_mini_next);
    lv_obj_add_event_cb(ui->btn_mini_next, on_sound_next_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *mn_lbl = make_label(ui->btn_mini_next, ">", &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_center(mn_lbl);

    lv_obj_add_flag(ui->mini_win, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *make_aspect_overlay_rect(lv_obj_t *parent, lv_color_t color, uint8_t bg_opa);

static void build_palette_widgets(zvp_ui_t *ui, lv_obj_t *parent)
{
    /* 1. 左下角大尺寸高通透双模式调色盘悬浮窗 (216x254, 75%透明 bg_opa=64, 距 52px 底栏留 8px) */
    ui->pal_win = lv_obj_create(parent);
    lv_obj_set_pos(ui->pal_win, ZVP_PAL_WIN_X, ZVP_PAL_WIN_Y);
    lv_obj_set_size(ui->pal_win, ZVP_PAL_WIN_W, ZVP_PAL_WIN_H);
    lv_obj_set_style_bg_color(ui->pal_win, ZVP_COLOR_BG_BLACK, 0);
    lv_obj_set_style_bg_opa(ui->pal_win, 64, 0);
    lv_obj_set_style_border_color(ui->pal_win, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_border_width(ui->pal_win, 1, 0);
    lv_obj_set_style_border_opa(ui->pal_win, 145, 0);
    lv_obj_set_style_radius(ui->pal_win, 10, 0);
    lv_obj_set_style_shadow_width(ui->pal_win, 0, 0);
    lv_obj_set_style_pad_all(ui->pal_win, 0, 0);
    lv_obj_set_scrollbar_mode(ui->pal_win, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(ui->pal_win, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(ui->pal_win, LV_OBJ_FLAG_CLICKABLE);

    /* 顶栏单行大尺寸 3 按钮: [调色盘/白平衡] [滤镜名称] [↺] (内宽 214px, 高度 38px, 零底部死区并扩充热区) */
    ui->btn_pal_mode = lv_button_create(ui->pal_win);
    lv_obj_set_pos(ui->btn_pal_mode, 2, 2);
    lv_obj_set_size(ui->btn_pal_mode, 80, 38);
    style_mono_btn(ui->btn_pal_mode);
    lv_obj_set_style_radius(ui->btn_pal_mode, 7, 0);
    lv_obj_set_style_pad_all(ui->btn_pal_mode, 0, 0);
    lv_obj_set_ext_click_area(ui->btn_pal_mode, 3);
    lv_obj_add_event_cb(ui->btn_pal_mode, on_pal_mode_clicked, LV_EVENT_CLICKED, NULL);
    ui->lbl_pal_mode = make_label(ui->btn_pal_mode, ZVP_TR("调色盘", "Style", "Tông"), &zvp_font_zh20, ZVP_COLOR_WHITE);
    lv_obj_center(ui->lbl_pal_mode);

    ui->btn_pal_filter = lv_button_create(ui->pal_win);
    lv_obj_set_pos(ui->btn_pal_filter, 84, 2);
    lv_obj_set_size(ui->btn_pal_filter, 92, 38);
    style_mono_btn(ui->btn_pal_filter);
    lv_obj_set_style_radius(ui->btn_pal_filter, 7, 0);
    lv_obj_set_style_pad_hor(ui->btn_pal_filter, 3, 0);
    lv_obj_set_style_pad_ver(ui->btn_pal_filter, 0, 0);
    lv_obj_set_ext_click_area(ui->btn_pal_filter, 3);
    lv_obj_add_event_cb(ui->btn_pal_filter, on_pal_filter_clicked, LV_EVENT_CLICKED, NULL);
    ui->lbl_pal_filter = make_label(ui->btn_pal_filter, ZVP_TR("原厂", "Stock", "Gốc"), &zvp_font_zh20, ZVP_COLOR_WHITE);
    lv_obj_set_width(ui->lbl_pal_filter, 86);
    lv_label_set_long_mode(ui->lbl_pal_filter, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(ui->lbl_pal_filter, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(ui->lbl_pal_filter);

    ui->btn_pal_reset = lv_button_create(ui->pal_win);
    lv_obj_set_pos(ui->btn_pal_reset, 178, 2);
    lv_obj_set_size(ui->btn_pal_reset, 34, 38);
    style_mono_btn(ui->btn_pal_reset);
    lv_obj_set_style_radius(ui->btn_pal_reset, 7, 0);
    lv_obj_set_style_pad_all(ui->btn_pal_reset, 0, 0);
    lv_obj_set_ext_click_area(ui->btn_pal_reset, 3);
    lv_obj_add_event_cb(ui->btn_pal_reset, on_pal_reset_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *rst_ico = make_label(ui->btn_pal_reset, "\xee\x80\x87", &zvp_font_lut_icons, ZVP_COLOR_WHITE);
    lv_obj_center(rst_ico);

    /* 下方 206x206 二维触控调色盘方格（内区 204x204，紧贴顶栏留 4px 视觉隔离） */
    ui->pal_box = lv_obj_create(ui->pal_win);
    lv_obj_set_pos(ui->pal_box, 4, 44);
    lv_obj_set_size(ui->pal_box, ZVP_PAL_PAD_SIZE, ZVP_PAL_PAD_SIZE);
    lv_obj_set_style_bg_opa(ui->pal_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(ui->pal_box, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_border_width(ui->pal_box, 1, 0);
    lv_obj_set_style_border_opa(ui->pal_box, 115, 0);
    lv_obj_set_style_radius(ui->pal_box, 0, 0);
    lv_obj_set_style_pad_all(ui->pal_box, 0, 0);
    lv_obj_set_scrollbar_mode(ui->pal_box, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(ui->pal_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ui->pal_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->pal_box, on_pal_box_event, LV_EVENT_ALL, NULL);

    /* 四象限轻薄通透底色块 (4 x 102x102, bg_opa=34 透过取景色彩) */
    int32_t inner = ZVP_PAL_PAD_SIZE - 2; /* 204 */
    int32_t half = inner / 2;             /* 102 */
    int16_t k_qx[4] = { 0, (int16_t)half, 0, (int16_t)half };
    int16_t k_qy[4] = { 0, 0, (int16_t)half, (int16_t)half };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *q = lv_obj_create(ui->pal_box);
        lv_obj_remove_style_all(q);
        lv_obj_set_pos(q, k_qx[i], k_qy[i]);
        lv_obj_set_size(q, half, half);
        lv_obj_set_style_bg_color(q, ZVP_COLOR_WHITE, 0);
        lv_obj_set_style_bg_opa(q, 34, 0);
        lv_obj_clear_flag(q, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        ui->pal_quads[i] = q;
    }

    /* 均匀 6x6 细网格 (204 / 6 = 34px) 与静态中心十字参考线 */
    static const int16_t k_grid_pos[4] = { 34, 68, 136, 170 };
    for (int i = 0; i < 4; i++) {
        lv_obj_t *gv = make_aspect_overlay_rect(ui->pal_box, ZVP_COLOR_WHITE, 38);
        lv_obj_set_pos(gv, k_grid_pos[i], 0);
        lv_obj_set_size(gv, 1, inner);
        lv_obj_clear_flag(gv, LV_OBJ_FLAG_HIDDEN);

        lv_obj_t *gh = make_aspect_overlay_rect(ui->pal_box, ZVP_COLOR_WHITE, 38);
        lv_obj_set_pos(gh, 0, k_grid_pos[i]);
        lv_obj_set_size(gh, inner, 1);
        lv_obj_clear_flag(gh, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_t *cv = make_aspect_overlay_rect(ui->pal_box, ZVP_COLOR_WHITE, 125);
    lv_obj_set_pos(cv, half, 0);
    lv_obj_set_size(cv, 1, inner);
    lv_obj_clear_flag(cv, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *ch = make_aspect_overlay_rect(ui->pal_box, ZVP_COLOR_WHITE, 125);
    lv_obj_set_pos(ch, 0, half);
    lv_obj_set_size(ch, inner, 1);
    lv_obj_clear_flag(ch, LV_OBJ_FLAG_HIDDEN);

    /* 四向边缘简标: 上/下/左/右 */
    ui->pal_axis_lbls[0] = make_label(ui->pal_box, ZVP_TR("亮", "L", "S"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_set_style_text_opa(ui->pal_axis_lbls[0], 195, 0);
    lv_obj_align(ui->pal_axis_lbls[0], LV_ALIGN_TOP_MID, 0, 2);

    ui->pal_axis_lbls[1] = make_label(ui->pal_box, ZVP_TR("暗", "D", "T"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_set_style_text_opa(ui->pal_axis_lbls[1], 195, 0);
    lv_obj_align(ui->pal_axis_lbls[1], LV_ALIGN_BOTTOM_MID, 0, -2);

    ui->pal_axis_lbls[2] = make_label(ui->pal_box, ZVP_TR("冷", "C", "L"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_set_style_text_opa(ui->pal_axis_lbls[2], 195, 0);
    lv_obj_align(ui->pal_axis_lbls[2], LV_ALIGN_LEFT_MID, 5, 0);

    ui->pal_axis_lbls[3] = make_label(ui->pal_box, ZVP_TR("暖", "W", "Ấ"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_set_style_text_opa(ui->pal_axis_lbls[3], 195, 0);
    lv_obj_align(ui->pal_axis_lbls[3], LV_ALIGN_RIGHT_MID, -5, 0);

    /* 16x16 高对比白圆点滑块（拖动仅触发 16x16 微小脏区刷新） */
    ui->pal_line_h = NULL;
    ui->pal_line_v = NULL;
    ui->pal_dot = lv_obj_create(ui->pal_box);
    lv_obj_remove_style_all(ui->pal_dot);
    lv_obj_set_size(ui->pal_dot, 16, 16);
    lv_obj_set_pos(ui->pal_dot, half - 8, half - 8);
    lv_obj_set_style_bg_color(ui->pal_dot, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_bg_opa(ui->pal_dot, 255, 0);
    lv_obj_set_style_border_color(ui->pal_dot, ZVP_COLOR_BG_BLACK, 0);
    lv_obj_set_style_border_width(ui->pal_dot, 2, 0);
    lv_obj_set_style_radius(ui->pal_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_clear_flag(ui->pal_dot, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_add_flag(ui->pal_win, LV_OBJ_FLAG_HIDDEN);

    /* 2. 双击中间滤镜名称弹出的快捷滤镜列表浮窗 */
    ui->pal_picker_win = lv_obj_create(parent);
    lv_obj_set_pos(ui->pal_picker_win, ZVP_PAL_PICKER_X, ZVP_PAL_PICKER_Y);
    lv_obj_set_size(ui->pal_picker_win, ZVP_PAL_PICKER_W, ZVP_PAL_PICKER_H);
    lv_obj_set_style_bg_color(ui->pal_picker_win, ZVP_COLOR_BG_BLACK, 0);
    lv_obj_set_style_bg_opa(ui->pal_picker_win, 140, 0);
    lv_obj_set_style_border_color(ui->pal_picker_win, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_border_width(ui->pal_picker_win, 1, 0);
    lv_obj_set_style_border_opa(ui->pal_picker_win, 185, 0);
    lv_obj_set_style_radius(ui->pal_picker_win, 8, 0);
    lv_obj_set_style_shadow_width(ui->pal_picker_win, 0, 0);
    lv_obj_set_style_pad_all(ui->pal_picker_win, 5, 0);
    lv_obj_set_style_pad_row(ui->pal_picker_win, 4, 0);
    lv_obj_set_flex_flow(ui->pal_picker_win, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(ui->pal_picker_win, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(ui->pal_picker_win, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(ui->pal_picker_win, LV_OBJ_FLAG_CLICKABLE);

    for (uint32_t i = 0u; i < ZVP_LUT_NUM_SLOTS; i++) {
        lv_obj_t *pb = lv_button_create(ui->pal_picker_win);
        lv_obj_set_size(pb, ZVP_PAL_PICKER_W - 12, 32);
        style_mono_btn(pb);
        lv_obj_set_style_radius(pb, 6, 0);
        lv_obj_set_style_pad_hor(pb, 6, 0);
        lv_obj_set_style_pad_ver(pb, 0, 0);
        lv_obj_add_event_cb(pb, on_pal_picker_item_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        lv_obj_t *pl = make_label(pb, "LUT", &zvp_font_zh20, ZVP_COLOR_WHITE);
        lv_obj_set_width(pl, ZVP_PAL_PICKER_W - 24);
        lv_label_set_long_mode(pl, LV_LABEL_LONG_CLIP);
        lv_obj_align(pl, LV_ALIGN_LEFT_MID, 0, 0);
        ui->pal_picker_btns[i] = pb;
    }

    lv_obj_add_flag(ui->pal_picker_win, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *make_aspect_overlay_rect(lv_obj_t *parent, lv_color_t color, uint8_t bg_opa)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_style_bg_color(obj, color, 0);
    lv_obj_set_style_bg_opa(obj, bg_opa, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    return obj;
}

static void build_aspect_overlay(zvp_ui_t *ui, lv_obj_t *parent)
{
    ui->aspect_layer = lv_obj_create(parent);
    lv_obj_remove_style_all(ui->aspect_layer);
    lv_obj_set_pos(ui->aspect_layer, 0, 0);
    lv_obj_set_size(ui->aspect_layer, ZVP_SCREEN_WIDTH, ZVP_SCREEN_HEIGHT);
    lv_obj_set_style_bg_opa(ui->aspect_layer, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(ui->aspect_layer, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(ui->aspect_layer, LV_OBJ_FLAG_SCROLLABLE);

    for (int i = 0; i < 4; ++i) {
        ui->aspect_bars[i] = make_aspect_overlay_rect(ui->aspect_layer, ZVP_COLOR_BG_BLACK, 115);
    }

    ui->aspect_frame_box = lv_obj_create(ui->aspect_layer);
    lv_obj_remove_style_all(ui->aspect_frame_box);
    lv_obj_set_style_bg_opa(ui->aspect_frame_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(ui->aspect_frame_box, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_border_width(ui->aspect_frame_box, 1, 0);
    lv_obj_set_style_border_opa(ui->aspect_frame_box, 180, 0);
    lv_obj_set_style_radius(ui->aspect_frame_box, 0, 0);
    lv_obj_clear_flag(ui->aspect_frame_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(ui->aspect_frame_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ui->aspect_frame_box, LV_OBJ_FLAG_HIDDEN);

    for (int i = 0; i < 4; ++i) {
        ui->aspect_thirds[i] = make_aspect_overlay_rect(ui->aspect_layer, ZVP_COLOR_WHITE, 120);
    }

    lv_obj_add_flag(ui->aspect_layer, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_background(ui->aspect_layer);
}

static lv_obj_t *make_aspect_opt_btn(lv_obj_t *parent, const char *title, const char *init_val, lv_obj_t **out_lbl)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, 128, 98);
    style_mono_btn(btn);
    lv_obj_set_style_pad_hor(btn, 6, 0);
    lv_obj_set_style_pad_ver(btn, 10, 0);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(btn, 6, 0);

    make_label(btn, title, &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    lv_obj_t *val = make_label(btn, init_val, &zvp_font_zh24, ZVP_COLOR_WHITE);
    if (out_lbl) {
        *out_lbl = val;
    }
    return btn;
}

static void build_aspect_page(zvp_ui_t *ui, lv_obj_t *page)
{
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page, 10, 0);

    /* 1. 纵横比参考遮罩总开关 (430x84) */
    ui->btn_aspect_enable = create_click_card(page, 430, 84);
    lv_obj_set_flex_flow(ui->btn_aspect_enable, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->btn_aspect_enable, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(ui->btn_aspect_enable, on_aspect_focus_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *txt_box = lv_obj_create(ui->btn_aspect_enable);
    lv_obj_remove_style_all(txt_box);
    lv_obj_set_size(txt_box, 274, 62);
    lv_obj_set_flex_flow(txt_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(txt_box, 3, 0);
    lv_obj_clear_flag(txt_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(txt_box, LV_OBJ_FLAG_SCROLLABLE);
    make_label(txt_box, ZVP_TR("纵横比取景遮罩", "Aspect Frame Mask", "Khung bố cục"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    ui->lbl_aspect_status = make_label(txt_box, ZVP_TR("已关闭 · 仅实时取景参考", "OFF · Live View guide only", "Tắt · Chỉ hiện khi ngắm"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);

    ui->badge_aspect_enable = make_state_badge(ui->btn_aspect_enable, 114, 52, ZVP_TR("已关闭", "OFF", "Tắt"), &ui->lbl_aspect_badge);
    lv_obj_add_flag(ui->badge_aspect_enable, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->badge_aspect_enable, on_aspect_badge_clicked, LV_EVENT_CLICKED, NULL);

    /* 2. 12 档构图纵横比 4x3 触控网格 (430x210) */
    lv_obj_t *grid_card = create_card(page, 430, 210);
    lv_obj_set_style_pad_ver(grid_card, 11, 0);
    ui->aspect_grid = lv_obj_create(grid_card);
    lv_obj_remove_style_all(ui->aspect_grid);
    lv_obj_set_size(ui->aspect_grid, 402, 188);
    lv_obj_set_flex_flow(ui->aspect_grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(ui->aspect_grid, 8, 0);
    lv_obj_set_style_pad_column(ui->aspect_grid, 8, 0);
    lv_obj_clear_flag(ui->aspect_grid, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(ui->aspect_grid, LV_OBJ_FLAG_SCROLLABLE);

    size_t cnt = 0;
    const zvp_aspect_preset_t *presets = zvp_aspect_get_presets(&cnt);
    for (size_t i = 0; i < cnt && i < ZVP_ASPECT_PRESET_COUNT; ++i) {
        lv_obj_t *btn = lv_button_create(ui->aspect_grid);
        lv_obj_set_size(btn, 94, 56);
        style_mono_btn(btn);
        lv_obj_add_event_cb(btn, on_aspect_preset_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        lv_obj_t *lbl = make_label(btn, presets[i].label, &zvp_font_zh24, ZVP_COLOR_WHITE);
        lv_obj_center(lbl);
        ui->aspect_btns[i] = btn;
    }

    /* 3. 遮罩外观 / 辅助线 / 屏幕基准三项调节卡 (430x126) */
    lv_obj_t *opt_card = create_card(page, 430, 126);
    lv_obj_set_style_pad_ver(opt_card, 13, 0);
    lv_obj_t *opt_row = lv_obj_create(opt_card);
    lv_obj_remove_style_all(opt_row);
    lv_obj_set_size(opt_row, 402, 100);
    lv_obj_set_flex_flow(opt_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(opt_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(opt_row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(opt_row, LV_OBJ_FLAG_SCROLLABLE);

    ui->btn_aspect_style = make_aspect_opt_btn(opt_row, ZVP_TR("遮罩浓度", "Mask Dim", "Độ tối"), ZVP_TR("45%压暗", "45% Dim", "Tối 45%"), &ui->lbl_aspect_style);
    lv_obj_add_event_cb(ui->btn_aspect_style, on_aspect_style_clicked, LV_EVENT_CLICKED, NULL);

    ui->btn_aspect_guide = make_aspect_opt_btn(opt_row, ZVP_TR("参考辅助线", "Guides", "Đường kẻ"), ZVP_TR("构图框线", "Frame", "Viền"), &ui->lbl_aspect_guide);
    lv_obj_add_event_cb(ui->btn_aspect_guide, on_aspect_guide_clicked, LV_EVENT_CLICKED, NULL);

    ui->btn_aspect_par = make_aspect_opt_btn(opt_row, ZVP_TR("取景基准", "View Area", "Vùng ngắm"), ZVP_TR("自动跟画面", "Auto Frame", "Tự động"), &ui->lbl_aspect_par);
    lv_obj_add_event_cb(ui->btn_aspect_par, on_aspect_par_clicked, LV_EVENT_CLICKED, NULL);
}

static lv_obj_t *make_craw_action_btn(lv_obj_t *parent, const char *title,
                                      const char *init_sub, lv_obj_t **out_sub)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, 128, 88);
    style_mono_btn(btn);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(btn, 4, 0);

    make_label(btn, title, &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_t *sub = make_label(btn, init_sub, &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    if (out_sub) {
        *out_sub = sub;
    }
    return btn;
}

static void build_craw_page(zvp_ui_t *ui, lv_obj_t *page)
{
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page, 10, 0);

    /* 1. 2K cRAW 模式总开关卡片 (430x92) */
    ui->btn_craw_mode = create_click_card(page, 430, 92);
    lv_obj_set_flex_flow(ui->btn_craw_mode, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->btn_craw_mode, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(ui->btn_craw_mode, on_craw_mode_focus_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *txt_box = lv_obj_create(ui->btn_craw_mode);
    lv_obj_remove_style_all(txt_box);
    lv_obj_set_size(txt_box, 274, 66);
    lv_obj_set_flex_flow(txt_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(txt_box, 4, 0);
    lv_obj_clear_flag(txt_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(txt_box, LV_OBJ_FLAG_SCROLLABLE);
    make_label(txt_box, ZVP_TR("2K cRAW 纯内存", "2K cRAW In-Memory", "2K cRAW trong RAM"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    ui->lbl_craw_mode_desc = make_label(txt_box, ZVP_TR("未挂载 · 原厂流程", "Unmounted · Stock Flow", "Chưa nạp · Chế độ gốc"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);

    ui->badge_craw_mode = make_state_badge(ui->btn_craw_mode, 114, 52, ZVP_TR("旁路", "Bypass", "Bỏ qua"), &ui->lbl_craw_mode_badge);
    lv_obj_add_flag(ui->badge_craw_mode, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->badge_craw_mode, on_craw_mode_badge_clicked, LV_EVENT_CLICKED, NULL);

    /* 2. 三联操作按钮卡片 (430x114) */
    lv_obj_t *act_card = create_card(page, 430, 114);
    lv_obj_set_style_pad_ver(act_card, 13, 0);
    lv_obj_t *act_row = lv_obj_create(act_card);
    lv_obj_remove_style_all(act_row);
    lv_obj_set_size(act_row, 402, 88);
    lv_obj_set_flex_flow(act_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(act_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(act_row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(act_row, LV_OBJ_FLAG_SCROLLABLE);

    ui->btn_craw_pool = make_craw_action_btn(act_row, ZVP_TR("DMM 缓冲", "DMM Pool", "Bộ nhớ DMM"), ZVP_TR("未分配", "Unalloc", "Chưa cấp"), &ui->lbl_craw_pool);
    lv_obj_add_event_cb(ui->btn_craw_pool, on_craw_pool_clicked, LV_EVENT_CLICKED, NULL);

    ui->btn_craw_snap = make_craw_action_btn(act_row, ZVP_TR("写卡快照", "Snapshot", "Chụp mẫu"), ZVP_TR("8MiB直写", "8MiB Direct", "Ghi 8MiB"), &ui->lbl_craw_snap);
    lv_obj_add_event_cb(ui->btn_craw_snap, on_craw_snap_clicked, LV_EVENT_CLICKED, NULL);

    ui->btn_craw_uninstall = make_craw_action_btn(act_row, ZVP_TR("安全卸载", "Uninstall", "Gỡ"), ZVP_TR("恢复原厂", "Restore", "Khôi phục"), &ui->lbl_craw_uninstall);
    lv_obj_add_event_cb(ui->btn_craw_uninstall, on_craw_uninstall_clicked, LV_EVENT_CLICKED, NULL);

    /* 3. 实时遥测与物理地址监测卡片 (430x216) */
    lv_obj_t *tel_card = create_card(page, 430, 216);
    lv_obj_set_flex_flow(tel_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(tel_card, 10, 0);

    make_label(tel_card, ZVP_TR("LIRO 遥测与帧槽", "LIRO Telemetry & Slots", "Thông số LIRO và ô nhớ"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    ui->lbl_craw_telem_1 = make_label(tel_card, "Rdc:0 Seq:0 Aif:0 ISR:0", &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    lv_label_set_long_mode(ui->lbl_craw_telem_1, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(ui->lbl_craw_telem_1, 400);

    ui->lbl_craw_telem_2 = make_label(tel_card, "1920x1088 enc=2 | SD:-- MB", &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    lv_label_set_long_mode(ui->lbl_craw_telem_2, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(ui->lbl_craw_telem_2, 400);
}

static void build_hires_page(zvp_ui_t *ui, lv_obj_t *page)
{
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page, 8, 0);

    static const char *const k_init_titles[3] = {
        ZVP_TR("关闭增强 (恢复原厂 4K/1080p)", "OFF (Stock 4K/1080p)", "Tắt (4K/1080p gốc)"),
        ZVP_TR("4.9K 超采 1080p", "4.9K -> 1080p", "4.9K -> 1080p"),
        ZVP_TR("4.9K 超采 4K", "4.9K -> 4K", "4.9K -> 4K")
    };

    for (uint32_t i = 0u; i < 3u; i++) {
        lv_obj_t *btn = create_click_card(page, 430, 50);
        lv_obj_set_style_pad_hor(btn, 10, 0);
        lv_obj_set_style_pad_ver(btn, 4, 0);
        lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_add_event_cb(btn, on_hires_cat_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        lv_obj_t *lbl = make_label(btn, k_init_titles[i], &zvp_font_zh20, ZVP_COLOR_WHITE);
        lv_obj_set_width(lbl, 332);
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_CLIP);
        ui->hires_cat_lbls[i] = lbl;

        ui->hires_cat_badges[i] = make_state_badge(btn, 72, 34, ZVP_TR("未选", "--", "--"), &ui->hires_cat_badge_lbls[i]);
        lv_obj_add_flag(ui->hires_cat_badges[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(ui->hires_cat_badges[i], on_hires_cat_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        ui->hires_cat_btns[i] = btn;
    }

    /* Slot 3: 全幅 合并采样 1080p (点击打开二级参数选择窗) */
    lv_obj_t *bin_btn = create_click_card(page, 430, 50);
    lv_obj_set_style_pad_hor(bin_btn, 10, 0);
    lv_obj_set_style_pad_ver(bin_btn, 4, 0);
    lv_obj_set_flex_flow(bin_btn, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bin_btn, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_add_event_cb(bin_btn, on_hires_cat_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)3u);

    ui->hires_cat_lbls[3] = make_label(bin_btn,
                                       ZVP_TR("全幅 合并采样 1080p", "Full-FOV Binning 1080p", "Gộp 3x3 1080p toàn khung"),
                                       &zvp_font_zh20, ZVP_COLOR_WHITE);
    lv_obj_set_width(ui->hires_cat_lbls[3], 332);
    lv_label_set_long_mode(ui->hires_cat_lbls[3], LV_LABEL_LONG_CLIP);

    ui->hires_cat_badges[3] = make_state_badge(bin_btn, 72, 34, ZVP_TR("设置", "Set", "Chọn"), &ui->hires_cat_badge_lbls[3]);
    lv_obj_add_flag(ui->hires_cat_badges[3], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ui->hires_cat_badges[3], on_hires_cat_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)3u);
    ui->hires_cat_btns[3] = bin_btn;

    /* 底部录制与机内回放指引卡片 */
    lv_obj_t *info_card = create_card(page, 430, 134);
    lv_obj_set_style_pad_ver(info_card, 8, 0);
    lv_obj_set_flex_flow(info_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(info_card, 5, 0);

    make_label(info_card,
               ZVP_TR("4.9K 超采设 4K 30p · 全幅合并设 HD 24p/30p",
                      "4.9K->Cam 4K 30p · Binning->Cam HD 24p/30p", "4.9K->4K 30p · Gộp->HD 24p/30p"),
               &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_t *lbl_hint = make_label(
        info_card,
        ZVP_TR("8bit 420 支持机内回放 · 422 需导出电脑观看 (仅 RAM)",
               "8b 420 in-cam playback OK · 422 PC only (RAM-only)", "8b 420 phát máy OK · 422 xem PC"),
        &zvp_font_zh18,
        ZVP_COLOR_TEXT_SUB);
    lv_label_set_long_mode(lbl_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(lbl_hint, 400);

    ui->lbl_hires_status = make_label(info_card, ZVP_TR("状态: 就绪", "Status: Ready", "Sẵn sàng"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_label_set_long_mode(ui->lbl_hires_status, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(ui->lbl_hires_status, 400);
}

static lv_obj_t *make_hires_modal_btn(lv_obj_t *parent, int32_t w, const char *txt, uint32_t code, lv_obj_t **out_lbl)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, w, 38);
    style_mono_btn(btn);
    lv_obj_set_style_radius(btn, 6, 0);
    lv_obj_set_style_pad_hor(btn, 4, 0);
    lv_obj_add_event_cb(btn, on_hires_modal_opt_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)code);
    lv_obj_t *lbl = make_label(btn, txt, &zvp_font_zh20, ZVP_COLOR_WHITE);
    lv_obj_center(lbl);
    if (out_lbl) *out_lbl = lbl;
    return btn;
}

static void build_hires_modal(zvp_ui_t *ui, lv_obj_t *scr)
{
    ui->hires_modal_backdrop = lv_obj_create(scr);
    lv_obj_remove_style_all(ui->hires_modal_backdrop);
    lv_obj_set_pos(ui->hires_modal_backdrop, 0, 0);
    lv_obj_set_size(ui->hires_modal_backdrop, ZVP_SCREEN_WIDTH, ZVP_SCREEN_HEIGHT);
    lv_obj_set_style_bg_color(ui->hires_modal_backdrop, ZVP_COLOR_BG_BLACK, 0);
    lv_obj_set_style_bg_opa(ui->hires_modal_backdrop, 128, 0);
    lv_obj_add_flag(ui->hires_modal_backdrop, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(ui->hires_modal_backdrop, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(ui->hires_modal_backdrop, on_hires_modal_backdrop_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)0u);

    ui->hires_modal_win = lv_obj_create(ui->hires_modal_backdrop);
    lv_obj_set_pos(ui->hires_modal_win, 114, 14);
    lv_obj_set_size(ui->hires_modal_win, 508, 452);
    style_glass_panel(ui->hires_modal_win, 10);
    lv_obj_set_style_bg_opa(ui->hires_modal_win, 238, 0);
    lv_obj_set_style_border_width(ui->hires_modal_win, 2, 0);
    lv_obj_set_style_border_opa(ui->hires_modal_win, 220, 0);
    lv_obj_set_style_pad_all(ui->hires_modal_win, 10, 0);
    lv_obj_set_flex_flow(ui->hires_modal_win, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ui->hires_modal_win, 5, 0);
    lv_obj_clear_flag(ui->hires_modal_win, LV_OBJ_FLAG_SCROLLABLE);

    /* 顶栏 */
    lv_obj_t *hdr = lv_obj_create(ui->hires_modal_win);
    lv_obj_remove_style_all(hdr);
    lv_obj_set_size(hdr, 484, 32);
    lv_obj_set_flex_flow(hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(hdr, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    ui->lbl_hires_modal_title = make_label(hdr, ZVP_TR("4.9K 超采 1080p", "4.9K -> 1080p", "4.9K -> 1080p"), &zvp_font_zh24, ZVP_COLOR_WHITE);

    ui->btn_hires_modal_close = lv_button_create(hdr);
    lv_obj_set_size(ui->btn_hires_modal_close, 72, 28);
    style_mono_btn(ui->btn_hires_modal_close);
    lv_obj_add_event_cb(ui->btn_hires_modal_close, on_hires_modal_backdrop_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)1u);
    lv_obj_t *lbl_cls = make_label(ui->btn_hires_modal_close, ZVP_TR("关闭", "Close", "Đóng"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_center(lbl_cls);

    /* 分组0: 帧率 (24p / 25·30p, 仅全幅合并采样显示) */
    ui->lbl_hires_fps_title = make_label(ui->hires_modal_win, ZVP_TR("帧率时序", "Framerate", "Khung hình"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    ui->hires_fps_row = lv_obj_create(ui->hires_modal_win);
    lv_obj_remove_style_all(ui->hires_fps_row);
    lv_obj_set_size(ui->hires_fps_row, 484, 40);
    lv_obj_set_flex_flow(ui->hires_fps_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(ui->hires_fps_row, 8, 0);
    lv_obj_clear_flag(ui->hires_fps_row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    ui->hires_fps_btns[0] = make_hires_modal_btn(ui->hires_fps_row, 238, "24p",    (3u << 8u) | 0u, &ui->hires_fps_lbls[0]);
    ui->hires_fps_btns[1] = make_hires_modal_btn(ui->hires_fps_row, 238, "25/30p", (3u << 8u) | 1u, &ui->hires_fps_lbls[1]);

    /* 分组1: 色深 (10bit / 8bit) */
    make_label(ui->hires_modal_win, ZVP_TR("色深选择", "Bit Depth", "Độ sâu màu"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    lv_obj_t *row_d = lv_obj_create(ui->hires_modal_win);
    lv_obj_remove_style_all(row_d);
    lv_obj_set_size(row_d, 484, 40);
    lv_obj_set_flex_flow(row_d, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row_d, 8, 0);
    lv_obj_clear_flag(row_d, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    ui->hires_depth_btns[0] = make_hires_modal_btn(row_d, 238, "10bit", (0u << 8u) | 0u, &ui->hires_depth_lbls[0]);
    ui->hires_depth_btns[1] = make_hires_modal_btn(row_d, 238, "8bit",  (0u << 8u) | 1u, &ui->hires_depth_lbls[1]);

    /* 分组2: 录制采样 (422 / 420) */
    make_label(ui->hires_modal_win, ZVP_TR("录制采样", "Chroma", "Lấy mẫu màu"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    lv_obj_t *row_f = lv_obj_create(ui->hires_modal_win);
    lv_obj_remove_style_all(row_f);
    lv_obj_set_size(row_f, 484, 40);
    lv_obj_set_flex_flow(row_f, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row_f, 8, 0);
    lv_obj_clear_flag(row_f, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    ui->hires_fmt_btns[0] = make_hires_modal_btn(row_f, 238, "422", (1u << 8u) | 0u, &ui->hires_fmt_lbls[0]);
    ui->hires_fmt_btns[1] = make_hires_modal_btn(row_f, 238, "420", (1u << 8u) | 1u, &ui->hires_fmt_lbls[1]);

    /* 分组3: 码率 (50M / 100M / 150M / 200M) */
    make_label(ui->hires_modal_win, ZVP_TR("码率", "Bitrate", "Bitrate"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    lv_obj_t *row_r = lv_obj_create(ui->hires_modal_win);
    lv_obj_remove_style_all(row_r);
    lv_obj_set_size(row_r, 484, 40);
    lv_obj_set_flex_flow(row_r, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row_r, 8, 0);
    lv_obj_clear_flag(row_r, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    ui->hires_rate_btns[0] = make_hires_modal_btn(row_r, 115, "50M",  (2u << 8u) | 0u, &ui->hires_rate_lbls[0]);
    ui->hires_rate_btns[1] = make_hires_modal_btn(row_r, 115, "100M", (2u << 8u) | 1u, &ui->hires_rate_lbls[1]);
    ui->hires_rate_btns[2] = make_hires_modal_btn(row_r, 115, "150M", (2u << 8u) | 2u, &ui->hires_rate_lbls[2]);
    ui->hires_rate_btns[3] = make_hires_modal_btn(row_r, 115, "200M", (2u << 8u) | 3u, &ui->hires_rate_lbls[3]);

    /* 底部状态提示 + 确定/启用按钮 */
    lv_obj_t *ftr = lv_obj_create(ui->hires_modal_win);
    lv_obj_remove_style_all(ftr);
    lv_obj_set_size(ftr, 484, 54);
    lv_obj_set_flex_flow(ftr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ftr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_top(ftr, 4, 0);
    lv_obj_clear_flag(ftr, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    ui->lbl_hires_modal_hint = make_label(ftr, "", &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    lv_label_set_long_mode(ui->lbl_hires_modal_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(ui->lbl_hires_modal_hint, 358);

    ui->btn_hires_modal_ok = lv_button_create(ftr);
    lv_obj_set_size(ui->btn_hires_modal_ok, 114, 40);
    style_mono_btn(ui->btn_hires_modal_ok);
    lv_obj_set_style_radius(ui->btn_hires_modal_ok, 6, 0);
    lv_obj_add_event_cb(ui->btn_hires_modal_ok, on_hires_modal_ok_clicked, LV_EVENT_CLICKED, NULL);
    ui->lbl_hires_modal_ok = make_label(ui->btn_hires_modal_ok, ZVP_TR("确定", "OK", "Xong"), &zvp_font_zh20, ZVP_COLOR_WHITE);
    lv_obj_center(ui->lbl_hires_modal_ok);

    lv_obj_add_flag(ui->hires_modal_backdrop, LV_OBJ_FLAG_HIDDEN);
}

static void build_opengate_page(zvp_ui_t *ui, lv_obj_t *page)
{
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page, 6, 0);

    static const char *const k_opt_titles[ZVP_OPENGATE_PAGE_OPT_COUNT] = {
        ZVP_TR("关闭 (原厂 16:9)", "OFF (Stock 16:9)", "Tắt (16:9 gốc)"),
        ZVP_TR("5.1K / 4.1K 真 3:2 片门", "5.1K / 4.1K True 3:2", "5.1K / 4.1K tỷ lệ 3:2"),
        ZVP_TR("全幅 2K 片门 24p (1.00x)", "Full-FOV 2K 24p (1.00x)", "2K toàn khung 24p (1.00x)"),
        ZVP_TR("全幅 2K 片门 25/30p (1.00x)", "Full-FOV 2K 25/30p (1.00x)", "2K toàn khung 25/30p (1.00x)")
    };
    static const char *const k_opt_descs[ZVP_OPENGATE_PAGE_OPT_COUNT] = {
        ZVP_TR("还原全部 54 位点 · 原厂 16:9 视角", "Stock 54 sites · Native 16:9 crop", "54 vị trí gốc · Khung cắt 16:9"),
        ZVP_TR("Exl 3:2 · 24/25p=5064x3376 · 30p=4140", "Exl 3:2 · 5064x3376@24/25 · 4140@30", "3:2 · 5064x3376 ở 24/25p · 4140 ở 30p"),
        ZVP_TR("Mode10 解裁切 1996x1332 · V=2425 时序", "Mode10 uncrop 1996x1332 · V=2425", "Mode10 full 1996x1332 · V=2425"),
        ZVP_TR("Mode10 解裁切 1996x1332 · 原厂 25/30p", "Mode10 uncrop 1996x1332 · Stock V", "Mode10 full 1996x1332 · V gốc")
    };

    for (uint32_t i = 0u; i < ZVP_OPENGATE_PAGE_OPT_COUNT; i++) {
        lv_obj_t *btn = create_click_card(page, 430, 62);
        lv_obj_set_style_pad_ver(btn, 6, 0);
        lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_add_event_cb(btn, on_opengate_opt_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        lv_obj_t *txt_box = lv_obj_create(btn);
        lv_obj_remove_style_all(txt_box);
        lv_obj_set_size(txt_box, 312, 48);
        lv_obj_set_flex_flow(txt_box, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(txt_box, 2, 0);
        lv_obj_clear_flag(txt_box, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(txt_box, LV_OBJ_FLAG_SCROLLABLE);

        make_label(txt_box, k_opt_titles[i], &zvp_font_zh20, ZVP_COLOR_WHITE);
        make_label(txt_box, k_opt_descs[i], &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);

        ui->opengate_opt_badges[i] = make_state_badge(btn, 78, 38, ZVP_TR("未选", "--", "--"), &ui->opengate_opt_badge_lbls[i]);
        lv_obj_add_flag(ui->opengate_opt_badges[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_event_cb(ui->opengate_opt_badges[i], on_opengate_opt_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        ui->opengate_opt_btns[i] = btn;
    }

    /* 底部拍摄指引与内存状态卡片 (430x114) */
    lv_obj_t *info_card = create_card(page, 430, 114);
    lv_obj_set_style_pad_ver(info_card, 6, 0);
    lv_obj_set_flex_flow(info_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(info_card, 4, 0);

    make_label(info_card, ZVP_TR("片门指引 · 仅改 RAM 零写闪存", "Open Gate Guide · RAM-Only Patch", "Open Gate · Chỉ áp dụng trong RAM"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_t *lbl_hint = make_label(
        info_card,
        ZVP_TR("3:2 画面封装在 16:9 内，后期还原 DAR 3:2 即可恢复全高",
               "3:2 is squeezed in 16:9 file; set DAR 3:2 in post", "Tệp 16:9 chứa hình nén ngang. Đặt DAR 3:2 khi dựng."),
        &zvp_font_zh18,
        ZVP_COLOR_TEXT_SUB);
    lv_label_set_long_mode(lbl_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(lbl_hint, 400);

    ui->lbl_opengate_status = make_label(info_card, ZVP_TR("状态: 就绪", "Status: Ready", "Sẵn sàng"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_label_set_long_mode(ui->lbl_opengate_status, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(ui->lbl_opengate_status, 400);
}

static void build_lut_page(zvp_ui_t *ui, lv_obj_t *page)
{
    /* 二级菜单整体保持极窄纯列表 (98x408)，顶部大图标横栏位于其正上方 */
    ui->lut_list = lv_obj_create(page);
    lv_obj_remove_style_all(ui->lut_list);
    lv_obj_set_size(ui->lut_list, 98, 408);
    lv_obj_set_flex_flow(ui->lut_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ui->lut_list, 5, 0);
    lv_obj_set_style_bg_opa(ui->lut_list, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(ui->lut_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(ui->lut_list, LV_DIR_VER);
    lv_obj_clear_flag(ui->lut_list, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_scrollbar_mode(ui->lut_list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(ui->lut_list, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(ui->lut_list, 0, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(ui->lut_list, ZVP_COLOR_WHITE, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(ui->lut_list, LV_OPA_60, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(ui->lut_list, 2, LV_PART_SCROLLBAR);

    for (uint32_t i = 0u; i < ZVP_LUT_NUM_SLOTS; i++) {
        lv_obj_t *row = lv_button_create(ui->lut_list);
        lv_obj_set_size(row, 94, 46);
        style_mono_btn(row);
        lv_obj_set_style_pad_hor(row, 3, 0);
        lv_obj_set_style_pad_ver(row, 4, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 2, 0);
        lv_obj_add_event_cb(row, on_lut_row_clicked, LV_EVENT_ALL, (void *)(uintptr_t)i);

        lv_obj_t *lbl_name = make_label(row, "LUT", &zvp_font_zh18, ZVP_COLOR_WHITE);
        lv_obj_set_flex_grow(lbl_name, 1);
        lv_obj_set_style_min_width(lbl_name, 46, 0);
        lv_label_set_long_mode(lbl_name, LV_LABEL_LONG_CLIP);
        lv_obj_set_style_anim_duration(lbl_name, 3200, 0);

        lv_obj_t *lbl_fav = make_label(row, "\xee\x80\x8a", &zvp_font_lut_icons, ZVP_COLOR_WHITE);
        lv_obj_add_flag(lbl_fav, LV_OBJ_FLAG_HIDDEN);

        lv_obj_t *lbl_badge = make_label(row, "", &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
        lv_obj_set_style_text_align(lbl_badge, LV_TEXT_ALIGN_RIGHT, 0);

        ui->lut_row_btns[i] = row;
        ui->lut_row_fav_icons[i] = lbl_fav;
        ui->lut_row_badges[i] = lbl_badge;
    }
}

static void build_lut_top_layer(zvp_ui_t *ui, lv_obj_t *parent)
{
    /* 置于滤镜二级菜单正上方的大号横栏：[⊘] [★] [索尼] [富士] [哈苏] [理光] [松下] [阿莱] [宾徕] [SD] (110, 8, 522x42) */
    ui->lut_top_layer = lv_obj_create(parent);
    lv_obj_set_pos(ui->lut_top_layer, 110, 8);
    lv_obj_set_size(ui->lut_top_layer, 522, 42);
    style_glass_panel(ui->lut_top_layer, 8);
    lv_obj_set_style_pad_all(ui->lut_top_layer, 3, 0);
    lv_obj_set_flex_flow(ui->lut_top_layer, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->lut_top_layer, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(ui->lut_top_layer, 2, 0);
    lv_obj_set_scrollbar_mode(ui->lut_top_layer, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(ui->lut_top_layer, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(ui->lut_top_layer, LV_OBJ_FLAG_SCROLLABLE);

    ui->btn_lut_off = lv_button_create(ui->lut_top_layer);
    lv_obj_set_size(ui->btn_lut_off, 32, 34);
    style_mono_btn(ui->btn_lut_off);
    lv_obj_set_style_radius(ui->btn_lut_off, 6, 0);
    lv_obj_set_style_pad_hor(ui->btn_lut_off, 1, 0);
    lv_obj_set_style_pad_ver(ui->btn_lut_off, 1, 0);
    lv_obj_add_event_cb(ui->btn_lut_off, on_lut_off_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lbl_off = make_label(ui->btn_lut_off, "\xee\x80\x88", &zvp_font_lut_top_icons, ZVP_COLOR_WHITE);
    lv_obj_center(lbl_off);

    static const char *const k_cat_names[ZVP_LUT_CAT_COUNT] = {
        "\xee\x80\x8a", /* U+E00A: ★ 收藏夹 */
        ZVP_TR("索尼", "Sony", "Sony"),
        ZVP_TR("富士", "Fuji", "Fuji"),
        ZVP_TR("哈苏", "Hassel", "Hassel"),
        ZVP_TR("理光", "Ricoh", "Ricoh"),
        ZVP_TR("松下", "Lumix", "Lumix"),
        ZVP_TR("阿莱", "ARRI", "ARRI"),
        ZVP_TR("宾徕", "Px/M8", "Px/M8")
    };
    for (uint32_t c = 0u; c < ZVP_LUT_CAT_COUNT; c++) {
        lv_obj_t *cbtn = lv_button_create(ui->lut_top_layer);
        lv_obj_set_size(cbtn, (c == ZVP_LUT_CAT_FAV) ? 32 : 56, 34);
        style_mono_btn(cbtn);
        lv_obj_set_style_radius(cbtn, 6, 0);
        lv_obj_set_style_pad_hor(cbtn, 1, 0);
        lv_obj_set_style_pad_ver(cbtn, 1, 0);
        lv_obj_add_event_cb(cbtn, on_lut_cat_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)c);
        lv_obj_t *clbl = make_label(cbtn, k_cat_names[c],
                                    (c == ZVP_LUT_CAT_FAV) ? &zvp_font_lut_top_icons : &zvp_font_zh18,
                                    ZVP_COLOR_WHITE);
        lv_obj_center(clbl);
        ui->lut_cat_btns[c] = cbtn;
    }

    ui->btn_lut_sd = lv_button_create(ui->lut_top_layer);
    lv_obj_set_size(ui->btn_lut_sd, 32, 34);
    style_mono_btn(ui->btn_lut_sd);
    lv_obj_set_style_radius(ui->btn_lut_sd, 6, 0);
    lv_obj_set_style_pad_hor(ui->btn_lut_sd, 1, 0);
    lv_obj_set_style_pad_ver(ui->btn_lut_sd, 1, 0);
    lv_obj_add_event_cb(ui->btn_lut_sd, on_lut_sd_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lbl_sd = make_label(ui->btn_lut_sd, "\xee\x80\x89", &zvp_font_lut_top_icons, ZVP_COLOR_WHITE);
    lv_obj_center(lbl_sd);

    lv_obj_add_flag(ui->lut_top_layer, LV_OBJ_FLAG_HIDDEN);
}

static void build_lut_fine_layer(zvp_ui_t *ui, lv_obj_t *parent)
{
    /* 右侧预览区底部浮块：悬浮于原厂 52px 底部黑条上方 8px (228, 378, 394x42 -> x=228..622)，11格×34px + 10×2px */
    ui->lut_fine_layer = lv_obj_create(parent);
    lv_obj_remove_style_all(ui->lut_fine_layer);
    lv_obj_set_pos(ui->lut_fine_layer, 228, 378);
    lv_obj_set_size(ui->lut_fine_layer, 394, 42);
    lv_obj_set_style_bg_opa(ui->lut_fine_layer, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(ui->lut_fine_layer, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->lut_fine_layer, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(ui->lut_fine_layer, 2, 0);
    lv_obj_clear_flag(ui->lut_fine_layer, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(ui->lut_fine_layer, LV_OBJ_FLAG_SCROLLABLE);

    /* 对应 tools/gen_zh_font.py 生成的 U+E000..U+E006, U+E008..U+E00A 16x16 摄影图标 */
    static const char *const k_param_icons[ZVP_LUT_PARAM_COUNT] = {
        "\xee\x80\x80", /* 强度 */
        "\xee\x80\x81", /* 对比 */
        "\xee\x80\x82", /* 高光 */
        "\xee\x80\x83", /* 阴影 */
        "\xee\x80\x84", /* 褪色 */
        "\xee\x80\x85", /* 饱和 */
        "\xee\x80\x86", /* 锐度 */
        "\xee\x80\x88", /* 颗粒 */
        "\xee\x80\x89", /* 黑柔 */
    };
    for (uint32_t i = 0u; i < ZVP_LUT_PARAM_COUNT; i++) {
        lv_obj_t *tile = lv_button_create(ui->lut_fine_layer);
        lv_obj_set_size(tile, 34, 42);
        style_fine_tile(tile);
        lv_obj_set_style_pad_hor(tile, 0, 0);
        lv_obj_set_style_pad_ver(tile, 2, 0);
        lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(tile, -3, 0);
        lv_obj_add_event_cb(tile, on_lut_param_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        make_label(tile, k_param_icons[i], &zvp_font_lut_icons, ZVP_COLOR_WHITE);
        ui->lut_param_vals[i] = make_label(tile, "0", &zvp_font_zh18, ZVP_COLOR_WHITE);
        lv_label_set_long_mode(ui->lut_param_vals[i], LV_LABEL_LONG_CLIP);
        ui->lut_param_btns[i] = tile;
    }

    ui->btn_lut_fine_reset = lv_button_create(ui->lut_fine_layer);
    lv_obj_set_size(ui->btn_lut_fine_reset, 34, 42);
    style_fine_tile(ui->btn_lut_fine_reset);
    lv_obj_set_style_pad_hor(ui->btn_lut_fine_reset, 0, 0);
    lv_obj_set_style_pad_ver(ui->btn_lut_fine_reset, 2, 0);
    lv_obj_set_flex_flow(ui->btn_lut_fine_reset, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ui->btn_lut_fine_reset, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(ui->btn_lut_fine_reset, -3, 0);
    lv_obj_add_event_cb(ui->btn_lut_fine_reset, on_lut_fine_reset_clicked, LV_EVENT_CLICKED, NULL);
    make_label(ui->btn_lut_fine_reset, "\xee\x80\x87", &zvp_font_lut_icons, ZVP_COLOR_WHITE);
    lv_obj_t *lbl_rst = make_label(ui->btn_lut_fine_reset, ZVP_TR("重置", "Rst", "Gốc"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_label_set_long_mode(lbl_rst, LV_LABEL_LONG_CLIP);

    ui->btn_lut_fine_fav = lv_button_create(ui->lut_fine_layer);
    lv_obj_set_size(ui->btn_lut_fine_fav, 34, 42);
    style_fine_tile(ui->btn_lut_fine_fav);
    lv_obj_set_style_bg_color(ui->btn_lut_fine_fav, ZVP_COLOR_WHITE, LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(ui->btn_lut_fine_fav, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_set_style_pad_hor(ui->btn_lut_fine_fav, 0, 0);
    lv_obj_set_style_pad_ver(ui->btn_lut_fine_fav, 2, 0);
    lv_obj_set_flex_flow(ui->btn_lut_fine_fav, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ui->btn_lut_fine_fav, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(ui->btn_lut_fine_fav, -3, 0);
    lv_obj_add_event_cb(ui->btn_lut_fine_fav, on_lut_fine_fav_clicked, LV_EVENT_CLICKED, NULL);
    ui->lbl_lut_fine_fav_ico = make_label(ui->btn_lut_fine_fav, "\xee\x80\x8a", &zvp_font_lut_icons, ZVP_COLOR_WHITE);
    ui->lbl_lut_fine_fav_txt = make_label(ui->btn_lut_fine_fav, ZVP_TR("收藏", "Fav", "Lưu"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_label_set_long_mode(ui->lbl_lut_fine_fav_txt, LV_LABEL_LONG_CLIP);

    lv_obj_add_flag(ui->lut_fine_layer, LV_OBJ_FLAG_HIDDEN);

    /* 右侧竖向触控滑轨面板 (550, 58, 54x312 -> x=550..604)：居于此前两次范围正中，全透无背景大框，右缘与底条对齐 */
    ui->lut_vslider_layer = lv_obj_create(parent);
    lv_obj_remove_style_all(ui->lut_vslider_layer);
    lv_obj_set_pos(ui->lut_vslider_layer, 550, 58);
    lv_obj_set_size(ui->lut_vslider_layer, 54, 312);
    lv_obj_set_style_bg_opa(ui->lut_vslider_layer, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollbar_mode(ui->lut_vslider_layer, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(ui->lut_vslider_layer, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(ui->lut_vslider_layer, LV_OBJ_FLAG_CLICKABLE);

    ui->lut_vs_lbl_name = make_label(ui->lut_vslider_layer, ZVP_TR("强度", "Str", "Mức"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_set_size(ui->lut_vs_lbl_name, 50, 18);
    lv_obj_set_pos(ui->lut_vs_lbl_name, 2, 4);
    lv_obj_set_style_text_align(ui->lut_vs_lbl_name, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(ui->lut_vs_lbl_name, LV_LABEL_LONG_CLIP);

    ui->lut_vs_lbl_val = make_label(ui->lut_vslider_layer, "100", &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_set_size(ui->lut_vs_lbl_val, 50, 18);
    lv_obj_set_pos(ui->lut_vs_lbl_val, 2, 23);
    lv_obj_set_style_text_align(ui->lut_vs_lbl_val, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(ui->lut_vs_lbl_val, LV_LABEL_LONG_CLIP);

    /* 与 pal_box 一致的标准透明触控区 + 横向容错；先于 +/- 创建以确保按钮优先级更高 */
    ui->lut_vs_track_area = lv_obj_create(ui->lut_vslider_layer);
    lv_obj_set_pos(ui->lut_vs_track_area, 0, 72);
    lv_obj_set_size(ui->lut_vs_track_area, 54, ZVP_LUT_VS_TRACK_H);
    lv_obj_set_style_bg_opa(ui->lut_vs_track_area, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ui->lut_vs_track_area, 0, 0);
    lv_obj_set_style_radius(ui->lut_vs_track_area, 0, 0);
    lv_obj_set_style_pad_all(ui->lut_vs_track_area, 0, 0);
    lv_obj_set_scrollbar_mode(ui->lut_vs_track_area, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(ui->lut_vs_track_area, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ui->lut_vs_track_area, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_set_ext_click_area(ui->lut_vs_track_area, 10);
    lv_obj_add_event_cb(ui->lut_vs_track_area, on_lut_vs_track_event, LV_EVENT_ALL, NULL);

    ui->lut_vs_track = lv_obj_create(ui->lut_vs_track_area);
    lv_obj_remove_style_all(ui->lut_vs_track);
    lv_obj_set_pos(ui->lut_vs_track, 24, ZVP_LUT_VS_TOP_PAD - 2);
    lv_obj_set_size(ui->lut_vs_track, 6, ZVP_LUT_VS_SPAN + 4);
    lv_obj_set_style_bg_color(ui->lut_vs_track, lv_color_hex(0x202020), 0);
    lv_obj_set_style_bg_opa(ui->lut_vs_track, 110, 0);
    lv_obj_set_style_border_color(ui->lut_vs_track, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_border_width(ui->lut_vs_track, 1, 0);
    lv_obj_set_style_border_opa(ui->lut_vs_track, 150, 0);
    lv_obj_set_style_radius(ui->lut_vs_track, 3, 0);
    lv_obj_clear_flag(ui->lut_vs_track, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    ui->lut_vs_zero_tick = lv_obj_create(ui->lut_vs_track_area);
    lv_obj_remove_style_all(ui->lut_vs_zero_tick);
    lv_obj_set_pos(ui->lut_vs_zero_tick, 19, (ZVP_LUT_VS_TOP_PAD + ZVP_LUT_VS_SPAN / 2) - 1);
    lv_obj_set_size(ui->lut_vs_zero_tick, 16, 2);
    lv_obj_set_style_bg_color(ui->lut_vs_zero_tick, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_bg_opa(ui->lut_vs_zero_tick, 180, 0);
    lv_obj_set_style_radius(ui->lut_vs_zero_tick, 1, 0);
    lv_obj_clear_flag(ui->lut_vs_zero_tick, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    ui->lut_vs_fill = lv_obj_create(ui->lut_vs_track_area);
    lv_obj_remove_style_all(ui->lut_vs_fill);
    lv_obj_set_pos(ui->lut_vs_fill, 25, ZVP_LUT_VS_TOP_PAD);
    lv_obj_set_size(ui->lut_vs_fill, 4, 2);
    lv_obj_set_style_bg_color(ui->lut_vs_fill, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_bg_opa(ui->lut_vs_fill, 245, 0);
    lv_obj_set_style_radius(ui->lut_vs_fill, 2, 0);
    lv_obj_clear_flag(ui->lut_vs_fill, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    ui->lut_vs_thumb = lv_obj_create(ui->lut_vs_track_area);
    lv_obj_remove_style_all(ui->lut_vs_thumb);
    lv_obj_set_pos(ui->lut_vs_thumb, 15, ZVP_LUT_VS_TOP_PAD - (ZVP_LUT_VS_THUMB_H / 2));
    lv_obj_set_size(ui->lut_vs_thumb, 24, ZVP_LUT_VS_THUMB_H);
    lv_obj_set_style_bg_color(ui->lut_vs_thumb, ZVP_COLOR_WHITE, 0);
    lv_obj_set_style_bg_opa(ui->lut_vs_thumb, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(ui->lut_vs_thumb, lv_color_hex(0x202020), 0);
    lv_obj_set_style_border_width(ui->lut_vs_thumb, 1, 0);
    lv_obj_set_style_border_opa(ui->lut_vs_thumb, 160, 0);
    lv_obj_set_style_radius(ui->lut_vs_thumb, 6, 0);
    lv_obj_clear_flag(ui->lut_vs_thumb, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    ui->lut_vs_btn_inc = lv_button_create(ui->lut_vslider_layer);
    lv_obj_set_pos(ui->lut_vs_btn_inc, 7, 45);
    lv_obj_set_size(ui->lut_vs_btn_inc, 40, 24);
    style_fine_tile(ui->lut_vs_btn_inc);
    lv_obj_set_style_pad_all(ui->lut_vs_btn_inc, 0, 0);
    lv_obj_add_event_cb(ui->lut_vs_btn_inc, on_lut_vs_step_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)1);
    lv_obj_t *lbl_inc = make_label(ui->lut_vs_btn_inc, "+", &zvp_font_zh20, ZVP_COLOR_WHITE);
    lv_obj_center(lbl_inc);

    ui->lut_vs_btn_dec = lv_button_create(ui->lut_vslider_layer);
    lv_obj_set_pos(ui->lut_vs_btn_dec, 7, 285);
    lv_obj_set_size(ui->lut_vs_btn_dec, 40, 24);
    style_fine_tile(ui->lut_vs_btn_dec);
    lv_obj_set_style_pad_all(ui->lut_vs_btn_dec, 0, 0);
    lv_obj_add_event_cb(ui->lut_vs_btn_dec, on_lut_vs_step_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
    lv_obj_t *lbl_dec = make_label(ui->lut_vs_btn_dec, "-", &zvp_font_zh20, ZVP_COLOR_WHITE);
    lv_obj_center(lbl_dec);

    lv_obj_add_flag(ui->lut_vslider_layer, LV_OBJ_FLAG_HIDDEN);
}

static lv_obj_t *make_cal_side_btn(lv_obj_t *parent, int32_t h, const char *title,
                                   const char *init_sub, lv_obj_t **out_sub)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_size(btn, 122, h);
    style_mono_btn(btn);
    lv_obj_set_style_pad_hor(btn, 4, 0);
    lv_obj_set_style_pad_ver(btn, 4, 0);
    lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(btn, 2, 0);

    make_label(btn, title, &zvp_font_zh20, ZVP_COLOR_WHITE);
    if (out_sub) {
        *out_sub = make_label(btn, init_sub, &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
        lv_label_set_long_mode(*out_sub, LV_LABEL_LONG_CLIP);
    }
    return btn;
}

static void build_color_cal_page(zvp_ui_t *ui, lv_obj_t *page)
{
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page, 5, 0);

    /* 1. 总开关按钮卡 (122x64) */
    ui->btn_cal_enable = create_click_card(page, 122, 64);
    lv_obj_set_style_pad_hor(ui->btn_cal_enable, 6, 0);
    lv_obj_set_style_pad_ver(ui->btn_cal_enable, 4, 0);
    lv_obj_set_flex_flow(ui->btn_cal_enable, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ui->btn_cal_enable, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(ui->btn_cal_enable, 3, 0);
    lv_obj_add_event_cb(ui->btn_cal_enable, on_cal_enable_clicked, LV_EVENT_CLICKED, NULL);
    make_label(ui->btn_cal_enable, ZVP_TR("屏幕校色", "Display Cal", "Cân màu LCD"), &zvp_font_zh20, ZVP_COLOR_WHITE);
    ui->badge_cal_enable = make_state_badge(ui->btn_cal_enable, 104, 28, ZVP_TR("已关闭", "OFF", "Tắt"), &ui->lbl_cal_badge);
    lv_obj_set_style_text_font(ui->lbl_cal_badge, &zvp_font_zh18, 0);

    /* 2. 原生亮度档位切换按钮 (122x58: -2 / -1 / 0 / +1 / +2 / 晴天) */
    ui->btn_cal_bright = make_cal_side_btn(page, 58, ZVP_TR("亮度档位", "Bright", "Độ sáng"), ZVP_TR("标准  0", "Std   0", "Chuẩn 0"), &ui->lbl_cal_bright);
    lv_obj_add_event_cb(ui->btn_cal_bright, on_cal_bright_clicked, LV_EVENT_CLICKED, NULL);

    /* 3. 一键对比原色按钮 (122x58) */
    ui->btn_cal_compare = make_cal_side_btn(page, 58, ZVP_TR("对比原色", "Compare", "So sánh"), ZVP_TR("切换基准", "Toggle Orig", "Xem màu gốc"), &ui->lbl_cal_compare);
    lv_obj_add_event_cb(ui->btn_cal_compare, on_cal_compare_clicked, LV_EVENT_CLICKED, NULL);

    /* 4. 校色预设循环按钮 (122x58) */
    ui->btn_cal_preset = make_cal_side_btn(page, 58, ZVP_TR("校色预设", "Preset", "Mẫu màu"), ZVP_TR("自定义", "Custom", "Tùy chỉnh"), &ui->lbl_cal_preset);
    lv_obj_add_event_cb(ui->btn_cal_preset, on_cal_preset_clicked, LV_EVENT_CLICKED, NULL);

    /* 5. 当前亮度参数归零 (122x46) */
    ui->btn_cal_reset = lv_button_create(page);
    lv_obj_set_size(ui->btn_cal_reset, 122, 46);
    style_mono_btn(ui->btn_cal_reset);
    lv_obj_add_event_cb(ui->btn_cal_reset, on_cal_reset_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lbl_z = make_label(ui->btn_cal_reset, ZVP_TR("全部归零", "Reset All", "Đặt lại hết"), &zvp_font_zh20, ZVP_COLOR_WHITE);
    lv_obj_center(lbl_z);

    /* 6. 状态摘要卡 (122x138，只读透传运行信息，无遮挡中央取景区) */
    lv_obj_t *st_card = create_card(page, 122, 138);
    lv_obj_set_style_pad_hor(st_card, 6, 0);
    lv_obj_set_style_pad_ver(st_card, 5, 0);
    lv_obj_set_flex_flow(st_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(st_card, 3, 0);
    make_label(st_card, ZVP_TR("11bit 仅屏显", "11bit LCD", "LCD 11-bit"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    ui->lbl_cal_status = make_label(st_card, ZVP_TR("纯RAM无损", "RAM Only", "Chỉ RAM"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    lv_obj_set_width(ui->lbl_cal_status, 108);
    lv_label_set_long_mode(ui->lbl_cal_status, LV_LABEL_LONG_WRAP);
}

static void build_cal_top_layer(zvp_ui_t *ui, lv_obj_t *parent)
{
    /* 右上角极窄步进胶囊 (252, 8, 380x40)，中间留出超大透明实景取景窗 */
    ui->cal_top_layer = lv_obj_create(parent);
    lv_obj_set_pos(ui->cal_top_layer, 252, 8);
    lv_obj_set_size(ui->cal_top_layer, 380, 40);
    style_glass_panel(ui->cal_top_layer, 8);
    lv_obj_set_style_pad_hor(ui->cal_top_layer, 8, 0);
    lv_obj_set_style_pad_ver(ui->cal_top_layer, 4, 0);
    lv_obj_set_flex_flow(ui->cal_top_layer, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->cal_top_layer, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(ui->cal_top_layer, 6, 0);
    lv_obj_clear_flag(ui->cal_top_layer, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(ui->cal_top_layer, LV_OBJ_FLAG_SCROLLABLE);

    ui->lbl_cal_top_param = make_label(ui->cal_top_layer, ZVP_TR("色温: 0", "Temp: 0", "Nhiệt độ: 0"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_set_width(ui->lbl_cal_top_param, 254);
    lv_label_set_long_mode(ui->lbl_cal_top_param, LV_LABEL_LONG_CLIP);

    ui->btn_cal_minus = lv_button_create(ui->cal_top_layer);
    lv_obj_set_size(ui->btn_cal_minus, 46, 30);
    style_mono_btn(ui->btn_cal_minus);
    lv_obj_set_style_radius(ui->btn_cal_minus, 6, 0);
    lv_obj_add_event_cb(ui->btn_cal_minus, on_cal_minus_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lm = make_label(ui->btn_cal_minus, "-", &zvp_font_zh24, ZVP_COLOR_WHITE);
    lv_obj_center(lm);

    ui->btn_cal_plus = lv_button_create(ui->cal_top_layer);
    lv_obj_set_size(ui->btn_cal_plus, 46, 30);
    style_mono_btn(ui->btn_cal_plus);
    lv_obj_set_style_radius(ui->btn_cal_plus, 6, 0);
    lv_obj_add_event_cb(ui->btn_cal_plus, on_cal_plus_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *lp = make_label(ui->btn_cal_plus, "+", &zvp_font_zh24, ZVP_COLOR_WHITE);
    lv_obj_center(lp);

    lv_obj_add_flag(ui->cal_top_layer, LV_OBJ_FLAG_HIDDEN);
}

static void build_cal_fine_layer(zvp_ui_t *ui, lv_obj_t *parent)
{
    /* 右下 1x9 独立全透明参数磁贴条，贴于原厂 52px 黑条上方 (252, 378, 380x44) */
    ui->cal_fine_layer = lv_obj_create(parent);
    lv_obj_remove_style_all(ui->cal_fine_layer);
    lv_obj_set_pos(ui->cal_fine_layer, 252, 378);
    lv_obj_set_size(ui->cal_fine_layer, 380, 44);
    lv_obj_set_style_bg_opa(ui->cal_fine_layer, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(ui->cal_fine_layer, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(ui->cal_fine_layer, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(ui->cal_fine_layer, 2, 0);
    lv_obj_clear_flag(ui->cal_fine_layer, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(ui->cal_fine_layer, LV_OBJ_FLAG_SCROLLABLE);

    static const char *const k_cal_short[ZVP_CAL_PARAM_COUNT] = {
        ZVP_TR("色温", "Temp", "Nhiệt"),
        ZVP_TR("色调", "Tint", "Sắc"),
        ZVP_TR("饱和", "Sat", "BH"),
        ZVP_TR("对比", "Con", "TP"),
        ZVP_TR("伽马", "Gam", "Gam"),
        ZVP_TR("红", "R", "R"),
        ZVP_TR("绿", "G", "G"),
        ZVP_TR("蓝", "B", "B")
    };
    for (uint32_t i = 0u; i < ZVP_CAL_PARAM_COUNT; i++) {
        lv_obj_t *tile = lv_button_create(ui->cal_fine_layer);
        lv_obj_set_size(tile, 40, 44);
        style_fine_tile(tile);
        lv_obj_set_style_pad_hor(tile, 0, 0);
        lv_obj_set_style_pad_ver(tile, 2, 0);
        lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(tile, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(tile, -2, 0);
        lv_obj_add_event_cb(tile, on_cal_param_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);

        lv_obj_t *lbl_t = make_label(tile, k_cal_short[i], &zvp_font_zh18, ZVP_COLOR_WHITE);
        lv_label_set_long_mode(lbl_t, LV_LABEL_LONG_CLIP);
        ui->cal_param_vals[i] = make_label(tile, "0", &zvp_font_zh18, ZVP_COLOR_WHITE);
        lv_label_set_long_mode(ui->cal_param_vals[i], LV_LABEL_LONG_CLIP);
        ui->cal_param_btns[i] = tile;
    }

    ui->btn_cal_fine_reset = lv_button_create(ui->cal_fine_layer);
    lv_obj_set_size(ui->btn_cal_fine_reset, 42, 44);
    style_fine_tile(ui->btn_cal_fine_reset);
    lv_obj_set_style_pad_hor(ui->btn_cal_fine_reset, 0, 0);
    lv_obj_set_style_pad_ver(ui->btn_cal_fine_reset, 2, 0);
    lv_obj_set_flex_flow(ui->btn_cal_fine_reset, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(ui->btn_cal_fine_reset, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(ui->btn_cal_fine_reset, -2, 0);
    lv_obj_add_event_cb(ui->btn_cal_fine_reset, on_cal_fine_reset_clicked, LV_EVENT_CLICKED, NULL);
    make_label(ui->btn_cal_fine_reset, "\xee\x80\x87", &zvp_font_lut_icons, ZVP_COLOR_WHITE);
    lv_obj_t *lbl_cr = make_label(ui->btn_cal_fine_reset, ZVP_TR("重置", "Rst", "Gốc"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_label_set_long_mode(lbl_cr, LV_LABEL_LONG_CLIP);

    lv_obj_add_flag(ui->cal_fine_layer, LV_OBJ_FLAG_HIDDEN);
}

void zvp_ui_build(zvp_ui_t *ui)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!ui || ui->built || !rt) {
        return;
    }

    ui->input_group = lv_group_create();

    /* 全画幅透明根容器：背景完全透传实时取景与原生参数 */
    ui->scr = lv_screen_active();
    lv_obj_set_style_bg_opa(ui->scr, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(ui->scr, 0, 0);
    lv_obj_set_scrollbar_mode(ui->scr, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(ui->scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(ui->scr, LV_OBJ_FLAG_CLICKABLE);

    /* 最底层：纵横比实时取景遮罩与构图线画布 (640x480 全屏，无任何交互) */
    build_aspect_overlay(ui, ui->scr);

    /* 左侧一级菜单栏：保持 96x464 紧凑外框，选项扩大至 85x48 防触控误触 */
    ui->left_nav = lv_obj_create(ui->scr);
    lv_obj_set_pos(ui->left_nav, 8, 8);
    lv_obj_set_size(ui->left_nav, 96, 464);
    style_glass_panel(ui->left_nav, 10);
    lv_obj_set_style_pad_hor(ui->left_nav, 3, 0);
    lv_obj_set_style_pad_ver(ui->left_nav, 4, 0);
    lv_obj_set_flex_flow(ui->left_nav, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ui->left_nav, 3, 0);
    lv_obj_set_scrollbar_mode(ui->left_nav, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(ui->left_nav, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(ui->left_nav, LV_OBJ_FLAG_CLICKABLE);

    /* 可垂直滚动的一级菜单列表容器 */
    ui->nav_list = lv_obj_create(ui->left_nav);
    lv_obj_remove_style_all(ui->nav_list);
    lv_obj_set_size(ui->nav_list, 88, 428);
    lv_obj_set_flex_flow(ui->nav_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ui->nav_list, 5, 0);
    lv_obj_set_style_bg_opa(ui->nav_list, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(ui->nav_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(ui->nav_list, LV_DIR_VER);
    lv_obj_clear_flag(ui->nav_list, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_scrollbar_mode(ui->nav_list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(ui->nav_list, 3, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(ui->nav_list, 0, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(ui->nav_list, lv_color_hex(0xFFFFFF), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(ui->nav_list, LV_OPA_60, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(ui->nav_list, 2, LV_PART_SCROLLBAR);

    static const char *nav_titles[ZVP_PAGE_COUNT] = {
        ZVP_TR("滤镜", "Filter", "Bộ lọc"),
        ZVP_TR("快门音", "Sound", "Âm"),
        ZVP_TR("比例", "Ratio", "Tỷ lệ"),
        ZVP_TR("采样", "Sample", "Lấy mẫu"),
        ZVP_TR("片门", "Gate", "Khung"),
        ZVP_TR("校色", "Color", "Màu"),
        ZVP_TR("拨杆", "Lever", "Cần zoom"),
        "cRAW",
        ZVP_TR("外录", "Rec", "Ghi"),
        ZVP_TR("设置", "Setup", "Cài đặt")
    };
    for (int i = 0; i < ZVP_PAGE_COUNT; ++i) {
        lv_obj_t *btn = lv_button_create(ui->nav_list);
        lv_obj_set_size(btn, 85, 48);
        style_mono_btn(btn);
        lv_obj_set_style_pad_hor(btn, 2, 0);
        lv_obj_set_style_pad_ver(btn, 4, 0);
        lv_obj_add_event_cb(btn, on_nav_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        lv_obj_t *lbl = make_label(btn, nav_titles[i], &zvp_font_zh20, ZVP_COLOR_WHITE);
        lv_obj_center(lbl);
        ui->nav_btns[i] = btn;
    }

    ui->lbl_nav_hint = make_label(ui->left_nav, ZVP_TR("C1 开/关", "C1 Menu", "Menu C1"), &zvp_font_zh18, ZVP_COLOR_TEXT_SUB);
    lv_obj_set_width(ui->lbl_nav_hint, 88);
    lv_obj_set_style_text_align(ui->lbl_nav_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_top(ui->lbl_nav_hint, 1, 0);

    /* 右侧二级操作区：非LUT页为 522x464，LUT页极限压窄至 92x464 留出右半屏透明取景 */
    ui->right_panel = lv_obj_create(ui->scr);
    lv_obj_set_pos(ui->right_panel, 110, 8);
    lv_obj_set_size(ui->right_panel, 522, 464);
    style_glass_panel(ui->right_panel, 10);
    lv_obj_set_style_pad_all(ui->right_panel, 10, 0);
    lv_obj_set_scrollbar_mode(ui->right_panel, LV_SCROLLBAR_MODE_OFF);
    lv_obj_clear_flag(ui->right_panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(ui->right_panel, LV_OBJ_FLAG_CLICKABLE);

    for (int i = 0; i < ZVP_PAGE_COUNT; ++i) {
        lv_obj_t *p = lv_obj_create(ui->right_panel);
        lv_obj_remove_style_all(p);
        lv_obj_set_pos(p, 0, 0);
        if (i == ZVP_PAGE_LUT) {
            lv_obj_set_size(p, 98, 408);
        } else if (i == ZVP_PAGE_COLOR_CAL) {
            lv_obj_set_size(p, 124, 452);
        } else {
            lv_obj_set_size(p, 502, 444);
            lv_obj_set_style_pad_left(p, 36, 0);
        }
        lv_obj_clear_flag(p, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
        ui->pages[i] = p;
    }

    /* 外录暂留空；片门已实现 5.1K 与 Mode 10 全幅 2K 3:2 */
    build_lut_page(ui, ui->pages[ZVP_PAGE_LUT]);
    build_custom_shutter_page(ui, ui->pages[ZVP_PAGE_CUSTOM_SHUTTER]);
    build_color_cal_page(ui, ui->pages[ZVP_PAGE_COLOR_CAL]);
    build_zoom_lever_page(ui, ui->pages[ZVP_PAGE_ZOOM_LEVER]);
    build_aspect_page(ui, ui->pages[ZVP_PAGE_ASPECT_RATIO]);
    build_craw_page(ui, ui->pages[ZVP_PAGE_2K_CRAW]);
    build_hires_page(ui, ui->pages[ZVP_PAGE_1080P_OVERSAMPLE]);
    build_opengate_page(ui, ui->pages[ZVP_PAGE_OPEN_GATE]);
    build_settings_page(ui, ui->pages[ZVP_PAGE_SETTINGS]);
    build_mini_widget(ui, ui->scr);
    build_palette_widgets(ui, ui->scr);
    build_lut_top_layer(ui, ui->scr);
    build_lut_fine_layer(ui, ui->scr);
    build_cal_top_layer(ui, ui->scr);
    build_cal_fine_layer(ui, ui->scr);

    /* 变焦拨杆下拉选择浮层（置于最顶层遮罩内，支持点击外部取消） */
    ui->zoom_drop_backdrop = lv_obj_create(ui->scr);
    lv_obj_remove_style_all(ui->zoom_drop_backdrop);
    lv_obj_set_pos(ui->zoom_drop_backdrop, 0, 0);
    lv_obj_set_size(ui->zoom_drop_backdrop, ZVP_SCREEN_WIDTH, ZVP_SCREEN_HEIGHT);
    lv_obj_set_style_bg_color(ui->zoom_drop_backdrop, ZVP_COLOR_BG_BLACK, 0);
    lv_obj_set_style_bg_opa(ui->zoom_drop_backdrop, 120, 0);
    lv_obj_add_flag(ui->zoom_drop_backdrop, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(ui->zoom_drop_backdrop, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(ui->zoom_drop_backdrop, on_zoom_drop_backdrop_clicked, LV_EVENT_CLICKED, NULL);

    ui->zoom_drop_win = lv_obj_create(ui->zoom_drop_backdrop);
    lv_obj_set_pos(ui->zoom_drop_win, 148, 30);
    lv_obj_set_size(ui->zoom_drop_win, 404, 420);
    style_glass_panel(ui->zoom_drop_win, 10);
    lv_obj_set_style_bg_opa(ui->zoom_drop_win, 236, 0);
    lv_obj_set_style_border_width(ui->zoom_drop_win, 2, 0);
    lv_obj_set_style_border_opa(ui->zoom_drop_win, 220, 0);
    lv_obj_set_style_pad_all(ui->zoom_drop_win, 10, 0);
    lv_obj_set_flex_flow(ui->zoom_drop_win, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ui->zoom_drop_win, 8, 0);
    lv_obj_clear_flag(ui->zoom_drop_win, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *zd_hdr = lv_obj_create(ui->zoom_drop_win);
    lv_obj_remove_style_all(zd_hdr);
    lv_obj_set_size(zd_hdr, 380, 34);
    lv_obj_set_flex_flow(zd_hdr, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(zd_hdr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(zd_hdr, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    ui->lbl_zoom_drop_title = make_label(zd_hdr, ZVP_TR("变焦拨杆 W 端功能", "Zoom Lever W Function", "Chức năng cần zoom W"), &zvp_font_zh24, ZVP_COLOR_WHITE);
    lv_obj_t *zd_close = lv_button_create(zd_hdr);
    lv_obj_set_size(zd_close, 68, 30);
    style_mono_btn(zd_close);
    lv_obj_add_event_cb(zd_close, on_zoom_drop_backdrop_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)1u);
    lv_obj_t *zd_close_lbl = make_label(zd_close, ZVP_TR("取消", "Close", "Đóng"), &zvp_font_zh18, ZVP_COLOR_WHITE);
    lv_obj_center(zd_close_lbl);

    ui->zoom_drop_list = lv_obj_create(ui->zoom_drop_win);
    lv_obj_remove_style_all(ui->zoom_drop_list);
    lv_obj_set_size(ui->zoom_drop_list, 380, 352);
    lv_obj_set_flex_flow(ui->zoom_drop_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(ui->zoom_drop_list, 5, 0);
    lv_obj_set_style_bg_opa(ui->zoom_drop_list, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(ui->zoom_drop_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(ui->zoom_drop_list, LV_DIR_VER);
    lv_obj_clear_flag(ui->zoom_drop_list, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_scrollbar_mode(ui->zoom_drop_list, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_width(ui->zoom_drop_list, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(ui->zoom_drop_list, ZVP_COLOR_WHITE, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(ui->zoom_drop_list, LV_OPA_70, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(ui->zoom_drop_list, 2, LV_PART_SCROLLBAR);

    for (uint32_t i = 0u; i < ZVP_ZOOM_FUNC_COUNT; i++) {
        lv_obj_t *zb = lv_button_create(ui->zoom_drop_list);
        lv_obj_set_size(zb, 368, 42);
        style_mono_btn(zb);
        lv_obj_set_style_radius(zb, 6, 0);
        lv_obj_set_style_pad_hor(zb, 12, 0);
        lv_obj_add_event_cb(zb, on_zoom_drop_item_clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)i);
        lv_obj_t *zl = make_label(zb, zoom_func_ui_label((zvp_zoom_func_t)i), &zvp_font_zh20, ZVP_COLOR_WHITE);
        lv_obj_align(zl, LV_ALIGN_LEFT_MID, 0, 0);
        ui->zoom_drop_btns[i] = zb;
    }
    lv_obj_add_flag(ui->zoom_drop_backdrop, LV_OBJ_FLAG_HIDDEN);
    build_hires_modal(ui, ui->scr);

    ui->built = true;
    zvp_ui_switch_page(ui, ZVP_PAGE_LUT);
    set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_LUT]);
    zvp_ui_refresh(ui);
}

void zvp_ui_switch_page(zvp_ui_t *ui, zvp_ui_page_t page)
{
    if (!ui || !ui->built || page >= ZVP_PAGE_COUNT) {
        return;
    }
    if (ui->zoom_drop_open && page != ZVP_PAGE_ZOOM_LEVER) {
        ui->zoom_drop_open = false;
        if (ui->zoom_drop_backdrop) {
            lv_obj_add_flag(ui->zoom_drop_backdrop, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (ui->hires_modal_open && page != ZVP_PAGE_1080P_OVERSAMPLE) {
        ui->hires_modal_open = false;
        if (ui->hires_modal_backdrop) {
            lv_obj_add_flag(ui->hires_modal_backdrop, LV_OBJ_FLAG_HIDDEN);
        }
    }
    ui->active_page = page;
    if (ui->right_panel) {
        if (page == ZVP_PAGE_LUT) {
            lv_obj_set_pos(ui->right_panel, 110, 54);
            lv_obj_set_size(ui->right_panel, 108, 418);
            lv_obj_set_style_pad_all(ui->right_panel, 4, 0);
            zvp_runtime_t *rt = zvp_runtime_get();
            if (rt) {
                if (rt->lut.active_sel > 0u && rt->lut.active_sel < rt->lut.num_slots) {
                    if (!(ui->lut_cat == ZVP_LUT_CAT_FAV && zvp_lut_is_favorite(&rt->lut, rt->lut.active_sel))) {
                        ui->lut_cat = lut_slot_category(&rt->lut, rt->lut.active_sel);
                    }
                } else if (ui->lut_cat == ZVP_LUT_CAT_FAV && zvp_lut_favorite_count(&rt->lut) == 0u) {
                    ui->lut_cat = ZVP_LUT_CAT_SONY;
                }
                lut_rebuild_visible_rows(ui, &rt->lut);
            }
        } else if (page == ZVP_PAGE_COLOR_CAL) {
            lv_obj_set_pos(ui->right_panel, 110, 8);
            lv_obj_set_size(ui->right_panel, 136, 464);
            lv_obj_set_style_pad_all(ui->right_panel, 6, 0);
        } else {
            lv_obj_set_pos(ui->right_panel, 110, 8);
            lv_obj_set_size(ui->right_panel, 522, 464);
            lv_obj_set_style_pad_all(ui->right_panel, 10, 0);
        }
    }
    if (page == ZVP_PAGE_CUSTOM_SHUTTER) {
        zvp_runtime_t *rt = zvp_runtime_get();
        if (rt && rt->sound.count <= 2u) {
            zvp_sound_scan(&rt->sound);
            zvp_ui_refresh(ui);
        }
    } else if (page == ZVP_PAGE_COLOR_CAL) {
        zvp_runtime_t *rt = zvp_runtime_get();
        if (rt && zvp_color_cal_sync_external_bright(&rt->color_cal, zvp_monotonic_ms())) {
            zvp_ui_refresh(ui);
        }
    } else if (page == ZVP_PAGE_1080P_OVERSAMPLE) {
        zvp_runtime_t *rt = zvp_runtime_get();
        if (rt) {
            hires_sync_ui(ui, rt);
        }
    }
    for (int i = 0; i < ZVP_PAGE_COUNT; ++i) {
        if (i == (int)page) {
            lv_obj_add_state(ui->nav_btns[i], LV_STATE_CHECKED);
            lv_obj_t *lbl = lv_obj_get_child(ui->nav_btns[i], 0);
            if (lbl) lv_obj_set_style_text_color(lbl, ZVP_COLOR_BG_BLACK, 0);
            lv_obj_clear_flag(ui->pages[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_clear_state(ui->nav_btns[i], LV_STATE_CHECKED);
            lv_obj_t *lbl = lv_obj_get_child(ui->nav_btns[i], 0);
            if (lbl) lv_obj_set_style_text_color(lbl, ZVP_COLOR_WHITE, 0);
            lv_obj_add_flag(ui->pages[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    zvp_ui_sync_overlay(ui);
}

/* 清晰直观的左右分栏 + 二维信道网格导航 */
bool zvp_ui_handle_nav_key(zvp_ui_t *ui, uint32_t act_mask)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!ui || !ui->built || !rt) {
        return false;
    }

    lv_obj_t *cur = ui->focused_obj;

    /* 0. 焦点位于单行 1x(PARAM_COUNT+2) 全透明三级微调条 (←/→切项, ↑/↓/拨轮直接调值, OK保存/重置/收藏) */
    if (ui->active_page == ZVP_PAGE_LUT && rt->lut.active_sel > 0u) {
        enum { k_fine_tiles = ZVP_LUT_PARAM_COUNT + 2 };
        lv_obj_t *fine_row[k_fine_tiles];
        for (int k = 0; k < (int)ZVP_LUT_PARAM_COUNT; k++) {
            fine_row[k] = ui->lut_param_btns[k];
        }
        fine_row[ZVP_LUT_PARAM_COUNT] = ui->btn_lut_fine_reset;
        fine_row[ZVP_LUT_PARAM_COUNT + 1] = ui->btn_lut_fine_fav;
        int fidx = -1;
        for (int k = 0; k < k_fine_tiles; k++) {
            if (cur == fine_row[k]) {
                fidx = k;
                break;
            }
        }
        if (fidx >= 0) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                if (fidx == 0) {
                    /* 最左格往左直接无缝回到二级列表当前高亮 LUT 行 */
                    lut_focus_slot_or_cat(ui, &rt->lut);
                    zvp_ui_refresh(ui);
                } else {
                    int prev = fidx - 1;
                    if (prev < (int)ZVP_LUT_PARAM_COUNT) ui->lut_fine_param = (zvp_lut_param_t)prev;
                    set_focus_obj(ui, fine_row[prev]);
                    zvp_ui_refresh(ui);
                }
                return true;
            }
            if (act_mask & ZVP_ACT_NAV_RIGHT) {
                if (fidx < (k_fine_tiles - 1)) {
                    int next = fidx + 1;
                    if (next < (int)ZVP_LUT_PARAM_COUNT) ui->lut_fine_param = (zvp_lut_param_t)next;
                    set_focus_obj(ui, fine_row[next]);
                    zvp_ui_refresh(ui);
                }
                return true;
            }
            if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_NEXT)) {
                if (fidx < (int)ZVP_LUT_PARAM_COUNT) {
                    ui->lut_fine_param = (zvp_lut_param_t)fidx;
                    trigger_lut_fine_step(rt, 1, "fine_inc");
                }
                return true;
            }
            if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_PREV)) {
                if (fidx < (int)ZVP_LUT_PARAM_COUNT) {
                    ui->lut_fine_param = (zvp_lut_param_t)fidx;
                    trigger_lut_fine_step(rt, -1, "fine_dec");
                }
                return true;
            }
            if (act_mask & ZVP_ACT_NAV_ENTER) {
                if (fidx == (int)ZVP_LUT_PARAM_COUNT) {
                    trigger_lut_fine_reset(rt, "key_reset");
                } else if (fidx == (int)ZVP_LUT_PARAM_COUNT + 1) {
                    trigger_lut_favorite_toggle(rt, rt->lut.active_sel, "key_fav");
                } else {
                    (void)zvp_lut_flush_pending_cfg(&rt->lut);
                    rt->lut_cfg_dirty_ms = 0u;
                    zvp_ui_refresh(ui);
                }
                return true;
            }
            return true;
        }
    }

    if (!cur) {
        cur = ui->nav_btns[ui->active_page];
        set_focus_obj(ui, cur);
    }

    /* 1. 焦点位于左侧一级菜单栏 */
    for (int i = 0; i < ZVP_PAGE_COUNT; ++i) {
        if (cur == ui->nav_btns[i]) {
            if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                int next = (i + ZVP_PAGE_COUNT - 1) % ZVP_PAGE_COUNT;
                zvp_ui_switch_page(ui, (zvp_ui_page_t)next);
                set_focus_obj(ui, ui->nav_btns[next]);
                return true;
            }
            if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                int next = (i + 1) % ZVP_PAGE_COUNT;
                zvp_ui_switch_page(ui, (zvp_ui_page_t)next);
                set_focus_obj(ui, ui->nav_btns[next]);
                return true;
            }
            if (act_mask & (ZVP_ACT_NAV_RIGHT | ZVP_ACT_NAV_ENTER)) {
                zvp_ui_switch_page(ui, (zvp_ui_page_t)i);
                lv_obj_t *first = NULL;
                if (i == ZVP_PAGE_LUT) {
                    lut_focus_slot_or_cat(ui, &rt->lut);
                    zvp_ui_refresh(ui);
                    return true;
                } else if (i == ZVP_PAGE_CUSTOM_SHUTTER) {
                    first = ui->btn_shutter_enable;
                } else if (i == ZVP_PAGE_COLOR_CAL) {
                    first = ui->btn_cal_enable;
                } else if (i == ZVP_PAGE_ZOOM_LEVER) {
                    first = ui->btn_zoom_w_card;
                } else if (i == ZVP_PAGE_ASPECT_RATIO) {
                    first = ui->btn_aspect_enable;
                } else if (i == ZVP_PAGE_2K_CRAW) {
                    first = ui->btn_craw_mode;
                } else if (i == ZVP_PAGE_1080P_OVERSAMPLE) {
                    hires_sync_ui(ui, rt);
                    uint32_t sel = hires_default_cat_slot(rt);
                    first = ui->hires_cat_btns[sel];
                } else if (i == ZVP_PAGE_OPEN_GATE) {
                    uint32_t sel = ((uint32_t)rt->opengate.mode < ZVP_OPENGATE_PAGE_OPT_COUNT) ? (uint32_t)rt->opengate.mode : 0u;
                    first = ui->opengate_opt_btns[sel];
                } else if (i == ZVP_PAGE_SETTINGS) {
                    first = ui->btn_c1_mode;
                }
                if (first) {
                    set_focus_obj(ui, first);
                }
                return true;
            }
            return true;
        }
    }

    /* 1.5 焦点位于中栏 Page 1 (上方独立横栏 [关闭|索尼|富士|理光|松下|宾徕|SD卡导入] + 下方窄列表/SD包列表) */
    if (ui->active_page == ZVP_PAGE_LUT) {
        lut_rebuild_visible_rows(ui, &rt->lut);
        uint32_t vis = ui->lut_sd_mode ? lut_sd_visible_rows(ui) : ui->lut_visible_count;
        uint32_t cat_idx = (ui->lut_cat < ZVP_LUT_CAT_COUNT) ? ui->lut_cat : 0u;
        enum { k_top_cnt = ZVP_LUT_CAT_COUNT + 2, k_sd_idx = ZVP_LUT_CAT_COUNT + 1 };
        lv_obj_t *top_btns[k_top_cnt];
        top_btns[0] = ui->btn_lut_off;
        for (uint32_t c = 0u; c < ZVP_LUT_CAT_COUNT; c++) {
            top_btns[1u + c] = ui->lut_cat_btns[c];
        }
        top_btns[k_sd_idx] = ui->btn_lut_sd;

        for (int t = 0; t < k_top_cnt; t++) {
            if (cur == top_btns[t]) {
                if (act_mask & ZVP_ACT_NAV_LEFT) {
                    if (t == 0) {
                        ui->lut_sd_mode = false;
                        set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_LUT]);
                        zvp_ui_sync_overlay(ui);
                    } else {
                        int prev = t - 1;
                        if (prev >= 1 && prev <= (int)ZVP_LUT_CAT_COUNT) {
                            ui->lut_sd_mode = false;
                            ui->lut_cat = (uint8_t)(prev - 1);
                            lut_rebuild_visible_rows(ui, &rt->lut);
                            zvp_ui_sync_overlay(ui);
                        }
                        set_focus_obj(ui, top_btns[prev]);
                    }
                } else if (act_mask & ZVP_ACT_NAV_RIGHT) {
                    if (t < k_sd_idx) {
                        int next = t + 1;
                        if (next >= 1 && next <= (int)ZVP_LUT_CAT_COUNT) {
                            ui->lut_sd_mode = false;
                            ui->lut_cat = (uint8_t)(next - 1);
                            lut_rebuild_visible_rows(ui, &rt->lut);
                            zvp_ui_sync_overlay(ui);
                        }
                        set_focus_obj(ui, top_btns[next]);
                    }
                } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                    if (t == k_sd_idx && !ui->lut_sd_mode) {
                        trigger_lut_enter_sd_mode(rt, "key_sd_down");
                    } else if (ui->lut_sd_mode) {
                        if (vis > 0u) set_focus_obj(ui, ui->lut_row_btns[0]);
                    } else if (vis > 0u && ui->lut_row_slots[0] != 0xFFu) {
                        int act_row = lut_find_row_for_slot(ui, rt->lut.active_sel);
                        if (act_row >= 0) {
                            set_focus_obj(ui, ui->lut_row_btns[act_row]);
                        } else {
                            set_focus_obj(ui, ui->lut_row_btns[0]);
                            trigger_lut_preview_slot(rt, ui->lut_row_slots[0], false, "top_down");
                            zvp_ui_refresh(ui);
                        }
                    }
                } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                    if (t == 0) {
                        ui->lut_sd_mode = false;
                        trigger_lut_preview_slot(rt, 0u, true, "key_off");
                        zvp_ui_sync_overlay(ui);
                    } else if (t == k_sd_idx) {
                        trigger_lut_enter_sd_mode(rt, "key_sd_enter");
                    } else if (vis > 0u && ui->lut_row_slots[0] != 0xFFu) {
                        ui->lut_sd_mode = false;
                        zvp_ui_sync_overlay(ui);
                        int act_row = lut_find_row_for_slot(ui, rt->lut.active_sel);
                        if (act_row >= 0) {
                            set_focus_obj(ui, ui->lut_row_btns[act_row]);
                        } else {
                            set_focus_obj(ui, ui->lut_row_btns[0]);
                            trigger_lut_preview_slot(rt, ui->lut_row_slots[0], false, "cat_enter");
                            zvp_ui_refresh(ui);
                        }
                    }
                }
                return true;
            }
        }

        for (uint32_t r = 0u; r < vis; r++) {
            if (cur == ui->lut_row_btns[r]) {
                if (act_mask & ZVP_ACT_NAV_LEFT) {
                    if (ui->lut_sd_mode) {
                        ui->lut_sd_mode = false;
                        zvp_ui_sync_overlay(ui);
                        set_focus_obj(ui, ui->btn_lut_sd);
                    } else {
                        (void)zvp_lut_flush_pending_cfg(&rt->lut);
                        rt->lut_cfg_dirty_ms = 0u;
                        set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_LUT]);
                    }
                    return true;
                }
                if (ui->lut_sd_mode) {
                    if (!ui->lut_sd_mode && ui->lut_row_slots[r] == 0xFFu) {
                    if (act_mask & ZVP_ACT_NAV_UP) {
                        set_focus_obj(ui, ui->lut_cat_btns[cat_idx]);
                    }
                    return true;
                }
                if (act_mask & ZVP_ACT_NAV_UP) {
                        if (r == 0u) set_focus_obj(ui, ui->btn_lut_sd);
                        else set_focus_obj(ui, ui->lut_row_btns[r - 1u]);
                    } else if (act_mask & ZVP_ACT_DIAL_PREV) {
                        set_focus_obj(ui, ui->lut_row_btns[(r + vis - 1u) % vis]);
                    } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                        set_focus_obj(ui, ui->lut_row_btns[(r + 1u) % vis]);
                    } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                        trigger_lut_sd_row_activate(rt, r, "key_sd_row");
                    }
                    zvp_ui_refresh(ui);
                    return true;
                }
                if (!ui->lut_sd_mode && ui->lut_row_slots[r] == 0xFFu) {
                    if (act_mask & ZVP_ACT_NAV_UP) {
                        set_focus_obj(ui, ui->lut_cat_btns[cat_idx]);
                    }
                    return true;
                }
                if (act_mask & ZVP_ACT_NAV_UP) {
                    if (r == 0u) {
                        set_focus_obj(ui, ui->lut_cat_btns[cat_idx]);
                    } else {
                        set_focus_obj(ui, ui->lut_row_btns[r - 1u]);
                        trigger_lut_preview_slot(rt, ui->lut_row_slots[r - 1u], false, "scroll_up");
                        zvp_ui_refresh(ui);
                    }
                    return true;
                }
                if (act_mask & ZVP_ACT_DIAL_PREV) {
                    uint32_t next = (r + vis - 1u) % vis;
                    set_focus_obj(ui, ui->lut_row_btns[next]);
                    trigger_lut_preview_slot(rt, ui->lut_row_slots[next], false, "dial_prev");
                    zvp_ui_refresh(ui);
                    return true;
                }
                if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                    uint32_t next = (r + 1u) % vis;
                    set_focus_obj(ui, ui->lut_row_btns[next]);
                    trigger_lut_preview_slot(rt, ui->lut_row_slots[next], false, "scroll_down");
                    zvp_ui_refresh(ui);
                    return true;
                }
                if (act_mask & (ZVP_ACT_NAV_RIGHT | ZVP_ACT_NAV_ENTER)) {
                    if (rt->lut.active_sel > 0u) {
                        if ((uint32_t)ui->lut_fine_param >= ZVP_LUT_PARAM_COUNT) {
                            ui->lut_fine_param = ZVP_LUT_PARAM_STRENGTH;
                        }
                        set_focus_obj(ui, ui->lut_param_btns[ui->lut_fine_param]);
                        zvp_ui_refresh(ui);
                    } else {
                        trigger_lut_preview_slot(rt, ui->lut_row_slots[r], true, "key_apply");
                        zvp_ui_refresh(ui);
                    }
                    return true;
                }
                return true;
            }
        }

        lut_focus_slot_or_cat(ui, &rt->lut);
        return true;
    }

    /* 3. 焦点位于右侧 Page (自定义快门音) */
    if (ui->active_page == ZVP_PAGE_CUSTOM_SHUTTER) {
        if (cur == ui->btn_shutter_enable) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_CUSTOM_SHUTTER]);
            } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_mini_enable);
            } else if (act_mask & ZVP_ACT_DIAL_PREV) {
                set_focus_obj(ui, ui->btn_sound_test);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_shutter_sound_toggle(rt, "key");
            }
            return true;
        }
        if (cur == ui->btn_mini_enable) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_CUSTOM_SHUTTER]);
            } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_shutter_enable);
            } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_sound_prev);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_mini_widget_toggle(rt, "key");
            }
            return true;
        }
        if (cur == ui->btn_sound_prev) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_CUSTOM_SHUTTER]);
            } else if (act_mask & (ZVP_ACT_NAV_RIGHT | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_sound_next);
            } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_mini_enable);
            } else if (act_mask & ZVP_ACT_NAV_DOWN) {
                set_focus_obj(ui, ui->btn_sound_test);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_sound_step(rt, -1, "key");
            }
            return true;
        }
        if (cur == ui->btn_sound_next) {
            if (act_mask & (ZVP_ACT_NAV_LEFT | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_sound_prev);
            } else if (act_mask & ZVP_ACT_NAV_UP) {
                set_focus_obj(ui, ui->btn_mini_enable);
            } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_sound_test);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_sound_step(rt, 1, "key");
            }
            return true;
        }
        if (cur == ui->btn_sound_test) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_CUSTOM_SHUTTER]);
            } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_sound_next);
            } else if (act_mask & ZVP_ACT_DIAL_NEXT) {
                set_focus_obj(ui, ui->btn_shutter_enable);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_sound_play(rt, "key");
            }
            return true;
        }

        set_focus_obj(ui, ui->btn_shutter_enable);
        return true;
    }

    /* 4. 焦点位于右侧 Page (纵横比) */
    if (ui->active_page == ZVP_PAGE_ASPECT_RATIO) {
        if (cur == ui->btn_aspect_enable) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_ASPECT_RATIO]);
            } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->aspect_btns[0]);
            } else if (act_mask & ZVP_ACT_DIAL_PREV) {
                set_focus_obj(ui, ui->btn_aspect_par);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_aspect_toggle(rt, "key");
            }
            return true;
        }

        for (size_t i = 0; i < ZVP_ASPECT_PRESET_COUNT; ++i) {
            if (cur == ui->aspect_btns[i]) {
                if (act_mask & ZVP_ACT_NAV_ENTER) {
                    trigger_aspect_preset(rt, (uint8_t)i, "key");
                } else if (act_mask & ZVP_ACT_DIAL_NEXT) {
                    if (i + 1u < ZVP_ASPECT_PRESET_COUNT) {
                        set_focus_obj(ui, ui->aspect_btns[i + 1u]);
                    } else {
                        set_focus_obj(ui, ui->btn_aspect_style);
                    }
                } else if (act_mask & ZVP_ACT_DIAL_PREV) {
                    if (i == 0u) {
                        set_focus_obj(ui, ui->btn_aspect_enable);
                    } else {
                        set_focus_obj(ui, ui->aspect_btns[i - 1u]);
                    }
                } else if (act_mask & ZVP_ACT_NAV_LEFT) {
                    if ((i % 4u) == 0u) {
                        set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_ASPECT_RATIO]);
                    } else {
                        set_focus_obj(ui, ui->aspect_btns[i - 1u]);
                    }
                } else if (act_mask & ZVP_ACT_NAV_RIGHT) {
                    if ((i % 4u) < 3u && (i + 1u) < ZVP_ASPECT_PRESET_COUNT) {
                        set_focus_obj(ui, ui->aspect_btns[i + 1u]);
                    }
                } else if (act_mask & ZVP_ACT_NAV_UP) {
                    if (i < 4u) {
                        set_focus_obj(ui, ui->btn_aspect_enable);
                    } else {
                        set_focus_obj(ui, ui->aspect_btns[i - 4u]);
                    }
                } else if (act_mask & ZVP_ACT_NAV_DOWN) {
                    if (i + 4u < ZVP_ASPECT_PRESET_COUNT) {
                        set_focus_obj(ui, ui->aspect_btns[i + 4u]);
                    } else {
                        size_t col = i % 4u;
                        lv_obj_t *dst = (col == 0u) ? ui->btn_aspect_style
                                                    : ((col <= 2u) ? ui->btn_aspect_guide : ui->btn_aspect_par);
                        set_focus_obj(ui, dst);
                    }
                }
                return true;
            }
        }

        if (cur == ui->btn_aspect_style) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_ASPECT_RATIO]);
            } else if (act_mask & (ZVP_ACT_NAV_RIGHT | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_aspect_guide);
            } else if (act_mask & ZVP_ACT_DIAL_PREV) {
                set_focus_obj(ui, ui->aspect_btns[ZVP_ASPECT_PRESET_COUNT - 1u]);
            } else if (act_mask & ZVP_ACT_NAV_UP) {
                set_focus_obj(ui, ui->aspect_btns[8]);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_aspect_style_cycle(rt, 1, "key");
            }
            return true;
        }

        if (cur == ui->btn_aspect_guide) {
            if (act_mask & (ZVP_ACT_NAV_LEFT | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_aspect_style);
            } else if (act_mask & (ZVP_ACT_NAV_RIGHT | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_aspect_par);
            } else if (act_mask & ZVP_ACT_NAV_UP) {
                set_focus_obj(ui, ui->aspect_btns[9]);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_aspect_guide_cycle(rt, 1, "key");
            }
            return true;
        }

        if (cur == ui->btn_aspect_par) {
            if (act_mask & (ZVP_ACT_NAV_LEFT | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_aspect_guide);
            } else if (act_mask & ZVP_ACT_DIAL_NEXT) {
                set_focus_obj(ui, ui->btn_aspect_enable);
            } else if (act_mask & ZVP_ACT_NAV_UP) {
                set_focus_obj(ui, ui->aspect_btns[11]);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_aspect_par_cycle(rt, 1, "key");
            }
            return true;
        }

        set_focus_obj(ui, ui->btn_aspect_enable);
        return true;
    }

    /* 5. 焦点位于右侧 Page (设置与安全) */
    if (ui->active_page == ZVP_PAGE_SETTINGS) {
        if (ui->zoom_drop_open) {
            int cur_idx = -1;
            for (int i = 0; i < (int)ZVP_ZOOM_FUNC_COUNT; i++) {
                if (cur == ui->zoom_drop_btns[i]) {
                    cur_idx = i;
                    break;
                }
            }
            if (cur_idx < 0) {
                zvp_zoom_func_t sel_f = (ui->zoom_drop_target == 0u) ? rt->input.zoom_w_func : rt->input.zoom_t_func;
                cur_idx = ((uint32_t)sel_f < ZVP_ZOOM_FUNC_COUNT) ? (int)sel_f : 0;
                set_focus_obj(ui, ui->zoom_drop_btns[cur_idx]);
                return true;
            }
            if (act_mask & (ZVP_ACT_NAV_LEFT)) {
                close_zoom_drop(rt, true);
                return true;
            }
            if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                int prev = (cur_idx + (int)ZVP_ZOOM_FUNC_COUNT - 1) % (int)ZVP_ZOOM_FUNC_COUNT;
                set_focus_obj(ui, ui->zoom_drop_btns[prev]);
                return true;
            }
            if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                int next = (cur_idx + 1) % (int)ZVP_ZOOM_FUNC_COUNT;
                set_focus_obj(ui, ui->zoom_drop_btns[next]);
                return true;
            }
            if (act_mask & ZVP_ACT_NAV_ENTER) {
                select_zoom_drop_item(rt, (zvp_zoom_func_t)cur_idx, "key");
                return true;
            }
            return true;
        }
        if (cur == ui->btn_c1_mode) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_SETTINGS]);
            } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_flip_card);
            } else if (act_mask & ZVP_ACT_DIAL_PREV) {
                set_focus_obj(ui, ui->btn_recovery);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_c1_mode_toggle(rt, "key");
            }
            return true;
        }
        if (cur == ui->btn_flip_card) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_SETTINGS]);
            } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_c1_mode);
            } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_native_touch);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_auto_flip_toggle(rt, "key");
            }
            return true;
        }
        if (cur == ui->btn_native_touch) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_SETTINGS]);
            } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_flip_card);
            } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_palette_card);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_native_touch_toggle(rt, "key");
            }
            return true;
        }
        if (cur == ui->btn_palette_card) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_SETTINGS]);
            } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_native_touch);
            } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_wifi_card);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_palette_toggle(rt, "key");
            }
            return true;
        }
        if (cur == ui->btn_wifi_card) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_SETTINGS]);
            } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_palette_card);
            } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_recovery);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_wifi5g_toggle(rt, "key");
            }
            return true;
        }
        if (cur == ui->btn_recovery) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_SETTINGS]);
            } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_wifi_card);
            } else if (act_mask & ZVP_ACT_DIAL_NEXT) {
                set_focus_obj(ui, ui->btn_c1_mode);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_recovery(rt, "key");
            }
            return true;
        }

        set_focus_obj(ui, ui->btn_c1_mode);
        return true;
    }

    /* 4.2 焦点位于变焦拨杆页 */
    if (ui->active_page == ZVP_PAGE_ZOOM_LEVER) {
        bool is_t = (cur == ui->btn_zoom_t_card);
        if (cur != ui->btn_zoom_w_card && !is_t) {
            set_focus_obj(ui, ui->btn_zoom_w_card);
            return true;
        }
        if (act_mask & ZVP_ACT_NAV_LEFT) {
            set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_ZOOM_LEVER]);
        } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_PREV | ZVP_ACT_DIAL_NEXT)) {
            set_focus_obj(ui, is_t ? ui->btn_zoom_w_card : ui->btn_zoom_t_card);
        } else if (act_mask & ZVP_ACT_NAV_ENTER) {
            open_zoom_drop(rt, is_t ? 1u : 0u, is_t ? "key_t" : "key_w");
        }
        return true;
    }

    /* 4.5 焦点位于屏幕校色页（左副栏 5 按钮 <-> 右下 1x9 参数微调磁贴条） */
    if (ui->active_page == ZVP_PAGE_COLOR_CAL) {
        lv_obj_t *side_btns[5] = {
            ui->btn_cal_enable, ui->btn_cal_bright, ui->btn_cal_compare,
            ui->btn_cal_preset, ui->btn_cal_reset
        };
        for (int s = 0; s < 5; s++) {
            if (cur == side_btns[s]) {
                if (act_mask & ZVP_ACT_NAV_LEFT) {
                    set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_COLOR_CAL]);
                } else if (act_mask & ZVP_ACT_NAV_RIGHT) {
                    uint32_t p = ((uint32_t)ui->cal_sel_param < ZVP_CAL_PARAM_COUNT)
                                     ? (uint32_t)ui->cal_sel_param
                                     : 0u;
                    ui->cal_sel_param = (zvp_cal_param_t)p;
                    if (ui->cal_param_btns[p]) {
                        set_focus_obj(ui, ui->cal_param_btns[p]);
                    }
                    zvp_ui_refresh(ui);
                } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                    set_focus_obj(ui, side_btns[(s + 4) % 5]);
                } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                    set_focus_obj(ui, side_btns[(s + 1) % 5]);
                } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                    if (s == 0) trigger_cal_toggle_enable(rt, "key");
                    else if (s == 1) trigger_cal_cycle_bright(rt, 1, "key");
                    else if (s == 2) trigger_cal_toggle_compare(rt, "key");
                    else if (s == 3) trigger_cal_cycle_preset(rt, 1, "key");
                    else trigger_cal_reset(rt, "key");
                }
                return true;
            }
        }

        lv_obj_t *fine_row[9] = {
            ui->cal_param_btns[0], ui->cal_param_btns[1], ui->cal_param_btns[2],
            ui->cal_param_btns[3], ui->cal_param_btns[4], ui->cal_param_btns[5],
            ui->cal_param_btns[6], ui->cal_param_btns[7], ui->btn_cal_fine_reset
        };
        for (int f = 0; f < 9; f++) {
            if (cur == fine_row[f]) {
                if (act_mask & ZVP_ACT_NAV_LEFT) {
                    if (f == 0) {
                        set_focus_obj(ui, ui->btn_cal_enable);
                    } else {
                        int prev = f - 1;
                        if (prev < (int)ZVP_CAL_PARAM_COUNT) {
                            ui->cal_sel_param = (zvp_cal_param_t)prev;
                        }
                        set_focus_obj(ui, fine_row[prev]);
                        zvp_ui_refresh(ui);
                    }
                } else if (act_mask & ZVP_ACT_NAV_RIGHT) {
                    if (f < 8) {
                        int next = f + 1;
                        if (next < (int)ZVP_CAL_PARAM_COUNT) {
                            ui->cal_sel_param = (zvp_cal_param_t)next;
                        }
                        set_focus_obj(ui, fine_row[next]);
                        zvp_ui_refresh(ui);
                    }
                } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_NEXT)) {
                    if (f < (int)ZVP_CAL_PARAM_COUNT) {
                        ui->cal_sel_param = (zvp_cal_param_t)f;
                        trigger_cal_step_param(rt, 1, "key_inc");
                    }
                } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_PREV)) {
                    if (f < (int)ZVP_CAL_PARAM_COUNT) {
                        ui->cal_sel_param = (zvp_cal_param_t)f;
                        trigger_cal_step_param(rt, -1, "key_dec");
                    }
                } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                    if (f == 8) {
                        trigger_cal_reset(rt, "key_fine_reset");
                    } else {
                        /* 调参过程中按 OK 键即刻一键对比原色，再按恢复，提升盲操校色效率 */
                        trigger_cal_toggle_compare(rt, "key_fine_cmp");
                    }
                }
                return true;
            }
        }

        set_focus_obj(ui, ui->btn_cal_enable);
        return true;
    }

    /* 5. 焦点位于右侧 Page 9 (2K cRAW 纯内存录制) */
    if (ui->active_page == ZVP_PAGE_2K_CRAW) {
        if (cur == ui->btn_craw_mode) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_2K_CRAW]);
            } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_craw_pool);
            } else if (act_mask & ZVP_ACT_DIAL_PREV) {
                set_focus_obj(ui, ui->btn_craw_uninstall);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_craw_cycle_mode(rt, "key");
            }
            return true;
        }
        if (cur == ui->btn_craw_pool) {
            if (act_mask & ZVP_ACT_NAV_LEFT) {
                set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_2K_CRAW]);
            } else if (act_mask & (ZVP_ACT_NAV_RIGHT | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_craw_snap);
            } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_craw_mode);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_craw_pool_toggle(rt, "key");
            }
            return true;
        }
        if (cur == ui->btn_craw_snap) {
            if (act_mask & (ZVP_ACT_NAV_LEFT | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_craw_pool);
            } else if (act_mask & (ZVP_ACT_NAV_RIGHT | ZVP_ACT_DIAL_NEXT)) {
                set_focus_obj(ui, ui->btn_craw_uninstall);
            } else if (act_mask & ZVP_ACT_NAV_UP) {
                set_focus_obj(ui, ui->btn_craw_mode);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_craw_snap(rt, "key");
            }
            return true;
        }
        if (cur == ui->btn_craw_uninstall) {
            if (act_mask & (ZVP_ACT_NAV_LEFT | ZVP_ACT_DIAL_PREV)) {
                set_focus_obj(ui, ui->btn_craw_snap);
            } else if (act_mask & ZVP_ACT_DIAL_NEXT) {
                set_focus_obj(ui, ui->btn_craw_mode);
            } else if (act_mask & ZVP_ACT_NAV_UP) {
                set_focus_obj(ui, ui->btn_craw_mode);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                trigger_craw_uninstall(rt, "key");
            }
            return true;
        }

        set_focus_obj(ui, ui->btn_craw_mode);
        return true;
    }

    /* 6. 焦点位于右侧 Page (采样总览 + 2级弹窗参数选择器) */
    if (ui->active_page == ZVP_PAGE_1080P_OVERSAMPLE) {
        if (ui->hires_modal_open) {
            bool show_fps = (ui->hires_modal_res == 2u);
            /* 0..1=帧率(24p,25/30p), 2..3=色深(10b,8b), 4..5=采样(422,420), 6..9=码率(50M..200M), 10=确定, 11=关闭 */
            lv_obj_t *m_objs[12] = {
                ui->hires_fps_btns[0],   ui->hires_fps_btns[1],
                ui->hires_depth_btns[0], ui->hires_depth_btns[1],
                ui->hires_fmt_btns[0],   ui->hires_fmt_btns[1],
                ui->hires_rate_btns[0],  ui->hires_rate_btns[1], ui->hires_rate_btns[2], ui->hires_rate_btns[3],
                ui->btn_hires_modal_ok,
                ui->btn_hires_modal_close
            };
            int first_m = show_fps ? 0 : 2;
            int span_m = 12 - first_m;
            int cur_m = -1;
            for (int k = first_m; k < 12; k++) {
                if (cur == m_objs[k]) {
                    cur_m = k;
                    break;
                }
            }
            if (cur_m < 0) {
                int def_m = show_fps ? (int)(ui->hires_pick_fps & 1u) : (2 + (int)(ui->hires_pick_depth & 1u));
                set_focus_obj(ui, m_objs[def_m]);
                return true;
            }
            if (act_mask & ZVP_ACT_DIAL_PREV) {
                int rel = (cur_m - first_m + span_m - 1) % span_m;
                set_focus_obj(ui, m_objs[first_m + rel]);
            } else if (act_mask & ZVP_ACT_DIAL_NEXT) {
                int rel = (cur_m - first_m + 1) % span_m;
                set_focus_obj(ui, m_objs[first_m + rel]);
            } else if (act_mask & (ZVP_ACT_NAV_LEFT | ZVP_ACT_NAV_RIGHT)) {
                bool is_r = (act_mask & ZVP_ACT_NAV_RIGHT) != 0u;
                int next_m = cur_m;
                if (cur_m <= 1) next_m = cur_m ^ 1;
                else if (cur_m <= 3) next_m = 2 + ((cur_m - 2) ^ 1);
                else if (cur_m <= 5) next_m = 4 + ((cur_m - 4) ^ 1);
                else if (cur_m <= 9) next_m = 6 + ((cur_m - 6 + (is_r ? 1 : 3)) % 4);
                else if (!is_r) {
                    close_hires_modal(rt, true);
                    return true;
                }
                set_focus_obj(ui, m_objs[next_m]);
            } else if (act_mask & ZVP_ACT_NAV_UP) {
                int up_map[12] = { 11, 11, 0, 1, 2, 3, 4, 4, 5, 5, 8, 10 };
                int nm = up_map[cur_m];
                if (!show_fps && nm < 2) nm = 11;
                set_focus_obj(ui, m_objs[nm]);
            } else if (act_mask & ZVP_ACT_NAV_DOWN) {
                int dn_map[12] = { 2, 3, 4, 5, 6, 8, 10, 10, 10, 10, 11, 0 };
                int nm = dn_map[cur_m];
                if (!show_fps && cur_m == 11) nm = 2;
                set_focus_obj(ui, m_objs[nm]);
            } else if (act_mask & ZVP_ACT_NAV_ENTER) {
                if (cur_m <= 1) hires_pick_param(rt, 3u, (uint8_t)cur_m, "key_modal");
                else if (cur_m <= 3) hires_pick_param(rt, 0u, (uint8_t)(cur_m - 2), "key_modal");
                else if (cur_m <= 5) hires_pick_param(rt, 1u, (uint8_t)(cur_m - 4), "key_modal");
                else if (cur_m <= 9) hires_pick_param(rt, 2u, (uint8_t)(cur_m - 6), "key_modal");
                else if (cur_m == 10) on_hires_modal_ok_clicked(NULL);
                else close_hires_modal(rt, true);
            }
            return true;
        }

        int cur_idx = -1;
        for (int i = 0; i < 4; i++) {
            if (cur == ui->hires_cat_btns[i]) {
                cur_idx = i;
                break;
            }
        }
        if (cur_idx < 0) {
            uint32_t sel = hires_default_cat_slot(rt);
            set_focus_obj(ui, ui->hires_cat_btns[sel]);
            return true;
        }
        if (act_mask & ZVP_ACT_NAV_LEFT) {
            set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_1080P_OVERSAMPLE]);
        } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
            set_focus_obj(ui, ui->hires_cat_btns[(cur_idx + 3) % 4]);
        } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
            set_focus_obj(ui, ui->hires_cat_btns[(cur_idx + 1) % 4]);
        } else if (act_mask & (ZVP_ACT_NAV_RIGHT | ZVP_ACT_NAV_ENTER)) {
            if (cur_idx == 0) {
                if (act_mask & ZVP_ACT_NAV_ENTER) {
                    trigger_hires_disable_all(rt, "key");
                }
            } else {
                uint8_t res = (cur_idx == 1) ? 0u : (cur_idx == 2) ? 1u : 2u;
                open_hires_modal(rt, res, "key");
            }
        }
        return true;
    }

    /* 7. 焦点位于右侧 Page (片门 Open Gate 3:2 选项列表) */
    if (ui->active_page == ZVP_PAGE_OPEN_GATE) {
        int cur_idx = -1;
        for (int i = 0; i < (int)ZVP_OPENGATE_PAGE_OPT_COUNT; i++) {
            if (cur == ui->opengate_opt_btns[i]) {
                cur_idx = i;
                break;
            }
        }
        if (cur_idx < 0) {
            uint32_t sel = ((uint32_t)rt->opengate.mode < ZVP_OPENGATE_PAGE_OPT_COUNT) ? (uint32_t)rt->opengate.mode : 0u;
            set_focus_obj(ui, ui->opengate_opt_btns[sel]);
            return true;
        }
        if (act_mask & ZVP_ACT_NAV_LEFT) {
            set_focus_obj(ui, ui->nav_btns[ZVP_PAGE_OPEN_GATE]);
        } else if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_DIAL_PREV)) {
            int prev = (cur_idx + (int)ZVP_OPENGATE_PAGE_OPT_COUNT - 1) % (int)ZVP_OPENGATE_PAGE_OPT_COUNT;
            set_focus_obj(ui, ui->opengate_opt_btns[prev]);
        } else if (act_mask & (ZVP_ACT_NAV_DOWN | ZVP_ACT_DIAL_NEXT)) {
            int next = (cur_idx + 1) % (int)ZVP_OPENGATE_PAGE_OPT_COUNT;
            set_focus_obj(ui, ui->opengate_opt_btns[next]);
        } else if (act_mask & ZVP_ACT_NAV_ENTER) {
            trigger_opengate_select_mode(rt, (zvp_opengate_mode_t)cur_idx, "key");
        }
        return true;
    }

    return false;
}

void zvp_ui_refresh(zvp_ui_t *ui)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!ui || !ui->built || !rt) {
        return;
    }

    /* 自定义 LUT 顶栏开关、品牌分类页签、窄列表 & 微调浮块更新 */
    if (ui->lut_list) {
        uint32_t nslots = (rt->lut.num_slots > 0u && rt->lut.num_slots <= ZVP_LUT_NUM_SLOTS)
                              ? rt->lut.num_slots
                              : 1u;
        uint32_t cur_sel = (rt->lut.active_sel < nslots) ? rt->lut.active_sel : 0u;

        if (ui->btn_lut_off) {
            set_badge_checked(ui->btn_lut_off, lv_obj_get_child(ui->btn_lut_off, 0),
                              (!ui->lut_sd_mode && cur_sel == 0u), NULL);
        }
        for (uint32_t c = 0u; c < ZVP_LUT_CAT_COUNT; c++) {
            if (ui->lut_cat_btns[c]) {
                set_badge_checked(ui->lut_cat_btns[c], lv_obj_get_child(ui->lut_cat_btns[c], 0),
                                  (!ui->lut_sd_mode && (uint8_t)c == ui->lut_cat), NULL);
            }
        }
        if (ui->btn_lut_sd) {
            set_badge_checked(ui->btn_lut_sd, lv_obj_get_child(ui->btn_lut_sd, 0),
                              ui->lut_sd_mode, NULL);
        }

        if (ui->lut_sd_mode) {
            uint32_t sd_vis = lut_sd_visible_rows(ui);
            for (uint32_t r = 0u; r < ZVP_LUT_NUM_SLOTS; r++) {
                lv_obj_t *row = ui->lut_row_btns[r];
                if (!row) continue;
                if (r >= sd_vis) {
                    lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
                    continue;
                }
                lv_obj_clear_flag(row, LV_OBJ_FLAG_HIDDEN);
                lv_obj_t *lbl_title = lv_obj_get_child(row, 0);
                lv_obj_t *lbl_badge = ui->lut_row_badges[r];
                char row_buf[80];
                char badge_buf[16];
                bool is_cur = false;
                if (!ui->lut_sd_has_card_files && r == 0u) {
                    snprintf(row_buf, sizeof(row_buf), "%s", ZVP_TR("无SD包", "No SD", "Thiếu thẻ"));
                    snprintf(badge_buf, sizeof(badge_buf), "%s", ZVP_TR("重扫", "Scan", "Quét"));
                } else {
                    uint32_t item_idx = ui->lut_sd_has_card_files ? r : (r - 1u);
                    const zvp_lut_sd_item_t *it = &ui->lut_sd_items[item_idx];
                    snprintf(row_buf, sizeof(row_buf), "%s", it->name);
                    snprintf(badge_buf, sizeof(badge_buf), "%u", (unsigned)it->look_count);
                    is_cur = it->is_current;
                }
                if (lbl_title) {
                    const char *cur_txt = lv_label_get_text(lbl_title);
                    if (!cur_txt || strcmp(cur_txt, row_buf) != 0) lv_label_set_text(lbl_title, row_buf);
                    lv_label_long_mode_t wm = (ui->focused_obj == row) ? LV_LABEL_LONG_SCROLL : LV_LABEL_LONG_CLIP;
                    if (lv_label_get_long_mode(lbl_title) != wm) lv_label_set_long_mode(lbl_title, wm);
                }
                if (lbl_badge) lv_label_set_text(lbl_badge, badge_buf);
                set_badge_checked(row, lbl_title, is_cur, NULL);
                if (ui->lut_row_fav_icons[r]) lv_obj_add_flag(ui->lut_row_fav_icons[r], LV_OBJ_FLAG_HIDDEN);
                if (lbl_badge) lv_obj_set_style_text_color(lbl_badge, is_cur ? ZVP_COLOR_BG_BLACK : ZVP_COLOR_TEXT_SUB, 0);
            }
        } else {
            lut_rebuild_visible_rows(ui, &rt->lut);
        for (uint32_t r = 0u; r < ZVP_LUT_NUM_SLOTS; r++) {
            lv_obj_t *row = ui->lut_row_btns[r];
            if (!row) continue;
            if (r >= ui->lut_visible_count) {
                lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
                continue;
            }
            lv_obj_clear_flag(row, LV_OBJ_FLAG_HIDDEN);

            uint32_t slot = ui->lut_row_slots[r];
            lv_obj_t *lbl_title = lv_obj_get_child(row, 0);
            lv_obj_t *lbl_fav = ui->lut_row_fav_icons[r];
            lv_obj_t *lbl_badge = ui->lut_row_badges[r];
            if (slot == 0xFFu) {
                if (lbl_title) {
                    set_label_if_changed(lbl_title, ZVP_TR("暂无收藏", "No Favs", "Trống"));
                    if (lv_label_get_long_mode(lbl_title) != LV_LABEL_LONG_CLIP) {
                        lv_label_set_long_mode(lbl_title, LV_LABEL_LONG_CLIP);
                    }
                    lv_obj_set_style_text_color(lbl_title, ZVP_COLOR_TEXT_SUB, 0);
                }
                if (lbl_fav) lv_obj_add_flag(lbl_fav, LV_OBJ_FLAG_HIDDEN);
                if (lbl_badge) set_label_if_changed(lbl_badge, "");
                lv_obj_clear_state(row, LV_STATE_CHECKED);
                continue;
            }

            char row_buf[80];
            const char *name = (slot < nslots)
                                   ? (rt->lut.look_short_names[slot][0]
                                          ? rt->lut.look_short_names[slot]
                                          : zvp_lut_short_display_name(rt->lut.look_ids[slot], rt->lut.look_names[slot]))
                                   : "LUT";
            snprintf(row_buf, sizeof(row_buf), "%s", name);
            if (lbl_title) {
                const char *cur_txt = lv_label_get_text(lbl_title);
                if (!cur_txt || strcmp(cur_txt, row_buf) != 0) {
                    lv_label_set_text(lbl_title, row_buf);
                }
            }

            bool is_active = (slot > 0u && slot == cur_sel);
            bool is_fav = zvp_lut_is_favorite(&rt->lut, slot);
            if (lbl_title) {
                lv_label_long_mode_t want_mode = (is_active || ui->focused_obj == row)
                                                     ? LV_LABEL_LONG_SCROLL
                                                     : LV_LABEL_LONG_CLIP;
                if (lv_label_get_long_mode(lbl_title) != want_mode) {
                    lv_label_set_long_mode(lbl_title, want_mode);
                }
            }
            if (lbl_fav) {
                if (is_fav) {
                    lv_obj_clear_flag(lbl_fav, LV_OBJ_FLAG_HIDDEN);
                    lv_obj_set_style_text_color(lbl_fav, is_active ? ZVP_COLOR_BG_BLACK : ZVP_COLOR_WHITE, 0);
                } else {
                    lv_obj_add_flag(lbl_fav, LV_OBJ_FLAG_HIDDEN);
                }
            }
            bool is_mod = zvp_lut_slot_is_modified(&rt->lut, slot);
            if (lbl_badge) {
                lv_label_set_text(lbl_badge, is_mod ? "*" : "");
            }

            if (is_active) {
                lv_obj_add_state(row, LV_STATE_CHECKED);
                if (lbl_title) lv_obj_set_style_text_color(lbl_title, ZVP_COLOR_BG_BLACK, 0);
                if (lbl_badge) lv_obj_set_style_text_color(lbl_badge, ZVP_COLOR_BG_BLACK, 0);
            } else {
                lv_obj_clear_state(row, LV_STATE_CHECKED);
                if (lbl_title) lv_obj_set_style_text_color(lbl_title, ZVP_COLOR_WHITE, 0);
                if (lbl_badge) lv_obj_set_style_text_color(lbl_badge, ZVP_COLOR_TEXT_SUB, 0);
            }
        }
        }

        /* 切换滤镜分类/SD模式或条目数变化时，重算布局并重置滚动位置，防止长列表滚动偏移污染短列表 */
        {
            static lv_obj_t *s_last_lut_list = NULL;
            static uint8_t s_last_lut_cat = 0xFFu;
            static uint8_t s_last_lut_sd = 0xFFu;
            static uint32_t s_last_lut_vis = 0xFFFFFFFFu;
            uint8_t cur_sd = ui->lut_sd_mode ? 1u : 0u;
            uint32_t cur_vis = ui->lut_sd_mode ? lut_sd_visible_rows(ui) : ui->lut_visible_count;
            bool view_changed = (s_last_lut_list != ui->lut_list ||
                                 s_last_lut_sd != cur_sd ||
                                 (!ui->lut_sd_mode && s_last_lut_cat != ui->lut_cat) ||
                                 s_last_lut_vis != cur_vis);
            if (view_changed) {
                s_last_lut_list = ui->lut_list;
                s_last_lut_sd = cur_sd;
                s_last_lut_cat = ui->lut_cat;
                s_last_lut_vis = cur_vis;
                lv_obj_update_layout(ui->lut_list);
                lv_obj_scroll_to_y(ui->lut_list, 0, LV_ANIM_OFF);
                if (ui->focused_obj &&
                    lv_obj_get_parent(ui->focused_obj) == ui->lut_list &&
                    !lv_obj_has_flag(ui->focused_obj, LV_OBJ_FLAG_HIDDEN)) {
                    lv_obj_scroll_to_view(ui->focused_obj, LV_ANIM_OFF);
                }
            } else {
                int32_t sb = lv_obj_get_scroll_bottom(ui->lut_list);
                if (sb < 0) {
                    int32_t target_y = lv_obj_get_scroll_y(ui->lut_list) + sb;
                    lv_obj_scroll_to_y(ui->lut_list, (target_y > 0) ? target_y : 0, LV_ANIM_OFF);
                }
            }
        }
    }

    update_lut_fine_visual(ui, rt);

    /* 5GHz 状态更新（设置页卡片） */
    if (ui->btn_wifi_card) {
        set_badge_checked(ui->badge_wifi5g, ui->lbl_wifi5g_badge,
                          rt->wifi.enabled, rt->wifi.enabled ? ZVP_TR("已开启", "ON", "Bật") : ZVP_TR("已关闭", "OFF", "Tắt"));
        set_label_if_changed(ui->lbl_wifi_status, rt->wifi.last_msg);
    }

    /* 自定义快门音页及小悬浮窗更新 */
    set_badge_checked(ui->badge_shutter_enable, ui->lbl_shutter_badge,
                      rt->shutter_sound_enabled, rt->shutter_sound_enabled ? ZVP_TR("已开启", "ON", "Bật") : ZVP_TR("已关闭", "OFF", "Tắt"));
    set_label_if_changed(ui->lbl_shutter_status,
                         rt->shutter_sound_enabled
                             ? ZVP_TR("快门按下自动播放", "Auto play on shutter", "Phát âm khi bấm chụp")
                             : ZVP_TR("已关闭 (点击或OK开启)", "OFF (Tap or OK to enable)", "Tắt (chạm hoặc nhấn OK để bật)"));
    set_badge_checked(ui->badge_mini_enable, ui->lbl_mini_badge,
                      rt->mini_widget_enabled, rt->mini_widget_enabled ? ZVP_TR("已开启", "ON", "Bật") : ZVP_TR("已关闭", "OFF", "Tắt"));

    const char *cur_snd = rt->sound.selected_name[0] ? rt->sound.selected_name : ZVP_TR("内置: 苏哈", "Built-in: Suha", "Có sẵn: Suha");
    set_label_if_changed(ui->lbl_sound_name, cur_snd);
    if (rt->sound.last_source_label[0]) {
        set_label_if_changed(ui->lbl_sound_src, rt->sound.last_source_label);
    }

    char test_buf[96];
    if (rt->sound.last_error != 0) {
        snprintf(test_buf, sizeof(test_buf), ZVP_TR("转换失败 err=%d (请检查16bit PCM WAV)", "Convert err=%d (Need 16bit PCM WAV)", "Lỗi đổi âm %d (cần WAV PCM 16-bit)"), (int)rt->sound.last_error);
    } else if (rt->sound.play_count > 0u) {
        snprintf(test_buf, sizeof(test_buf), ZVP_TR("已播放 %u 次 (%uB F0)", "Played %ux (%uB F0)", "Đã phát %u lần (%uB F0)"),
                 (unsigned)rt->sound.play_count, (unsigned)rt->sound.last_f0_bytes);
    } else {
        snprintf(test_buf, sizeof(test_buf), "%s", ZVP_TR("目录: PRIVATE/M4ROOT/GENERAL/SOUNDS", "Dir: PRIVATE/M4ROOT/GENERAL/SOUNDS", "Thư mục: PRIVATE/M4ROOT/GENERAL/SOUNDS"));
    }
    set_label_if_changed(ui->lbl_sound_test, test_buf);

    if (ui->lbl_mini_play) {
        char mini_txt[80];
        const char *short_name = cur_snd;
        const char *builtin_pfx = ZVP_TR("内置: ", "Built-in: ", "Có sẵn: ");
        size_t pfx_len = strlen(builtin_pfx);
        if (strncmp(cur_snd, builtin_pfx, pfx_len) == 0) {
            short_name = cur_snd + pfx_len;
        }
        snprintf(mini_txt, sizeof(mini_txt), ZVP_TR("播: %s", "Play: %s", "Phát: %s"), short_name);
        size_t mlen = strlen(mini_txt);
        if (mlen > 0u) {
            size_t pos = mlen - 1u;
            while (pos > 0u && ((unsigned char)mini_txt[pos] & 0xC0u) == 0x80u) {
                pos--;
            }
            unsigned char lead = (unsigned char)mini_txt[pos];
            size_t need = (lead < 0x80u) ? 1u : (lead < 0xE0u) ? 2u : (lead < 0xF0u) ? 3u : 4u;
            if (mlen - pos < need) {
                mini_txt[pos] = '\0';
            }
        }
        lv_label_set_text(ui->lbl_mini_play, mini_txt);
    }

    /* 纵横比页面更新 */
    if (ui->btn_aspect_enable) {
        const zvp_aspect_preset_t *cur_p = zvp_aspect_get_current_preset(&rt->aspect);
        set_badge_checked(ui->badge_aspect_enable, ui->lbl_aspect_badge,
                          rt->aspect.enabled, rt->aspect.enabled ? ZVP_TR("已开启", "ON", "Bật") : ZVP_TR("已关闭", "OFF", "Tắt"));
        char asp_buf[96];
        if (rt->aspect.enabled && rt->aspect.layout.valid) {
            snprintf(asp_buf, sizeof(asp_buf), ZVP_TR("%s · %dx%d (画面 %dx%d)", "%s · %dx%d (View %dx%d)", "%s · %dx%d (ngắm %dx%d)"),
                     cur_p->label,
                     (int)rt->aspect.layout.frame_rect.w,
                     (int)rt->aspect.layout.frame_rect.h,
                     (int)rt->aspect.layout.view_rect.w,
                     (int)rt->aspect.layout.view_rect.h);
        } else {
            snprintf(asp_buf, sizeof(asp_buf), ZVP_TR("已选中 %s · 去底栏实拍基准 %dx%d", "Selected %s · View base %dx%d", "Đã chọn %s · Vùng ngắm %dx%d"),
                     cur_p->label,
                     (int)rt->aspect.layout.view_rect.w,
                     (int)rt->aspect.layout.view_rect.h);
        }
        lv_label_set_text(ui->lbl_aspect_status, asp_buf);
        lv_obj_set_style_opa(ui->aspect_grid, rt->aspect.enabled ? LV_OPA_COVER : 185, 0);

        for (size_t i = 0; i < ZVP_ASPECT_PRESET_COUNT; ++i) {
            lv_obj_t *btn = ui->aspect_btns[i];
            lv_obj_t *lbl = btn ? lv_obj_get_child(btn, 0) : NULL;
            if (!btn) continue;
            if (rt->aspect.preset_idx == (uint8_t)i) {
                lv_obj_add_state(btn, LV_STATE_CHECKED);
                if (lbl) lv_obj_set_style_text_color(lbl, ZVP_COLOR_BG_BLACK, 0);
            } else {
                lv_obj_clear_state(btn, LV_STATE_CHECKED);
                if (lbl) lv_obj_set_style_text_color(lbl, ZVP_COLOR_WHITE, 0);
            }
        }
        set_label_if_changed(ui->lbl_aspect_style, zvp_aspect_style_name(rt->aspect.style));
        set_label_if_changed(ui->lbl_aspect_guide, zvp_aspect_guide_name(rt->aspect.guide));
        set_label_if_changed(ui->lbl_aspect_par, zvp_aspect_par_mode_name(rt->aspect.par_mode));
    }

    /* 设置与安全页更新 */
    bool c1_excl = (rt->input.c1_mode == ZVP_C1_MODE_SHORT_EXCLUSIVE);
    set_badge_checked(ui->badge_c1_mode, ui->lbl_c1_mode,
                      c1_excl, c1_excl ? ZVP_TR("短按独占", "Short", "Nhấn ngắn") : ZVP_TR("长按推荐", "Hold >=.5s", "Giữ ≥0,5s"));

    set_badge_checked(ui->badge_auto_flip, ui->lbl_auto_flip_badge,
                      rt->input.auto_flip, rt->input.auto_flip ? ZVP_TR("已开启", "ON", "Bật") : ZVP_TR("已关闭", "OFF", "Tắt"));
    lv_label_set_text(ui->lbl_flip_state,
                      rt->input.auto_flip
                          ? (rt->input.hw_flipped ? ZVP_TR("自动跟随 · 180°", "Auto · 180°", "Tự động · 180°") : ZVP_TR("自动跟随 · 正向", "Auto · Normal", "Tự động · Bình thường"))
                          : ZVP_TR("保持正向", "Keep Normal", "Giữ nguyên"));

    if (ui->btn_native_touch) {
        zvp_menu_touch_stats_t mtf_st;
        zvp_menu_touch_get_stats(&mtf_st);
        bool mtf_on = rt->native_menu_touch_enabled;
        set_badge_checked(ui->badge_native_touch, ui->lbl_native_touch_badge,
                          mtf_on, mtf_on ? ZVP_TR("已开启", "ON", "Bật") : ZVP_TR("已关闭", "OFF", "Tắt"));
        if (!mtf_on) {
            lv_label_set_text(ui->lbl_native_touch_state, ZVP_TR("已暂停 · 保持原厂无触控菜单", "Paused · Stock menu (no touch)", "Tạm dừng · Dùng phím trên menu gốc"));
        } else if (mtf_st.hooks_installed) {
            lv_label_set_text_fmt(ui->lbl_native_touch_state,
                                  ZVP_TR("已就绪 · 已处理 %u 次点击", "Ready · %u taps handled", "Sẵn sàng · %u lần chạm"),
                                  (unsigned)mtf_st.events_handled);
        } else {
            lv_label_set_text(ui->lbl_native_touch_state, ZVP_TR("钩子待激活 · 检查基址/序言", "Hooks pending · Check addr", "Chờ kết nối · Kiểm tra địa chỉ"));
        }
    }

    if (ui->btn_palette_card) {
        bool pal_on = rt->palette.enabled;
        set_badge_checked(ui->badge_palette, ui->lbl_palette_badge,
                          pal_on, pal_on ? ZVP_TR("已开启", "ON", "Bật") : ZVP_TR("已关闭", "OFF", "Tắt"));
        if (ui->lbl_palette_state) {
            if (pal_on) {
                lv_label_set_text_fmt(ui->lbl_palette_state,
                                      ZVP_TR("色(%+.1f,%+.1f) 平衡(%+.1f,%+.1f)", "S(%+.1f,%+.1f) WB(%+.1f,%+.1f)", "T(%+.1f,%+.1f) WB(%+.1f,%+.1f)"),
                                      (double)rt->palette.style_x10 / 10.0,
                                      (double)rt->palette.style_y10 / 10.0,
                                      (double)rt->palette.wb_x10 / 10.0,
                                      (double)rt->palette.wb_y10 / 10.0);
            } else {
                lv_label_set_text(ui->lbl_palette_state,
                                  ZVP_TR("左下角常驻 · 调色盘/白平衡", "Bottom-left float · Style/WB", "Góc dưới trái · Tông/WB"));
            }
        }
    }

    struct {
        lv_obj_t *badge;
        lv_obj_t *lbl;
        zvp_zoom_func_t func;
    } zcards[2] = {
        { ui->badge_zoom_w, ui->lbl_zoom_w_badge, rt->input.zoom_w_func },
        { ui->badge_zoom_t, ui->lbl_zoom_t_badge, rt->input.zoom_t_func }
    };
    for (int zi = 0; zi < 2; zi++) {
        if (zcards[zi].badge && zcards[zi].lbl) {
            char zbuf[48];
            snprintf(zbuf, sizeof(zbuf), "%s ▼", zoom_func_ui_label(zcards[zi].func));
            set_badge_checked(zcards[zi].badge, zcards[zi].lbl,
                              zcards[zi].func != ZVP_ZOOM_FUNC_STOCK, zbuf);
        }
    }
    sync_zoom_drop_popup(ui, rt);

    update_palette_pad_visual(ui, rt);
    sync_pal_picker_list(ui, rt);

    if (rt->rec.phase == ZVP_REC_ARMED) {
        lv_obj_add_state(ui->btn_recovery, LV_STATE_CHECKED);
        lv_obj_t *lbl = lv_obj_get_child(ui->btn_recovery, 0);
        if (lbl) lv_obj_set_style_text_color(lbl, ZVP_COLOR_BG_BLACK, 0);
    } else {
        lv_obj_clear_state(ui->btn_recovery, LV_STATE_CHECKED);
        lv_obj_t *lbl = lv_obj_get_child(ui->btn_recovery, 0);
        if (lbl) lv_obj_set_style_text_color(lbl, ZVP_COLOR_WHITE, 0);
    }
    set_label_if_changed(ui->lbl_recovery, rt->rec.status_text);

    /* 2K cRAW 纯内存录制页更新 */
    if (ui->btn_craw_mode) {
        const char *badge_txt = ZVP_TR("旁路", "Bypass", "Bỏ qua");
        bool active = (rt->craw.mode != ZVP_CRAW_LIRO_BYPASS);
        if (rt->craw.mode == ZVP_CRAW_LIRO_SPY_ONLY) {
            badge_txt = ZVP_TR("观测", "Spy", "Theo dõi");
        } else if (rt->craw.mode == ZVP_CRAW_LIRO_ARM_2K) {
            badge_txt = ZVP_TR("2K接管", "2K Arm", "Bật 2K");
        } else if (rt->craw.mode == ZVP_CRAW_LIRO_RAW_W0) {
            badge_txt = "W0RAW";
        }
        set_badge_checked(ui->badge_craw_mode, ui->lbl_craw_mode_badge, active, badge_txt);
        lv_label_set_text(ui->lbl_craw_mode_desc,
                          rt->craw.status_msg[0] ? rt->craw.status_msg : ZVP_TR("未挂载", "Unmounted", "Chưa nạp"));

        if (ui->lbl_craw_pool) {
            char pbuf[48];
            if (rt->craw.pool_allocated) {
                snprintf(pbuf, sizeof(pbuf), ZVP_TR("%.1fM/%u槽", "%.1fM/%u", "%.1fM/%u"),
                         (double)rt->craw.pool_total_bytes / 1048576.0,
                         (unsigned)rt->craw.total_slots);
            } else {
                snprintf(pbuf, sizeof(pbuf), "%s", ZVP_TR("未分配", "Unalloc", "Chưa cấp"));
            }
            lv_label_set_text(ui->lbl_craw_pool, pbuf);
        }
        if (ui->lbl_craw_snap) {
            char sbuf[48];
            snprintf(sbuf, sizeof(sbuf), ZVP_TR("已存 %u 帧", "Saved %u", "Đã lưu %u"), (unsigned)rt->craw.frames_written);
            lv_label_set_text(ui->lbl_craw_snap, sbuf);
        }
        if (ui->lbl_craw_telem_1) {
            char t1[128];
            snprintf(t1, sizeof(t1),
                     "Rdc:%u (%ux%u e%u) PA:%08X | Aif:%u p%u",
                     (unsigned)rt->craw.shm_snap.rdc_calls,
                     (unsigned)rt->craw.shm_snap.rdc_last_w,
                     (unsigned)rt->craw.shm_snap.rdc_last_h,
                     (unsigned)rt->craw.shm_snap.rdc_last_enc,
                     (unsigned)rt->craw.shm_snap.last_ring_pa_written,
                     (unsigned)rt->craw.shm_snap.aif_calls,
                     (unsigned)rt->craw.shm_snap.aif_last_port);
            lv_label_set_text(ui->lbl_craw_telem_1, t1);
        }
        if (ui->lbl_craw_telem_2) {
            char t2[128];
            snprintf(t2, sizeof(t2),
                     "ST:%u REC:%u DF:%u Mask:0x%x SD:%uMB",
                     (unsigned)rt->craw.shm_snap.state_calls,
                     (unsigned)rt->craw.shm_snap.rec_state,
                     (unsigned)rt->craw.shm_snap.dfe_rdcw0_calls,
                     (unsigned)rt->craw.shm_snap.hook_installed_mask,
                     (unsigned)rt->craw.free_sd_mb);
            lv_label_set_text(ui->lbl_craw_telem_2, t2);
        }
    }

    /* 4.9K 超采 多级分类页更新 */
    hires_sync_ui(ui, rt);

    /* 片门 3:2 Open Gate 选项列表页更新 */
    if (ui->opengate_opt_btns[0]) {
        for (uint32_t i = 0u; i < ZVP_OPENGATE_PAGE_OPT_COUNT; i++) {
            bool is_cur = ((uint32_t)rt->opengate.mode == i);
            set_badge_checked(ui->opengate_opt_badges[i], ui->opengate_opt_badge_lbls[i], is_cur,
                              is_cur ? ZVP_TR("已选", "ON", "Bật") : ZVP_TR("未选", "--", "--"));
        }
        if (ui->lbl_opengate_status) {
            char ogst[160];
            const char *sync_tag = ui_movie_sync_tag(rt->movie_sync_rc);
            snprintf(ogst, sizeof(ogst), ZVP_TR("状态: %s (切换:%u)%s", "Status: %s (cnt:%u)%s", "%s (đổi %u lần)%s"),
                     rt->opengate.status_msg[0] ? rt->opengate.status_msg : ZVP_TR("就绪", "Ready", "Sẵn sàng"),
                     (unsigned)rt->opengate.apply_count,
                     sync_tag);
            set_label_if_changed(ui->lbl_opengate_status, ogst);
        }
    }

    /* 屏幕校色页实时刷新 */
    if (ui->btn_cal_enable) {
        bool cal_on = rt->color_cal.enabled;
        bool cal_cmp = cal_on && rt->color_cal.compare_original;
        set_badge_checked(ui->badge_cal_enable, ui->lbl_cal_badge,
                          cal_on, cal_on ? ZVP_TR("已开启", "ON", "Bật") : ZVP_TR("已关闭", "OFF", "Tắt"));
        if (ui->btn_cal_compare && ui->lbl_cal_compare) {
            if (cal_cmp) {
                lv_obj_add_state(ui->btn_cal_compare, LV_STATE_CHECKED);
                lv_obj_t *t = lv_obj_get_child(ui->btn_cal_compare, 0);
                if (t) lv_obj_set_style_text_color(t, ZVP_COLOR_BG_BLACK, 0);
                lv_obj_set_style_text_color(ui->lbl_cal_compare, ZVP_COLOR_BG_BLACK, 0);
                set_label_if_changed(ui->lbl_cal_compare, ZVP_TR("原色预览中", "Orig Preview", "Xem màu gốc"));
            } else {
                lv_obj_clear_state(ui->btn_cal_compare, LV_STATE_CHECKED);
                lv_obj_t *t = lv_obj_get_child(ui->btn_cal_compare, 0);
                if (t) lv_obj_set_style_text_color(t, ZVP_COLOR_WHITE, 0);
                lv_obj_set_style_text_color(ui->lbl_cal_compare, ZVP_COLOR_TEXT_SUB, 0);
                set_label_if_changed(ui->lbl_cal_compare, cal_on ? ZVP_TR("校色生效中", "Cal Active", "Đã cân màu") : ZVP_TR("点击对比", "Tap Compare", "Chạm so sánh"));
            }
        }
        if (ui->lbl_cal_bright) {
            set_label_if_changed(ui->lbl_cal_bright,
                                 zvp_cal_bright_label(rt->color_cal.active_bright, false));
        }
        if (ui->lbl_cal_preset) {
            const zvp_cal_preset_info_t *pi = zvp_cal_get_preset(rt->color_cal.preset_idx);
            set_label_if_changed(ui->lbl_cal_preset, pi ? pi->short_name : ZVP_TR("自定义", "Custom", "Tùy chỉnh"));
        }
        if (ui->lbl_cal_status) {
            char stbuf[96];
            snprintf(stbuf, sizeof(stbuf), ZVP_TR("档位:%s\n%s 重刷:%u", "Br:%s\n%s Sync:%u", "Sáng:%s\n%s Đồng bộ:%u"),
                     zvp_cal_bright_label(rt->color_cal.active_bright, true),
                     rt->color_cal.factory_captured ? ZVP_TR("基准OK", "BaseOK", "Có gốc") : ZVP_TR("待采集", "NoBase", "Thiếu gốc"),
                     (unsigned)rt->color_cal.reapply_count);
            set_label_if_changed(ui->lbl_cal_status, stbuf);
        }

        static const char *const k_cal_top_names[ZVP_CAL_PARAM_COUNT] = {
            ZVP_TR("色温(暖/冷)", "Temp (W/C)", "Nhiệt độ (ấm/lạnh)"),
            ZVP_TR("色调(红/绿)", "Tint (R/G)", "Sắc (đỏ/lục)"),
            ZVP_TR("饱和度", "Saturation", "Độ bão hòa"),
            ZVP_TR("对比度", "Contrast", "Tương phản"),
            ZVP_TR("伽马(明暗)", "Gamma", "Gamma"),
            ZVP_TR("红增益(R)", "Red Gain (R)", "Kênh đỏ (R)"),
            ZVP_TR("绿增益(G)", "Green Gain (G)", "Kênh lục (G)"),
            ZVP_TR("蓝增益(B)", "Blue Gain (B)", "Kênh lam (B)")
        };
        uint32_t sel_p = ((uint32_t)ui->cal_sel_param < ZVP_CAL_PARAM_COUNT)
                             ? (uint32_t)ui->cal_sel_param
                             : 0u;
        if (ui->lbl_cal_top_param) {
            const char *br_s = zvp_cal_bright_label(rt->color_cal.active_bright, true);
            if (cal_cmp) {
                char cbuf[64];
                snprintf(cbuf, sizeof(cbuf),
                         ZVP_TR("[%s] 原色对比中 · OK恢复", "[%s] Compare · OK restore", "[%s] So màu · OK để về"), br_s);
                set_label_if_changed(ui->lbl_cal_top_param, cbuf);
            } else {
                int v = (int)rt->color_cal.params.vals[sel_p];
                char tbuf[64];
                snprintf(tbuf, sizeof(tbuf), "[%s] %s: %s%d",
                         br_s, k_cal_top_names[sel_p], (v > 0) ? "+" : "", v);
                set_label_if_changed(ui->lbl_cal_top_param, tbuf);
            }
        }
        for (uint32_t i = 0u; i < ZVP_CAL_PARAM_COUNT; i++) {
            if (ui->cal_param_btns[i] && ui->cal_param_vals[i]) {
                int v = (int)rt->color_cal.params.vals[i];
                char vbuf[16];
                snprintf(vbuf, sizeof(vbuf), "%s%d", (v > 0) ? "+" : "", v);
                bool active_tile = (i == sel_p);
                set_badge_checked(ui->cal_param_btns[i], lv_obj_get_child(ui->cal_param_btns[i], 0),
                                  active_tile, NULL);
                lv_obj_set_style_text_color(ui->cal_param_vals[i],
                                            active_tile ? ZVP_COLOR_BG_BLACK : ZVP_COLOR_WHITE, 0);
                set_label_if_changed(ui->cal_param_vals[i], vbuf);
            }
        }
    }
}

static void apply_overlay_bar(lv_obj_t *bar, const zvp_aspect_rect_t *r, uint8_t opa)
{
    if (!bar) return;
    if (!r || r->w <= 0 || r->h <= 0 || opa == 0u) {
        lv_obj_add_flag(bar, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_set_pos(bar, r->x, r->y);
    lv_obj_set_size(bar, r->w, r->h);
    lv_obj_set_style_bg_opa(bar, opa, 0);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_HIDDEN);
}

static void apply_overlay_line(lv_obj_t *line, int16_t x, int16_t y, int16_t w, int16_t h, bool show)
{
    if (!line) return;
    if (!show || w <= 0 || h <= 0) {
        lv_obj_add_flag(line, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_set_pos(line, x, y);
    lv_obj_set_size(line, w, h);
    lv_obj_clear_flag(line, LV_OBJ_FLAG_HIDDEN);
}

static void sync_aspect_overlay_visual(zvp_ui_t *ui, const zvp_runtime_t *rt, bool show_aspect)
{
    if (!ui || !ui->built || !ui->aspect_layer || !rt) {
        return;
    }

    static bool s_prev_show = false;
    static zvp_aspect_layout_t s_prev_layout;
    static zvp_aspect_style_t s_prev_style = ZVP_ASPECT_STYLE_COUNT;
    static zvp_aspect_guide_t s_prev_guide = ZVP_ASPECT_GUIDE_COUNT;

    if (!show_aspect || !rt->aspect.layout.valid) {
        if (s_prev_show) {
            s_prev_show = false;
            lv_obj_add_flag(ui->aspect_layer, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    const zvp_aspect_layout_t *ly = &rt->aspect.layout;
    bool unchanged = s_prev_show &&
                     s_prev_style == rt->aspect.style &&
                     s_prev_guide == rt->aspect.guide &&
                     memcmp(&s_prev_layout, ly, sizeof(*ly)) == 0;
    if (unchanged) {
        return;
    }

    s_prev_show = true;
    s_prev_style = rt->aspect.style;
    s_prev_guide = rt->aspect.guide;
    s_prev_layout = *ly;

    uint8_t mask_opa = zvp_aspect_style_opa(rt->aspect.style);
    apply_overlay_bar(ui->aspect_bars[0], &ly->bar_top, mask_opa);
    apply_overlay_bar(ui->aspect_bars[1], &ly->bar_bottom, mask_opa);
    apply_overlay_bar(ui->aspect_bars[2], &ly->bar_left, mask_opa);
    apply_overlay_bar(ui->aspect_bars[3], &ly->bar_right, mask_opa);

    if (rt->aspect.guide != ZVP_ASPECT_GUIDE_NONE &&
        ly->frame_rect.w > 2 && ly->frame_rect.h > 2) {
        int32_t bw = (rt->aspect.style == ZVP_ASPECT_STYLE_FRAME_ONLY) ? 2 : 1;
        uint8_t b_opa = (rt->aspect.style == ZVP_ASPECT_STYLE_FRAME_ONLY) ? 230u : 175u;
        lv_obj_set_pos(ui->aspect_frame_box, ly->frame_rect.x, ly->frame_rect.y);
        lv_obj_set_size(ui->aspect_frame_box, ly->frame_rect.w, ly->frame_rect.h);
        lv_obj_set_style_border_width(ui->aspect_frame_box, bw, 0);
        lv_obj_set_style_border_opa(ui->aspect_frame_box, b_opa, 0);
        lv_obj_clear_flag(ui->aspect_frame_box, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(ui->aspect_frame_box, LV_OBJ_FLAG_HIDDEN);
    }

    bool show_thirds = (rt->aspect.guide == ZVP_ASPECT_GUIDE_THIRDS) &&
                       (ly->frame_rect.w >= 30) && (ly->frame_rect.h >= 30);
    int16_t fx = ly->frame_rect.x;
    int16_t fy = ly->frame_rect.y;
    int16_t fw = ly->frame_rect.w;
    int16_t fh = ly->frame_rect.h;
    apply_overlay_line(ui->aspect_thirds[0], (int16_t)(fx + fw / 3), fy, 1, fh, show_thirds);
    apply_overlay_line(ui->aspect_thirds[1], (int16_t)(fx + (fw * 2) / 3), fy, 1, fh, show_thirds);
    apply_overlay_line(ui->aspect_thirds[2], fx, (int16_t)(fy + fh / 3), fw, 1, show_thirds);
    apply_overlay_line(ui->aspect_thirds[3], fx, (int16_t)(fy + (fh * 2) / 3), fw, 1, show_thirds);

    lv_obj_clear_flag(ui->aspect_layer, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_background(ui->aspect_layer);
}

void zvp_ui_sync_overlay(zvp_ui_t *ui)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!ui || !rt) {
        return;
    }

    bool show_menu = rt->input.menu_visible;
    bool show_mini = (!show_menu) && rt->mini_widget_enabled;
    bool show_pal = (!show_menu) && rt->palette.enabled;
    if (!show_pal) {
        ui->pal_picker_open = false;
    }
    bool show_pal_picker = show_pal && ui->pal_picker_open;
    bool show_aspect = zvp_aspect_should_display(&rt->aspect, show_menu);
    bool need_overlay = show_menu || show_mini || show_pal || show_aspect;

    static bool s_was_overlay = false;

    if (need_overlay) {
        if (zvp_bridge_ensure_canvas(&rt->bridge) == 0 && !rt->lvgl.initialized) {
            if (zvp_lvgl_port_init(&rt->lvgl, &rt->bridge) == 0) {
                zvp_ui_build(ui);
            }
        }
        if (ui->built) {
            if (show_menu) {
                /* 选中非 0 LUT 且非 SD 包列表态时，右下独立微调条随二级列表同屏显示 */
                bool show_fine = (ui->active_page == ZVP_PAGE_LUT) &&
                                 (!ui->lut_sd_mode) &&
                                 (rt->lut.active_sel > 0u) &&
                                 (rt->lut.active_sel < rt->lut.num_slots);
                ui->lut_fine_visible = show_fine;
                lv_obj_clear_flag(ui->left_nav, LV_OBJ_FLAG_HIDDEN);
                lv_obj_clear_flag(ui->right_panel, LV_OBJ_FLAG_HIDDEN);
                if (ui->lut_top_layer) {
                    if (ui->active_page == ZVP_PAGE_LUT) {
                        lv_obj_clear_flag(ui->lut_top_layer, LV_OBJ_FLAG_HIDDEN);
                    } else {
                        lv_obj_add_flag(ui->lut_top_layer, LV_OBJ_FLAG_HIDDEN);
                    }
                }
                if (ui->lut_fine_layer) {
                    if (show_fine) {
                        lv_obj_clear_flag(ui->lut_fine_layer, LV_OBJ_FLAG_HIDDEN);
                    } else {
                        lv_obj_add_flag(ui->lut_fine_layer, LV_OBJ_FLAG_HIDDEN);
                    }
                }
                if (ui->lut_vslider_layer) {
                    if (show_fine) {
                        lv_obj_clear_flag(ui->lut_vslider_layer, LV_OBJ_FLAG_HIDDEN);
                    } else {
                        lv_obj_add_flag(ui->lut_vslider_layer, LV_OBJ_FLAG_HIDDEN);
                    }
                }
                bool show_cal_layers = (ui->active_page == ZVP_PAGE_COLOR_CAL);
                if (ui->cal_top_layer) {
                    if (show_cal_layers) lv_obj_clear_flag(ui->cal_top_layer, LV_OBJ_FLAG_HIDDEN);
                    else lv_obj_add_flag(ui->cal_top_layer, LV_OBJ_FLAG_HIDDEN);
                }
                if (ui->cal_fine_layer) {
                    if (show_cal_layers) lv_obj_clear_flag(ui->cal_fine_layer, LV_OBJ_FLAG_HIDDEN);
                    else lv_obj_add_flag(ui->cal_fine_layer, LV_OBJ_FLAG_HIDDEN);
                }
                lv_obj_add_flag(ui->mini_win, LV_OBJ_FLAG_HIDDEN);
                if (ui->pal_win) lv_obj_add_flag(ui->pal_win, LV_OBJ_FLAG_HIDDEN);
                if (ui->pal_picker_win) lv_obj_add_flag(ui->pal_picker_win, LV_OBJ_FLAG_HIDDEN);
            } else {
                ui->lut_fine_visible = false;
                ui->zoom_drop_open = false;
                if (ui->zoom_drop_backdrop) {
                    lv_obj_add_flag(ui->zoom_drop_backdrop, LV_OBJ_FLAG_HIDDEN);
                }
                ui->hires_modal_open = false;
                if (ui->hires_modal_backdrop) {
                    lv_obj_add_flag(ui->hires_modal_backdrop, LV_OBJ_FLAG_HIDDEN);
                }
                lv_obj_add_flag(ui->left_nav, LV_OBJ_FLAG_HIDDEN);
                lv_obj_add_flag(ui->right_panel, LV_OBJ_FLAG_HIDDEN);
                if (ui->lut_top_layer) {
                    lv_obj_add_flag(ui->lut_top_layer, LV_OBJ_FLAG_HIDDEN);
                }
                if (ui->lut_fine_layer) {
                    lv_obj_add_flag(ui->lut_fine_layer, LV_OBJ_FLAG_HIDDEN);
                }
                if (ui->lut_vslider_layer) {
                    lv_obj_add_flag(ui->lut_vslider_layer, LV_OBJ_FLAG_HIDDEN);
                }
                if (ui->cal_top_layer) {
                    lv_obj_add_flag(ui->cal_top_layer, LV_OBJ_FLAG_HIDDEN);
                }
                if (ui->cal_fine_layer) {
                    lv_obj_add_flag(ui->cal_fine_layer, LV_OBJ_FLAG_HIDDEN);
                }
                if (show_mini) {
                    lv_obj_clear_flag(ui->mini_win, LV_OBJ_FLAG_HIDDEN);
                } else {
                    lv_obj_add_flag(ui->mini_win, LV_OBJ_FLAG_HIDDEN);
                }
                if (ui->pal_win) {
                    if (show_pal) lv_obj_clear_flag(ui->pal_win, LV_OBJ_FLAG_HIDDEN);
                    else lv_obj_add_flag(ui->pal_win, LV_OBJ_FLAG_HIDDEN);
                }
                if (ui->pal_picker_win) {
                    if (show_pal_picker) lv_obj_clear_flag(ui->pal_picker_win, LV_OBJ_FLAG_HIDDEN);
                    else lv_obj_add_flag(ui->pal_picker_win, LV_OBJ_FLAG_HIDDEN);
                }
            }
            sync_aspect_overlay_visual(ui, rt, show_aspect);
            zvp_ui_refresh(ui);
            if (!s_was_overlay && ui->scr) {
                lv_obj_invalidate(ui->scr);
            }
        }
        zvp_input_set_mini_widget(&rt->input,
                                  show_mini,
                                  ZVP_MINI_WIDGET_X,
                                  ZVP_MINI_WIDGET_Y,
                                  ZVP_MINI_WIDGET_W,
                                  ZVP_MINI_WIDGET_H);
        zvp_input_set_extra_float(&rt->input, 0u, show_pal,
                                  ZVP_PAL_WIN_X, ZVP_PAL_WIN_Y, ZVP_PAL_WIN_W, ZVP_PAL_WIN_H);
        zvp_input_set_extra_float(&rt->input, 1u, show_pal_picker,
                                  ZVP_PAL_PICKER_X, ZVP_PAL_PICKER_Y, ZVP_PAL_PICKER_W, ZVP_PAL_PICKER_H);
        zvp_bridge_set_overlay_visible(&rt->bridge, true);
        s_was_overlay = true;
    } else {
        zvp_input_set_mini_widget(&rt->input,
                                  false,
                                  ZVP_MINI_WIDGET_X,
                                  ZVP_MINI_WIDGET_Y,
                                  ZVP_MINI_WIDGET_W,
                                  ZVP_MINI_WIDGET_H);
        zvp_input_set_extra_float(&rt->input, 0u, false,
                                  ZVP_PAL_WIN_X, ZVP_PAL_WIN_Y, ZVP_PAL_WIN_W, ZVP_PAL_WIN_H);
        zvp_input_set_extra_float(&rt->input, 1u, false,
                                  ZVP_PAL_PICKER_X, ZVP_PAL_PICKER_Y, ZVP_PAL_PICKER_W, ZVP_PAL_PICKER_H);
        if (ui->built) {
            lv_obj_add_flag(ui->left_nav, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(ui->right_panel, LV_OBJ_FLAG_HIDDEN);
            if (ui->lut_top_layer) {
                lv_obj_add_flag(ui->lut_top_layer, LV_OBJ_FLAG_HIDDEN);
            }
            if (ui->lut_fine_layer) {
                lv_obj_add_flag(ui->lut_fine_layer, LV_OBJ_FLAG_HIDDEN);
            }
            if (ui->lut_vslider_layer) {
                lv_obj_add_flag(ui->lut_vslider_layer, LV_OBJ_FLAG_HIDDEN);
            }
            if (ui->cal_top_layer) {
                lv_obj_add_flag(ui->cal_top_layer, LV_OBJ_FLAG_HIDDEN);
            }
            if (ui->cal_fine_layer) {
                lv_obj_add_flag(ui->cal_fine_layer, LV_OBJ_FLAG_HIDDEN);
            }
            ui->zoom_drop_open = false;
            if (ui->zoom_drop_backdrop) {
                lv_obj_add_flag(ui->zoom_drop_backdrop, LV_OBJ_FLAG_HIDDEN);
            }
            ui->hires_modal_open = false;
            if (ui->hires_modal_backdrop) {
                lv_obj_add_flag(ui->hires_modal_backdrop, LV_OBJ_FLAG_HIDDEN);
            }
            lv_obj_add_flag(ui->mini_win, LV_OBJ_FLAG_HIDDEN);
            if (ui->pal_win) lv_obj_add_flag(ui->pal_win, LV_OBJ_FLAG_HIDDEN);
            if (ui->pal_picker_win) lv_obj_add_flag(ui->pal_picker_win, LV_OBJ_FLAG_HIDDEN);
            sync_aspect_overlay_visual(ui, rt, false);
        }
        if (s_was_overlay) {
            zvp_bridge_clear_canvas(&rt->bridge);
            s_was_overlay = false;
        }
        zvp_bridge_set_overlay_visible(&rt->bridge, false);
    }
}

void zvp_ui_set_visible(zvp_ui_t *ui, bool visible)
{
    (void)visible;
    zvp_ui_sync_overlay(ui);
}

void zvp_ui_set_lut_fine_mode(zvp_ui_t *ui, bool enable)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (!ui || !ui->built || !rt) {
        return;
    }
    if (enable && rt->lut.active_sel > 0u) {
        if ((uint32_t)ui->lut_fine_param >= ZVP_LUT_PARAM_COUNT) {
            ui->lut_fine_param = ZVP_LUT_PARAM_STRENGTH;
        }
        set_focus_obj(ui, ui->lut_param_btns[ui->lut_fine_param]);
    } else {
        lut_focus_slot_or_cat(ui, &rt->lut);
    }
    zvp_ui_sync_overlay(ui);
}
