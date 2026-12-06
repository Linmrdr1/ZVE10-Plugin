#define _GNU_SOURCE
#include "zvp_runtime.h"
#include "zvp_capture_probe.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif

#if defined(__arm__) && !defined(ZVP_HOST_TEST)
__asm__(".symver dlsym, dlsym@GLIBC_2.4");
#endif

static zvp_runtime_t g_rt;

static long zvp_gettid(void)
{
#if defined(__linux__) && defined(SYS_gettid)
    return (long)syscall(SYS_gettid);
#else
    return 1L;
#endif
}

static uint32_t parse_u32_simple(const char *s)
{
    if (!s || !s[0]) return 0;
    uint32_t base = 10u;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16u;
        s += 2;
    }
    uint32_t val = 0;
    while (*s) {
        char c = *s++;
        uint32_t d = 0xFFu;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (base == 16u && c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
        else if (base == 16u && c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
        else break;
        val = val * base + d;
    }
    return val;
}

zvp_runtime_t *zvp_runtime_get(void)
{
    return &g_rt;
}

static inline bool should_bypass_all(void)
{
    return g_rt.boot_tripped || (g_rt.boot_evaluated && !g_rt.plugin_active);
}

bool zvp_runtime_is_bypassed(void)
{
    return should_bypass_all();
}

bool zvp_runtime_is_power_quiescing(void)
{
    return __atomic_load_n(&g_rt.shutting_down, __ATOMIC_ACQUIRE) ||
           __atomic_load_n(&g_rt.power_off_seen, __ATOMIC_ACQUIRE);
}

bool zvp_runtime_should_handle_native_touch(void)
{
    return g_rt.plugin_active && !zvp_runtime_is_power_quiescing() && !should_bypass_all() &&
           g_rt.native_menu_touch_enabled &&
           !g_rt.input.menu_visible && !g_rt.input.mini_touch_active;
}

static int plat_bg_read_file(const char *path, void *buf, size_t cap, size_t *out_len)
{
    if (!path || !buf || cap == 0u) {
        return -1;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        return -1;
    }
    ssize_t n = read(fd, buf, cap);
    close(fd);
    if (n < 0) {
        return -1;
    }
    if (out_len) {
        *out_len = (size_t)n;
    }
    return 0;
}

static int plat_bg_write_file(const char *path, const void *buf, size_t len)
{
    if (!path || (!buf && len > 0u)) {
        return -1;
    }
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return -1;
    }
    ssize_t wr = (len > 0u) ? write(fd, buf, len) : 0;
    (void)fsync(fd);
    close(fd);
    return (wr == (ssize_t)len) ? 0 : -1;
}

static int plat_bg_unlink_file(const char *path)
{
    return path ? unlink(path) : -1;
}

static const zvp_boot_guard_ops_t s_bg_ops = {
    plat_bg_read_file,
    plat_bg_write_file,
    plat_bg_unlink_file
};

#define ZVP_PREFS_PATH       "/tmp/zvp_prefs.bin"
#define ZVP_PREFS_MAGIC      0x5A565031u
#define ZVP_PREFS_VERSION_V1 1u
#define ZVP_PREFS_VERSION_V2 2u
#define ZVP_PREFS_VERSION_V3 3u
#define ZVP_PREFS_VERSION_V4 4u
#define ZVP_PREFS_VERSION_V5 5u
#define ZVP_PREFS_VERSION_V6 6u
#define ZVP_PREFS_VERSION_V7 7u
#define ZVP_PREFS_VERSION    8u

typedef struct zvp_prefs_disk_v1 {
    uint32_t magic;
    uint32_t version;
    uint8_t  wifi5g_enabled;
    uint8_t  selected_channel;
    uint8_t  c1_mode;
    uint8_t  auto_flip;
    uint8_t  orig_saved;
    uint8_t  orig_nvram_go;
    uint8_t  orig_nvram_sta;
    uint8_t  orig_band_menu;
    uint8_t  orig_ap_ch_band[2];
    uint8_t  reserved[2];
} zvp_prefs_disk_v1_t;

typedef struct zvp_prefs_disk_v2 {
    uint32_t magic;
    uint32_t version;
    uint8_t  wifi5g_enabled;
    uint8_t  selected_channel;
    uint8_t  c1_mode;
    uint8_t  auto_flip;
    uint8_t  orig_saved;
    uint8_t  orig_nvram_go;
    uint8_t  orig_nvram_sta;
    uint8_t  orig_band_menu;
    uint8_t  orig_ap_ch_band[2];
    uint8_t  shutter_sound_enabled;
    uint8_t  mini_widget_enabled;
    char     sound_name[ZVP_SOUND_NAME_LEN];
} zvp_prefs_disk_v2_t;

typedef struct zvp_prefs_disk_v3 {
    uint32_t magic;
    uint32_t version;
    uint8_t  wifi5g_enabled;
    uint8_t  selected_channel;
    uint8_t  c1_mode;
    uint8_t  auto_flip;
    uint8_t  orig_saved;
    uint8_t  orig_nvram_go;
    uint8_t  orig_nvram_sta;
    uint8_t  orig_band_menu;
    uint8_t  orig_ap_ch_band[2];
    uint8_t  shutter_sound_enabled;
    uint8_t  mini_widget_enabled;
    char     sound_name[ZVP_SOUND_NAME_LEN];
    uint8_t  aspect_enabled;
    uint8_t  aspect_preset;
    uint8_t  aspect_style;
    uint8_t  aspect_guide;
    uint8_t  aspect_par_mode;
    uint8_t  aspect_reserved[3];
} zvp_prefs_disk_v3_t;

typedef struct zvp_prefs_disk_v4 {
    uint32_t magic;
    uint32_t version;
    uint8_t  wifi5g_enabled;
    uint8_t  selected_channel;
    uint8_t  c1_mode;
    uint8_t  auto_flip;
    uint8_t  orig_saved;
    uint8_t  orig_nvram_go;
    uint8_t  orig_nvram_sta;
    uint8_t  orig_band_menu;
    uint8_t  orig_ap_ch_band[2];
    uint8_t  shutter_sound_enabled;
    uint8_t  mini_widget_enabled;
    char     sound_name[ZVP_SOUND_NAME_LEN];
    uint8_t  aspect_enabled;
    uint8_t  aspect_preset;
    uint8_t  aspect_style;
    uint8_t  aspect_guide;
    uint8_t  aspect_par_mode;
    uint8_t  aspect_reserved[3];
    uint8_t  palette_enabled;
    uint8_t  palette_mode;
    int16_t  palette_style_x10;
    int16_t  palette_style_y10;
    int16_t  palette_wb_x10;
    int16_t  palette_wb_y10;
    uint16_t palette_reserved;
} zvp_prefs_disk_v4_t;

typedef struct zvp_prefs_disk_v6 {
    uint32_t magic;
    uint32_t version;
    uint8_t  wifi5g_enabled;
    uint8_t  selected_channel;
    uint8_t  c1_mode;
    uint8_t  auto_flip;
    uint8_t  orig_saved;
    uint8_t  orig_nvram_go;
    uint8_t  orig_nvram_sta;
    uint8_t  orig_band_menu;
    uint8_t  orig_ap_ch_band[2];
    uint8_t  shutter_sound_enabled;
    uint8_t  mini_widget_enabled;
    char     sound_name[ZVP_SOUND_NAME_LEN];
    uint8_t  aspect_enabled;
    uint8_t  aspect_preset;
    uint8_t  aspect_style;
    uint8_t  aspect_guide;
    uint8_t  aspect_par_mode;
    uint8_t  aspect_reserved[3];
    uint8_t  palette_enabled;
    uint8_t  palette_mode;
    int16_t  palette_style_x10;
    int16_t  palette_style_y10;
    int16_t  palette_wb_x10;
    int16_t  palette_wb_y10;
    uint16_t palette_reserved;
    uint8_t  zoom_w_func;
    uint8_t  zoom_t_func;
    uint8_t  zoom_reserved[2];
} zvp_prefs_disk_v6_t;

typedef struct zvp_prefs_disk_v7 {
    uint32_t magic;
    uint32_t version;
    uint8_t  wifi5g_enabled;
    uint8_t  selected_channel;
    uint8_t  c1_mode;
    uint8_t  auto_flip;
    uint8_t  orig_saved;
    uint8_t  orig_nvram_go;
    uint8_t  orig_nvram_sta;
    uint8_t  orig_band_menu;
    uint8_t  orig_ap_ch_band[2];
    uint8_t  shutter_sound_enabled;
    uint8_t  mini_widget_enabled;
    char     sound_name[ZVP_SOUND_NAME_LEN];
    uint8_t  aspect_enabled;
    uint8_t  aspect_preset;
    uint8_t  aspect_style;
    uint8_t  aspect_guide;
    uint8_t  aspect_par_mode;
    uint8_t  aspect_reserved[3];
    uint8_t  palette_enabled;
    uint8_t  palette_mode;
    int16_t  palette_style_x10;
    int16_t  palette_style_y10;
    int16_t  palette_wb_x10;
    int16_t  palette_wb_y10;
    uint16_t palette_reserved;
    uint8_t  zoom_w_func;
    uint8_t  zoom_t_func;
    uint8_t  zoom_reserved[2];
    uint8_t  hires_mode;
    uint8_t  opengate_mode;
    uint8_t  hires_reserved[2];
} zvp_prefs_disk_v7_t;

typedef struct zvp_prefs_disk {
    uint32_t magic;
    uint32_t version;
    uint8_t  wifi5g_enabled;
    uint8_t  selected_channel;
    uint8_t  c1_mode;
    uint8_t  auto_flip;
    uint8_t  orig_saved;
    uint8_t  orig_nvram_go;
    uint8_t  orig_nvram_sta;
    uint8_t  orig_band_menu;
    uint8_t  orig_ap_ch_band[2];
    uint8_t  shutter_sound_enabled;
    uint8_t  mini_widget_enabled;
    char     sound_name[ZVP_SOUND_NAME_LEN];
    uint8_t  aspect_enabled;
    uint8_t  aspect_preset;
    uint8_t  aspect_style;
    uint8_t  aspect_guide;
    uint8_t  aspect_par_mode;
    uint8_t  aspect_reserved[3];
    uint8_t  palette_enabled;
    uint8_t  palette_mode;
    int16_t  palette_style_x10;
    int16_t  palette_style_y10;
    int16_t  palette_wb_x10;
    int16_t  palette_wb_y10;
    uint16_t palette_reserved;
    uint8_t  zoom_w_func;
    uint8_t  zoom_t_func;
    uint8_t  zoom_reserved[2];
    uint8_t  hires_mode;
    uint8_t  opengate_mode;
    uint8_t  hires_reserved[2];
    uint8_t  zoom_bk_saved;
    uint8_t  zoom_bk_orig[4];
    uint8_t  zoom_bk_reserved[3];
} zvp_prefs_disk_t;

static size_t prefs_expected_size_for_version(uint32_t version)
{
    switch (version) {
        case ZVP_PREFS_VERSION_V1: return sizeof(zvp_prefs_disk_v1_t);
        case ZVP_PREFS_VERSION_V2: return sizeof(zvp_prefs_disk_v2_t);
        case ZVP_PREFS_VERSION_V3: return sizeof(zvp_prefs_disk_v3_t);
        case ZVP_PREFS_VERSION_V4: return sizeof(zvp_prefs_disk_v4_t);
        case ZVP_PREFS_VERSION_V5:
        case ZVP_PREFS_VERSION_V6: return sizeof(zvp_prefs_disk_v6_t);
        case ZVP_PREFS_VERSION_V7: return sizeof(zvp_prefs_disk_v7_t);
        case ZVP_PREFS_VERSION:    return sizeof(zvp_prefs_disk_t);
        default:                   return 0u;
    }
}

static bool prefs_is_valid_buf(const zvp_prefs_disk_t *cfg, ssize_t read_len)
{
    if (!cfg || read_len < (ssize_t)sizeof(zvp_prefs_disk_v1_t) || cfg->magic != ZVP_PREFS_MAGIC) {
        return false;
    }
    size_t exp = prefs_expected_size_for_version(cfg->version);
    if (exp == 0u) {
        return false;
    }
    if (cfg->version == ZVP_PREFS_VERSION_V1) {
        return read_len >= (ssize_t)sizeof(zvp_prefs_disk_v1_t);
    }
    return read_len == (ssize_t)exp;
}

void zvp_runtime_save_prefs(void)
{
    if (zvp_runtime_is_power_quiescing()) {
        return;
    }
    zvp_prefs_disk_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.magic = ZVP_PREFS_MAGIC;
    cfg.version = ZVP_PREFS_VERSION;
    cfg.wifi5g_enabled = g_rt.wifi.enabled ? 1u : 0u;
    cfg.selected_channel = ZVP_WIFI_CH_AUTO;
    cfg.c1_mode = (uint8_t)g_rt.input.c1_mode;
    cfg.auto_flip = g_rt.input.auto_flip ? 1u : 0u;
    cfg.orig_saved = g_rt.wifi.backup_initialized ? 1u : 0u;
    cfg.orig_nvram_go = g_rt.wifi.orig_nvram_go;
    cfg.orig_nvram_sta = g_rt.wifi.orig_nvram_sta;
    cfg.orig_band_menu = g_rt.wifi.orig_band_menu;
    cfg.orig_ap_ch_band[0] = g_rt.wifi.orig_ap_ch_band[0];
    cfg.orig_ap_ch_band[1] = g_rt.wifi.orig_ap_ch_band[1];
    cfg.shutter_sound_enabled = g_rt.shutter_sound_enabled ? 1u : 0u;
    cfg.mini_widget_enabled = g_rt.mini_widget_enabled ? 1u : 0u;
    snprintf(cfg.sound_name, sizeof(cfg.sound_name), "%s", g_rt.sound.selected_name);
    cfg.aspect_enabled = g_rt.aspect.enabled ? 1u : 0u;
    cfg.aspect_preset = g_rt.aspect.preset_idx;
    cfg.aspect_style = (uint8_t)g_rt.aspect.style;
    cfg.aspect_guide = (uint8_t)g_rt.aspect.guide;
    cfg.aspect_par_mode = (uint8_t)g_rt.aspect.par_mode;
    cfg.aspect_reserved[0] = g_rt.native_menu_touch_enabled ? 0u : 1u;
    cfg.palette_enabled = g_rt.palette.enabled ? 1u : 0u;
    cfg.palette_mode = (uint8_t)g_rt.palette.mode;
    cfg.palette_style_x10 = g_rt.palette.style_x10;
    cfg.palette_style_y10 = g_rt.palette.style_y10;
    cfg.palette_wb_x10 = g_rt.palette.wb_x10;
    cfg.palette_wb_y10 = g_rt.palette.wb_y10;
    cfg.zoom_w_func = (uint8_t)g_rt.input.zoom_w_func;
    cfg.zoom_t_func = (uint8_t)g_rt.input.zoom_t_func;
    cfg.hires_mode = (uint8_t)g_rt.hires.mode;
    cfg.opengate_mode = (uint8_t)g_rt.opengate.mode;
    cfg.zoom_bk_saved = g_rt.zoom_bk_captured ? 1u : 0u;
    memcpy(cfg.zoom_bk_orig, g_rt.zoom_bk_orig, sizeof(cfg.zoom_bk_orig));

    int fd = open(ZVP_PREFS_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) {
        (void)write(fd, &cfg, sizeof(cfg));
        close(fd);
    }
}

void zvp_runtime_reset_prefs(void)
{
    (void)unlink(ZVP_PREFS_PATH);
    (void)unlink(ZVP_SOUND_ACTIVE_BIN_PATH);
}

static uint8_t read_bk_byte(uint32_t bkid, uint8_t fallback)
{
    if (!g_rt.wifi.ops.backup_read) {
        return fallback;
    }
    uint32_t v = 0u;
    if (g_rt.wifi.ops.backup_read(bkid, &v) < 0) {
        return fallback;
    }
    return (uint8_t)(v & 0xFFu);
}

static int write_bk_byte(uint32_t bkid, uint8_t val)
{
    if (!g_rt.wifi.ops.backup_write) {
        return 0;
    }
    uint32_t v = (uint32_t)val;
    return (g_rt.wifi.ops.backup_write(ZVP_BKID_SUBSYS_SYS, bkid, &v) < 0) ? -1 : 0;
}

int zvp_runtime_sync_zoom_backup(void)
{
    if (!g_rt.wifi.ops.backup_read || !g_rt.wifi.ops.backup_write) {
        return 0;
    }
    if (!g_rt.zoom_bk_captured) {
        g_rt.zoom_bk_orig[0] = read_bk_byte(ZVP_BKID_KEY_AEL_STILL, ZVP_CUST_FID_NOT_SET);
        g_rt.zoom_bk_orig[1] = read_bk_byte(ZVP_BKID_KEY_AEL_MOVIE, ZVP_CUST_FID_NOT_SET);
        g_rt.zoom_bk_orig[2] = read_bk_byte(ZVP_BKID_KEY_C4_STILL, ZVP_CUST_FID_NOT_SET);
        g_rt.zoom_bk_orig[3] = read_bk_byte(ZVP_BKID_KEY_C4_MOVIE, ZVP_CUST_FID_NOT_SET);
        g_rt.zoom_bk_captured = true;
        zvp_logf("zoom_bk orig: AEL=%02x/%02x AFMF=%02x/%02x C4=%02x/%02x C1=%02x/%02x C2=%02x/%02x C3=%02x/%02x",
                 g_rt.zoom_bk_orig[0], g_rt.zoom_bk_orig[1],
                 read_bk_byte(ZVP_BKID_KEY_AFMF_STILL, 0xFFu), read_bk_byte(ZVP_BKID_KEY_AFMF_MOVIE, 0xFFu),
                 g_rt.zoom_bk_orig[2], g_rt.zoom_bk_orig[3],
                 read_bk_byte(ZVP_BKID_KEY_C1_STILL, 0xFFu), read_bk_byte(ZVP_BKID_KEY_C1_MOVIE, 0xFFu),
                 read_bk_byte(ZVP_BKID_KEY_C2_STILL, 0xFFu), read_bk_byte(ZVP_BKID_KEY_C2_MOVIE, 0xFFu),
                 read_bk_byte(ZVP_BKID_KEY_C3_STILL, 0xFFu), read_bk_byte(ZVP_BKID_KEY_C3_MOVIE, 0xFFu));
    }

    zvp_zoom_slot_plan_t plan;
    zvp_zoom_build_slot_plan(g_rt.input.zoom_w_func, g_rt.input.zoom_t_func, &plan);

    int err = 0;
    if (write_bk_byte(ZVP_BKID_KEY_AEL_STILL, plan.use_ael_slot ? plan.ael_still_fid : g_rt.zoom_bk_orig[0]) != 0) err = -1;
    if (write_bk_byte(ZVP_BKID_KEY_AEL_MOVIE, plan.use_ael_slot ? plan.ael_movie_fid : g_rt.zoom_bk_orig[1]) != 0) err = -1;
    if (write_bk_byte(ZVP_BKID_KEY_C4_STILL,  plan.use_c4_slot  ? plan.c4_still_fid  : g_rt.zoom_bk_orig[2]) != 0) err = -1;
    if (write_bk_byte(ZVP_BKID_KEY_C4_MOVIE,  plan.use_c4_slot  ? plan.c4_movie_fid  : g_rt.zoom_bk_orig[3]) != 0) err = -1;

    zvp_logf("zoom_bk sync: w_kc=0x%x t_kc=0x%x ael=%d(%02x/%02x) c4=%d(%02x/%02x) rc=%d",
             (unsigned)plan.w_keycode, (unsigned)plan.t_keycode,
             plan.use_ael_slot ? 1 : 0, plan.ael_still_fid, plan.ael_movie_fid,
             plan.use_c4_slot ? 1 : 0, plan.c4_still_fid, plan.c4_movie_fid, err);
    return err;
}

static int zvp_runtime_full_reset_cb(void *user_data)
{
    zvp_runtime_t *rt = (zvp_runtime_t *)user_data;
    if (!rt) {
        return -1;
    }

    /* 0. 先清零延迟防抖写入与 STR 重绑待处理状态，防止复位后定时回调重新落盘或重绑 */
    rt->lut_cfg_dirty_ms = 0u;
    rt->lut_resume_pending = false;
    rt->lut_resume_retry_left = 0u;
    rt->last_lut_probe_ms = 0u;
    rt->last_lut_restore_ms = 0u;
    rt->pal_prefs_dirty_ms = 0u;
    rt->sound_resume_armed = false;
    rt->sound_resume_urgent = false;
    rt->sound_resume_reason_mask = 0u;
    rt->ui.lut_sd_mode = false;
    rt->ui.lut_fine_visible = false;
    rt->ui.lut_cat = 0u;
    rt->ui.pal_picker_open = false;
    rt->ui.zoom_drop_open = false;

    /* 1. 回退自定义快门音效、SoundTable 原始槽位、ADF 槽位、fopen 钩子与临时音频 */
    rt->shutter_sound_enabled = false;
    rt->mini_widget_enabled = false;
    rt->last_shutter_trig_ms = 0u;
    zvp_shutter_burst_init(&rt->shutter_burst);
    zvp_sound_reset(&rt->sound);

    /* 2. 回退 2K cRAW、超采、片门、自定义滤镜（含微调与默认包）、调色盘、屏幕校色、纵横比遮罩、输入与原生触控钩子 */
    zvp_palette_init(&rt->palette);
    rt->pal_last_base_sel = 0u;
    rt->lut_last_nonzero_sel = 1u;
    int lut_rc   = zvp_lut_full_reset(&rt->lut);
    int cal_rc   = zvp_color_cal_shutdown_reset(&rt->color_cal, true);
    int craw_rc  = zvp_craw_shutdown(&rt->craw);
    int hires_rc = zvp_hires_shutdown(&rt->hires);
    int og_rc    = zvp_opengate_shutdown(&rt->opengate);
    (void)zvp_bridge_restore_movie_rec_snapshot();
    rt->movie_sync_rc = 0;
    zvp_aspect_reset_defaults(&rt->aspect);
    rt->aspect_hw_dirty = true;
    zvp_input_set_c1_mode(&rt->input, ZVP_C1_MODE_SHORT_EXCLUSIVE);
    zvp_input_set_zoom_map(&rt->input, ZVP_ZOOM_FUNC_STOCK, ZVP_ZOOM_FUNC_STOCK);
    int zoom_rc  = zvp_runtime_sync_zoom_backup();
    zvp_input_set_auto_flip(&rt->input, true);
    rt->native_menu_touch_enabled = false;
    zvp_menu_touch_uninstall();

    /* 3. 清除持久化偏好配置文件并同步叠加层显隐 */
    zvp_runtime_reset_prefs();
    zvp_ui_sync_overlay(&rt->ui);

    if (lut_rc != 0 || cal_rc != 0 || craw_rc != 0 || hires_rc != 0 || og_rc != 0 || zoom_rc != 0) {
        zvp_logf("全量安全复位部分失败: lut=%d cal=%d craw=%d hires=%d og=%d zoom=%d",
                 lut_rc, cal_rc, craw_rc, hires_rc, og_rc, zoom_rc);
        return -1;
    }
    zvp_logf("全量安全复位完成: 已清除全部内核/内存修改、配置与持久化文件");
    return 0;
}

static void load_prefs_and_apply(void)
{
    int fd = open(ZVP_PREFS_PATH, O_RDONLY);
    if (fd < 0) {
        return;
    }
    zvp_prefs_disk_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    ssize_t n = read(fd, &cfg, sizeof(cfg));
    close(fd);
    if (!prefs_is_valid_buf(&cfg, n)) {
        return;
    }

    zvp_input_set_c1_mode(&g_rt.input,
                          (cfg.c1_mode == (uint8_t)ZVP_C1_MODE_LONG_PRESS)
                              ? ZVP_C1_MODE_LONG_PRESS
                              : ZVP_C1_MODE_SHORT_EXCLUSIVE);
    zvp_input_set_auto_flip(&g_rt.input, cfg.auto_flip != 0u);

    if (cfg.orig_saved) {
        if (cfg.orig_nvram_go >= 1u && cfg.orig_nvram_go <= 26u) {
            g_rt.wifi.orig_nvram_go = cfg.orig_nvram_go;
        }
        if (cfg.orig_nvram_sta >= 1u && cfg.orig_nvram_sta <= 26u) {
            g_rt.wifi.orig_nvram_sta = cfg.orig_nvram_sta;
        }
        g_rt.wifi.orig_band_menu = cfg.orig_band_menu ? 1u : 0u;
        g_rt.wifi.orig_ap_ch_band[0] = cfg.orig_ap_ch_band[0];
        g_rt.wifi.orig_ap_ch_band[1] = cfg.orig_ap_ch_band[1];
        g_rt.wifi.backup_initialized = true;
    }

    if (cfg.wifi5g_enabled) {
        (void)zvp_wifi5g_set_enabled(&g_rt.wifi, true);
    }

    if (cfg.version >= ZVP_PREFS_VERSION_V2) {
        g_rt.shutter_sound_enabled = (cfg.shutter_sound_enabled != 0u);
        g_rt.mini_widget_enabled = (cfg.mini_widget_enabled != 0u);
        cfg.sound_name[sizeof(cfg.sound_name) - 1u] = '\0';
        if (cfg.sound_name[0]) {
            (void)zvp_sound_select_by_name(&g_rt.sound, cfg.sound_name);
        }
    }
    if (cfg.version >= ZVP_PREFS_VERSION_V3) {
        if (cfg.aspect_preset < ZVP_ASPECT_PRESET_COUNT) {
            zvp_aspect_select_preset(&g_rt.aspect, cfg.aspect_preset);
        }
        if (cfg.aspect_style < (uint8_t)ZVP_ASPECT_STYLE_COUNT) {
            g_rt.aspect.style = (zvp_aspect_style_t)cfg.aspect_style;
        }
        if (cfg.aspect_guide < (uint8_t)ZVP_ASPECT_GUIDE_COUNT) {
            g_rt.aspect.guide = (zvp_aspect_guide_t)cfg.aspect_guide;
        }
        if (cfg.aspect_par_mode < (uint8_t)ZVP_ASPECT_PAR_COUNT) {
            g_rt.aspect.par_mode = (zvp_aspect_par_mode_t)cfg.aspect_par_mode;
        }
        zvp_aspect_set_enabled(&g_rt.aspect, cfg.aspect_enabled != 0u);
        zvp_aspect_recompute(&g_rt.aspect, zvp_input_is_ui_rotated_180(&g_rt.input));
        g_rt.native_menu_touch_enabled = (cfg.aspect_reserved[0] == 0u);
        zvp_menu_touch_set_enabled(g_rt.native_menu_touch_enabled);
    }
    if (cfg.version >= ZVP_PREFS_VERSION_V4) {
        zvp_palette_set_enabled(&g_rt.palette, cfg.palette_enabled != 0u);
        zvp_palette_set_mode(&g_rt.palette,
                             (cfg.palette_mode == (uint8_t)ZVP_PALETTE_MODE_WB)
                                 ? ZVP_PALETTE_MODE_WB
                                 : ZVP_PALETTE_MODE_STYLE);
        zvp_palette_set_coords(&g_rt.palette, ZVP_PALETTE_MODE_STYLE,
                               cfg.palette_style_x10, cfg.palette_style_y10);
        zvp_palette_set_coords(&g_rt.palette, ZVP_PALETTE_MODE_WB,
                               cfg.palette_wb_x10, cfg.palette_wb_y10);
    }
    if (cfg.version >= ZVP_PREFS_VERSION && cfg.zoom_bk_saved && !g_rt.zoom_bk_captured) {
        memcpy(g_rt.zoom_bk_orig, cfg.zoom_bk_orig, sizeof(g_rt.zoom_bk_orig));
        g_rt.zoom_bk_captured = true;
    }
    if (cfg.version >= ZVP_PREFS_VERSION_V5) {
        zvp_zoom_func_t wf = (cfg.version == ZVP_PREFS_VERSION_V5)
                                 ? zvp_zoom_migrate_v5_func(cfg.zoom_w_func)
                                 : (zvp_zoom_func_t)cfg.zoom_w_func;
        zvp_zoom_func_t tf = (cfg.version == ZVP_PREFS_VERSION_V5)
                                 ? zvp_zoom_migrate_v5_func(cfg.zoom_t_func)
                                 : (zvp_zoom_func_t)cfg.zoom_t_func;
        zvp_input_set_zoom_map(&g_rt.input, wf, tf);
        (void)zvp_runtime_sync_zoom_backup();
    }
    if (cfg.version >= ZVP_PREFS_VERSION_V7 &&
        cfg.hires_mode > (uint8_t)ZVP_HIRES_MODE_OFF &&
        cfg.hires_mode < (uint8_t)ZVP_HIRES_MODE_COUNT) {
        int hrc = zvp_hires_set_mode(&g_rt.hires, (zvp_hires_mode_t)cfg.hires_mode);
        zvp_logf("[hires] restore prefs -> mode=%u rc=%d msg=%s",
                 (unsigned)cfg.hires_mode, hrc, g_rt.hires.status_msg);
    }
    if (cfg.version >= ZVP_PREFS_VERSION_V7 &&
        cfg.opengate_mode > (uint8_t)ZVP_OPENGATE_MODE_OFF &&
        cfg.opengate_mode < (uint8_t)ZVP_OPENGATE_MODE_COUNT) {
        int ogrc = zvp_opengate_set_mode(&g_rt.opengate, (zvp_opengate_mode_t)cfg.opengate_mode);
        zvp_logf("[opengate] restore prefs -> mode=%u rc=%d msg=%s",
                 (unsigned)cfg.opengate_mode, ogrc, g_rt.opengate.status_msg);
    }
    if ((g_rt.shutter_sound_enabled || g_rt.mini_widget_enabled) && !g_rt.sound.prepared) {
        (void)zvp_sound_prepare_current(&g_rt.sound);
    }
}

int zvp_runtime_sync_palette(uint64_t now_ms, bool force)
{
    if (!zvp_palette_is_neutral(&g_rt.palette)) {
        if (g_rt.pal_last_base_sel != g_rt.lut.active_sel || !g_rt.lut.pal_override_active) {
            g_rt.palette.dirty = true;
        }
    } else if (g_rt.lut.pal_override_active) {
        g_rt.palette.dirty = true;
    }

    bool do_force = force || g_rt.palette.force_sync;
    if (!zvp_palette_should_apply_now(&g_rt.palette, now_ms, do_force)) {
        return 0;
    }

    int rc = 0;
    if (zvp_palette_is_neutral(&g_rt.palette)) {
        rc = zvp_lut_apply_palette_override(&g_rt.lut, NULL, true);
    } else {
        zvp_lut_slot_packet_t base_pkt;
        zvp_lut_slot_packet_t adj_pkt;
        zvp_lut_slot_packet_t comp_pkt;
        bool has_base = zvp_lut_get_base_slot_packet(&g_rt.lut, g_rt.lut.active_sel, &base_pkt);
        if (has_base) {
            zvp_lut_apply_adjust_to_packet(&base_pkt, g_rt.lut.adjust[g_rt.lut.active_sel], &adj_pkt);
        }
        zvp_palette_compose_packet(&g_rt.palette, has_base ? &adj_pkt : NULL, &comp_pkt);
        rc = zvp_lut_apply_palette_override(&g_rt.lut, &comp_pkt, true);
    }

    if (rc == 0) {
        g_rt.pal_last_base_sel = g_rt.lut.active_sel;
        zvp_palette_mark_applied(&g_rt.palette, now_ms);
    } else {
        /* 出错时推后下次节流重试窗口，并每 2s 打 1 条错误日志以便排错 */
        static uint64_t s_last_pal_err_ms = 0u;
        if (s_last_pal_err_ms == 0u || now_ms < s_last_pal_err_ms || (now_ms - s_last_pal_err_ms) >= 2000u) {
            s_last_pal_err_ms = now_ms;
            zvp_logf("[lut] pal_sync failed rc=%d sel=%u ovr=%d seq=%u apply_rc=%d",
                     rc, (unsigned)g_rt.lut.active_sel,
                     g_rt.lut.pal_override_active ? 1 : 0,
                     (unsigned)g_rt.lut.pal_override_seq,
                     g_rt.lut.last_apply_rc);
        }
        g_rt.palette.last_apply_ms = now_ms;
    }
    return rc;
}

static void rollback_state_on_gate_block(zvp_gate_status_t st,
                                         const zvp_wifi5g_platform_ops_t *wops)
{
    zvp_prefs_disk_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    int fd = open(ZVP_PREFS_PATH, O_RDONLY);
    bool has_cfg = false;
    ssize_t read_len = 0;
    if (fd >= 0) {
        read_len = read(fd, &cfg, sizeof(cfg));
        close(fd);
        has_cfg = prefs_is_valid_buf(&cfg, read_len);
    }

    int bk_rc = 0;
    if (has_cfg && (cfg.orig_saved || cfg.wifi5g_enabled)) {
        bk_rc = zvp_recovery_restore_backup_vals(
            wops, cfg.orig_saved != 0u,
            cfg.orig_nvram_go, cfg.orig_nvram_sta,
            cfg.orig_band_menu, cfg.orig_ap_ch_band);
        zvp_logf("门禁自恢复 WiFi Backup: wifi5g=%u orig_saved=%u rc=%d",
                 (unsigned)cfg.wifi5g_enabled, (unsigned)cfg.orig_saved, bk_rc);
    }
    if (has_cfg && cfg.version >= ZVP_PREFS_VERSION && cfg.zoom_bk_saved) {
        int zbk_rc = zvp_recovery_restore_zoom_backup_vals(
            wops, true, cfg.zoom_bk_orig);
        zvp_logf("门禁自恢复 Zoom Backup: w=%u t=%u rc=%d",
                 (unsigned)cfg.zoom_w_func, (unsigned)cfg.zoom_t_func, zbk_rc);
    }

    if (st == ZVP_GATE_DISABLED_NO_CARD) {
        /* 拔卡时仅把 NVRAM 修改相关开关置回原厂防止下次误写，保留其余配置 */
        bool need_rewrite = false;
        if (has_cfg && cfg.wifi5g_enabled != 0u) {
            cfg.wifi5g_enabled = 0u;
            need_rewrite = true;
        }
        if (has_cfg && cfg.version >= ZVP_PREFS_VERSION_V5 &&
            (cfg.zoom_w_func != (uint8_t)ZVP_ZOOM_FUNC_STOCK ||
             cfg.zoom_t_func != (uint8_t)ZVP_ZOOM_FUNC_STOCK)) {
            cfg.zoom_w_func = (uint8_t)ZVP_ZOOM_FUNC_STOCK;
            cfg.zoom_t_func = (uint8_t)ZVP_ZOOM_FUNC_STOCK;
            need_rewrite = true;
        }
        if (need_rewrite) {
            size_t wr_len = prefs_expected_size_for_version(cfg.version);
            if (wr_len > 0u) {
                (void)plat_bg_write_file(ZVP_PREFS_PATH, &cfg, wr_len);
            }
        }
    } else if (st == ZVP_GATE_DISABLED_KILL_FILE) {
        zvp_runtime_reset_prefs();
        (void)unlink(ZVP_CAL_CFG_PATH);
        (void)unlink(ZVP_LUT_CFG_PATH);
        (void)unlink(ZVP_LUT_BUNDLE_PATH);
    } else if (st == ZVP_GATE_DISABLED_UNINSTALL) {
        zvp_runtime_reset_prefs();
        (void)unlink(ZVP_CAL_CFG_PATH);
        (void)unlink(ZVP_LUT_CFG_PATH);
        (void)unlink(ZVP_LUT_BUNDLE_PATH);
        bool un_ok = zvp_boot_guard_disable_preload(
            &s_bg_ops, ZVP_MODE_DMODE_PATH, ZVP_MODE_PRELOAD_PATH);
        (void)unlink(ZVP_BOOT_GUARD_PATH);
        (void)unlink("/log/libzve10plugin.so");
        (void)unlink("/log/zvp_mtf.log");
        (void)unlink("/log/zvp_w0.log");
        zvp_logf("ZVP_UNINSTALL 一键卸载: ok=%d (已还原 dmode=3、preload 空及清除配置与插件本体)", un_ok ? 1 : 0);
    }
}

/* 仅在 UI 主线程执行非阻塞开机卡控门禁评估，严禁 usleep 卡死系统 */
static void ensure_boot_evaluated_ui_thread(uint64_t now)
{
    if (g_rt.boot_evaluated) {
        return;
    }
    if (g_rt.boot_start_ms == 0u) {
        g_rt.boot_start_ms = now;
    }

    zvp_wifi5g_platform_ops_t wops;
    zvp_gate_ops_t gops;
    zvp_bridge_init_platform(&wops, &gops);

    static uint64_t s_last_gate_poll_ms = 0u;
    if (s_last_gate_poll_ms != 0u && (now - s_last_gate_poll_ms) < 200u &&
        (now - g_rt.boot_start_ms) < 20000u) {
        return;
    }
    s_last_gate_poll_ms = now;

    zvp_gate_status_t st = zvp_gate_evaluate_boot(&gops, 0u, 0u);
    uint32_t cur_drives = gops.get_mount_drives ? gops.get_mount_drives() : 0u;
    if (st == ZVP_GATE_DISABLED_NO_CARD && (now - g_rt.boot_start_ms) < 20000u) {
        /* 实测 ZV-E10 Fsys 在开机约 11.5s 挂载 B: SD 卡，最多非阻塞等待 20s */
        return;
    }

    g_rt.boot_evaluated = true;
    g_rt.gate_status = st;

    if (st != ZVP_GATE_ALLOW) {
        g_rt.plugin_active = false;
        zvp_bridge_stop_ticker(&g_rt.bridge);
        rollback_state_on_gate_block(st, &wops);
        if (st != ZVP_GATE_DISABLED_UNINSTALL) {
            zvp_boot_guard_mark_healthy(&s_bg_ops, ZVP_BOOT_GUARD_PATH);
        }
        g_rt.guard_cleared = true;
        zvp_logf("卡控门禁拦截启动: %s drives=0x%x elapsed=%llums (保持纯原厂运行)",
                 zvp_gate_status_str(st), (unsigned)cur_drives,
                 (unsigned long long)(now - g_rt.boot_start_ms));
        return;
    }
    zvp_logf("卡控门禁放行: %s drives=0x%x elapsed=%llums",
             zvp_gate_status_str(st), (unsigned)cur_drives,
             (unsigned long long)(now - g_rt.boot_start_ms));

    if (access("/tmp/ZVP_PROBE", F_OK) == 0) {
        zvp_capture_probe_set_enabled(true);
    }

    /* 允许通过环境变量 ZVP_C1_KEY 覆盖默认 C1 键码以便探针/调试 */
    uint32_t c1_code = ZVP_KEY_C1_DEFAULT;
    const char *env_c1 = getenv("ZVP_C1_KEY");
    if (env_c1 && env_c1[0]) {
        uint32_t parsed = parse_u32_simple(env_c1);
        if (parsed != 0u) {
            c1_code = parsed;
        }
    }

    zvp_craw_platform_ops_t cops;
    zvp_bridge_init_craw_ops(&cops);
    zvp_craw_init(&g_rt.craw, &cops);
    zvp_hires_platform_ops_t hops;
    zvp_bridge_init_hires_ops(&hops);
    zvp_hires_init(&g_rt.hires, &hops);
    zvp_opengate_platform_ops_t ogops;
    zvp_bridge_init_opengate_ops(&ogops);
    zvp_opengate_init(&g_rt.opengate, &ogops);
    zvp_bridge_cleanup_internal_drive_b();

    zvp_wifi5g_init(&g_rt.wifi, &wops);
    zvp_recovery_init(&g_rt.rec);
    zvp_recovery_set_full_reset_cb(&g_rt.rec, zvp_runtime_full_reset_cb, &g_rt);
    zvp_sound_init(&g_rt.sound);
    zvp_aspect_init(&g_rt.aspect);

    zvp_lut_platform_ops_t lops;
    zvp_bridge_init_lut_ops(&lops);
    zvp_lut_init(&g_rt.lut, &lops);
    int lut_boot_rc = zvp_lut_boot_activate(&g_rt.lut);
    g_rt.lut_last_nonzero_sel = (g_rt.lut.active_sel > 0u) ? g_rt.lut.active_sel : 1u;
    if (g_rt.lut.active_sel > 0u && g_rt.lut.last_preview.rc != 0) {
        g_rt.lut_resume_retry_left = 8u;
    }
    zvp_logf("[lut] boot activate rc=%d slots=%u active_sel=%u hook=%d preview=%d",
             lut_boot_rc, (unsigned)g_rt.lut.num_slots,
             (unsigned)g_rt.lut.active_sel,
             g_rt.lut.hook_installed ? 1 : 0,
             g_rt.lut.last_preview.rc);

    zvp_color_cal_platform_ops_t ccops;
    zvp_bridge_init_color_cal_ops(&ccops);
    zvp_color_cal_init(&g_rt.color_cal, &ccops);
    int cal_boot_rc = zvp_color_cal_boot_activate(&g_rt.color_cal);
    zvp_logf("[cal] boot activate rc=%d cap=%d en=%d bright=%s(hw=%d) preset=%u src=%u patched=%d",
             cal_boot_rc,
             g_rt.color_cal.factory_captured ? 1 : 0,
             g_rt.color_cal.enabled ? 1 : 0,
             zvp_cal_bright_label(g_rt.color_cal.active_bright, true),
             g_rt.color_cal.has_hw_bright ? 1 : 0,
             (unsigned)g_rt.color_cal.preset_idx,
             (unsigned)g_rt.color_cal.src_active_count,
             g_rt.color_cal.src_patched ? 1 : 0);

    zvp_input_init(&g_rt.input, c1_code);
    zvp_palette_init(&g_rt.palette);
    g_rt.pal_last_base_sel = g_rt.lut.active_sel;
    g_rt.native_menu_touch_enabled = true;
    load_prefs_and_apply();
    (void)zvp_runtime_sync_zoom_backup();
    if (!zvp_palette_is_neutral(&g_rt.palette)) {
        (void)zvp_runtime_sync_palette(0u, true);
    }

    if (g_rt.native_menu_touch_enabled) {
        zvp_menu_touch_ops_t mops;
        if (zvp_bridge_init_menu_touch_ops(&mops) == 0) {
            (void)zvp_menu_touch_init(&mops);
        }
    }
    zvp_menu_touch_set_enabled(g_rt.native_menu_touch_enabled);

    zvp_bridge_ensure_canvas(&g_rt.bridge);

    __sync_synchronize();
    g_rt.active_since_ms = now;
    g_rt.plugin_active = true;
    if (g_rt.mini_widget_enabled || g_rt.aspect.enabled) {
        zvp_ui_sync_overlay(&g_rt.ui);
    }
    zvp_logf("zve10plugin UI主线程激活成功: tid=%ld c1_key=0x%x canvas=%d sounds=%u",
             g_rt.ui_tid, (unsigned)c1_code, g_rt.bridge.canvas_ready ? 1 : 0,
             (unsigned)g_rt.sound.count);
}

#include <unistd.h>

__attribute__((constructor))
static void zvp_on_preload_init(void)
{
    memset(&g_rt, 0, sizeof(g_rt));
    g_rt.boot_start_ms = zvp_monotonic_ms();

    /* 仅允许注入相机主进程 im.elf，避免在 /etc/ld.so.preload 或子进程 fork/exec 场景下误触发门禁/看门狗 */
    char exe_path[256];
    ssize_t exe_len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1u);
    if (exe_len <= 0) {
        g_rt.boot_tripped = true;
        g_rt.boot_evaluated = true;
        g_rt.guard_cleared = true;
        g_rt.plugin_active = false;
        return;
    }
    exe_path[(size_t)exe_len] = '\0';
    if (!zvp_is_target_im_exe_path(exe_path)) {
        g_rt.boot_tripped = true;
        g_rt.boot_evaluated = true;
        g_rt.guard_cleared = true;
        g_rt.plugin_active = false;
        return;
    }

    zvp_boot_guard_state_t bg;
    if (zvp_boot_guard_enter(&s_bg_ops,
                             ZVP_BOOT_GUARD_PATH,
                             ZVP_MODE_DMODE_PATH,
                             ZVP_MODE_PRELOAD_PATH,
                             ZVP_BOOT_GUARD_MAX_FAILS,
                             &bg)) {
        g_rt.boot_tripped = true;
        g_rt.boot_evaluated = true;
        g_rt.guard_cleared = true;
        g_rt.plugin_active = false;
        zvp_logf("开机看门狗自熔断触发: 连续异常>=%u次 (累计熔断=%u), 已自动还原mode3并清空preload",
                 (unsigned)ZVP_BOOT_GUARD_MAX_FAILS, (unsigned)bg.trip_count);
    }
}

__attribute__((destructor))
static void zvp_on_process_exit(void)
{
    __atomic_store_n(&g_rt.shutting_down, true, __ATOMIC_RELEASE);
    (void)zvp_color_cal_shutdown_reset(&g_rt.color_cal, false);
    (void)zvp_craw_shutdown(&g_rt.craw);
    (void)zvp_hires_shutdown(&g_rt.hires);
    (void)zvp_opengate_shutdown(&g_rt.opengate);
    if (!g_rt.boot_tripped && g_rt.boot_evaluated && !g_rt.guard_cleared) {
        zvp_boot_guard_mark_healthy(&s_bg_ops, ZVP_BOOT_GUARD_PATH);
        g_rt.guard_cleared = true;
    }
}

void zvp_runtime_handle_action_mask(uint32_t act_mask)
{
    if (!g_rt.plugin_active) {
        return;
    }
    bool quiescing = zvp_runtime_is_power_quiescing();
    if (quiescing && !(act_mask & ZVP_ACT_CLOSE_MENU)) {
        return;
    }
    if (act_mask & ZVP_ACT_TOGGLE_MENU) {
        zvp_logf("menu_toggle -> visible=%d (canvas_ready=%d)",
                 g_rt.input.menu_visible ? 1 : 0,
                 g_rt.bridge.canvas_ready ? 1 : 0);
        if (!g_rt.input.menu_visible) {
            (void)zvp_lut_flush_pending_cfg(&g_rt.lut);
            (void)zvp_color_cal_flush_cfg(&g_rt.color_cal);
            g_rt.lvgl.cur_touch_pressed = false;
            g_rt.tp_head = g_rt.tp_tail;
        } else {
            (void)zvp_color_cal_sync_external_bright(&g_rt.color_cal, zvp_monotonic_ms());
            g_rt.last_lut_probe_ms = 0u;
        }
        zvp_ui_set_visible(&g_rt.ui, g_rt.input.menu_visible);
    } else if (act_mask & ZVP_ACT_CLOSE_MENU) {
        if (!quiescing) {
            zvp_logf("menu_close -> visible=0");
            (void)zvp_lut_flush_pending_cfg(&g_rt.lut);
            (void)zvp_color_cal_flush_cfg(&g_rt.color_cal);
        }
        g_rt.lvgl.cur_touch_pressed = false;
        g_rt.tp_head = g_rt.tp_tail;
        zvp_ui_set_visible(&g_rt.ui, false);
        if (quiescing) {
            return;
        }
    }

    if (act_mask & ZVP_ACT_TOGGLE_PALETTE) {
        if (g_rt.input.menu_visible && !g_rt.palette.enabled) {
            g_rt.input.menu_visible = false;
            (void)zvp_lut_flush_pending_cfg(&g_rt.lut);
            (void)zvp_color_cal_flush_cfg(&g_rt.color_cal);
            zvp_ui_set_visible(&g_rt.ui, false);
        }
        zvp_ui_toggle_palette(&g_rt.ui, "fn_long");
    }

    if (act_mask & (ZVP_ACT_NAV_UP | ZVP_ACT_NAV_DOWN |
                    ZVP_ACT_NAV_LEFT | ZVP_ACT_NAV_RIGHT | ZVP_ACT_NAV_ENTER |
                    ZVP_ACT_DIAL_NEXT | ZVP_ACT_DIAL_PREV)) {
        if (!zvp_ui_handle_nav_key(&g_rt.ui, act_mask)) {
            if (act_mask & ZVP_ACT_NAV_UP)    zvp_lvgl_port_push_key(&g_rt.lvgl, LV_KEY_PREV);
            if (act_mask & ZVP_ACT_NAV_DOWN)  zvp_lvgl_port_push_key(&g_rt.lvgl, LV_KEY_NEXT);
            if (act_mask & ZVP_ACT_NAV_LEFT)  zvp_lvgl_port_push_key(&g_rt.lvgl, LV_KEY_LEFT);
            if (act_mask & ZVP_ACT_NAV_RIGHT) zvp_lvgl_port_push_key(&g_rt.lvgl, LV_KEY_RIGHT);
            if (act_mask & ZVP_ACT_NAV_ENTER) zvp_lvgl_port_push_key(&g_rt.lvgl, LV_KEY_ENTER);
        }
    }
}

static bool read_str_ref_clock_ms(int64_t *out_ms, bool *out_is_boottime)
{
    if (!out_ms) {
        return false;
    }
#if defined(__arm__) && defined(SYS_clock_gettime)
    int32_t ts[2] = { 0, 0 }; /* 32-bit ARM EABI struct timespec，规避 __clock_gettime64@GLIBC_2.34 */
    if (syscall(SYS_clock_gettime, 7 /* CLOCK_BOOTTIME */, ts) == 0) {
        *out_ms = (int64_t)(uint32_t)ts[0] * 1000LL + (int64_t)(uint32_t)ts[1] / 1000000LL;
        if (out_is_boottime) *out_is_boottime = true;
        return true;
    }
    if (syscall(SYS_clock_gettime, 0 /* CLOCK_REALTIME */, ts) == 0) {
        *out_ms = (int64_t)(uint32_t)ts[0] * 1000LL + (int64_t)(uint32_t)ts[1] / 1000000LL;
        if (out_is_boottime) *out_is_boottime = false;
        return true;
    }
#else
    (void)out_is_boottime;
#endif
    return false;
}

static void arm_sound_resume(uint64_t due_ms, uint32_t reason_bit, bool urgent)
{
    if (!g_rt.sound_resume_armed || due_ms > g_rt.sound_resume_due_ms) {
        g_rt.sound_resume_due_ms = due_ms;
    }
    g_rt.sound_resume_reason_mask |= reason_bit;
    if (urgent) {
        g_rt.sound_resume_urgent = true;
    }
    g_rt.sound_resume_armed = true;
}

static void format_resume_reasons(uint32_t mask, char *buf, size_t cap)
{
    if (!buf || cap == 0u) return;
    buf[0] = '\0';
    static const struct { uint32_t bit; const char *name; } k_tags[] = {
        { 0x01u, "audio_pin" },
        { 0x02u, "audio_res" },
        { 0x04u, "mem_pipe" },
        { 0x08u, "power_key" },
        { 0x10u, "boottime" },
        { 0x20u, "wall_clk" },
        { 0x40u, "ui_gap" },
        { 0x80u, "bin_miss" },
    };
    size_t pos = 0u;
    for (size_t i = 0u; i < sizeof(k_tags) / sizeof(k_tags[0]); i++) {
        if (mask & k_tags[i].bit) {
            pos += (size_t)snprintf(buf + pos, cap - pos, "%s%s", pos ? "+" : "", k_tags[i].name);
            if (pos + 1u >= cap) break;
        }
    }
    if (pos == 0u) {
        snprintf(buf, cap, "none");
    }
}

static void trigger_visual_resume(const char *reason)
{
    if (zvp_color_cal_verify_once(&g_rt.color_cal) > 0) {
        zvp_logf("[cal] 休眠/息屏唤醒(%s)检测到重置，已重刷源模板 (#%u src=%u)",
                 reason ? reason : "?",
                 (unsigned)g_rt.color_cal.reapply_count,
                 (unsigned)g_rt.color_cal.src_active_count);
    }
    if (g_rt.lut.active_sel > 0u || !zvp_palette_is_neutral(&g_rt.palette)) {
        g_rt.lut_resume_pending = true;
        g_rt.lut_resume_retry_left = 8u;
        g_rt.last_lut_probe_ms = 0u;
    }
}

static void process_lut_resume_and_watchdog(uint64_t now)
{
    if (!g_rt.plugin_active || zvp_runtime_is_power_quiescing() ||
        !g_rt.boot_evaluated || !g_rt.lut.bundle_ready) {
        return;
    }

    bool lut_expected = (g_rt.lut.active_sel > 0u) || !zvp_palette_is_neutral(&g_rt.palette);
    if (!lut_expected) {
        g_rt.lut_resume_pending = false;
        g_rt.lut_resume_retry_left = 0u;
        if (g_rt.lut.hook_installed &&
            (g_rt.last_lut_probe_ms == 0u || now < g_rt.last_lut_probe_ms ||
             (now - g_rt.last_lut_probe_ms) >= 500u)) {
            g_rt.last_lut_probe_ms = now;
            bool intact = true;
            (void)zvp_lut_probe_kernel_intact(&g_rt.lut, &intact);
        }
        return;
    }

    bool need_restore = g_rt.lut_resume_pending;
    if (!need_restore &&
        (g_rt.last_lut_probe_ms == 0u || now < g_rt.last_lut_probe_ms ||
         (now - g_rt.last_lut_probe_ms) >= 500u)) {
        g_rt.last_lut_probe_ms = now;
        bool intact = true;
        if (zvp_lut_probe_kernel_intact(&g_rt.lut, &intact) == 0 && !intact) {
            need_restore = true;
        }
    }

    if (need_restore) {
        if (g_rt.last_lut_restore_ms != 0u && now >= g_rt.last_lut_restore_ms &&
            (now - g_rt.last_lut_restore_ms) < 400u) {
            return;
        }
        g_rt.last_lut_restore_ms = now;
        bool was_resume_ev = g_rt.lut_resume_pending;

        int rc = 0;
        if (!zvp_palette_is_neutral(&g_rt.palette)) {
            if (g_rt.lut.active_sel > 0u && g_rt.lut.active_sel < g_rt.lut.num_slots &&
                g_rt.lut.grain[g_rt.lut.active_sel] > 0u) {
                g_rt.lut.applied_grain = 0xFFu;
            } else {
                g_rt.lut.applied_grain = 0u;
            }
            rc = zvp_runtime_sync_palette(now, true);
        } else {
            rc = zvp_lut_force_refresh(&g_rt.lut);
        }

        bool kernel_ok = g_rt.lut.hook_installed && (g_rt.lut.last_apply_rc == 0);
        if (kernel_ok) {
            g_rt.lut_resume_pending = false;
            if (g_rt.lut.last_preview.rc == 0) {
                g_rt.lut_resume_retry_left = 0u;
            } else if (g_rt.lut_resume_retry_left == 0u) {
                g_rt.lut_resume_retry_left = 8u;
            }
            zvp_logf("[lut] %s自愈恢复 slot=%u (%s) pal=%d hook=%d preview=%d",
                     was_resume_ev ? "唤醒" : "巡检",
                     (unsigned)g_rt.lut.active_sel,
                     g_rt.lut.look_names[g_rt.lut.active_sel],
                     !zvp_palette_is_neutral(&g_rt.palette) ? 1 : 0,
                     g_rt.lut.hook_installed ? 1 : 0,
                     g_rt.lut.last_preview.rc);
        } else {
            static uint64_t s_last_lut_rst_err_ms = 0u;
            if (s_last_lut_rst_err_ms == 0u || now < s_last_lut_rst_err_ms ||
                (now - s_last_lut_rst_err_ms) >= 2000u) {
                s_last_lut_rst_err_ms = now;
                zvp_logf("[lut] %s恢复失败 slot=%u rc=%d apply=%d hook_rc=%d",
                         was_resume_ev ? "唤醒" : "巡检",
                         (unsigned)g_rt.lut.active_sel, rc,
                         g_rt.lut.last_apply_rc, g_rt.lut.last_hook_rc);
            }
            if (g_rt.lut_resume_retry_left > 0u) {
                g_rt.lut_resume_retry_left--;
                if (g_rt.lut_resume_retry_left == 0u) {
                    g_rt.lut_resume_pending = false;
                }
            } else {
                g_rt.lut_resume_pending = false;
            }
        }
        return;
    }

    if (g_rt.lut_resume_retry_left > 0u &&
        (g_rt.last_lut_restore_ms == 0u || now < g_rt.last_lut_restore_ms ||
         (now - g_rt.last_lut_restore_ms) >= 400u)) {
        g_rt.last_lut_restore_ms = now;
        if (zvp_lut_refresh_preview_only(&g_rt.lut) == 0) {
            g_rt.lut_resume_retry_left = 0u;
        } else {
            g_rt.lut_resume_retry_left--;
        }
    }
}

static void process_sound_resume_if_needed(uint64_t now)
{
    uint32_t pwr_seq = __atomic_load_n(&g_rt.power_resume_seq, __ATOMIC_ACQUIRE);
    if (pwr_seq != g_rt.handled_power_resume_seq) {
        g_rt.handled_power_resume_seq = pwr_seq;
        trigger_visual_resume("power_key");
        if (g_rt.shutter_sound_enabled || g_rt.sound.prepared) {
            uint64_t pwr_ms = __atomic_load_n(&g_rt.power_resume_ms, __ATOMIC_ACQUIRE);
            uint64_t base = (pwr_ms > now) ? pwr_ms : now;
            arm_sound_resume(base + 1200u, 0x08u, false);
        }
    }

    uint32_t snd_seq = zvp_sound_hook_get_resume_seq();
    if (snd_seq != g_rt.handled_audio_resume_seq) {
        g_rt.handled_audio_resume_seq = snd_seq;
        uint32_t hook_reasons = zvp_sound_hook_take_resume_reasons() & 0x07u;
        if (hook_reasons == 0u) hook_reasons = 0x02u;
        if (g_rt.shutter_sound_enabled || g_rt.sound.prepared) {
            arm_sound_resume(now + 1200u, hook_reasons, false);
        }
    }

    if (g_rt.last_resume_check_ms == 0u || (now - g_rt.last_resume_check_ms) >= 500u) {
        uint64_t gap = (g_rt.last_resume_check_ms > 0u && now > g_rt.last_resume_check_ms)
                           ? (now - g_rt.last_resume_check_ms) : 0u;
        g_rt.last_resume_check_ms = now;

        int64_t ref_ms = 0;
        bool is_boot = false;
        if (read_str_ref_clock_ms(&ref_ms, &is_boot)) {
            int64_t diff_ms = ref_ms - (int64_t)now;
            if (g_rt.has_wall_mono_diff && g_rt.wall_mono_is_boottime == is_boot) {
                int64_t delta = diff_ms - g_rt.last_wall_mono_diff_ms;
                if (delta < 0) delta = -delta;
                if (delta > 1500LL || gap > 3000u) {
                    const char *rtag = (delta > 1500LL) ? (is_boot ? "boottime" : "wall_clk") : "ui_gap";
                    trigger_visual_resume(rtag);
                    if (g_rt.shutter_sound_enabled || g_rt.sound.prepared) {
                        uint32_t rbit = (delta > 1500LL) ? (is_boot ? 0x10u : 0x20u) : 0x40u;
                        arm_sound_resume(now + 1200u, rbit, false);
                    }
                }
            }
            g_rt.last_wall_mono_diff_ms = diff_ms;
            g_rt.wall_mono_is_boottime = is_boot;
            g_rt.has_wall_mono_diff = true;
        } else if (gap > 3000u) {
            trigger_visual_resume("ui_gap");
            if (g_rt.shutter_sound_enabled || g_rt.sound.prepared) {
                arm_sound_resume(now + 1200u, 0x40u, false);
            }
        }

        if (g_rt.shutter_sound_enabled && g_rt.sound.prepared) {
            static uint64_t s_last_bin_check_ms = 0u;
            if (s_last_bin_check_ms == 0u || now < s_last_bin_check_ms || (now - s_last_bin_check_ms) >= 2500u) {
                s_last_bin_check_ms = now;
                const char *bin_path = g_rt.sound.active_bin_path[0]
                                           ? g_rt.sound.active_bin_path
                                           : ZVP_SOUND_ACTIVE_BIN_PATH;
                if (access(bin_path, F_OK) != 0) {
                    arm_sound_resume(now, 0x80u, true);
                }
            }
        }
    }

    /* 仅在启动门禁通过且 UI 通道就绪后执行，且非 bin_missing 场景强制 >=5000ms 去抖 */
    if (g_rt.sound_resume_armed &&
        g_rt.boot_evaluated && g_rt.bridge.canvas_ready &&
        now >= g_rt.sound_resume_due_ms) {
        if (!g_rt.sound_resume_urgent &&
            g_rt.last_sound_resume_exec_ms != 0u &&
            (now - g_rt.last_sound_resume_exec_ms) < 5000u) {
            g_rt.sound_resume_armed = false;
            g_rt.sound_resume_reason_mask = 0u;
            return;
        }
        uint32_t rmask = g_rt.sound_resume_reason_mask;
        g_rt.sound_resume_armed = false;
        g_rt.sound_resume_urgent = false;
        g_rt.sound_resume_reason_mask = 0u;
        if (g_rt.shutter_sound_enabled || g_rt.sound.prepared) {
            char rbuf[64];
            format_resume_reasons(rmask, rbuf, sizeof(rbuf));
            g_rt.last_sound_resume_exec_ms = now;
            zvp_sound_invalidate_for_resume(&g_rt.sound, g_rt.shutter_sound_enabled, rbuf);
            g_rt.handled_audio_resume_seq = zvp_sound_hook_get_resume_seq();
            (void)zvp_sound_hook_take_resume_reasons();
        }
    }
}

static void runtime_on_animate_at(uint64_t now)
{
    if (!g_rt.plugin_active) {
        return;
    }

    /* 0. 处理电源开关/息屏唤醒后的视觉管道恢复与自定义快门音热重载 */
    process_sound_resume_if_needed(now);
    process_lut_resume_and_watchdog(now);

    /* 排空静态拍照管线只读测绘探针日志 */
    zvp_capture_probe_drain_logs();

    /* 0. 在 UI 主线程安全打印菜单开启期按键诊断码（限前 256 条，屏蔽陀螺仪/姿态传感器刷屏） */
    static uint32_t s_kl_logs = 0;
    while (g_rt.kl_head != g_rt.kl_tail) {
        uint32_t h = g_rt.kl_head;
        zvp_keylog_sample_t ks = g_rt.keylog_queue[h];
        __sync_synchronize();
        g_rt.kl_head = (h + 1u) % ZVP_KEYLOG_QUEUE_SIZE;
        if ((ks.w0 & 0xFFFF8000u) == 0x15078000u) {
            continue;
        }
        g_rt.diag_last_key_w0 = ks.w0;
        bool is_std_rel = (ks.w2 == 0u) &&
            (ks.w0 == ZVP_KEY_UP || ks.w0 == ZVP_KEY_DOWN ||
             ks.w0 == ZVP_KEY_LEFT || ks.w0 == ZVP_KEY_RIGHT ||
             ks.w0 == ZVP_KEY_MENU || ks.w0 == ZVP_KEY_C1_DEFAULT ||
             ks.w0 == ZVP_KEY_C1_DEFOCUS_AUX);
        if (s_kl_logs < 256u && !is_std_rel) {
            s_kl_logs++;
            zvp_logf("menu_key #%u: w0=0x%08x w2=0x%08x consumed=%d",
                     (unsigned)s_kl_logs, (unsigned)ks.w0, (unsigned)ks.w2, ks.consumed ? 1 : 0);
        }
    }

    /* 0. 在处理触控和按键之前先推进 LVGL 毫秒时基，确保 lv_indev_read 看到准确的帧时间 */
    if (g_rt.lvgl.initialized) {
        zvp_lvgl_port_advance_tick(&g_rt.lvgl, (uint32_t)now);
    }

    /* 1. 排空输入线程 SPSC 按键动作队列 */
    bool had_key_nav = false;
    while (g_rt.q_head != g_rt.q_tail) {
        uint32_t h = g_rt.q_head;
        uint32_t act = g_rt.act_queue[h];
        __sync_synchronize();
        g_rt.q_head = (h + 1u) % ZVP_ACT_QUEUE_SIZE;

        if (act & (ZVP_ACT_NAV_UP | ZVP_ACT_NAV_DOWN | ZVP_ACT_NAV_LEFT |
                   ZVP_ACT_NAV_RIGHT | ZVP_ACT_NAV_ENTER |
                   ZVP_ACT_DIAL_NEXT | ZVP_ACT_DIAL_PREV |
                   ZVP_ACT_TOGGLE_MENU | ZVP_ACT_CLOSE_MENU | ZVP_ACT_TOGGLE_PALETTE)) {
            had_key_nav = true;
        }
        zvp_runtime_handle_action_mask(act);
    }

    /* 2. 使用事件驱动模式 (LV_INDEV_MODE_EVENT) 直读触控样本：
     *    严格保留每一处 PRESS / RELEASE 状态边沿，并对同帧内连续 MOVE 样本合并到最新坐标 */
    bool drained_touch = false;
    static uint32_t s_tp_ui_logs = 0;
    static bool s_prev_tp_log_down = false;
    static bool s_prev_indev_down = false;
    while (g_rt.tp_head != g_rt.tp_tail) {
        uint32_t h = g_rt.tp_head;
        zvp_touch_sample_t smp = g_rt.touch_queue[h];
        __sync_synchronize();
        g_rt.tp_head = (h + 1u) % ZVP_TOUCH_QUEUE_SIZE;

        g_rt.diag_last_tp_x = smp.x;
        g_rt.diag_last_tp_y = smp.y;
        if (s_tp_ui_logs < 120u && (smp.pressed != s_prev_tp_log_down)) {
            s_tp_ui_logs++;
            zvp_logf("tp ui #%u: raw=(%d,%d) ui=(%d,%d) down=%d",
                     (unsigned)s_tp_ui_logs, (int)smp.raw_x, (int)smp.raw_y,
                     (int)smp.x, (int)smp.y, smp.pressed ? 1 : 0);
        }
        s_prev_tp_log_down = smp.pressed;

        if (smp.pressed && s_prev_indev_down &&
            g_rt.tp_head != g_rt.tp_tail &&
            g_rt.touch_queue[g_rt.tp_head].pressed) {
            if (g_rt.palette.dragging) {
                g_rt.ui.pal_drag_tp_cnt++;
            }
            continue;
        }
        s_prev_indev_down = smp.pressed;

        g_rt.lvgl.cur_touch_x = smp.x;
        g_rt.lvgl.cur_touch_y = smp.y;
        g_rt.lvgl.cur_touch_pressed = smp.pressed;
        if (zvp_input_has_active_overlay(&g_rt.input) &&
            g_rt.lvgl.initialized && g_rt.lvgl.indev_touch) {
            if (g_rt.palette.dragging) {
                g_rt.ui.pal_drag_tp_cnt++;
            }
            lv_indev_read(g_rt.lvgl.indev_touch);
            drained_touch = true;
        }
    }
    g_rt.touch_dirty = false;

    bool flip_pending = false;
    if (g_rt.flip_dirty) {
        g_rt.flip_dirty = false;
        flip_pending = true;
    }

    bool aspect_need_sync = false;
    if (g_rt.aspect_hw_dirty) {
        g_rt.aspect_hw_dirty = false;
        if (g_rt.pending_vdf_valid) {
            int16_t vx = g_rt.pending_vdf_x;
            int16_t vy = g_rt.pending_vdf_y;
            int16_t vw = g_rt.pending_vdf_w;
            int16_t vh = g_rt.pending_vdf_h;
            if (!g_rt.aspect.hw.vdf_rect_valid ||
                g_rt.aspect.hw.vdf_rect.x != vx || g_rt.aspect.hw.vdf_rect.y != vy ||
                g_rt.aspect.hw.vdf_rect.w != vw || g_rt.aspect.hw.vdf_rect.h != vh) {
                zvp_aspect_update_vdf_rect(&g_rt.aspect, vx, vy, vw, vh);
                aspect_need_sync = true;
            }
        }
        if (g_rt.pending_panel_valid) {
            uint8_t r0 = g_rt.pending_panel_raw[0];
            uint8_t r1 = g_rt.pending_panel_raw[1];
            bool p16 = (r1 == 2u);
            if (!g_rt.aspect.hw.panel_aspect_valid ||
                g_rt.aspect.hw.vdf_panel_raw[0] != r0 ||
                g_rt.aspect.hw.vdf_panel_raw[1] != r1) {
                zvp_aspect_update_panel_aspect(&g_rt.aspect, p16, r0, r1);
                aspect_need_sync = true;
            }
        }
    }

    static uint64_t s_last_view_poll_ms = 0u;
    if (g_rt.aspect.enabled &&
        (s_last_view_poll_ms == 0u || (now - s_last_view_poll_ms) >= 80u)) {
        s_last_view_poll_ms = now;
        extern void zvp_aspect_poll_native_view_state(bool *out_changed);
        bool view_changed = false;
        zvp_aspect_poll_native_view_state(&view_changed);
        if (view_changed) {
            aspect_need_sync = true;
        }
    }

    if (flip_pending) {
        aspect_need_sync = true;
    }

    if (aspect_need_sync) {
        zvp_aspect_recompute(&g_rt.aspect, zvp_input_is_ui_rotated_180(&g_rt.input));
        static uint32_t s_asp_sync_logs = 0u;
        if (s_asp_sync_logs < 32u) {
            s_asp_sync_logs++;
            uint32_t p_push = 0u, p_drain = 0u, p_dl = 0u, p_dh = 0u, p_df = 0u;
            int p_lk = 0;
            zvp_capture_probe_get_stats(&p_push, &p_drain, &p_dl, &p_dh, &p_df, &p_lk);
            zvp_logf("aspect sync #%u: en=%d view=(%d,%d,%d,%d) frame=(%d,%d,%d,%d) menu=%d pb=%d probe=(%u/%u dl=%u dh=%u df=%u lk=%d)",
                     (unsigned)s_asp_sync_logs, g_rt.aspect.enabled ? 1 : 0,
                     (int)g_rt.aspect.layout.view_rect.x, (int)g_rt.aspect.layout.view_rect.y,
                     (int)g_rt.aspect.layout.view_rect.w, (int)g_rt.aspect.layout.view_rect.h,
                     (int)g_rt.aspect.layout.frame_rect.x, (int)g_rt.aspect.layout.frame_rect.y,
                     (int)g_rt.aspect.layout.frame_rect.w, (int)g_rt.aspect.layout.frame_rect.h,
                     g_rt.aspect.hw.camera_in_menu ? 1 : 0,
                     g_rt.aspect.hw.camera_in_playback ? 1 : 0,
                     (unsigned)p_push, (unsigned)p_drain,
                     (unsigned)p_dl, (unsigned)p_dh, (unsigned)p_df, p_lk);
        }
        if (g_rt.aspect.enabled || g_rt.ui.built) {
            zvp_ui_sync_overlay(&g_rt.ui);
        }
    }

    /* 3. 处理长按阈值定时器与后台业务轮询 */
    if (!g_rt.guard_cleared && g_rt.active_since_ms != 0u &&
        now >= g_rt.active_since_ms &&
        (now - g_rt.active_since_ms) >= ZVP_BOOT_GUARD_HEALTHY_MS) {
        zvp_boot_guard_mark_healthy(&s_bg_ops, ZVP_BOOT_GUARD_PATH);
        g_rt.guard_cleared = true;
        zvp_logf("开机看门狗已解除: 插件已稳定运行 %llums",
                 (unsigned long long)(now - g_rt.active_since_ms));
    }
    /* 诊断期暂停 12s 自动开启 OSAL 抓包刷屏，保留 /log/zve10plugin.log 关键轨迹 */
    (void)now;

    uint32_t tick_act = zvp_input_tick(&g_rt.input, now);
    if (tick_act != ZVP_ACT_NONE) {
        had_key_nav = true;
        zvp_runtime_handle_action_mask(tick_act);
    }

    zvp_wifi5g_state_t prev_st = g_rt.wifi.state;
    zvp_wifi5g_poll(&g_rt.wifi);
    if (g_rt.wifi.state != prev_st && g_rt.ui.built) {
        zvp_ui_refresh(&g_rt.ui);
    }

    zvp_recovery_phase_t prev_rec = g_rt.rec.phase;
    zvp_recovery_tick(&g_rt.rec, now);
    if (g_rt.rec.phase != prev_rec && g_rt.ui.built) {
        zvp_ui_refresh(&g_rt.ui);
    }

    /* LUT / 调色盘防抖延迟落盘 (600ms 无新切换时写入，避免点选/拖拽触发闪存 I/O 卡顿) */
    if (zvp_runtime_is_power_quiescing()) {
        return;
    }
    if (g_rt.lut.cfg_dirty && !g_rt.lut.fine_editing &&
        g_rt.lut_cfg_dirty_ms != 0u && now >= g_rt.lut_cfg_dirty_ms &&
        (now - g_rt.lut_cfg_dirty_ms) >= 600u) {
        g_rt.lut_cfg_dirty_ms = 0u;
        (void)zvp_lut_flush_pending_cfg(&g_rt.lut);
    }
    if (g_rt.pal_prefs_dirty_ms != 0u && !g_rt.palette.dragging &&
        now >= g_rt.pal_prefs_dirty_ms &&
        (now - g_rt.pal_prefs_dirty_ms) >= 600u) {
        g_rt.pal_prefs_dirty_ms = 0u;
        zvp_runtime_save_prefs();
    }

    uint32_t prev_cal_reapply = g_rt.color_cal.reapply_count;
    bool prev_hw_br = g_rt.color_cal.has_hw_bright;
    uint8_t prev_br_lv = g_rt.color_cal.active_bright;
    zvp_color_cal_tick(&g_rt.color_cal, now);
    if ((!prev_hw_br && g_rt.color_cal.has_hw_bright) ||
        (g_rt.color_cal.has_hw_bright && prev_br_lv != g_rt.color_cal.active_bright)) {
        zvp_logf("[cal] 延迟同步原生亮度 -> %s (lvl=%u en=%d)",
                 zvp_cal_bright_label(g_rt.color_cal.active_bright, true),
                 (unsigned)g_rt.color_cal.active_bright,
                 g_rt.color_cal.enabled ? 1 : 0);
    }
    if (g_rt.color_cal.reapply_count != prev_cal_reapply) {
        zvp_logf("[cal] 延迟就绪补刷完成 (#%u src=%u patched=%d)",
                 (unsigned)g_rt.color_cal.reapply_count,
                 (unsigned)g_rt.color_cal.src_active_count,
                 g_rt.color_cal.src_patched ? 1 : 0);
    }

    uint64_t lut_t0 = zvp_monotonic_ms();
    int sync_rc = zvp_runtime_sync_palette(lut_t0, false);
    if (g_rt.palette.dragging) {
        uint64_t lut_dt = zvp_monotonic_ms() - lut_t0;
        g_rt.ui.pal_drag_anim_cnt++;
        if (lut_dt > 0u || sync_rc != 0) {
            g_rt.ui.pal_drag_sync_cnt++;
        }
        if ((uint32_t)lut_dt > g_rt.ui.pal_drag_max_lut_ms) {
            g_rt.ui.pal_drag_max_lut_ms = (uint32_t)lut_dt;
        }
    }

    if (g_rt.craw.liro_installed &&
        (g_rt.ui.active_page == ZVP_PAGE_2K_CRAW || g_rt.craw.mode != ZVP_CRAW_LIRO_BYPASS)) {
        uint32_t prev_rdc = g_rt.craw.shm_snap.rdc_calls;
        uint32_t prev_dfe = g_rt.craw.shm_snap.dfe_rdc_calls + g_rt.craw.shm_snap.dfe_main_calls;
        uint32_t prev_aif = g_rt.craw.shm_snap.aif_calls;
        uint32_t prev_wr  = g_rt.craw.shm_snap.write_seq;
        if (zvp_craw_poll_telemetry(&g_rt.craw, now) == 0 && g_rt.ui.built &&
            g_rt.ui.active_page == ZVP_PAGE_2K_CRAW &&
            (g_rt.craw.shm_snap.rdc_calls != prev_rdc ||
             (g_rt.craw.shm_snap.dfe_rdc_calls + g_rt.craw.shm_snap.dfe_main_calls) != prev_dfe ||
             g_rt.craw.shm_snap.aif_calls != prev_aif ||
             g_rt.craw.shm_snap.write_seq != prev_wr)) {
            zvp_ui_refresh(&g_rt.ui);
        }
    }

    if (flip_pending && g_rt.ui.built) {
        zvp_ui_refresh(&g_rt.ui);
        if ((zvp_input_has_active_overlay(&g_rt.input) ||
             zvp_aspect_should_display(&g_rt.aspect, g_rt.input.menu_visible)) &&
            g_rt.ui.scr) {
            lv_obj_invalidate(g_rt.ui.scr);
        }
    }

    /* 4. 仅在 UI 主线程执行 LVGL 刷新与 Sprite 提交（菜单 / 悬浮窗 / 纵横比遮罩） */
    bool overlay_active = zvp_input_has_active_overlay(&g_rt.input);
    bool aspect_active = zvp_aspect_should_display(&g_rt.aspect, g_rt.input.menu_visible);
    if ((overlay_active || aspect_active) && g_rt.lvgl.initialized) {
        static uint64_t s_last_static_lvgl_ms = 0u;
        bool run_lvgl = overlay_active || aspect_need_sync || flip_pending || drained_touch || had_key_nav ||
                        (s_last_static_lvgl_ms == 0u || (now - s_last_static_lvgl_ms) >= 100u);
        if (run_lvgl) {
            if (!overlay_active) {
                s_last_static_lvgl_ms = now;
            }
            uint64_t lv_t0 = g_rt.palette.dragging ? zvp_monotonic_ms() : 0u;
            zvp_lvgl_port_render(&g_rt.lvgl);
            if ((drained_touch || had_key_nav) && g_rt.lvgl.disp) {
                /* 触摸/按键改变界面后当帧立即同步提交，不等待定时器对齐 */
                lv_refr_now(g_rt.lvgl.disp);
            }
            if (g_rt.palette.dragging) {
                uint32_t lv_dt = (uint32_t)(zvp_monotonic_ms() - lv_t0);
                if (lv_dt > g_rt.ui.pal_drag_max_lvgl_ms) {
                    g_rt.ui.pal_drag_max_lvgl_ms = lv_dt;
                }
            }
        }
    }
}

void zvp_runtime_on_animate(void)
{
    runtime_on_animate_at(zvp_monotonic_ms());
}

static bool runtime_needs_fast_tick(const zvp_runtime_t *rt, uint64_t now)
{
    if (!rt) {
        return false;
    }
    if (zvp_input_has_active_overlay(&rt->input) ||
        rt->input.c1_is_down || rt->input.fn_is_down ||
        rt->lut.cfg_dirty || rt->pal_prefs_dirty_ms != 0u ||
        zvp_color_cal_needs_fast_tick(&rt->color_cal) || rt->sound_resume_armed ||
        rt->rec.phase == ZVP_REC_ARMED || !rt->guard_cleared) {
        return true;
    }
    if (rt->wifi.enabled &&
        (rt->wifi.state == ZVP_PATCH_WAIT_NETSVC || !rt->wifi.net_patched || !rt->wifi.caution_patched)) {
        return true;
    }
    if (rt->craw.liro_installed &&
        (rt->ui.active_page == ZVP_PAGE_2K_CRAW || rt->craw.mode != ZVP_CRAW_LIRO_BYPASS)) {
        return true;
    }
    return false;
}

void zvp_runtime_ui_frame_tick(void)
{
    if (__atomic_load_n(&g_rt.shutting_down, __ATOMIC_ACQUIRE) || should_bypass_all()) {
        return;
    }

    long tid = zvp_gettid();
    if (g_rt.ui_tid == 0) {
        g_rt.ui_tid = tid;
    } else if (tid != g_rt.ui_tid) {
        return;
    }

    if (__atomic_load_n(&g_rt.power_off_seen, __ATOMIC_ACQUIRE)) {
        /* 关机瞬态静默：降回默认 30Hz 节奏，冻结防抖刷盘、/dev/mem 轮询与日志写入 */
        if (g_rt.bridge.ws_fast_active) {
            zvp_bridge_set_fast_cadence(&g_rt.bridge, false);
        }
        return;
    }

    static volatile int s_in_anim = 0;
    if (s_in_anim != 0) {
        return;
    }
    s_in_anim = 1;

    uint64_t now = zvp_monotonic_ms();
    /* 稳态（开机看门狗解除后）一次性统计 Sony WidgetBase::onAnimate 原生回调真实周期 */
    if (g_rt.plugin_active && g_rt.guard_cleared) {
        static uint64_t s_raw_prev_ms = 0u;
        static uint32_t s_raw_cnt = 0u;
        static uint64_t s_raw_sum = 0u;
        static uint32_t s_raw_min = 0xFFFFFFFFu;
        static uint32_t s_raw_max = 0u;
        static uint32_t s_b0 = 0u, s_b16 = 0u, s_b33 = 0u, s_b50 = 0u;
        if (s_raw_cnt < 64u) {
            if (s_raw_prev_ms != 0u && now >= s_raw_prev_ms) {
                uint32_t dt = (uint32_t)(now - s_raw_prev_ms);
                s_raw_sum += dt;
                if (dt < s_raw_min) s_raw_min = dt;
                if (dt > s_raw_max) s_raw_max = dt;
                if (dt <= 5u) s_b0++;
                else if (dt <= 22u) s_b16++;
                else if (dt <= 42u) s_b33++;
                else s_b50++;
                s_raw_cnt++;
                if (s_raw_cnt == 64u) {
                    zvp_logf("[perf] steady onAnimate (n=64): avg=%u.%ums min=%ums max=%ums hist(<=5:%u 6-22:%u 23-42:%u >42:%u)",
                             (unsigned)(s_raw_sum / 64u),
                             (unsigned)(((s_raw_sum % 64u) * 10u) / 64u),
                             (unsigned)s_raw_min, (unsigned)s_raw_max,
                             (unsigned)s_b0, (unsigned)s_b16, (unsigned)s_b33, (unsigned)s_b50);
                }
            }
            s_raw_prev_ms = now;
        }
    }
    ensure_boot_evaluated_ui_thread(now);

    if (g_rt.plugin_active) {
        if (!g_rt.bridge.canvas_ready && !g_rt.bridge.canvas_failed) {
            zvp_bridge_ensure_canvas(&g_rt.bridge);
        }

        bool want_60hz = zvp_input_has_active_overlay(&g_rt.input) ||
                         g_rt.input.c1_is_down || g_rt.input.fn_is_down;
        zvp_bridge_set_fast_cadence(&g_rt.bridge, want_60hz);
        if (g_rt.bridge.ws_fast_active) {
            static uint64_t s_f_prev_ms = 0u;
            static uint32_t s_f_cnt = 0u;
            static uint64_t s_f_sum = 0u;
            static uint32_t s_f_min = 0xFFFFFFFFu;
            static uint32_t s_f_max = 0u;
            static uint32_t s_fb0 = 0u, s_fb16 = 0u, s_fb33 = 0u, s_fb50 = 0u;
            if (s_f_cnt < 64u) {
                if (s_f_prev_ms != 0u && now >= s_f_prev_ms) {
                    uint32_t fdt = (uint32_t)(now - s_f_prev_ms);
                    s_f_sum += fdt;
                    if (fdt < s_f_min) s_f_min = fdt;
                    if (fdt > s_f_max) s_f_max = fdt;
                    if (fdt <= 5u) s_fb0++;
                    else if (fdt <= 22u) s_fb16++;
                    else if (fdt <= 42u) s_fb33++;
                    else s_fb50++;
                    s_f_cnt++;
                    if (s_f_cnt == 64u) {
                        zvp_logf("[perf] fast 60Hz onAnimate (n=64): avg=%u.%ums min=%ums max=%ums hist(<=5:%u 6-22:%u 23-42:%u >42:%u)",
                                 (unsigned)(s_f_sum / 64u),
                                 (unsigned)(((s_f_sum % 64u) * 10u) / 64u),
                                 (unsigned)s_f_min, (unsigned)s_f_max,
                                 (unsigned)s_fb0, (unsigned)s_fb16, (unsigned)s_fb33, (unsigned)s_fb50);
                    }
                }
                s_f_prev_ms = now;
            }
        }

        bool has_pending = (g_rt.q_head != g_rt.q_tail) ||
                           (g_rt.tp_head != g_rt.tp_tail) ||
                           g_rt.touch_dirty || g_rt.flip_dirty;
        /* 使用 12ms 门槛容纳 ~16.6ms VSYNC 轻微调度抖动，防止偶发 15ms 被延迟到下一跳 (~33ms) */
        uint64_t tick_interval = (has_pending || runtime_needs_fast_tick(&g_rt, now)) ? 12u : 100u;
        if (has_pending || g_rt.last_anim_ms == 0u || (now - g_rt.last_anim_ms) >= tick_interval) {
            g_rt.last_anim_ms = now;
            g_rt.bridge.anim_ticks++;
            runtime_on_animate_at(now);
        }
    }

    s_in_anim = 0;
}

static void ui_thread_bootstrap_if_needed(void)
{
    if (zvp_runtime_is_power_quiescing() || should_bypass_all()) {
        return;
    }
    if (g_rt.bridge.ticker_ready || g_rt.bridge.ticker_failed) {
        return;
    }

    static volatile int s_in_boot = 0;
    if (!__sync_bool_compare_and_swap(&s_in_boot, 0, 1)) {
        return;
    }

    if (!g_rt.bridge.ticker_ready && !g_rt.bridge.ticker_failed) {
        zvp_bridge_ensure_ticker(&g_rt.bridge);
    }

    __sync_synchronize();
    s_in_boot = 0;
}

/* ============================================================================
 * Sony UI 主线程哨兵钩子 + 输入/createEvent 总闸阻断钩子
 * ========================================================================== */

typedef void  (*fn_widget_set_mode_t)(void *self, int mode);
typedef void  (*fn_set_disp_state_t)(void *self, bool disp);
typedef int   (*fn_snd_event_t)(zvp_infra_input_event_t *ev);
typedef int   (*fn_cb_panel_t)(int dev, zvp_infra_input_event_t *ev);
typedef int   (*fn_cb_tp_t)(int dev, zvp_infra_input_event_t *ev);
typedef void *(*fn_create_event_t)(void *self, unsigned long ev_id, unsigned char flag);
typedef void  (*fn_set_flip_t)(void *self, bool flip, bool b2);
typedef void  (*fn_set_r180_t)(void *self, bool r180);

void _ZN2ux6wgtsys6Widget7setModeENS0_10WidgetModeE(void *self, int mode)
{
    static fn_widget_set_mode_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_widget_set_mode_t)dlsym(RTLD_NEXT, "_ZN2ux6wgtsys6Widget7setModeENS0_10WidgetModeE");
    }
    if (real_fn) {
        real_fn(self, mode);
    }
    ui_thread_bootstrap_if_needed();
}

void _ZN2ux6wgtsys6Widget7setModeENS1_10WidgetModeE(void *self, int mode)
{
    static fn_widget_set_mode_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_widget_set_mode_t)dlsym(RTLD_NEXT, "_ZN2ux6wgtsys6Widget7setModeENS1_10WidgetModeE");
    }
    if (real_fn) {
        real_fn(self, mode);
    }
    ui_thread_bootstrap_if_needed();
}

void _ZN20LayoutableWidgetBase12setDispStateEb(void *self, bool disp)
{
    static fn_set_disp_state_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_set_disp_state_t)dlsym(RTLD_NEXT, "_ZN20LayoutableWidgetBase12setDispStateEb");
    }
    if (real_fn) {
        real_fn(self, disp);
    }
    ui_thread_bootstrap_if_needed();
}

static bool is_touch_event(const zvp_infra_input_event_t *ev)
{
    if (!ev) return false;
    return (ev->w0 == ZVP_EV_W0_TOUCH_MAGIC) || ((ev->w1 & 0xFFFFu) == ZVP_EV_TYPE_TOUCH);
}

static void enqueue_action_mask(uint32_t act)
{
    uint32_t q_act = act & ~(ZVP_ACT_CONSUME_SYS | ZVP_ACT_DEFER_C1 | ZVP_ACT_REPLAY_C1 |
                             ZVP_ACT_DEFER_FN | ZVP_ACT_REPLAY_FN);
    if (q_act == ZVP_ACT_NONE) {
        return;
    }
    uint32_t tail = g_rt.q_tail;
    uint32_t next = (tail + 1u) % ZVP_ACT_QUEUE_SIZE;
    if (next != g_rt.q_head) {
        g_rt.act_queue[tail] = q_act;
        __sync_synchronize();
        g_rt.q_tail = next;
    }
}

static void enqueue_touch_sample(int16_t raw_x, int16_t raw_y, int16_t x, int16_t y, bool pressed)
{
    uint32_t tail = g_rt.tp_tail;
    uint32_t next = (tail + 1u) % ZVP_TOUCH_QUEUE_SIZE;
    if (next == g_rt.tp_head) {
        return;
    }
    g_rt.touch_queue[tail].raw_x = raw_x;
    g_rt.touch_queue[tail].raw_y = raw_y;
    g_rt.touch_queue[tail].x = x;
    g_rt.touch_queue[tail].y = y;
    g_rt.touch_queue[tail].pressed = pressed;
    __sync_synchronize();
    g_rt.tp_tail = next;
}

static void enqueue_keylog(uint32_t w0, uint32_t w2, bool consumed)
{
    uint32_t tail = g_rt.kl_tail;
    uint32_t next = (tail + 1u) % ZVP_KEYLOG_QUEUE_SIZE;
    if (next == g_rt.kl_head) {
        return;
    }
    g_rt.keylog_queue[tail].w0 = w0;
    g_rt.keylog_queue[tail].w2 = w2;
    g_rt.keylog_queue[tail].consumed = consumed;
    __sync_synchronize();
    g_rt.kl_tail = next;
}

#define ZVP_SUPPRESS_SLOTS 8u
typedef struct zvp_suppress_slot {
    volatile long tid;
    volatile uint64_t until_ms;
} zvp_suppress_slot_t;

static zvp_suppress_slot_t s_suppress_slots[ZVP_SUPPRESS_SLOTS];

static void mark_thread_suppress(long tid, bool enable)
{
    uint64_t deadline = enable ? (zvp_monotonic_ms() + 15u) : 0u;
    int empty_idx = -1;
    for (int i = 0; i < (int)ZVP_SUPPRESS_SLOTS; ++i) {
        if (s_suppress_slots[i].tid == tid) {
            s_suppress_slots[i].until_ms = deadline;
            __sync_synchronize();
            return;
        }
        if (empty_idx < 0 && s_suppress_slots[i].tid == 0L) {
            empty_idx = i;
        }
    }
    if (enable && empty_idx >= 0) {
        if (__sync_bool_compare_and_swap(&s_suppress_slots[empty_idx].tid, 0L, tid)) {
            s_suppress_slots[empty_idx].until_ms = deadline;
            __sync_synchronize();
        }
    }
}

static bool should_suppress_thread(long tid)
{
    uint64_t now = zvp_monotonic_ms();
    for (int i = 0; i < (int)ZVP_SUPPRESS_SLOTS; ++i) {
        if (s_suppress_slots[i].tid == tid) {
            uint64_t until = s_suppress_slots[i].until_ms;
            return (until != 0u && now <= until);
        }
    }
    return false;
}

static bool is_dial_event_id(unsigned long ev_id)
{
    uint32_t c = (uint32_t)ev_id;
    return (c >= 0x15070030u && c <= 0x1507004Fu) ||
           (c >= 0x150700D0u && c <= 0x150700DFu) ||
           (c >= 0x150701C0u && c <= 0x150701CFu);
}

static bool is_shutter_event_id(unsigned long ev_id)
{
    uint32_t c = (uint32_t)ev_id;
    return (c >= 0x15010020u && c <= 0x1501003Fu) ||
           (c >= 0x15010230u && c <= 0x1501029Fu);
}

static bool is_power_event_id(unsigned long ev_id)
{
    return zvp_input_is_power_keycode((uint32_t)ev_id);
}

static bool is_touch_event_id(unsigned long ev_id)
{
    uint32_t c = (uint32_t)ev_id;
    return (c == 0x11013001u || c == 0x11013008u ||
            c == 0x17005004u || c == 0x17005005u);
}

static bool is_sensor_noise_event_id(uint32_t ev_id)
{
    return zvp_input_is_sensor_noise_keycode(ev_id);
}

static void trigger_shutter_sound_if_enabled(uint64_t now)
{
    if (!g_rt.plugin_active || !g_rt.shutter_sound_enabled || zvp_runtime_is_power_quiescing()) {
        return;
    }
    if (zvp_shutter_should_play_on_key(&g_rt.shutter_burst, now)) {
        g_rt.last_shutter_trig_ms = now;
        /* 输入线程快路径只允许零阻塞播音（确保已在 UI 主线程提前 prepare） */
        (void)zvp_sound_play_prepared(&g_rt.sound, now);
    }
}

bool zvp_runtime_on_exposure_osal_msg(uint32_t msg_id,
                                      const uint8_t *pkt,
                                      uint32_t pkt_len,
                                      const char *src_tag)
{
    (void)msg_id;
    (void)src_tag;
    if (!g_rt.plugin_active || !g_rt.shutter_sound_enabled ||
        should_bypass_all() || zvp_runtime_is_power_quiescing()) {
        return false;
    }
    zvp_shutter_exp_pkt_t exp_pkt;
    if (!zvp_shutter_parse_osal_exposure_pkt(pkt, pkt_len, &exp_pkt)) {
        return false;
    }
    uint64_t now = zvp_monotonic_ms();
    if (zvp_shutter_should_play_on_exposure(&g_rt.shutter_burst, &exp_pkt, now)) {
        g_rt.last_shutter_trig_ms = now;
        return zvp_sound_play_prepared(&g_rt.sound, now);
    }
    return false;
}

static bool is_playback_open_fast(void)
{
#if defined(__arm__) && !defined(ZVP_HOST_TEST)
    typedef int (*fn_is_pb_open_t)(void);
    static fn_is_pb_open_t s_fn_pb = NULL;
    static volatile int s_looked = 0;
    fn_is_pb_open_t fn = __atomic_load_n(&s_fn_pb, __ATOMIC_ACQUIRE);
    if (!fn && !__atomic_load_n(&s_looked, __ATOMIC_RELAXED)) {
        fn = (fn_is_pb_open_t)dlsym(RTLD_DEFAULT, "_ZN18WrapperSettingUtil14isPlaybackOpenEv");
        if (fn) {
            __atomic_store_n(&s_fn_pb, fn, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&s_looked, 1, __ATOMIC_RELEASE);
    }
    return fn ? (fn() != 0) : false;
#else
    return false;
#endif
}

/* 输入线程快路径：<10us，严禁磁盘 I/O、usleep、LVGL 或 libObj 调用 */
static uint32_t dispatch_event_fast(const zvp_infra_input_event_t *ev)
{
    if (!g_rt.plugin_active || !ev) {
        return ZVP_ACT_NONE;
    }

    if (is_touch_event(ev)) {
        /* libObj.so 0x11cb80 (callback_tp_raw) / 0x11e6ae 与实机坐标确认：
         * _InfraInputEvent 偏移 +4 (w1 低16位) = Y (0..479)，偏移 +6 (w1 高16位) = X (0..639) */
        int16_t raw_x = ZVP_TOUCH_UNPACK_X(ev->w1);
        int16_t raw_y = ZVP_TOUCH_UNPACK_Y(ev->w1);
        bool is_down = (ev->w2 != 0u);
        uint32_t tact = zvp_input_process_touch(&g_rt.input, raw_x, raw_y, is_down);
        if (tact & ZVP_ACT_CONSUME_SYS) {
            enqueue_touch_sample(raw_x, raw_y, g_rt.input.touch_x, g_rt.input.touch_y, g_rt.input.touch_pressed);
            g_rt.touch_dirty = true;
            __sync_synchronize();
        }
        return (tact & ZVP_ACT_CONSUME_SYS) ? ZVP_ACT_CONSUME_SYS : ZVP_ACT_NONE;
    }

    uint32_t keycode = ev->w0;
    uint64_t now = zvp_monotonic_ms();
    if (zvp_input_step_power_state(&g_rt.power_off_seen, keycode, ev->w2)) {
        g_rt.power_resume_ms = now;
        __atomic_add_fetch(&g_rt.power_resume_seq, 1u, __ATOMIC_ACQ_REL);
    }
    /* S2 快门全按按下 (0x15010030)：不拦截，仅异步触发自定义快门音 */
    if (keycode == 0x15010030u && ev->w2 != 0u) {
        trigger_shutter_sound_if_enabled(now);
    }
    bool was_menu = g_rt.input.menu_visible;
    uint32_t kact = ZVP_ACT_NONE;
    if (zvp_input_is_dial_keycode(keycode)) {
        kact = zvp_input_process_dial(&g_rt.input, keycode, (int32_t)ev->w2);
    } else {
        if (zvp_input_is_zoom_keycode(keycode)) {
            zvp_zoom_func_t zf = (keycode == ZVP_KEY_ZOOM_W || keycode == ZVP_KEY_ZOOM_W_AUX)
                                     ? g_rt.input.zoom_w_func
                                     : g_rt.input.zoom_t_func;
            if (zf != ZVP_ZOOM_FUNC_STOCK && zf != ZVP_ZOOM_FUNC_DISABLE) {
                g_rt.input.playback_active = is_playback_open_fast();
            } else {
                g_rt.input.playback_active = false;
            }
        }
        bool is_press = (ev->w2 != 0u);
        kact = zvp_input_process_key(&g_rt.input, keycode, is_press, now);
    }
    bool consumed = (kact & ZVP_ACT_CONSUME_SYS) != 0u;
    if (kact != ZVP_ACT_NONE) {
        enqueue_action_mask(kact);
    }
    bool is_c1_key = (keycode == g_rt.input.c1_keycode || keycode == ZVP_KEY_C1_DEFOCUS_AUX);
    bool is_fn_key = (keycode == ZVP_KEY_FN);
    bool is_zoom_key = zvp_input_is_zoom_keycode(keycode);
    if ((was_menu || g_rt.input.menu_visible || is_c1_key || is_fn_key ||
         is_zoom_key || is_power_event_id(keycode)) &&
        keycode != 0u && !is_sensor_noise_event_id(keycode)) {
        enqueue_keylog(keycode, ev->w2, consumed);
    }
    return kact;
}

typedef struct zvp_deferred_key_pkt {
    bool is_snd;
    void *fn;
    int dev;
    zvp_infra_input_event_t ev;
} zvp_deferred_key_pkt_t;

#define ZVP_DEFER_CHAN_C1  0
#define ZVP_DEFER_CHAN_FN  1
#define ZVP_KEY_DEFER_MAX  4u
static zvp_deferred_key_pkt_t s_defer_pkts[2][ZVP_KEY_DEFER_MAX];
static uint32_t s_defer_cnt[2] = {0u, 0u};
static volatile long s_key_dispatch_tid = 0;

static void record_deferred_pkt(int chan, bool is_snd, void *fn, int dev, const zvp_infra_input_event_t *ev)
{
    if (!ev || !fn || (chan != ZVP_DEFER_CHAN_C1 && chan != ZVP_DEFER_CHAN_FN)) {
        return;
    }
    if ((chan == ZVP_DEFER_CHAN_C1 && ev->w0 == g_rt.input.c1_keycode) ||
        (chan == ZVP_DEFER_CHAN_FN && ev->w0 == ZVP_KEY_FN)) {
        s_defer_cnt[chan] = 0u;
    }
    uint32_t cnt = s_defer_cnt[chan];
    for (uint32_t i = 0u; i < cnt; i++) {
        if (s_defer_pkts[chan][i].is_snd == is_snd &&
            s_defer_pkts[chan][i].ev.w0 == ev->w0) {
            return;
        }
    }
    if (cnt < ZVP_KEY_DEFER_MAX) {
        s_defer_pkts[chan][cnt].is_snd = is_snd;
        s_defer_pkts[chan][cnt].fn = fn;
        s_defer_pkts[chan][cnt].dev = dev;
        s_defer_pkts[chan][cnt].ev = *ev;
        s_defer_cnt[chan] = cnt + 1u;
    }
}

static void replay_deferred_pkts(int chan)
{
    if (chan != ZVP_DEFER_CHAN_C1 && chan != ZVP_DEFER_CHAN_FN) {
        return;
    }
    uint32_t cnt = s_defer_cnt[chan];
    s_defer_cnt[chan] = 0u;
    for (uint32_t i = 0u; i < cnt; i++) {
        zvp_deferred_key_pkt_t *p = &s_defer_pkts[chan][i];
        if (!p->fn) {
            continue;
        }
        if (p->is_snd) {
            ((fn_snd_event_t)p->fn)(&p->ev);
        } else {
            ((fn_cb_panel_t)p->fn)(p->dev, &p->ev);
        }
    }
}

static int dispatch_key_entry_impl(bool is_snd, void *fn_ptr, int dev, zvp_infra_input_event_t *ev)
{
    long tid = zvp_gettid();
    if (__sync_bool_compare_and_swap(&s_key_dispatch_tid, 0L, tid)) {
        uint32_t kact = dispatch_event_fast(ev);
        bool consumed = (kact & ZVP_ACT_CONSUME_SYS) != 0u;
        if (kact & ZVP_ACT_DEFER_C1) {
            record_deferred_pkt(ZVP_DEFER_CHAN_C1, is_snd, fn_ptr, dev, ev);
        }
        if (kact & ZVP_ACT_DEFER_FN) {
            record_deferred_pkt(ZVP_DEFER_CHAN_FN, is_snd, fn_ptr, dev, ev);
        }
        uint32_t remap_kc = 0u;
        if (kact & (ZVP_ACT_ZOOM_W_REMAP | ZVP_ACT_ZOOM_T_REMAP)) {
            bool is_w = (kact & ZVP_ACT_ZOOM_W_REMAP) != 0u;
            remap_kc = zvp_zoom_func_target_keycode(&g_rt.input, is_w);
        }
        bool has_remap = (remap_kc != 0u);
        bool suppress = consumed && !has_remap;
        mark_thread_suppress(tid, suppress);
        if (suppress) {
            __sync_bool_compare_and_swap(&s_key_dispatch_tid, tid, 0L);
            return 0;
        }
        if (has_remap) {
            zvp_infra_input_event_t remapped_ev = *ev;
            remapped_ev.w0 = remap_kc;
            enqueue_keylog(remap_kc, 0x7A000000u | (ev->w2 ? 1u : 0u), false);
            int ret = 0;
            if (fn_ptr) {
                ret = is_snd ? ((fn_snd_event_t)fn_ptr)(&remapped_ev)
                             : ((fn_cb_panel_t)fn_ptr)(dev, &remapped_ev);
            }
            __sync_bool_compare_and_swap(&s_key_dispatch_tid, tid, 0L);
            return ret;
        }
        if (kact & ZVP_ACT_REPLAY_C1) {
            replay_deferred_pkts(ZVP_DEFER_CHAN_C1);
        }
        if (kact & ZVP_ACT_REPLAY_FN) {
            replay_deferred_pkts(ZVP_DEFER_CHAN_FN);
        }
        int ret = 0;
        if (fn_ptr) {
            ret = is_snd ? ((fn_snd_event_t)fn_ptr)(ev)
                         : ((fn_cb_panel_t)fn_ptr)(dev, ev);
        }
        __sync_bool_compare_and_swap(&s_key_dispatch_tid, tid, 0L);
        return ret;
    }
    if (!fn_ptr) {
        return 0;
    }
    return is_snd ? ((fn_snd_event_t)fn_ptr)(ev)
                  : ((fn_cb_panel_t)fn_ptr)(dev, ev);
}

int snd_InfraInputEvent_to_InputServant(zvp_infra_input_event_t *ev)
{
    static fn_snd_event_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_snd_event_t)dlsym(RTLD_NEXT, "snd_InfraInputEvent_to_InputServant");
    }
    if (should_bypass_all()) {
        return real_fn ? real_fn(ev) : 0;
    }
    return dispatch_key_entry_impl(true, (void *)real_fn, 0, ev);
}

static int dispatch_key_cb_common(fn_cb_panel_t *real_cache, const char *sym, int dev, zvp_infra_input_event_t *ev)
{
    if (!*real_cache) {
        *real_cache = (fn_cb_panel_t)dlsym(RTLD_NEXT, sym);
    }
    if (should_bypass_all()) {
        return *real_cache ? (*real_cache)(dev, ev) : 0;
    }
    return dispatch_key_entry_impl(false, (void *)(*real_cache), dev, ev);
}

int _ZN12InputService14callback_panelEiP16_InfraInputEvent(int dev, zvp_infra_input_event_t *ev)
{
    static fn_cb_panel_t real_fn = NULL;
    return dispatch_key_cb_common(&real_fn, "_ZN12InputService14callback_panelEiP16_InfraInputEvent", dev, ev);
}

int _ZN12InputService15callback_directEiP16_InfraInputEvent(int dev, zvp_infra_input_event_t *ev)
{
    static fn_cb_panel_t real_fn = NULL;
    return dispatch_key_cb_common(&real_fn, "_ZN12InputService15callback_directEiP16_InfraInputEvent", dev, ev);
}

int _ZN12InputService16callback_convertEiP16_InfraInputEvent(int dev, zvp_infra_input_event_t *ev)
{
    static fn_cb_panel_t real_fn = NULL;
    return dispatch_key_cb_common(&real_fn, "_ZN12InputService16callback_convertEiP16_InfraInputEvent", dev, ev);
}

int _ZN12InputService53callback_direct_not_user_operation_and_not_reload_mssEiP16_InfraInputEvent(int dev, zvp_infra_input_event_t *ev)
{
    static fn_cb_panel_t real_fn = NULL;
    return dispatch_key_cb_common(&real_fn, "_ZN12InputService53callback_direct_not_user_operation_and_not_reload_mssEiP16_InfraInputEvent", dev, ev);
}

int _ZN12InputService20callback_convert_capEiP16_InfraInputEvent(int dev, zvp_infra_input_event_t *ev)
{
    static fn_cb_panel_t real_fn = NULL;
    return dispatch_key_cb_common(&real_fn, "_ZN12InputService20callback_convert_capEiP16_InfraInputEvent", dev, ev);
}

int _ZN12InputService26callback_convert_focus_magEiP16_InfraInputEvent(int dev, zvp_infra_input_event_t *ev)
{
    static fn_cb_panel_t real_fn = NULL;
    return dispatch_key_cb_common(&real_fn, "_ZN12InputService26callback_convert_focus_magEiP16_InfraInputEvent", dev, ev);
}

int _ZN12InputService26callback_dial_signed_speedEiP16_InfraInputEvent(int dev, zvp_infra_input_event_t *ev)
{
    static fn_cb_panel_t real_fn = NULL;
    return dispatch_key_cb_common(&real_fn, "_ZN12InputService26callback_dial_signed_speedEiP16_InfraInputEvent", dev, ev);
}

int _ZN12InputService18callback_mode_dialEiP16_InfraInputEvent(int dev, zvp_infra_input_event_t *ev)
{
    static fn_cb_panel_t real_fn = NULL;
    return dispatch_key_cb_common(&real_fn, "_ZN12InputService18callback_mode_dialEiP16_InfraInputEvent", dev, ev);
}

static volatile long s_tp_dispatch_tid = 0;

static int dispatch_tp_cb_common(fn_cb_tp_t *real_cache, const char *sym, int dev, zvp_infra_input_event_t *ev)
{
    if (!*real_cache) {
        *real_cache = (fn_cb_tp_t)dlsym(RTLD_NEXT, sym);
    }
    if (should_bypass_all()) {
        return *real_cache ? (*real_cache)(dev, ev) : 0;
    }
    long tid = zvp_gettid();
    if (__sync_bool_compare_and_swap(&s_tp_dispatch_tid, 0L, tid)) {
        bool consumed = dispatch_event_fast(ev);
        mark_thread_suppress(tid, consumed);
        if (consumed) {
            __sync_bool_compare_and_swap(&s_tp_dispatch_tid, tid, 0L);
            return 0;
        }
        int ret = *real_cache ? (*real_cache)(dev, ev) : 0;
        __sync_bool_compare_and_swap(&s_tp_dispatch_tid, tid, 0L);
        return ret;
    }
    return *real_cache ? (*real_cache)(dev, ev) : 0;
}

int _ZN12InputService11callback_tpEiP16_InfraInputEvent(int dev, zvp_infra_input_event_t *ev)
{
    static fn_cb_tp_t real_fn = NULL;
    return dispatch_tp_cb_common(&real_fn, "_ZN12InputService11callback_tpEiP16_InfraInputEvent", dev, ev);
}

int _ZN12InputService15callback_tp_rawEiP16_InfraInputEvent(int dev, zvp_infra_input_event_t *ev)
{
    static fn_cb_tp_t real_fn = NULL;
    return dispatch_tp_cb_common(&real_fn, "_ZN12InputService15callback_tp_rawEiP16_InfraInputEvent", dev, ev);
}

typedef void (*fn_post_mouse_btn_t)(void *, unsigned char, unsigned char, const void *);
typedef void (*fn_post_mouse_move_t)(void *, unsigned char, short, short, const void *);

void _ZN2ux6wgtsys12WidgetSystem14postMousePressEhhNS_4core8MsecTimeE(void *self, unsigned char id, unsigned char btn, const void *msec)
{
    static fn_post_mouse_btn_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_post_mouse_btn_t)dlsym(RTLD_NEXT, "_ZN2ux6wgtsys12WidgetSystem14postMousePressEhhNS_4core8MsecTimeE");
    }
    if (g_rt.plugin_active && (g_rt.input.menu_visible || g_rt.input.mini_touch_active)) {
        return;
    }
    if (real_fn) {
        real_fn(self, id, btn, msec);
    }
}

void _ZN2ux6wgtsys12WidgetSystem13postMouseMoveEhssNS_4core8MsecTimeE(void *self, unsigned char id, short x, short y, const void *msec)
{
    static fn_post_mouse_move_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_post_mouse_move_t)dlsym(RTLD_NEXT, "_ZN2ux6wgtsys12WidgetSystem13postMouseMoveEhssNS_4core8MsecTimeE");
    }
    if (g_rt.plugin_active && (g_rt.input.menu_visible || g_rt.input.mini_touch_active)) {
        return;
    }
    if (real_fn) {
        real_fn(self, id, x, y, msec);
    }
}

void _ZN2ux6wgtsys12WidgetSystem16postMouseReleaseEhhNS_4core8MsecTimeE(void *self, unsigned char id, unsigned char btn, const void *msec)
{
    static fn_post_mouse_btn_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_post_mouse_btn_t)dlsym(RTLD_NEXT, "_ZN2ux6wgtsys12WidgetSystem16postMouseReleaseEhhNS_4core8MsecTimeE");
    }
    if (g_rt.plugin_active &&
        (g_rt.input.menu_visible || g_rt.input.mini_touch_active || g_rt.input.mini_suppress_release)) {
        g_rt.input.mini_suppress_release = false;
        return;
    }
    if (real_fn) {
        real_fn(self, id, btn, msec);
    }
}

/* 总闸：libObj.so 内 callback_panel / callback_direct / callback_convert / callback_tp 全部走此 PLT 分配 Event。
 * 当事件已被插件消费时直接返回 NULL，Sony 调用方安全跳过 pushFilterEvent / pushEvent，零泄露零透传。 */
void *_ZN12InputService11createEventEmh(void *self, unsigned long ev_id, unsigned char flag)
{
    static fn_create_event_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_create_event_t)dlsym(RTLD_NEXT, "_ZN12InputService11createEventEmh");
    }
    if (should_bypass_all()) {
        return real_fn ? real_fn(self, ev_id, flag) : NULL;
    }
    long tid = zvp_gettid();
    if (should_suppress_thread(tid)) {
        return NULL;
    }
    if (g_rt.plugin_active) {
        uint32_t ev32_s = (uint32_t)ev_id;
        if ((ev32_s & 0xFFFFFFF0u) == 0x15010030u && (ev32_s == 0x15010030u || (ev32_s & 0xFu) == 2u)) {
            trigger_shutter_sound_if_enabled(zvp_monotonic_ms());
        }
        /* 防御性拦截：若禁用 W/T 或开启重映射且不在回放模式，阻止旁路变焦事件漏进 createEvent */
        uint32_t base_s = ev32_s & 0xFFFFFFF0u;
        if (base_s == ZVP_KEY_ZOOM_W && g_rt.input.zoom_w_func == ZVP_ZOOM_FUNC_DISABLE) {
            return NULL;
        }
        if (base_s == ZVP_KEY_ZOOM_T && g_rt.input.zoom_t_func == ZVP_ZOOM_FUNC_DISABLE) {
            return NULL;
        }
    }
    if (g_rt.plugin_active && g_rt.input.menu_visible) {
        if (is_touch_event_id(ev_id)) {
            return NULL;
        }
        uint32_t ev32 = (uint32_t)ev_id;
        /* 实机日志确认：ZV-E10 轮盘中心 OK 键走 viewUnified2.so 0x429b14 直接调用 createEvent，
         * 不经过 snd_InfraInputEvent_to_InputServant：按下=0x15010042，松开=0x15010041，连发=0x15010044 */
        if (ev32 == ZVP_EV_ENTER_PRESS || ev32 == ZVP_EV_ENTER_RELEASE) {
            bool is_press = (ev32 == ZVP_EV_ENTER_PRESS);
            uint32_t kact = zvp_input_process_key(&g_rt.input, ZVP_KEY_ENTER, is_press, zvp_monotonic_ms());
            if (kact != ZVP_ACT_NONE) {
                enqueue_action_mask(kact);
            }
        }
        uint32_t hi = ev32 & 0xFFFF0000u;
        bool is_input_group = (hi == 0x15010000u || hi == 0x15020000u ||
                               hi == 0x15030000u || hi == 0x15040000u ||
                               hi == 0x15050000u || hi == 0x15070000u);
        if (is_input_group && !is_shutter_event_id(ev_id) &&
            !is_power_event_id(ev_id) &&
            !is_sensor_noise_event_id((uint32_t)ev_id)) {
            enqueue_keylog((uint32_t)ev_id, 0xCE000000u | (uint32_t)flag, true);
        }
        if (((hi == 0x15010000u || hi == 0x15020000u || hi == 0x15030000u) &&
             !is_shutter_event_id(ev_id) && !is_power_event_id(ev_id)) ||
            is_dial_event_id(ev_id)) {
            return NULL;
        }
    }
    return real_fn ? real_fn(self, ev_id, flag) : NULL;
}

void _ZN12InputService13setFlipStatusEbb(void *self, bool flip, bool b2)
{
    static fn_set_flip_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_set_flip_t)dlsym(RTLD_NEXT, "_ZN12InputService13setFlipStatusEbb");
    }
    if (should_bypass_all()) {
        if (real_fn) real_fn(self, flip, b2);
        return;
    }
    bool prev_rot = zvp_input_is_ui_rotated_180(&g_rt.input);
    zvp_input_update_flip(&g_rt.input, flip);
    if (real_fn) {
        real_fn(self, flip, b2);
    }
    if (prev_rot != zvp_input_is_ui_rotated_180(&g_rt.input)) {
        g_rt.flip_dirty = true;
        __sync_synchronize();
    }
}

void _ZN12InputService16setViewCoordR180Eb(void *self, bool r180)
{
    static fn_set_r180_t real_fn = NULL;
    if (!real_fn) {
        real_fn = (fn_set_r180_t)dlsym(RTLD_NEXT, "_ZN12InputService16setViewCoordR180Eb");
    }
    if (should_bypass_all()) {
        if (real_fn) real_fn(self, r180);
        return;
    }
    bool prev_rot = zvp_input_is_ui_rotated_180(&g_rt.input);
    zvp_input_update_flip(&g_rt.input, r180);
    if (real_fn) {
        real_fn(self, r180);
    }
    if (prev_rot != zvp_input_is_ui_rotated_180(&g_rt.input)) {
        g_rt.flip_dirty = true;
        __sync_synchronize();
    }
}

/* ============================================================================
 * 音频系统拦截与动态重映射钩子 (ObjSystemSound / GlobalAccessor / fopen)
 * ========================================================================== */

typedef void     (*fn_ga_set_cat_t)(void *self, unsigned int cat_id);
typedef void     (*fn_ga_reg_sw_t)(void *self, unsigned int idx, void *ptr);
typedef int      (*fn_issue_async_t)(void *obj_if, void *msg);
typedef uint32_t (*fn_msg_get_cat_t)(const void *msg);

static void *volatile s_sound_ga = NULL;

void _ZN14GlobalAccessor16SetObjCategoryIDEj(void *self, unsigned int cat_id)
{
    static fn_ga_set_cat_t real_fn = NULL;
    fn_ga_set_cat_t fn = __atomic_load_n(&real_fn, __ATOMIC_ACQUIRE);
    if (!fn) {
        fn = (fn_ga_set_cat_t)dlsym(RTLD_NEXT, "_ZN14GlobalAccessor16SetObjCategoryIDEj");
        if (fn) {
            __atomic_store_n(&real_fn, fn, __ATOMIC_RELEASE);
        }
    }
    if (!should_bypass_all() && cat_id == 0x3410u) {
        __atomic_store_n(&s_sound_ga, self, __ATOMIC_RELEASE);
    }
    if (fn) {
        fn(self, cat_id);
    }
}

void _ZN14GlobalAccessor13RegistSwBlockEjPv(void *self, unsigned int idx, void *ptr)
{
    static fn_ga_reg_sw_t real_fn = NULL;
    fn_ga_reg_sw_t fn = __atomic_load_n(&real_fn, __ATOMIC_ACQUIRE);
    if (!fn) {
        fn = (fn_ga_reg_sw_t)dlsym(RTLD_NEXT, "_ZN14GlobalAccessor13RegistSwBlockEjPv");
        if (fn) {
            __atomic_store_n(&real_fn, fn, __ATOMIC_RELEASE);
        }
    }
    if (!should_bypass_all()) {
        void *ga = __atomic_load_n(&s_sound_ga, __ATOMIC_ACQUIRE);
        if (self && self == ga && idx == 2u && ptr) {
            zvp_sound_on_sys_data(ptr);
        }
    }
    if (fn) {
        fn(self, idx, ptr);
    }
}

int _ZN3MWF5ObjIf17IssueCommandAsyncEPvPNS_6ObjMsgE(void *obj_if, void *msg)
{
    static fn_issue_async_t real_fn = NULL;
    static fn_msg_get_cat_t get_cat_fn = NULL;
    fn_issue_async_t fn = __atomic_load_n(&real_fn, __ATOMIC_ACQUIRE);
    if (!fn) {
        fn = (fn_issue_async_t)dlsym(RTLD_NEXT, "_ZN3MWF5ObjIf17IssueCommandAsyncEPvPNS_6ObjMsgE");
        if (fn) {
            __atomic_store_n(&real_fn, fn, __ATOMIC_RELEASE);
        }
    }
    if (!should_bypass_all() && obj_if && msg) {
        fn_msg_get_cat_t cat_fn = __atomic_load_n(&get_cat_fn, __ATOMIC_ACQUIRE);
        if (!cat_fn) {
            cat_fn = (fn_msg_get_cat_t)dlsym(RTLD_DEFAULT, "_ZNK3MWF6ObjMsg13GetCategoryIdEv");
            if (cat_fn) {
                __atomic_store_n(&get_cat_fn, cat_fn, __ATOMIC_RELEASE);
            }
        }
        if (cat_fn && cat_fn(msg) == 0x3410u) {
            zvp_sound_on_obj_if(obj_if);
        }
    }
    return fn ? fn(obj_if, msg) : -1;
}

/* ============================================================================
 * 纵横比取景视图状态监测与 VdfCh 布局被动观察钩子（绝不篡改原厂参数）
 * ========================================================================== */

typedef int  (*fn_vdf_set_yuv_t)(void *self, const void *prm);
typedef int  (*fn_vdf_get_yuv_t)(void *self, const void *req, void *comp);
typedef int  (*fn_vdf_get_panel_aspect_t)(void *self, void *comp);
typedef bool (*fn_view_bool_getter_t)(void);

void zvp_aspect_poll_native_view_state(bool *out_changed)
{
    static int s_resolved = 0;
    static fn_view_bool_getter_t fn_menu = NULL;
    static fn_view_bool_getter_t fn_pb = NULL;
    static fn_view_bool_getter_t fn_pb_open = NULL;
    static fn_view_bool_getter_t fn_panel_16_9 = NULL;

    if (!s_resolved) {
        s_resolved = 1;
        fn_menu = (fn_view_bool_getter_t)dlsym(RTLD_DEFAULT, "_ZN27CmnForUseMultipleViewStatus22getMenuExistenceStatusEv");
        fn_pb = (fn_view_bool_getter_t)dlsym(RTLD_DEFAULT, "_ZN27CmnForUseMultipleViewStatus20getPbExistenceStatusEv");
        fn_pb_open = (fn_view_bool_getter_t)dlsym(RTLD_DEFAULT, "_ZN18WrapperSettingUtil14isPlaybackOpenEv");
        fn_panel_16_9 = (fn_view_bool_getter_t)dlsym(RTLD_DEFAULT, "_ZN21CmnViewFeatureManager17isPanelAspect16_9Ev");
        zvp_logf("视图状态符号解析: menu=%p pb=%p pb_open=%p p16_9=%p",
                 (void *)fn_menu, (void *)fn_pb, (void *)fn_pb_open, (void *)fn_panel_16_9);
    }

    bool in_menu = fn_menu ? fn_menu() : false;
    bool in_pb = (fn_pb && fn_pb()) || (fn_pb_open && fn_pb_open());

    bool changed = false;
    if (g_rt.aspect.hw.camera_in_menu != in_menu ||
        g_rt.aspect.hw.camera_in_playback != in_pb) {
        zvp_aspect_update_camera_ui_state(&g_rt.aspect, in_menu, in_pb);
        changed = true;
    }

    if (fn_panel_16_9) {
        bool p16 = fn_panel_16_9();
        if (!g_rt.aspect.hw.panel_aspect_valid ||
            g_rt.aspect.hw.panel_is_16_9 != p16) {
            zvp_aspect_update_panel_aspect(&g_rt.aspect, p16,
                                           g_rt.aspect.hw.vdf_panel_raw[0],
                                           g_rt.aspect.hw.vdf_panel_raw[1]);
            changed = true;
        }
    }

    if (out_changed) {
        *out_changed = changed;
    }
}

static void observe_vdf_yuv_rect(void *vdf_self, const void *prm_buf, const char *src_tag)
{
    if (!vdf_self || !prm_buf || should_bypass_all()) {
        return;
    }
    uint16_t ch = *(const uint16_t *)((const uint8_t *)vdf_self + 0x24u);
    const uint8_t *p = (const uint8_t *)prm_buf;
    int16_t dst_x = *(const int16_t *)(p + 20u);
    int16_t dst_y = *(const int16_t *)(p + 22u);
    int16_t dst_w = *(const int16_t *)(p + 24u);
    int16_t dst_h = *(const int16_t *)(p + 26u);

    static uint32_t s_vdf_logs = 0u;
    if (s_vdf_logs < 32u) {
        s_vdf_logs++;
        zvp_logf("VdfCh(%u) %s: dst=(%d,%d,%d,%d) route=%u",
                 (unsigned)ch, src_tag ? src_tag : "?",
                 (int)dst_x, (int)dst_y, (int)dst_w, (int)dst_h, (unsigned)p[8]);
    }

    /* 主 LCD LiveView 通道为 41 (0x29)；仅在收到合理屏幕矩形时更新观测缓存 */
    if (ch == 41u &&
        dst_w >= 160 && dst_h >= 120 &&
        dst_x >= 0 && dst_y >= 0 &&
        (int32_t)dst_x + (int32_t)dst_w <= ZVP_SCREEN_WIDTH &&
        (int32_t)dst_y + (int32_t)dst_h <= ZVP_SCREEN_HEIGHT) {
        g_rt.pending_vdf_x = dst_x;
        g_rt.pending_vdf_y = dst_y;
        g_rt.pending_vdf_w = dst_w;
        g_rt.pending_vdf_h = dst_h;
        g_rt.pending_vdf_valid = true;
        __sync_synchronize();
        g_rt.aspect_hw_dirty = true;
    }
}

int _ZN17OBJAVBBCBASECLASS5VdfCh12setYUVLayoutERKN3VDF28VDF_PRM_INPUT_SET_YUV_LAYOUTE(void *self, const void *prm)
{
    static fn_vdf_set_yuv_t real_fn = NULL;
    fn_vdf_set_yuv_t fn = __atomic_load_n(&real_fn, __ATOMIC_ACQUIRE);
    if (!fn) {
        fn = (fn_vdf_set_yuv_t)dlsym(RTLD_NEXT, "_ZN17OBJAVBBCBASECLASS5VdfCh12setYUVLayoutERKN3VDF28VDF_PRM_INPUT_SET_YUV_LAYOUTE");
        if (fn) {
            __atomic_store_n(&real_fn, fn, __ATOMIC_RELEASE);
        }
    }
    int rc = fn ? fn(self, prm) : -1;
    if (rc == 0) {
        observe_vdf_yuv_rect(self, prm, "setYUV");
    }
    return rc;
}

int _ZN17OBJAVBBCBASECLASS5VdfCh12getYuvLayoutERKN3VDF28VDF_PRM_INPUT_GET_YUV_LAYOUTERNS1_33VDF_PRM_INPUT_GET_YUV_LAYOUT_COMPE(void *self, const void *req, void *comp)
{
    static fn_vdf_get_yuv_t real_fn = NULL;
    fn_vdf_get_yuv_t fn = __atomic_load_n(&real_fn, __ATOMIC_ACQUIRE);
    if (!fn) {
        fn = (fn_vdf_get_yuv_t)dlsym(RTLD_NEXT, "_ZN17OBJAVBBCBASECLASS5VdfCh12getYuvLayoutERKN3VDF28VDF_PRM_INPUT_GET_YUV_LAYOUTERNS1_33VDF_PRM_INPUT_GET_YUV_LAYOUT_COMPE");
        if (fn) {
            __atomic_store_n(&real_fn, fn, __ATOMIC_RELEASE);
        }
    }
    int rc = fn ? fn(self, req, comp) : -1;
    if (rc == 0) {
        observe_vdf_yuv_rect(self, comp, "getYUV");
    }
    return rc;
}

int _ZN17OBJAVBBCBASECLASS5VdfCh14getPanelAspectERN3VDF34VDF_PRM_DISP_GET_PANEL_ASPECT_COMPE(void *self, void *comp)
{
    static fn_vdf_get_panel_aspect_t real_fn = NULL;
    fn_vdf_get_panel_aspect_t fn = __atomic_load_n(&real_fn, __ATOMIC_ACQUIRE);
    if (!fn) {
        fn = (fn_vdf_get_panel_aspect_t)dlsym(RTLD_NEXT, "_ZN17OBJAVBBCBASECLASS5VdfCh14getPanelAspectERN3VDF34VDF_PRM_DISP_GET_PANEL_ASPECT_COMPE");
        if (fn) {
            __atomic_store_n(&real_fn, fn, __ATOMIC_RELEASE);
        }
    }
    int rc = fn ? fn(self, comp) : -1;
    if (rc == 0 && self && comp && !should_bypass_all()) {
        uint16_t ch = *(const uint16_t *)((const uint8_t *)self + 0x24u);
        const uint8_t *c = (const uint8_t *)comp;
        static uint32_t s_pa_logs = 0u;
        if (s_pa_logs < 8u) {
            s_pa_logs++;
            zvp_logf("VdfCh(%u) getPanelAspect: raw=[%u, %u]",
                     (unsigned)ch, (unsigned)c[8], (unsigned)c[9]);
        }
        if (ch == 41u) {
            g_rt.pending_panel_raw[0] = c[8];
            g_rt.pending_panel_raw[1] = c[9];
            g_rt.pending_panel_valid = true;
            __sync_synchronize();
            g_rt.aspect_hw_dirty = true;
        }
    }
    return rc;
}
