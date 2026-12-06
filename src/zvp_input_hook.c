#include "zvp_core.h"
#include "zvp_abi.h"
#include <string.h>

void zvp_input_init(zvp_input_state_t *st, uint32_t c1_keycode)
{
    if (!st) {
        return;
    }
    memset(st, 0, sizeof(*st));
    st->c1_mode = ZVP_C1_MODE_SHORT_EXCLUSIVE;
    st->menu_visible = false;
    st->auto_flip = true;
    st->hw_flipped = false;
    st->c1_keycode = (c1_keycode != 0) ? c1_keycode : ZVP_KEY_C1_DEFAULT;
    st->zoom_w_func = ZVP_ZOOM_FUNC_STOCK;
    st->zoom_t_func = ZVP_ZOOM_FUNC_STOCK;
    st->playback_active = false;
    st->zoom_w_is_down = false;
    st->zoom_t_is_down = false;
}

typedef enum zvp_zoom_slot_kind {
    ZVP_ZOOM_SLOT_NONE = 0,
    ZVP_ZOOM_SLOT_DIRECT,
    ZVP_ZOOM_SLOT_FLEX,
    ZVP_ZOOM_SLOT_PREF_AEL,
    ZVP_ZOOM_SLOT_ONLY_AEL
} zvp_zoom_slot_kind_t;

typedef struct zvp_zoom_func_meta {
    uint32_t             direct_keycode;
    zvp_zoom_slot_kind_t slot_kind;
    uint8_t              still_fid;
    uint8_t              movie_fid;
    const char          *zh;
    const char          *en;
    const char          *vi;
} zvp_zoom_func_meta_t;

static const zvp_zoom_func_meta_t k_zoom_func_table[ZVP_ZOOM_FUNC_COUNT] = {
    [ZVP_ZOOM_FUNC_STOCK] = {
        0u, ZVP_ZOOM_SLOT_NONE, 0u, 0u,
        "原厂默认(变焦)", "Stock (Zoom)", "Mặc định (zoom)"
    },
    [ZVP_ZOOM_FUNC_EXP_FOCUS] = {
        0u, ZVP_ZOOM_SLOT_PREF_AEL, ZVP_CUST_FID_FOCUS_MAG_S, ZVP_CUST_FID_FOCUS_MAG_M,
        "放大对焦", "Focus Magnifier", "Phóng đại lấy nét"
    },
    [ZVP_ZOOM_FUNC_WB] = {
        0u, ZVP_ZOOM_SLOT_FLEX, ZVP_CUST_FID_WB, ZVP_CUST_FID_WB,
        "白平衡", "White Balance", "Cân bằng trắng"
    },
    [ZVP_ZOOM_FUNC_AEL] = {
        0u, ZVP_ZOOM_SLOT_FLEX, ZVP_CUST_FID_AEL_TOGGLE_S, ZVP_CUST_FID_AEL_TOGGLE_M,
        "AE锁定", "AEL", "Khóa AE"
    },
    [ZVP_ZOOM_FUNC_AF_MF] = {
        0u, ZVP_ZOOM_SLOT_FLEX, ZVP_CUST_FID_AFMF_TOGGLE, ZVP_CUST_FID_AFMF_TOGGLE,
        "AF·MF切换", "AF/MF Toggle", "Chuyển AF/MF"
    },
    [ZVP_ZOOM_FUNC_PEAKING] = {
        0u, ZVP_ZOOM_SLOT_FLEX, ZVP_CUST_FID_PEAKING_S, ZVP_CUST_FID_PEAKING_M,
        "峰值", "Peaking", "Viền nét"
    },
    [ZVP_ZOOM_FUNC_ZEBRA] = {
        0u, ZVP_ZOOM_SLOT_FLEX, ZVP_CUST_FID_ZEBRA_S, ZVP_CUST_FID_ZEBRA_M,
        "斑马纹", "Zebra", "Sọc zebra"
    },
    [ZVP_ZOOM_FUNC_EXP_MODE] = {
        0u, ZVP_ZOOM_SLOT_ONLY_AEL, ZVP_CUST_FID_SHOOT_MODE, ZVP_CUST_FID_SHOOT_MODE,
        "曝光模式P·A·S·M", "Exp Mode P/A/S/M", "Phơi sáng P/A/S/M"
    },
    [ZVP_ZOOM_FUNC_VIRTUAL_C2] = {
        ZVP_KEY_CUSTOM2, ZVP_ZOOM_SLOT_DIRECT, 0u, 0u,
        "虚拟C2", "Virtual C2", "Phím C2 ảo"
    },
    [ZVP_ZOOM_FUNC_VIRTUAL_C3] = {
        ZVP_KEY_CUSTOM3, ZVP_ZOOM_SLOT_DIRECT, 0u, 0u,
        "虚拟C3", "Virtual C3", "Phím C3 ảo"
    },
    [ZVP_ZOOM_FUNC_DISABLE] = {
        0u, ZVP_ZOOM_SLOT_NONE, 0u, 0u,
        "变焦拨杆禁用", "Disable Lever", "Tắt cần zoom"
    },
};

static bool zoom_func_needs_virtual_slot(zvp_zoom_func_t func)
{
    if ((uint32_t)func >= (uint32_t)ZVP_ZOOM_FUNC_COUNT) {
        return false;
    }
    zvp_zoom_slot_kind_t k = k_zoom_func_table[func].slot_kind;
    return k == ZVP_ZOOM_SLOT_FLEX ||
           k == ZVP_ZOOM_SLOT_PREF_AEL ||
           k == ZVP_ZOOM_SLOT_ONLY_AEL;
}

static void assign_slot_to_ael(const zvp_zoom_func_meta_t *m,
                               zvp_zoom_slot_plan_t *plan,
                               uint32_t *out_kc)
{
    plan->use_ael_slot = true;
    plan->ael_still_fid = m->still_fid;
    plan->ael_movie_fid = m->movie_fid;
    *out_kc = ZVP_KEY_AEL;
}

static void assign_slot_to_c4(const zvp_zoom_func_meta_t *m,
                              zvp_zoom_slot_plan_t *plan,
                              uint32_t *out_kc)
{
    plan->use_c4_slot = true;
    plan->c4_still_fid = m->still_fid;
    plan->c4_movie_fid = m->movie_fid;
    *out_kc = ZVP_KEY_CUSTOM4;
}

void zvp_zoom_build_slot_plan(zvp_zoom_func_t w_func,
                              zvp_zoom_func_t t_func,
                              zvp_zoom_slot_plan_t *out_plan)
{
    if (!out_plan) {
        return;
    }
    memset(out_plan, 0, sizeof(*out_plan));

    if ((uint32_t)w_func >= (uint32_t)ZVP_ZOOM_FUNC_COUNT) {
        w_func = ZVP_ZOOM_FUNC_STOCK;
    }
    if ((uint32_t)t_func >= (uint32_t)ZVP_ZOOM_FUNC_COUNT) {
        t_func = ZVP_ZOOM_FUNC_STOCK;
    }

    const zvp_zoom_func_meta_t *mw = &k_zoom_func_table[w_func];
    const zvp_zoom_func_meta_t *mt = &k_zoom_func_table[t_func];

    if (mw->slot_kind == ZVP_ZOOM_SLOT_DIRECT) {
        out_plan->w_keycode = mw->direct_keycode;
    }
    if (mt->slot_kind == ZVP_ZOOM_SLOT_DIRECT) {
        out_plan->t_keycode = mt->direct_keycode;
    }

    bool w_virt = zoom_func_needs_virtual_slot(w_func);
    bool t_virt = zoom_func_needs_virtual_slot(t_func);
    if (!w_virt && !t_virt) {
        return;
    }

    if (w_virt && !t_virt) {
        if (mw->slot_kind >= ZVP_ZOOM_SLOT_PREF_AEL) {
            assign_slot_to_ael(mw, out_plan, &out_plan->w_keycode);
        } else {
            assign_slot_to_c4(mw, out_plan, &out_plan->w_keycode);
        }
        return;
    }
    if (!w_virt && t_virt) {
        if (mt->slot_kind >= ZVP_ZOOM_SLOT_PREF_AEL) {
            assign_slot_to_ael(mt, out_plan, &out_plan->t_keycode);
        } else {
            assign_slot_to_c4(mt, out_plan, &out_plan->t_keycode);
        }
        return;
    }

    if (w_func == t_func) {
        if (mw->slot_kind >= ZVP_ZOOM_SLOT_PREF_AEL) {
            assign_slot_to_ael(mw, out_plan, &out_plan->w_keycode);
            out_plan->t_keycode = out_plan->w_keycode;
        } else {
            assign_slot_to_c4(mw, out_plan, &out_plan->w_keycode);
            out_plan->t_keycode = out_plan->w_keycode;
        }
        return;
    }

    /* 两端需要不同功能：ONLY_AEL > PREF_AEL > FLEX 独占 AEL 槽，另一端走 C4 槽 */
    if (mw->slot_kind > mt->slot_kind) {
        assign_slot_to_ael(mw, out_plan, &out_plan->w_keycode);
        assign_slot_to_c4(mt, out_plan, &out_plan->t_keycode);
    } else {
        assign_slot_to_c4(mw, out_plan, &out_plan->w_keycode);
        assign_slot_to_ael(mt, out_plan, &out_plan->t_keycode);
    }
}

zvp_zoom_func_t zvp_zoom_migrate_v5_func(uint8_t old_v5)
{
    switch (old_v5) {
    case 0:  return ZVP_ZOOM_FUNC_STOCK;
    case 1:  return ZVP_ZOOM_FUNC_EXP_FOCUS;
    case 3:  return ZVP_ZOOM_FUNC_WB;
    case 4:  return ZVP_ZOOM_FUNC_AEL;
    case 5:  return ZVP_ZOOM_FUNC_AF_MF;
    case 8:  return ZVP_ZOOM_FUNC_PEAKING;
    case 9:  return ZVP_ZOOM_FUNC_ZEBRA;
    case 11: return ZVP_ZOOM_FUNC_EXP_MODE;
    case 12: return ZVP_ZOOM_FUNC_VIRTUAL_C2;
    case 13: return ZVP_ZOOM_FUNC_VIRTUAL_C3;
    case 14: return ZVP_ZOOM_FUNC_DISABLE;
    default: return ZVP_ZOOM_FUNC_STOCK; /* 已删除的 ISO/ExpComp/Drive/DISP 自动回退默认 */
    }
}

void zvp_input_set_zoom_map(zvp_input_state_t *st, zvp_zoom_func_t w_func, zvp_zoom_func_t t_func)
{
    if (!st) {
        return;
    }
    st->zoom_w_func = ((uint32_t)w_func < (uint32_t)ZVP_ZOOM_FUNC_COUNT) ? w_func : ZVP_ZOOM_FUNC_STOCK;
    st->zoom_t_func = ((uint32_t)t_func < (uint32_t)ZVP_ZOOM_FUNC_COUNT) ? t_func : ZVP_ZOOM_FUNC_STOCK;
    st->zoom_w_is_down = false;
    st->zoom_t_is_down = false;
}

bool zvp_input_is_zoom_keycode(uint32_t keycode)
{
    return keycode == ZVP_KEY_ZOOM_W || keycode == ZVP_KEY_ZOOM_W_AUX ||
           keycode == ZVP_KEY_ZOOM_T || keycode == ZVP_KEY_ZOOM_T_AUX;
}

uint32_t zvp_zoom_func_target_keycode(const zvp_input_state_t *st, bool is_w)
{
    if (!st) {
        return 0u;
    }
    zvp_zoom_slot_plan_t plan;
    zvp_zoom_build_slot_plan(st->zoom_w_func, st->zoom_t_func, &plan);
    return is_w ? plan.w_keycode : plan.t_keycode;
}

const char *zvp_zoom_func_label(zvp_zoom_func_t func, zvp_label_lang_t lang)
{
    if ((uint32_t)func >= (uint32_t)ZVP_ZOOM_FUNC_COUNT) {
        func = ZVP_ZOOM_FUNC_STOCK;
    }
    if (lang == ZVP_LABEL_VI) return k_zoom_func_table[func].vi;
    return lang == ZVP_LABEL_ZH ? k_zoom_func_table[func].zh : k_zoom_func_table[func].en;
}

void zvp_input_set_c1_mode(zvp_input_state_t *st, zvp_c1_mode_t mode)
{
    if (!st) {
        return;
    }
    st->c1_mode = mode;
    st->c1_is_down = false;
    st->c1_long_fired = false;
    st->c1_suppress_aux_up = false;
}

void zvp_input_set_auto_flip(zvp_input_state_t *st, bool enable)
{
    if (st) {
        st->auto_flip = enable;
    }
}

void zvp_input_update_flip(zvp_input_state_t *st, bool is_flipped)
{
    if (st) {
        st->hw_flipped = is_flipped;
    }
}

bool zvp_input_is_ui_rotated_180(const zvp_input_state_t *st)
{
    return st && st->auto_flip && st->hw_flipped;
}

/* 通用长按判别状态机：>=500ms 触发 toggle_act 并吞掉事件；<500ms 松手回放暂扣事件 */
static uint32_t process_long_press_key(bool *io_is_down,
                                       bool *io_long_fired,
                                       uint64_t *io_press_ms,
                                       bool *opt_suppress_aux_up,
                                       bool menu_visible,
                                       bool is_press,
                                       uint64_t now_ms,
                                       uint32_t toggle_act,
                                       uint32_t defer_act,
                                       uint32_t replay_act)
{
    if (is_press) {
        if (!*io_is_down) {
            *io_is_down = true;
            *io_long_fired = false;
            if (opt_suppress_aux_up) {
                *opt_suppress_aux_up = false;
            }
            *io_press_ms = now_ms;
            return menu_visible ? ZVP_ACT_CONSUME_SYS : (defer_act | ZVP_ACT_CONSUME_SYS);
        }
        if (!*io_long_fired && (now_ms - *io_press_ms) >= ZVP_C1_LONG_PRESS_MS) {
            *io_long_fired = true;
            return toggle_act | ZVP_ACT_CONSUME_SYS;
        }
        return ZVP_ACT_CONSUME_SYS;
    }

    bool fired = *io_long_fired;
    uint64_t held = now_ms - *io_press_ms;
    bool was_down = *io_is_down;
    *io_is_down = false;
    *io_long_fired = false;

    if (fired) {
        if (opt_suppress_aux_up) *opt_suppress_aux_up = true;
        return ZVP_ACT_CONSUME_SYS;
    }
    if (was_down && held >= ZVP_C1_LONG_PRESS_MS) {
        if (opt_suppress_aux_up) *opt_suppress_aux_up = true;
        return toggle_act | ZVP_ACT_CONSUME_SYS;
    }
    if (menu_visible) {
        if (opt_suppress_aux_up) *opt_suppress_aux_up = true;
        return ZVP_ACT_CONSUME_SYS;
    }
    return was_down ? replay_act : ZVP_ACT_NONE;
}

bool zvp_input_is_power_keycode(uint32_t keycode)
{
    return (keycode & 0xFFFFFFF0u) == ZVP_KEY_POWER;
}

bool zvp_input_is_sensor_noise_keycode(uint32_t keycode)
{
    /* 0x150780c0 / 0x15078300 等为电子水平仪/机身姿态传感器事件，非用户按键 */
    return (keycode & 0xFFFF8000u) == 0x15078000u;
}

bool zvp_input_step_power_state(volatile bool *io_power_off_seen,
                                uint32_t keycode,
                                uint32_t w2)
{
    if (!io_power_off_seen) {
        return false;
    }
    if (zvp_input_is_power_keycode(keycode)) {
        if (w2 != 0u) {
            __atomic_store_n(io_power_off_seen, true, __ATOMIC_RELEASE);
            return false;
        }
        __atomic_store_n(io_power_off_seen, false, __ATOMIC_RELEASE);
        return true;
    }
    if (__atomic_load_n(io_power_off_seen, __ATOMIC_ACQUIRE) &&
        keycode != 0u &&
        !zvp_input_is_sensor_noise_keycode(keycode)) {
        __atomic_store_n(io_power_off_seen, false, __ATOMIC_RELEASE);
        return true;
    }
    return false;
}

static bool is_passthrough_hw_key(uint32_t keycode)
{
    /* 快门半按/全按与电源关机开关（覆盖 0x15010010..0x1501001F）在任何状态下直通原厂 */
    return zvp_input_is_power_keycode(keycode) ||
           keycode == 0x15010020u || keycode == 0x15010030u ||
           keycode == 0x15010230u || keycode == 0x15010290u;
}

static uint32_t menu_fallback_action(uint32_t keycode)
{
    if (is_passthrough_hw_key(keycode)) {
        return ZVP_ACT_NONE;
    }
    if ((keycode & 0xFFFF0000u) == 0x15010000u ||
        (keycode & 0xFFFF0000u) == 0x15020000u ||
        (keycode & 0xFFFF0000u) == 0x15030000u) {
        return ZVP_ACT_CONSUME_SYS;
    }
    return ZVP_ACT_NONE;
}

/* 统一处理变焦拨杆 W / T 端的主包与 +4 伴生辅包，并过滤连发抖动 */
static uint32_t process_zoom_lever_key(const zvp_input_state_t *st,
                                       zvp_zoom_func_t func,
                                       bool *io_is_down,
                                       bool is_aux,
                                       bool is_press,
                                       uint32_t remap_act)
{
    if (st->menu_visible) {
        *io_is_down = false;
        return ZVP_ACT_CONSUME_SYS;
    }
    if ((uint32_t)func >= (uint32_t)ZVP_ZOOM_FUNC_COUNT || func == ZVP_ZOOM_FUNC_STOCK) {
        *io_is_down = false;
        return ZVP_ACT_NONE;
    }
    if (func == ZVP_ZOOM_FUNC_DISABLE) {
        *io_is_down = false;
        return ZVP_ACT_CONSUME_SYS;
    }
    /* 回放界面中非禁用模式保留原厂照片放大与缩略图索引功能 */
    if (st->playback_active) {
        *io_is_down = false;
        return ZVP_ACT_NONE;
    }
    if (is_aux) {
        return ZVP_ACT_CONSUME_SYS;
    }
    if (is_press) {
        if (!*io_is_down) {
            *io_is_down = true;
            return remap_act | ZVP_ACT_CONSUME_SYS;
        }
        return ZVP_ACT_CONSUME_SYS;
    }
    if (*io_is_down) {
        *io_is_down = false;
        return remap_act | ZVP_ACT_CONSUME_SYS;
    }
    return ZVP_ACT_CONSUME_SYS;
}

uint32_t zvp_input_process_key(zvp_input_state_t *st,
                               uint32_t keycode,
                               bool is_press,
                               uint64_t now_ms)
{
    if (!st) {
        return ZVP_ACT_NONE;
    }

    /* 电源开关/关机键最高优先级直通系统：菜单开启时顺手关闭并刷盘配置，绝不置位 CONSUME_SYS */
    if (zvp_input_is_power_keycode(keycode)) {
        if (st->menu_visible) {
            st->menu_visible = false;
            return ZVP_ACT_CLOSE_MENU;
        }
        return ZVP_ACT_NONE;
    }

    if (keycode == ZVP_KEY_C1_DEFOCUS_AUX) {
        /* 短按独占模式、菜单开启状态或已触发长按时，一并吞掉伴生散焦/自定义事件 */
        if (st->c1_mode == ZVP_C1_MODE_SHORT_EXCLUSIVE || st->menu_visible ||
            st->c1_long_fired) {
            return ZVP_ACT_CONSUME_SYS;
        }
        /* 长按模式下等待 500ms 判别期间暂扣伴生按下事件，短按松手时一并回放给原厂 */
        if (is_press && st->c1_is_down) {
            return ZVP_ACT_DEFER_C1 | ZVP_ACT_CONSUME_SYS;
        }
        if (!is_press && st->c1_suppress_aux_up) {
            st->c1_suppress_aux_up = false;
            return ZVP_ACT_CONSUME_SYS;
        }
        return ZVP_ACT_NONE;
    }

    if (keycode == st->c1_keycode) {
        if (st->c1_mode == ZVP_C1_MODE_SHORT_EXCLUSIVE) {
            if (is_press) {
                if (!st->c1_is_down) {
                    st->c1_is_down = true;
                    st->menu_visible = !st->menu_visible;
                    return ZVP_ACT_TOGGLE_MENU | ZVP_ACT_CONSUME_SYS;
                }
                return ZVP_ACT_CONSUME_SYS;
            } else {
                st->c1_is_down = false;
                st->c1_long_fired = false;
                return ZVP_ACT_CONSUME_SYS;
            }
        } else {
            uint32_t act = process_long_press_key(&st->c1_is_down, &st->c1_long_fired,
                                                  &st->c1_press_ms, &st->c1_suppress_aux_up,
                                                  st->menu_visible, is_press, now_ms,
                                                  ZVP_ACT_TOGGLE_MENU, ZVP_ACT_DEFER_C1,
                                                  ZVP_ACT_REPLAY_C1);
            if (act & ZVP_ACT_TOGGLE_MENU) {
                st->menu_visible = !st->menu_visible;
            }
            return act;
        }
    }

    /* FN 键：长按 >=500ms 开关调色盘，短按回放给原厂打开 Fn 菜单 */
    if (keycode == ZVP_KEY_FN) {
        return process_long_press_key(&st->fn_is_down, &st->fn_long_fired,
                                      &st->fn_press_ms, NULL,
                                      st->menu_visible, is_press, now_ms,
                                      ZVP_ACT_TOGGLE_PALETTE, ZVP_ACT_DEFER_FN,
                                      ZVP_ACT_REPLAY_FN);
    }

    /* 变焦拨杆 W / T 端自定义重映射（分别支持 W 与 T 独立映射、禁用及回放保护） */
    if (keycode == ZVP_KEY_ZOOM_W || keycode == ZVP_KEY_ZOOM_W_AUX) {
        return process_zoom_lever_key(st, st->zoom_w_func, &st->zoom_w_is_down,
                                      (keycode == ZVP_KEY_ZOOM_W_AUX), is_press,
                                      ZVP_ACT_ZOOM_W_REMAP);
    }
    if (keycode == ZVP_KEY_ZOOM_T || keycode == ZVP_KEY_ZOOM_T_AUX) {
        return process_zoom_lever_key(st, st->zoom_t_func, &st->zoom_t_is_down,
                                      (keycode == ZVP_KEY_ZOOM_T_AUX), is_press,
                                      ZVP_ACT_ZOOM_T_REMAP);
    }

    /* 菜单关闭状态下，所有方向键/确认键全部放行给相机 */
    if (!st->menu_visible) {
        return ZVP_ACT_NONE;
    }

    /* 菜单开启状态下，拦截导航按键并转为 UI 控制动作 */
    if (!is_press) {
        switch (keycode) {
            case ZVP_KEY_UP:
            case ZVP_KEY_DOWN:
            case ZVP_KEY_LEFT:
            case ZVP_KEY_RIGHT:
            case ZVP_KEY_ENTER:
            case ZVP_KEY_MENU:
            case ZVP_KEY_PLAY:
            case ZVP_KEY_DELETE:
            case ZVP_KEY_LEGACY_UP:
            case ZVP_KEY_LEGACY_DOWN:
            case ZVP_KEY_LEGACY_LEFT:
            case ZVP_KEY_LEGACY_RIGHT:
            case ZVP_KEY_LEGACY_ENTER:
            case ZVP_KEY_LEGACY_MENU:
                return ZVP_ACT_CONSUME_SYS;
            default:
                return menu_fallback_action(keycode);
        }
    }

    switch (keycode) {
        case ZVP_KEY_UP:
        case ZVP_KEY_LEGACY_UP:
            return ZVP_ACT_NAV_UP    | ZVP_ACT_CONSUME_SYS;
        case ZVP_KEY_DOWN:
        case ZVP_KEY_LEGACY_DOWN:
            return ZVP_ACT_NAV_DOWN  | ZVP_ACT_CONSUME_SYS;
        case ZVP_KEY_LEFT:
        case ZVP_KEY_LEGACY_LEFT:
            return ZVP_ACT_NAV_LEFT  | ZVP_ACT_CONSUME_SYS;
        case ZVP_KEY_RIGHT:
        case ZVP_KEY_LEGACY_RIGHT:
            return ZVP_ACT_NAV_RIGHT | ZVP_ACT_CONSUME_SYS;
        case ZVP_KEY_ENTER:
        case ZVP_KEY_LEGACY_ENTER:
            return ZVP_ACT_NAV_ENTER | ZVP_ACT_CONSUME_SYS;
        case ZVP_KEY_MENU:
        case ZVP_KEY_LEGACY_MENU:
        case ZVP_KEY_PLAY:
        case ZVP_KEY_DELETE:
            /* 仅允许 C1 按键开启和关闭菜单，MENU 等按键在菜单打开期间仅做屏蔽拦截 */
            return ZVP_ACT_CONSUME_SYS;
        default:
            /* 菜单开启状态下：放行快门与电源关机开关，拦截其余面板键和转盘以免透传触发原厂菜单 */
            return menu_fallback_action(keycode);
    }
}

uint32_t zvp_input_tick(zvp_input_state_t *st, uint64_t now_ms)
{
    if (!st) {
        return ZVP_ACT_NONE;
    }
    uint32_t act = ZVP_ACT_NONE;
    if (st->c1_mode == ZVP_C1_MODE_LONG_PRESS &&
        st->c1_is_down && !st->c1_long_fired &&
        now_ms >= st->c1_press_ms &&
        (now_ms - st->c1_press_ms) >= ZVP_C1_LONG_PRESS_MS) {
        st->c1_long_fired = true;
        st->menu_visible = !st->menu_visible;
        act |= ZVP_ACT_TOGGLE_MENU | ZVP_ACT_CONSUME_SYS;
    }
    if (st->fn_is_down && !st->fn_long_fired &&
        now_ms >= st->fn_press_ms &&
        (now_ms - st->fn_press_ms) >= ZVP_C1_LONG_PRESS_MS) {
        st->fn_long_fired = true;
        act |= ZVP_ACT_TOGGLE_PALETTE | ZVP_ACT_CONSUME_SYS;
    }
    return act;
}

bool zvp_input_is_dial_keycode(uint32_t keycode)
{
    return keycode == ZVP_KEY_DIAL_TOP ||
           keycode == ZVP_KEY_DIAL_WHEEL ||
           keycode == ZVP_KEY_DIAL_TOP_R180 ||
           keycode == ZVP_KEY_DIAL_WHEEL_R180;
}

uint32_t zvp_input_process_dial(zvp_input_state_t *st,
                                uint32_t keycode,
                                int32_t delta)
{
    if (!st || !st->menu_visible || !zvp_input_is_dial_keycode(keycode)) {
        return ZVP_ACT_NONE;
    }
    if (delta > 0) {
        return ZVP_ACT_DIAL_NEXT | ZVP_ACT_CONSUME_SYS;
    }
    if (delta < 0) {
        return ZVP_ACT_DIAL_PREV | ZVP_ACT_CONSUME_SYS;
    }
    return ZVP_ACT_CONSUME_SYS;
}

static int16_t clamp_i16(int16_t v, int16_t lo, int16_t hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void zvp_input_set_mini_widget(zvp_input_state_t *st,
                               bool visible,
                               int16_t x,
                               int16_t y,
                               int16_t w,
                               int16_t h)
{
    if (!st) {
        return;
    }
    st->mini_widget_visible = visible;
    st->mini_x = x;
    st->mini_y = y;
    st->mini_w = w;
    st->mini_h = h;
    if (!visible && !zvp_input_has_active_overlay(st)) {
        st->mini_touch_active = false;
        st->mini_suppress_release = false;
    }
}

void zvp_input_set_extra_float(zvp_input_state_t *st,
                               uint32_t slot,
                               bool visible,
                               int16_t x,
                               int16_t y,
                               int16_t w,
                               int16_t h)
{
    if (!st || slot >= ZVP_INPUT_MAX_EXTRA_FLOATS) {
        return;
    }
    st->extra_floats[slot].visible = visible;
    st->extra_floats[slot].x = x;
    st->extra_floats[slot].y = y;
    st->extra_floats[slot].w = w;
    st->extra_floats[slot].h = h;
    if (!visible && !zvp_input_has_active_overlay(st)) {
        st->mini_touch_active = false;
        st->mini_suppress_release = false;
    }
}

bool zvp_input_has_active_overlay(const zvp_input_state_t *st)
{
    if (!st) {
        return false;
    }
    if (st->menu_visible || st->mini_widget_visible) {
        return true;
    }
    for (uint32_t i = 0u; i < ZVP_INPUT_MAX_EXTRA_FLOATS; i++) {
        if (st->extra_floats[i].visible) {
            return true;
        }
    }
    return false;
}

static bool point_in_rect(int16_t x, int16_t y, int16_t rx, int16_t ry, int16_t rw, int16_t rh)
{
    if (rw <= 0 || rh <= 0) {
        return false;
    }
    return x >= rx && x < (int16_t)(rx + rw) &&
           y >= ry && y < (int16_t)(ry + rh);
}

bool zvp_input_point_in_mini(const zvp_input_state_t *st, int16_t x, int16_t y)
{
    if (!st || !st->mini_widget_visible) {
        return false;
    }
    return point_in_rect(x, y, st->mini_x, st->mini_y, st->mini_w, st->mini_h);
}

bool zvp_input_point_in_any_float(const zvp_input_state_t *st, int16_t x, int16_t y)
{
    if (!st) {
        return false;
    }
    if (zvp_input_point_in_mini(st, x, y)) {
        return true;
    }
    for (uint32_t i = 0u; i < ZVP_INPUT_MAX_EXTRA_FLOATS; i++) {
        if (st->extra_floats[i].visible &&
            point_in_rect(x, y,
                          st->extra_floats[i].x, st->extra_floats[i].y,
                          st->extra_floats[i].w, st->extra_floats[i].h)) {
            return true;
        }
    }
    return false;
}

uint32_t zvp_input_process_touch(zvp_input_state_t *st,
                                 int16_t raw_x,
                                 int16_t raw_y,
                                 bool is_down)
{
    if (!st) {
        return ZVP_ACT_NONE;
    }

    if (!zvp_input_has_active_overlay(st)) {
        if (!is_down) {
            st->touch_pressed = false;
            st->mini_touch_active = false;
            st->mini_suppress_release = false;
        }
        return ZVP_ACT_NONE;
    }

    int16_t x = clamp_i16(raw_x, 0, ZVP_SCREEN_WIDTH - 1);
    int16_t y = clamp_i16(raw_y, 0, ZVP_SCREEN_HEIGHT - 1);

    if (zvp_input_is_ui_rotated_180(st)) {
        x = (int16_t)((ZVP_SCREEN_WIDTH - 1) - x);
        y = (int16_t)((ZVP_SCREEN_HEIGHT - 1) - y);
    }

    if (!st->menu_visible) {
        /* 仅拦截落入任一悬浮窗矩形热区内的触控，其余区域全部透传给相机对焦/追踪 */
        if (is_down) {
            bool first_down = !st->touch_pressed;
            bool in_rect = zvp_input_point_in_any_float(st, x, y);
            if (first_down && !in_rect) {
                st->mini_touch_active = false;
                st->mini_suppress_release = false;
                return ZVP_ACT_NONE;
            }
            if (!st->mini_touch_active && !in_rect) {
                return ZVP_ACT_NONE;
            }
            uint32_t act = ZVP_ACT_CONSUME_SYS |
                           (st->mini_touch_active ? ZVP_ACT_TOUCH_MOVE : ZVP_ACT_TOUCH_DOWN);
            st->mini_touch_active = true;
            st->mini_suppress_release = true;
            st->touch_pressed = true;
            st->touch_x = x;
            st->touch_y = y;
            return act;
        } else {
            st->touch_pressed = false;
            if (!st->mini_touch_active) {
                return ZVP_ACT_NONE;
            }
            st->mini_touch_active = false;
            st->touch_x = x;
            st->touch_y = y;
            return ZVP_ACT_CONSUME_SYS | ZVP_ACT_TOUCH_UP;
        }
    }

    st->mini_touch_active = false;
    st->touch_x = x;
    st->touch_y = y;

    uint32_t act = ZVP_ACT_CONSUME_SYS;
    if (is_down) {
        act |= st->touch_pressed ? ZVP_ACT_TOUCH_MOVE : ZVP_ACT_TOUCH_DOWN;
        st->touch_pressed = true;
    } else {
        st->touch_pressed = false;
        act |= ZVP_ACT_TOUCH_UP;
    }
    return act;
}
