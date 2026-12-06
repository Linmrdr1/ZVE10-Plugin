#ifndef ZVP_RUNTIME_H
#define ZVP_RUNTIME_H

#include "zvp_core.h"
#include "zvp_abi.h"
#include "zvp_sound.h"
#include "zvp_aspect.h"
#include "zvp_craw.h"
#include "zvp_hires.h"
#include "zvp_opengate.h"
#include "zvp_lut.h"
#include "zvp_color_cal.h"
#include "zvp_palette.h"
#include "zvp_menu_touch.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Sony 原生画布桥接状态 (zvp_native_bridge.c)
 * ========================================================================== */
typedef struct zvp_native_bridge {
    bool symbols_resolved;
    bool ticker_ready;
    bool ticker_failed;
    bool canvas_ready;
    bool canvas_failed;
    uint32_t anim_ticks;

    void *lib_obj;
    void *ticker_layer;
    void *ticker_widget;
    uint32_t ticker_layer_id;

    void *layer_obj;
    void *canvas_widget; /* 分配 0x400 字节的 GEN_CacheInsImg 实例 */
    void *bmp_obj;       /* grm::bmp::BitmapImpl* */
    void *gfx_img;       /* libra::ImageData::sys_getImageData() 缓存，避免每帧查表 */
    void *widget_system; /* ux::wgtsys::WidgetSystem* */
    uint32_t layer_id;
    uint32_t res_id;
    uint32_t ws_orig_step;
    uint64_t ws_orig_interval_us;
    bool ws_timing_valid;
    bool ws_fast_active;

    /* 克隆的 vtable（含前 2 个 RTTI/offset-to-top 负偏移槽）用于挂接常驻 ticker Widget::onAnimate */
    uintptr_t cloned_vtable[66];
    int on_animate_slot;
    void (*orig_on_animate)(void *self);
} zvp_native_bridge_t;

int zvp_bridge_init_platform(zvp_wifi5g_platform_ops_t *out_wifi_ops,
                             zvp_gate_ops_t *out_gate_ops);
int zvp_bridge_init_craw_ops(zvp_craw_platform_ops_t *out_craw_ops);
int zvp_bridge_init_hires_ops(zvp_hires_platform_ops_t *out_ops);
int zvp_bridge_sync_movie_rec_preset(zvp_movie_spec_t spec);
int zvp_bridge_restore_movie_rec_snapshot(void);
int zvp_bridge_init_opengate_ops(zvp_opengate_platform_ops_t *out_ops);
int zvp_bridge_init_lut_ops(zvp_lut_platform_ops_t *out_lut_ops);
int zvp_bridge_init_color_cal_ops(zvp_color_cal_platform_ops_t *out_ops);
int zvp_bridge_init_menu_touch_ops(zvp_menu_touch_ops_t *out_ops);
bool zvp_runtime_should_handle_native_touch(void);
void zvp_bridge_cleanup_internal_drive_b(void);
int zvp_bridge_ensure_ticker(zvp_native_bridge_t *br);
void zvp_bridge_stop_ticker(zvp_native_bridge_t *br);
void zvp_bridge_set_fast_cadence(zvp_native_bridge_t *br, bool fast);
int zvp_bridge_ensure_canvas(zvp_native_bridge_t *br);
void zvp_bridge_set_overlay_visible(zvp_native_bridge_t *br, bool visible);
void zvp_bridge_blit_argb8888(zvp_native_bridge_t *br,
                              int32_t x1, int32_t y1,
                              int32_t x2, int32_t y2,
                              const uint32_t *argb_pixels,
                              int32_t buf_stride_px,
                              bool rot180);
void zvp_bridge_commit_sprite(zvp_native_bridge_t *br);
void zvp_bridge_clear_canvas(zvp_native_bridge_t *br);

/* ============================================================================
 * LVGL 渲染驱动与输入绑定 (zvp_lvgl_port.c)
 * ========================================================================== */
typedef struct zvp_lvgl_port {
    bool initialized;
    lv_display_t *disp;
    lv_indev_t *indev_touch;
    lv_indev_t *indev_keypad;
    uint32_t pending_key;
    bool pending_key_pressed;
    int16_t cur_touch_x;
    int16_t cur_touch_y;
    bool cur_touch_pressed;
    uint32_t last_tick_ms;
    /* 双全屏或行缓冲：此处使用 640x80 行 ARGB8888 局部缓冲 (~200KB) 节省相机内存 */
    uint32_t draw_buf[ZVP_SCREEN_WIDTH * 80u];
} zvp_lvgl_port_t;

int zvp_lvgl_port_init(zvp_lvgl_port_t *port, zvp_native_bridge_t *br);
void zvp_lvgl_port_advance_tick(zvp_lvgl_port_t *port, uint32_t now_ms);
void zvp_lvgl_port_render(zvp_lvgl_port_t *port);
void zvp_lvgl_port_tick_and_render(zvp_lvgl_port_t *port);
void zvp_lvgl_port_push_key(zvp_lvgl_port_t *port, uint32_t lv_key);

/* ============================================================================
 * 单色极简全透明 UI 模块 (zvp_ui.c)
 * ========================================================================== */
#define ZVP_MINI_WIDGET_X 10
#define ZVP_MINI_WIDGET_Y 10
#define ZVP_MINI_WIDGET_W 252
#define ZVP_MINI_WIDGET_H 46

#define ZVP_PAL_WIN_X      8
#define ZVP_PAL_WIN_Y      162
#define ZVP_PAL_WIN_W      216
#define ZVP_PAL_WIN_H      258
#define ZVP_PAL_PAD_SIZE   206
#define ZVP_PAL_PICKER_X   230
#define ZVP_PAL_PICKER_Y   ZVP_PAL_WIN_Y
#define ZVP_PAL_PICKER_W   112
#define ZVP_PAL_PICKER_H   ZVP_PAL_WIN_H

typedef enum {
    ZVP_PAGE_LUT = 0,
    ZVP_PAGE_CUSTOM_SHUTTER = 1,
    ZVP_PAGE_ASPECT_RATIO = 2,
    ZVP_PAGE_1080P_OVERSAMPLE = 3,
    ZVP_PAGE_OPEN_GATE = 4,
    ZVP_PAGE_COLOR_CAL = 5,
    ZVP_PAGE_ZOOM_LEVER = 6,
    ZVP_PAGE_2K_CRAW = 7,
    ZVP_PAGE_USB_REC = 8,
    ZVP_PAGE_SETTINGS = 9,
    ZVP_PAGE_COUNT
} zvp_ui_page_t;

typedef enum {
    ZVP_LUT_CAT_FAV = 0,
    ZVP_LUT_CAT_SONY = 1,
    ZVP_LUT_CAT_FUJI = 2,
    ZVP_LUT_CAT_HASSEL = 3,
    ZVP_LUT_CAT_RICOH = 4,
    ZVP_LUT_CAT_LUMIX = 5,
    ZVP_LUT_CAT_ARRI = 6,
    ZVP_LUT_CAT_OTHER = 7,
    ZVP_LUT_CAT_COUNT = 8
} zvp_lut_cat_e;

typedef struct zvp_ui {
    bool built;
    zvp_ui_page_t active_page;
    lv_group_t *input_group;
    lv_obj_t *focused_obj;

    lv_obj_t *scr;
    lv_obj_t *left_nav;
    lv_obj_t *nav_list;
    lv_obj_t *nav_btns[ZVP_PAGE_COUNT];
    lv_obj_t *lbl_nav_hint;
    lv_obj_t *right_panel;
    lv_obj_t *pages[ZVP_PAGE_COUNT];

    /* 设置页 5GHz Wi-Fi 开关控件 */
    lv_obj_t *btn_wifi_card;
    lv_obj_t *badge_wifi5g;
    lv_obj_t *lbl_wifi5g_badge;
    lv_obj_t *lbl_wifi_status;

    /* 自定义快门音页控件 */
    lv_obj_t *btn_shutter_enable;
    lv_obj_t *badge_shutter_enable;
    lv_obj_t *lbl_shutter_badge;
    lv_obj_t *lbl_shutter_status;
    lv_obj_t *btn_mini_enable;
    lv_obj_t *badge_mini_enable;
    lv_obj_t *lbl_mini_badge;
    lv_obj_t *btn_sound_card;
    lv_obj_t *btn_sound_prev;
    lv_obj_t *btn_sound_next;
    lv_obj_t *lbl_sound_name;
    lv_obj_t *lbl_sound_src;
    lv_obj_t *btn_sound_test;
    lv_obj_t *lbl_sound_test;

    /* 拍摄界面左上角固定小悬浮窗控件 */
    lv_obj_t *mini_win;
    lv_obj_t *btn_mini_prev;
    lv_obj_t *btn_mini_play;
    lv_obj_t *lbl_mini_play;
    lv_obj_t *btn_mini_next;

    /* 自定义纵横比页控件 */
    lv_obj_t *btn_aspect_enable;
    lv_obj_t *badge_aspect_enable;
    lv_obj_t *lbl_aspect_badge;
    lv_obj_t *lbl_aspect_status;
    lv_obj_t *aspect_grid;
    lv_obj_t *aspect_btns[ZVP_ASPECT_PRESET_COUNT];
    lv_obj_t *btn_aspect_style;
    lv_obj_t *lbl_aspect_style;
    lv_obj_t *btn_aspect_guide;
    lv_obj_t *lbl_aspect_guide;
    lv_obj_t *btn_aspect_par;
    lv_obj_t *lbl_aspect_par;

    /* 实时取景纵横比遮罩底层容器（位于菜单/小悬浮窗之下） */
    lv_obj_t *aspect_layer;
    lv_obj_t *aspect_bars[4];   /* top, bottom, left, right */
    lv_obj_t *aspect_frame_box; /* 中空构图外框线 */
    lv_obj_t *aspect_thirds[4]; /* 三分构图线（2 竖 2 横） */

    /* 2K cRAW 纯内存录制页控件 */
    lv_obj_t *btn_craw_mode;
    lv_obj_t *badge_craw_mode;
    lv_obj_t *lbl_craw_mode_badge;
    lv_obj_t *lbl_craw_mode_desc;
    lv_obj_t *btn_craw_pool;
    lv_obj_t *lbl_craw_pool;
    lv_obj_t *btn_craw_snap;
    lv_obj_t *lbl_craw_snap;
    lv_obj_t *btn_craw_uninstall;
    lv_obj_t *lbl_craw_uninstall;
    lv_obj_t *lbl_craw_telem_1;
    lv_obj_t *lbl_craw_telem_2;

    /* 采样 (4.9K 超采 + Mode10 全幅合并采样) 主页与2级弹窗控件 */
    lv_obj_t *hires_cat_btns[4];
    lv_obj_t *hires_cat_lbls[4];
    lv_obj_t *hires_cat_badges[4];
    lv_obj_t *hires_cat_badge_lbls[4];
    lv_obj_t *lbl_hires_status;

    lv_obj_t *hires_modal_backdrop;
    lv_obj_t *hires_modal_win;
    lv_obj_t *lbl_hires_modal_title;
    lv_obj_t *btn_hires_modal_close;
    lv_obj_t *lbl_hires_fps_title;
    lv_obj_t *hires_fps_row;
    lv_obj_t *hires_fps_btns[2];    /* 0=24p, 1=25/30p (仅全幅合并采样显示) */
    lv_obj_t *hires_fps_lbls[2];
    lv_obj_t *hires_depth_btns[2];  /* 0=10bit, 1=8bit */
    lv_obj_t *hires_depth_lbls[2];
    lv_obj_t *hires_fmt_btns[2];    /* 0=422, 1=420 */
    lv_obj_t *hires_fmt_lbls[2];
    lv_obj_t *hires_rate_btns[4];   /* 0=50M, 1=100M, 2=150M, 3=200M */
    lv_obj_t *hires_rate_lbls[4];
    lv_obj_t *lbl_hires_modal_hint;
    lv_obj_t *btn_hires_modal_ok;
    lv_obj_t *lbl_hires_modal_ok;
    bool      hires_modal_open;
    uint8_t   hires_modal_res;      /* 0=4.9K 1080p, 1=4.9K 4K, 2=全幅合并 1080p */
    uint8_t   hires_pick_fps;       /* 0=24p, 1=25/30p */
    uint8_t   hires_pick_depth;     /* 0=10bit, 1=8bit */
    uint8_t   hires_pick_fmt;       /* 0=422, 1=420 */
    uint8_t   hires_pick_rate;      /* 0=50M, 1=100M, 2=150M, 3=200M */

    /* 片门 3:2 Open Gate 页控件 (0..3) */
    lv_obj_t *opengate_opt_btns[ZVP_OPENGATE_PAGE_OPT_COUNT];
    lv_obj_t *opengate_opt_badges[ZVP_OPENGATE_PAGE_OPT_COUNT];
    lv_obj_t *opengate_opt_badge_lbls[ZVP_OPENGATE_PAGE_OPT_COUNT];
    lv_obj_t *lbl_opengate_status;

    /* 设置与安全页控件 */
    lv_obj_t *btn_c1_mode;
    lv_obj_t *badge_c1_mode;
    lv_obj_t *lbl_c1_mode;
    lv_obj_t *btn_flip_card;
    lv_obj_t *badge_auto_flip;
    lv_obj_t *lbl_auto_flip_badge;
    lv_obj_t *lbl_flip_state;
    lv_obj_t *btn_native_touch;
    lv_obj_t *badge_native_touch;
    lv_obj_t *lbl_native_touch_badge;
    lv_obj_t *lbl_native_touch_state;
    lv_obj_t *btn_palette_card;
    lv_obj_t *badge_palette;
    lv_obj_t *lbl_palette_badge;
    lv_obj_t *lbl_palette_state;
    lv_obj_t *btn_zoom_w_card;
    lv_obj_t *badge_zoom_w;
    lv_obj_t *lbl_zoom_w_badge;
    lv_obj_t *btn_zoom_t_card;
    lv_obj_t *badge_zoom_t;
    lv_obj_t *lbl_zoom_t_badge;
    lv_obj_t *zoom_drop_backdrop;
    lv_obj_t *zoom_drop_win;
    lv_obj_t *lbl_zoom_drop_title;
    lv_obj_t *zoom_drop_list;
    lv_obj_t *zoom_drop_btns[ZVP_ZOOM_FUNC_COUNT];
    bool      zoom_drop_open;
    uint8_t   zoom_drop_target; /* 0 = W 端, 1 = T 端 */
    lv_obj_t *btn_recovery;
    lv_obj_t *lbl_recovery;
    lv_obj_t *lbl_gate_info;

    /* 拍摄界面左下角极简双模式调色盘悬浮窗与双击快捷滤镜弹窗 */
    lv_obj_t *pal_win;
    lv_obj_t *btn_pal_mode;
    lv_obj_t *lbl_pal_mode;
    lv_obj_t *btn_pal_filter;
    lv_obj_t *lbl_pal_filter;
    lv_obj_t *btn_pal_reset;
    lv_obj_t *pal_box;
    lv_obj_t *pal_quads[4];
    lv_obj_t *pal_axis_lbls[4];
    lv_obj_t *pal_line_h;
    lv_obj_t *pal_line_v;
    lv_obj_t *pal_dot;
    lv_obj_t *pal_picker_win;
    lv_obj_t *pal_picker_btns[ZVP_LUT_NUM_SLOTS];
    uint8_t   pal_picker_slots[ZVP_LUT_NUM_SLOTS];
    uint8_t   pal_picker_count;
    bool      pal_picker_open;
    bool      pal_vis_valid;
    uint8_t   pal_vis_mode;
    uint32_t  pal_vis_sel;
    bool      pal_vis_picker_open;
    int16_t   pal_vis_dot_x;
    int16_t   pal_vis_dot_y;
    uint64_t  pal_pad_tap_ms;
    int16_t   pal_pad_tap_x;
    int16_t   pal_pad_tap_y;
    bool      pal_pad_moved;
    uint64_t  pal_drag_start_ms;
    uint32_t  pal_drag_tp_cnt;
    uint32_t  pal_drag_anim_cnt;
    uint32_t  pal_drag_sync_cnt;
    uint32_t  pal_drag_max_lut_ms;
    uint32_t  pal_drag_max_lvgl_ms;
    uint32_t  pal_drag_max_blit_ms;
    uint32_t  pal_drag_max_spr_ms;
    uint32_t  pal_drag_max_blit_px;

    /* 自定义 LUT 独立顶部横栏(关闭/品牌/SD卡导入) + 窄竖向列表 + 右下独立微调浮块 */
    lv_obj_t *lut_top_layer;
    lv_obj_t *btn_lut_off;
    lv_obj_t *btn_lut_sd;
    lv_obj_t *lut_cat_btns[ZVP_LUT_CAT_COUNT];
    uint8_t   lut_cat;
    uint8_t   lut_visible_count;
    uint8_t   lut_row_slots[ZVP_LUT_NUM_SLOTS];
    lv_obj_t *lut_list;
    lv_obj_t *lut_row_btns[ZVP_LUT_NUM_SLOTS];
    lv_obj_t *lut_row_fav_icons[ZVP_LUT_NUM_SLOTS];
    lv_obj_t *lut_row_badges[ZVP_LUT_NUM_SLOTS];
    uint32_t  lut_row_long_skip_idx;
    bool      lut_row_long_skip_valid;

    bool              lut_sd_mode;
    uint8_t           lut_sd_count;
    bool              lut_sd_has_card_files;
    zvp_lut_sd_item_t lut_sd_items[ZVP_LUT_SD_MAX_ITEMS];

    bool            lut_fine_visible;
    zvp_lut_param_t lut_fine_param;
    lv_obj_t       *lut_fine_layer;
    lv_obj_t       *btn_lut_fine_reset;
    lv_obj_t       *btn_lut_fine_fav;
    lv_obj_t       *lbl_lut_fine_fav_ico;
    lv_obj_t       *lbl_lut_fine_fav_txt;
    lv_obj_t       *lut_param_btns[ZVP_LUT_PARAM_COUNT];
    lv_obj_t       *lut_param_vals[ZVP_LUT_PARAM_COUNT];
    lv_obj_t       *lut_vslider_layer;
    lv_obj_t       *lut_vs_lbl_name;
    lv_obj_t       *lut_vs_lbl_val;
    lv_obj_t       *lut_vs_btn_inc;
    lv_obj_t       *lut_vs_btn_dec;
    lv_obj_t       *lut_vs_track_area;
    lv_obj_t       *lut_vs_track;
    lv_obj_t       *lut_vs_zero_tick;
    lv_obj_t       *lut_vs_fill;
    lv_obj_t       *lut_vs_thumb;

    /* 屏幕校色全透明预览页控件（左窄操控栏 + 顶部信息步进胶囊 + 底部 1x9 微调磁贴条） */
    zvp_cal_param_t cal_sel_param;
    lv_obj_t       *btn_cal_enable;
    lv_obj_t       *badge_cal_enable;
    lv_obj_t       *lbl_cal_badge;
    lv_obj_t       *btn_cal_bright;
    lv_obj_t       *lbl_cal_bright;
    lv_obj_t       *btn_cal_compare;
    lv_obj_t       *lbl_cal_compare;
    lv_obj_t       *btn_cal_preset;
    lv_obj_t       *lbl_cal_preset;
    lv_obj_t       *btn_cal_reset;
    lv_obj_t       *lbl_cal_status;

    lv_obj_t       *cal_top_layer;
    lv_obj_t       *lbl_cal_top_param;
    lv_obj_t       *btn_cal_minus;
    lv_obj_t       *btn_cal_plus;

    lv_obj_t       *cal_fine_layer;
    lv_obj_t       *cal_param_btns[ZVP_CAL_PARAM_COUNT];
    lv_obj_t       *cal_param_vals[ZVP_CAL_PARAM_COUNT];
    lv_obj_t       *btn_cal_fine_reset;
} zvp_ui_t;

void zvp_ui_build(zvp_ui_t *ui);
void zvp_ui_refresh(zvp_ui_t *ui);
void zvp_ui_switch_page(zvp_ui_t *ui, zvp_ui_page_t page);
void zvp_ui_set_visible(zvp_ui_t *ui, bool visible);
void zvp_ui_set_lut_fine_mode(zvp_ui_t *ui, bool enable);
void zvp_ui_toggle_palette(zvp_ui_t *ui, const char *src);
void zvp_ui_sync_overlay(zvp_ui_t *ui);
bool zvp_ui_handle_nav_key(zvp_ui_t *ui, uint32_t act_mask);

/* ============================================================================
 * 全局运行时入口容器 (zvp_entry.c)
 * ========================================================================== */
#define ZVP_ACT_QUEUE_SIZE   32u
#define ZVP_TOUCH_QUEUE_SIZE 64u
#define ZVP_KEYLOG_QUEUE_SIZE 16u

typedef struct zvp_touch_sample {
    int16_t raw_x;
    int16_t raw_y;
    int16_t x;
    int16_t y;
    bool pressed;
} zvp_touch_sample_t;

typedef struct zvp_keylog_sample {
    uint32_t w0;
    uint32_t w2;
    bool consumed;
} zvp_keylog_sample_t;

typedef struct zvp_runtime {
    bool boot_evaluated;
    bool boot_tripped;
    bool guard_cleared;
    bool plugin_active;
    bool shutting_down;
    uint64_t boot_start_ms;
    uint64_t active_since_ms;
    uint64_t last_anim_ms;
    long ui_tid;
    zvp_gate_status_t gate_status;

    /* 输入线程 -> UI 主线程单生产者单消费者无锁队列 */
    volatile uint32_t act_queue[ZVP_ACT_QUEUE_SIZE];
    volatile uint32_t q_head;
    volatile uint32_t q_tail;
    volatile zvp_touch_sample_t touch_queue[ZVP_TOUCH_QUEUE_SIZE];
    volatile uint32_t tp_head;
    volatile uint32_t tp_tail;
    volatile zvp_keylog_sample_t keylog_queue[ZVP_KEYLOG_QUEUE_SIZE];
    volatile uint32_t kl_head;
    volatile uint32_t kl_tail;
    volatile bool touch_dirty;
    volatile bool flip_dirty;
    volatile bool aspect_hw_dirty;
    volatile int16_t pending_vdf_x;
    volatile int16_t pending_vdf_y;
    volatile int16_t pending_vdf_w;
    volatile int16_t pending_vdf_h;
    volatile bool pending_vdf_valid;
    volatile bool pending_panel_valid;
    volatile uint8_t pending_panel_raw[2];
    int16_t diag_last_tp_x;
    int16_t diag_last_tp_y;
    uint32_t diag_last_key_w0;

    zvp_wifi5g_ctx_t wifi;
    zvp_recovery_ctx_t rec;
    zvp_sound_mgr_t sound;
    zvp_aspect_ctx_t aspect;
    zvp_craw_ctx_t craw;
    zvp_hires_ctx_t hires;
    zvp_opengate_ctx_t opengate;
    int32_t movie_sync_rc;
    zvp_lut_ctx_t lut;
    zvp_color_cal_ctx_t color_cal;
    zvp_palette_ctx_t palette;
    uint32_t pal_last_base_sel;
    uint64_t pal_prefs_dirty_ms;
    uint32_t lut_last_nonzero_sel;
    uint64_t lut_cfg_dirty_ms;
    bool     lut_resume_pending;
    uint8_t  lut_resume_retry_left;
    uint64_t last_lut_probe_ms;
    uint64_t last_lut_restore_ms;
    bool shutter_sound_enabled;
    bool mini_widget_enabled;
    bool native_menu_touch_enabled;
    uint64_t last_shutter_trig_ms;
    zvp_shutter_burst_tracker_t shutter_burst;
    volatile bool     power_off_seen;
    volatile uint32_t power_resume_seq;
    volatile uint64_t power_resume_ms;
    uint32_t handled_power_resume_seq;
    uint32_t handled_audio_resume_seq;
    bool     sound_resume_armed;
    bool     sound_resume_urgent;
    uint32_t sound_resume_reason_mask;
    uint64_t sound_resume_due_ms;
    uint64_t last_sound_resume_exec_ms;
    uint64_t last_resume_check_ms;
    bool     has_wall_mono_diff;
    bool     wall_mono_is_boottime;
    int64_t  last_wall_mono_diff_ms;
    zvp_input_state_t input;
    bool     zoom_bk_captured;
    uint8_t  zoom_bk_orig[4]; /* [0]=AEL_S, [1]=AEL_M, [2]=C4_S, [3]=C4_M */
    zvp_native_bridge_t bridge;
    zvp_lvgl_port_t lvgl;
    zvp_ui_t ui;
} zvp_runtime_t;

zvp_runtime_t *zvp_runtime_get(void);
bool zvp_runtime_is_bypassed(void);
bool zvp_runtime_is_power_quiescing(void);
void zvp_runtime_save_prefs(void);
void zvp_runtime_reset_prefs(void);
int  zvp_runtime_sync_zoom_backup(void);
void zvp_runtime_ui_frame_tick(void);
void zvp_runtime_on_animate(void);
void zvp_runtime_handle_action_mask(uint32_t act_mask);
int  zvp_runtime_sync_palette(uint64_t now_ms, bool force);

#ifdef __cplusplus
}
#endif

#endif /* ZVP_RUNTIME_H */
