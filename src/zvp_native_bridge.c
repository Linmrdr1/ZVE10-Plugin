#define _GNU_SOURCE
#include "zvp_runtime.h"
#include "zvp_color_blob.h"
#include "zvp_zplook_builtins.h"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

/* 强制将 dlopen/dlsym 锁定到 GLIBC_2.4，防止新工具链引入 GLIBC_2.34 符号 */
#if defined(__arm__) && !defined(ZVP_HOST_TEST)
__asm__(".symver dlopen, dlopen@GLIBC_2.4");
__asm__(".symver dlsym, dlsym@GLIBC_2.4");
#endif

/* ============================================================================
 * 日志与基础时间辅助（严禁使用 glibc >= 2.12 高版本符号或 64-bit time_t）
 * ========================================================================== */

#define ZVP_LOG_PATH       "/log/zve10plugin.log"
#define ZVP_LOG_MAX_BYTES  (512u * 1024u)
#define ZVP_W0_LOG_PATH    "/log/zvp_w0.log"
#define ZVP_W0_LOG_MAX_BYTES (128u * 1024u)

static uint64_t s_last_mono_ms = 0;
static pthread_mutex_t s_mono_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t s_log_lock  = PTHREAD_MUTEX_INITIALIZER;

static void append_and_fsync_log(const char *path, uint32_t max_bytes,
                                 const char *buf, size_t total, int do_fsync)
{
    int flags = O_WRONLY | O_CREAT | O_APPEND;
    int probe_fd = open(path, O_RDONLY);
    if (probe_fd >= 0) {
        off_t sz = lseek(probe_fd, 0, SEEK_END);
        close(probe_fd);
        if (sz >= (off_t)max_bytes) {
            flags = O_WRONLY | O_CREAT | O_TRUNC;
        }
    }

    int fd = open(path, flags, 0644);
    if (fd < 0) {
        return;
    }
    ssize_t wr = write(fd, buf, total);
    (void)wr;
    if (do_fsync) {
        (void)fsync(fd);
    }
    close(fd);
}

uint64_t zvp_monotonic_ms(void)
{
    uint64_t now = 0;
#if defined(__arm__) && defined(SYS_clock_gettime)
    int32_t ts[2] = { 0, 0 }; /* 32-bit ARM EABI struct timespec */
    if (syscall(SYS_clock_gettime, 1 /* CLOCK_MONOTONIC */, ts) == 0) {
        now = (uint64_t)(uint32_t)ts[0] * 1000ull + (uint64_t)(uint32_t)ts[1] / 1000000ull;
    } else
#endif
    {
        int32_t tv[2] = { 0, 0 };
        if (syscall(SYS_gettimeofday, tv, NULL) == 0) {
            now = (uint64_t)(uint32_t)tv[0] * 1000ull + (uint64_t)(uint32_t)tv[1] / 1000ull;
        }
    }
    pthread_mutex_lock(&s_mono_lock);
    if (now < s_last_mono_ms) {
        now = s_last_mono_ms;
    } else {
        s_last_mono_ms = now;
    }
    pthread_mutex_unlock(&s_mono_lock);
    return now;
}

void zvp_logf(const char *fmt, ...)
{
    /* 关机瞬态及退出析构阶段立即暂停 /log/ 与 fsync 落盘，防止快关快开时与系统抢占闪存 */
    if (zvp_runtime_is_power_quiescing()) {
        return;
    }
    char buf[384];
    int prefix_len = snprintf(buf, sizeof(buf), "[zvp %llu] ",
                              (unsigned long long)zvp_monotonic_ms());
    if (prefix_len < 0) {
        prefix_len = 0;
    } else if ((size_t)prefix_len >= sizeof(buf)) {
        prefix_len = (int)sizeof(buf) - 1;
    }

    va_list ap;
    va_start(ap, fmt);
    int body_len = vsnprintf(buf + prefix_len,
                             sizeof(buf) - (size_t)prefix_len,
                             fmt, ap);
    va_end(ap);

    size_t total = (size_t)prefix_len + ((body_len > 0) ? (size_t)body_len : 0u);
    if (total >= sizeof(buf)) {
        total = sizeof(buf) - 1u;
    }
    if (total == 0u || buf[total - 1u] != '\n') {
        if (total + 1u < sizeof(buf)) {
            buf[total++] = '\n';
        } else {
            buf[sizeof(buf) - 2u] = '\n';
            total = sizeof(buf) - 1u;
        }
    }
    buf[total] = '\0';

    int is_crit = (strstr(buf, "[craw") != NULL || strstr(buf, "[w0_") != NULL ||
                   strstr(buf, "ui craw") != NULL || strstr(buf, "看门狗") != NULL ||
                   strstr(buf, "zve10plugin") != NULL);
    pthread_mutex_lock(&s_log_lock);
    append_and_fsync_log(ZVP_LOG_PATH, ZVP_LOG_MAX_BYTES, buf, total, is_crit);
    if (is_crit) {
        append_and_fsync_log(ZVP_W0_LOG_PATH, ZVP_W0_LOG_MAX_BYTES, buf, total, 1);
    }
    pthread_mutex_unlock(&s_log_lock);
}

/* ============================================================================
 * 模块定位与页对齐内存热补丁（基于 mprotect + __builtin___clear_cache）
 * ========================================================================== */

struct dl_find_ctx {
    const char *target_name;
    uintptr_t found_base;
};

static int dl_find_cb(struct dl_phdr_info *info, size_t size, void *data)
{
    (void)size;
    struct dl_find_ctx *ctx = (struct dl_find_ctx *)data;
    if (!info || !info->dlpi_name || !ctx || !ctx->target_name) {
        return 0;
    }
    if (strstr(info->dlpi_name, ctx->target_name) != NULL) {
        ctx->found_base = (uintptr_t)info->dlpi_addr;
        return 1;
    }
    return 0;
}

static uintptr_t plat_find_module_base(const char *soname)
{
    if (!soname) {
        return 0;
    }
    struct dl_find_ctx ctx;
    ctx.target_name = soname;
    ctx.found_base = 0;
    dl_iterate_phdr(dl_find_cb, &ctx);
    return ctx.found_base;
}

static int plat_read_mem(uintptr_t addr, void *out_buf, size_t len)
{
    if (!addr || !out_buf || len == 0) {
        return -1;
    }
    memcpy(out_buf, (const void *)addr, len);
    return 0;
}

static int plat_write_mem(uintptr_t addr, const void *buf, size_t len)
{
    if (!addr || !buf || len == 0) {
        return -1;
    }
    const size_t page_sz = 4096u;
    uintptr_t start = addr & ~(page_sz - 1u);
    uintptr_t end = (addr + len + page_sz - 1u) & ~(page_sz - 1u);
    size_t span = (size_t)(end - start);

    if (mprotect((void *)start, span, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        if (mprotect((void *)start, span, PROT_READ | PROT_WRITE) != 0) {
            return -1;
        }
    }
    memcpy((void *)addr, buf, len);
    __builtin___clear_cache((char *)addr, (char *)(addr + len));
    /* 恢复 RX（如为纯数据段也允许先保留 R|X 或恢复为 R|X） */
    (void)mprotect((void *)start, span, PROT_READ | PROT_EXEC);
    return 0;
}

/* ============================================================================
 * Sony libbackup / libInfraFsys 平台适配层
 * ========================================================================== */

static zvp_fn_backup_read_t      s_backup_read      = NULL;
static zvp_fn_backup_write_t     s_backup_write     = NULL;
static zvp_fn_fsys_mounts_t      s_fsys_mounts      = NULL;
static zvp_fn_fsys_open_t        s_fsys_open        = NULL;
static zvp_fn_fsys_close_t       s_fsys_close       = NULL;
typedef int (*zvp_fn_fsys_find_first_t)(const char *pattern, uint32_t attr_mask, void *find_info);
static zvp_fn_fsys_find_first_t  s_fsys_find_first  = NULL;

static int plat_backup_read(uint32_t bkid, void *buf)
{
    if (!s_backup_read) {
        s_backup_read = (zvp_fn_backup_read_t)dlsym(RTLD_DEFAULT, "Backup_read");
    }
    if (!s_backup_read) {
        return -1;
    }
    return s_backup_read(bkid, buf);
}

static int plat_backup_write(uint32_t subsys, uint32_t bkid, const void *buf)
{
    if (!s_backup_write) {
        s_backup_write = (zvp_fn_backup_write_t)dlsym(RTLD_DEFAULT, "Backup_write");
    }
    if (!s_backup_write) {
        return -1;
    }
    return s_backup_write(subsys, bkid, buf);
}

static uint32_t plat_get_mount_drives(void)
{
    if (!s_fsys_mounts) {
        s_fsys_mounts = (zvp_fn_fsys_mounts_t)dlsym(RTLD_DEFAULT, "Fsys_GetMountDrives");
    }
    if (s_fsys_mounts) {
        return s_fsys_mounts();
    }
    /* 若运行于未链接 libInfraFsys 的测试/极早环境，检查 POSIX 挂载备选路径 */
    int fd = open("/mnt/sd", O_RDONLY);
    if (fd >= 0) {
        close(fd);
        return ZVP_FSYS_DRIVE_B_BIT;
    }
    return 0;
}

static int plat_file_exists(const char *path)
{
    if (!path || !path[0]) {
        return 0;
    }
    /* 任意 PrFILE2 盘符路径 ("A:/" .. "Z:/") 均走 Sony Fsys_Open / Fsys_FindFirst */
    if ((path[0] >= 'A' && path[0] <= 'Z') && path[1] == ':' && path[2] == '/') {
        if (!s_fsys_open) {
            s_fsys_open = (zvp_fn_fsys_open_t)dlsym(RTLD_DEFAULT, "Fsys_Open");
        }
        if (!s_fsys_close) {
            s_fsys_close = (zvp_fn_fsys_close_t)dlsym(RTLD_DEFAULT, "Fsys_Close");
        }
        if (!s_fsys_find_first) {
            s_fsys_find_first = (zvp_fn_fsys_find_first_t)dlsym(RTLD_DEFAULT, "Fsys_FindFirst");
        }
        if (s_fsys_open && s_fsys_close) {
            int handle = -1;
            int rc = s_fsys_open(path, &handle, 0);
            if (rc == 0 && handle >= 0) {
                s_fsys_close(handle);
                return 1;
            }
        }
        if (s_fsys_find_first) {
            uint8_t *fi = (uint8_t *)calloc(1u, 2088u);
            if (fi) {
                int frc = s_fsys_find_first(path, 0x80u, fi);
                free(fi);
                if (frc == 0) {
                    return 1;
                }
            }
        }
        return 0;
    }
    int fd = open(path, O_RDONLY);
    if (fd >= 0) {
        close(fd);
        return 1;
    }
    return 0;
}

static void plat_sleep_ms(uint32_t ms)
{
    usleep((useconds_t)ms * 1000u);
}

int zvp_bridge_init_platform(zvp_wifi5g_platform_ops_t *out_wifi_ops,
                             zvp_gate_ops_t *out_gate_ops)
{
    if (out_wifi_ops) {
        out_wifi_ops->find_module_base = plat_find_module_base;
        out_wifi_ops->read_mem         = plat_read_mem;
        out_wifi_ops->write_mem        = plat_write_mem;
        out_wifi_ops->backup_read      = plat_backup_read;
        out_wifi_ops->backup_write     = plat_backup_write;
    }
    if (out_gate_ops) {
        out_gate_ops->get_mount_drives = plat_get_mount_drives;
        out_gate_ops->file_exists      = plat_file_exists;
        out_gate_ops->sleep_ms         = plat_sleep_ms;
    }
    return 0;
}

/* ============================================================================
 * Sony libObj.so 原生 GEN_CacheInsImg + RGBA4444 画布与 onAnimate 挂钩
 * ========================================================================== */

typedef void *(*fn_ws_get_instance_t)(void);
typedef void *(*fn_ws_layer_op_t)(void *ws, const uint32_t *core_id);
typedef void  (*fn_layer_bool_t)(void *layer, bool val);
typedef void  (*fn_layer_void_t)(void *layer);

typedef void  (*fn_cacheimg_ctor_t)(void *self);
typedef void  (*fn_cacheimg_size_t)(void *self, float w, float h);
typedef void  (*fn_cacheimg_clear_t)(void *self, uint32_t ccolor_packed);

typedef void  (*fn_widget_set_layer_t)(void *w, const uint32_t *core_id);
typedef void  (*fn_widget_set_pos_t)(void *w, const float xy[2]);
typedef void  (*fn_widget_set_size_t)(void *w, float w_px, float h_px);
typedef void  (*fn_widget_void_t)(void *w);
typedef void  (*fn_widget_ctor_t)(void *w);
typedef void  (*fn_widget_set_anim_t)(void *w, bool en);
typedef void  (*fn_widget_set_passive_t)(void *w, bool en);
typedef uint8_t (*fn_widget_get_arena_t)(void *w);

typedef void *(*fn_resmgr_get_instance_t)(void);
typedef int   (*fn_resmgr_create_img_t)(const void *param, void *img_data);
typedef void  (*fn_create_param_ctor_t)(void *param, uint16_t w, uint16_t h, int fmt);
typedef void  (*fn_create_param_arena_t)(void *param, uint8_t arena_id);

typedef void *(*fn_img_sys_get_t)(void *img_data);
typedef uint32_t (*fn_img_get_resid_t)(const void *img_data);
typedef void *(*fn_gfx_get_internal_t)(void *gfx_img);

typedef int   (*fn_grm_lock_bits_t)(void *bmp, int plane, void **out_bits);
typedef int   (*fn_grm_unlock_bits_t)(void *bmp);
typedef int   (*fn_grm_row_pixels_t)(void *bmp, uint16_t *out_px);

typedef void  (*fn_sprite_set_img_t)(void *sprite, uint32_t res_id, uint32_t flag);
typedef void  (*fn_sprite_invalidate_t)(void *sprite);
typedef void  (*fn_element_invalidate_t)(void *elem, int check_rect);
typedef void  (*fn_element_mark_dirty_t)(void *elem);
typedef void  (*fn_gfximg_set_dirty_t)(void *gfx_img);
typedef uint32_t (*fn_core_id_gen_t)(const char *name);

typedef struct zvp_libobj_api {
    fn_ws_get_instance_t    ws_get_instance;
    fn_ws_layer_op_t        ws_get_layer;
    fn_ws_layer_op_t        ws_create_layer;
    fn_layer_bool_t         layer_set_active;
    fn_layer_bool_t         layer_set_clear;
    fn_layer_void_t         layer_move_last;

    fn_cacheimg_ctor_t      cacheimg_ctor;
    fn_cacheimg_size_t      cacheimg_set_size;
    fn_cacheimg_clear_t     cacheimg_clear;

    fn_widget_set_layer_t   widget_set_layer;
    fn_widget_set_pos_t     widget_set_pos;
    fn_widget_set_size_t    widget_set_size;
    fn_widget_void_t        widget_move_last;
    fn_widget_ctor_t        widget_ctor;
    fn_widget_set_anim_t    widget_set_anim;
    fn_widget_set_passive_t widget_set_passive;
    fn_widget_get_arena_t   widget_get_arena;
    uintptr_t               addr_widgetbase_on_animate;

    fn_resmgr_get_instance_t resmgr_get_instance;
    fn_resmgr_create_img_t   resmgr_create_img;
    fn_create_param_ctor_t   create_param_ctor;
    fn_create_param_arena_t  create_param_arena;

    fn_img_sys_get_t        img_sys_get;
    fn_img_get_resid_t      img_get_resid;
    fn_gfx_get_internal_t   gfx_get_internal;

    fn_grm_lock_bits_t      grm_lock_bits;
    fn_grm_unlock_bits_t    grm_unlock_bits;
    fn_grm_row_pixels_t     grm_row_pixels;

    fn_sprite_set_img_t      sprite_set_img;
    fn_sprite_invalidate_t   sprite_invalidate;
    fn_element_invalidate_t  element_invalidate;
    fn_element_mark_dirty_t  element_mark_dirty;
    fn_gfximg_set_dirty_t    gfximg_set_dirty;
    fn_core_id_gen_t         core_id_gen;
} zvp_libobj_api_t;

static zvp_libobj_api_t s_obj;

static void zvp_ticker_on_animate_trampoline(void *self)
{
    zvp_runtime_t *rt = zvp_runtime_get();
    if (rt && rt->bridge.orig_on_animate) {
        rt->bridge.orig_on_animate(self);
    }
    zvp_runtime_ui_frame_tick();
}

static int resolve_libobj_symbols(zvp_native_bridge_t *br)
{
    if (br->symbols_resolved) {
        return 0;
    }

    uintptr_t libobj_base = plat_find_module_base("libObj.so");
    if (!libobj_base) {
        return -1;
    }

#define RESOLVE_REQ(field, type, sym) do { \
    s_obj.field = (type)dlsym(RTLD_DEFAULT, sym); \
    if (!s_obj.field) { \
        zvp_logf("dlsym 缺失关键符号: %s", sym); \
        return -1; \
    } \
} while (0)

#define RESOLVE_OPT(field, type, sym) do { \
    s_obj.field = (type)dlsym(RTLD_DEFAULT, sym); \
} while (0)

    RESOLVE_REQ(ws_get_instance, fn_ws_get_instance_t, "_ZN2ux6wgtsys12WidgetSystem15sys_getInstanceEv");
    RESOLVE_REQ(ws_get_layer, fn_ws_layer_op_t, "_ZNK2ux6wgtsys12WidgetSystem8getLayerERKNS_4core2IDE");
    RESOLVE_REQ(ws_create_layer, fn_ws_layer_op_t, "_ZN2ux6wgtsys12WidgetSystem11createLayerERKNS_4core2IDE");
    RESOLVE_REQ(layer_set_active, fn_layer_bool_t, "_ZN2ux6wgtsys5Layer9setActiveEb");
    RESOLVE_OPT(layer_set_clear, fn_layer_bool_t, "_ZN2ux6wgtsys5Layer8setClearEb");
    RESOLVE_OPT(layer_move_last, fn_layer_void_t, "_ZN2ux6wgtsys9LayerBase8moveLastEv");

    RESOLVE_REQ(cacheimg_ctor, fn_cacheimg_ctor_t, "_ZN15GEN_CacheInsImgC1Ev");
    RESOLVE_REQ(cacheimg_set_size, fn_cacheimg_size_t, "_ZN15GEN_CacheInsImg7setSizeEff");
    RESOLVE_OPT(cacheimg_clear, fn_cacheimg_clear_t, "_ZN15GEN_CacheInsImg10clearImageEN6stella6CColorE");

    RESOLVE_REQ(widget_set_layer, fn_widget_set_layer_t, "_ZN2ux6wgtsys6Widget10setLayerIDERKNS_4core2IDE");
    RESOLVE_REQ(widget_set_pos, fn_widget_set_pos_t, "_ZN2ux6wgtsys6Widget11setLocalPosERKNS_4core7Vector2E");
    RESOLVE_REQ(widget_set_size, fn_widget_set_size_t, "_ZN2ux6wgtsys6Widget7setSizeEff");
    RESOLVE_OPT(widget_move_last, fn_widget_void_t, "_ZN2ux6wgtsys6Widget8moveLastEv");
    RESOLVE_REQ(widget_ctor, fn_widget_ctor_t, "_ZN2ux6wgtsys6WidgetC1Ev");
    RESOLVE_REQ(widget_set_anim, fn_widget_set_anim_t, "_ZN2ux6wgtsys10WidgetBase10setAnimateEb");
    RESOLVE_OPT(widget_set_passive, fn_widget_set_passive_t, "_ZN2ux6wgtsys6Widget16setPassiveRegionEb");
    RESOLVE_OPT(widget_get_arena, fn_widget_get_arena_t, "_ZN13AppWidgetBase10getArenaIDEv");

    void *on_anim_ptr = dlsym(RTLD_DEFAULT, "_ZN2ux6wgtsys10WidgetBase9onAnimateEv");
    s_obj.addr_widgetbase_on_animate = (uintptr_t)on_anim_ptr;

    RESOLVE_OPT(resmgr_get_instance, fn_resmgr_get_instance_t, "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv");
    RESOLVE_REQ(resmgr_create_img, fn_resmgr_create_img_t, "_ZN2ux6resmgr15ResourceManager11createImageERKN5libra16CreateImageParamEPNS2_9ImageDataE");
    RESOLVE_REQ(create_param_ctor, fn_create_param_ctor_t, "_ZN5libra16CreateImageParamC1Etti");
    RESOLVE_OPT(create_param_arena, fn_create_param_arena_t, "_ZN5libra16CreateImageParam10setArenaIDEh");

    RESOLVE_REQ(img_sys_get, fn_img_sys_get_t, "_ZN5libra9ImageData16sys_getImageDataEv");
    RESOLVE_REQ(img_get_resid, fn_img_get_resid_t, "_ZNK5libra9ImageData8getResIDEv");
    RESOLVE_REQ(gfx_get_internal, fn_gfx_get_internal_t, "_ZN2ux4core13GraphicsImage21sys_getInternalObjectEPv");

    RESOLVE_REQ(grm_lock_bits, fn_grm_lock_bits_t, "GRM_bitmapWriteLockBits");
    RESOLVE_REQ(grm_unlock_bits, fn_grm_unlock_bits_t, "GRM_bitmapWriteUnlockBits");
    RESOLVE_OPT(grm_row_pixels, fn_grm_row_pixels_t, "GRM_bitmapGetRowPixelCount");

    RESOLVE_OPT(core_id_gen, fn_core_id_gen_t, "_ZN2ux4core2ID5genIDEPKc");

#undef RESOLVE_REQ
#undef RESOLVE_OPT

    /* 校验并绑定 Sprite / Element / GraphicsImage 内部未导出但已反汇编定位的函数指针 */
    uintptr_t s_set_addr = libobj_base + (ZVP_OFF_SPRITE_SET_IMG & ~1u);
    uintptr_t s_inv_addr = libobj_base + (ZVP_OFF_SPRITE_INVALIDATE & ~1u);
    uintptr_t e_inv_addr = libobj_base + (ZVP_OFF_ELEMENT_INVALIDATE & ~1u);
    uintptr_t e_drt_addr = libobj_base + (ZVP_OFF_ELEMENT_MARK_DIRTY & ~1u);
    uintptr_t g_drt_addr = libobj_base + (ZVP_OFF_GFXIMG_SET_DIRTY & ~1u);
    /* 0x624dd4: F1B1, 0x624eb4: B5F0, 0x62798a: B5B0, 0x8646f0: B580, 0x6427c8: B580 */
    if (*(const uint16_t *)s_set_addr == 0xF1B1u) {
        s_obj.sprite_set_img = (fn_sprite_set_img_t)(s_set_addr | 1u);
    }
    if (*(const uint16_t *)s_inv_addr == 0xB5F0u) {
        s_obj.sprite_invalidate = (fn_sprite_invalidate_t)(s_inv_addr | 1u);
    }
    if (*(const uint16_t *)e_inv_addr == 0xB5B0u) {
        s_obj.element_invalidate = (fn_element_invalidate_t)(e_inv_addr | 1u);
    }
    if (*(const uint16_t *)e_drt_addr == 0xB580u) {
        s_obj.element_mark_dirty = (fn_element_mark_dirty_t)(e_drt_addr | 1u);
    }
    if (*(const uint16_t *)g_drt_addr == 0xB580u) {
        s_obj.gfximg_set_dirty = (fn_gfximg_set_dirty_t)(g_drt_addr | 1u);
    }

    zvp_logf("libObj 符号解析完成: base=0x%lx sprite_inv=%p elem_inv=%p elem_dirty=%p gfx_dirty=%p onAnimate=%p",
             (unsigned long)libobj_base,
             (void *)s_obj.sprite_invalidate,
             (void *)s_obj.element_invalidate,
             (void *)s_obj.element_mark_dirty,
             (void *)s_obj.gfximg_set_dirty,
             (void *)s_obj.addr_widgetbase_on_animate);

    br->symbols_resolved = true;
    return 0;
}

int zvp_bridge_ensure_ticker(zvp_native_bridge_t *br)
{
    if (!br) {
        return -1;
    }
    if (br->ticker_ready) {
        return 0;
    }
    if (br->ticker_failed) {
        return -1;
    }
    if (resolve_libobj_symbols(br) != 0) {
        return -1;
    }

    void *ws = s_obj.ws_get_instance();
    if (!ws) {
        return -1;
    }

    uint32_t tlid = s_obj.core_id_gen ? s_obj.core_id_gen("ZVP_TICKER_LYR") : 0x9A557E11u;
    br->ticker_layer_id = tlid;
    void *tlayer = s_obj.ws_get_layer(ws, &tlid);
    if (!tlayer) {
        tlayer = s_obj.ws_create_layer(ws, &tlid);
    }
    if (!tlayer) {
        zvp_logf("createLayer(ticker) 失败 (tlid=0x%08x)", (unsigned)tlid);
        br->ticker_failed = true;
        return -1;
    }
    br->ticker_layer = tlayer;
    if (s_obj.layer_set_clear) {
        s_obj.layer_set_clear(tlayer, false);
    }

    void *tk = calloc(1, 0x300u);
    if (!tk) {
        br->ticker_failed = true;
        return -1;
    }
    s_obj.widget_ctor(tk);

    uintptr_t *orig_vt = *(uintptr_t **)tk;
    if (!orig_vt) {
        free(tk);
        br->ticker_failed = true;
        return -1;
    }

    /* 保留前 2 个负偏移 RTTI/offset-to-top 槽位（与 A6400 trial3 一致） */
    memcpy(br->cloned_vtable, orig_vt - 2, sizeof(br->cloned_vtable));
    int slot = -1;
    if (s_obj.addr_widgetbase_on_animate != 0u) {
        for (int i = 0; i < 48; ++i) {
            if (orig_vt[i] == s_obj.addr_widgetbase_on_animate) {
                slot = i;
                break;
            }
        }
    }
    if (slot < 0 || slot >= 64) {
        slot = (int)ZVP_WIDGETBASE_ONANIMATE_SLOT_DEFAULT;
    }
    br->on_animate_slot = slot;
    br->orig_on_animate = (void (*)(void *))orig_vt[slot];
    br->cloned_vtable[slot + 2] = (uintptr_t)zvp_ticker_on_animate_trampoline;
    *(uintptr_t **)tk = &br->cloned_vtable[2];

    if (s_obj.widget_set_passive) {
        s_obj.widget_set_passive(tk, true);
    }
    s_obj.widget_set_layer(tk, &tlid);
    const float xy[2] = { 0.0f, 0.0f };
    s_obj.widget_set_pos(tk, xy);
    s_obj.widget_set_size(tk, 0.0f, 0.0f);
    s_obj.layer_set_active(tlayer, true);
    s_obj.widget_set_anim(tk, true);

    br->ticker_widget = tk;
    br->ticker_ready = true;
    {
        uint32_t ws_step = *(const uint32_t *)((const uint8_t *)ws + 0x480u);
        uint64_t ws_interval_us = *(const uint64_t *)((const uint8_t *)ws + 16u);
        br->widget_system = ws;
        br->ws_orig_step = ws_step;
        br->ws_orig_interval_us = ws_interval_us;
        if (ws_step >= 1u && ws_step <= 3u &&
            ws_interval_us >= 20000ull && ws_interval_us <= 70000ull) {
            br->ws_timing_valid = true;
        }
        zvp_logf("常驻 ticker 心跳挂载完成: tlid=0x%08x slot=%d orig=%p ws=%p step=%u interval_us=%llu valid=%d",
                 (unsigned)tlid, slot, (void *)br->orig_on_animate,
                 ws, (unsigned)ws_step, (unsigned long long)ws_interval_us,
                 br->ws_timing_valid ? 1 : 0);
    }
    return 0;
}

void zvp_bridge_set_fast_cadence(zvp_native_bridge_t *br, bool fast)
{
    if (!br || !br->ws_timing_valid || !br->widget_system || br->ws_fast_active == fast) {
        return;
    }
    uint8_t *ws = (uint8_t *)br->widget_system;
    if (fast) {
        /* 将 Sony WidgetSystem 从 30Hz (step=1, 33333us) 切至 60Hz (step=0, 16666us) */
        *(volatile uint32_t *)(ws + 0x480u) = 0u;
        *(volatile uint64_t *)(ws + 16u) = 16666ull;
    } else {
        *(volatile uint32_t *)(ws + 0x480u) = br->ws_orig_step;
        *(volatile uint64_t *)(ws + 16u) = br->ws_orig_interval_us;
    }
    br->ws_fast_active = fast;
}

void zvp_bridge_stop_ticker(zvp_native_bridge_t *br)
{
    if (!br || !br->ticker_ready) {
        return;
    }
    if (br->ticker_widget && s_obj.widget_set_anim) {
        s_obj.widget_set_anim(br->ticker_widget, false);
    }
    if (br->ticker_layer && s_obj.layer_set_active) {
        s_obj.layer_set_active(br->ticker_layer, false);
    }
}

int zvp_bridge_ensure_canvas(zvp_native_bridge_t *br)
{
    if (!br) {
        return -1;
    }
    if (br->canvas_ready) {
        return 0;
    }
    if (br->canvas_failed) {
        return -1;
    }
    if (resolve_libobj_symbols(br) != 0) {
        return -1;
    }

    void *ws = s_obj.ws_get_instance();
    if (!ws) {
        /* 相机刚启动时 WidgetSystem 尚未就绪，稍后重试 */
        return -1;
    }

    /* 1. 创建或获取专属全屏叠加层 */
    uint32_t lid = s_obj.core_id_gen ? s_obj.core_id_gen("ZVP_OVERLAY_LYR") : 0x9A557E10u;
    br->layer_id = lid;
    void *layer = s_obj.ws_get_layer(ws, &lid);
    if (!layer) {
        layer = s_obj.ws_create_layer(ws, &lid);
    }
    if (!layer) {
        zvp_logf("createLayer 失败 (lid=0x%08x)", (unsigned)lid);
        br->canvas_failed = true;
        return -1;
    }
    br->layer_obj = layer;
    if (s_obj.layer_set_clear) {
        s_obj.layer_set_clear(layer, false);
    }
    s_obj.layer_set_active(layer, false);

    /* 2. 分配并构造 GEN_CacheInsImg 画布实例 */
    void *cw = calloc(1, ZVP_CACHEIMG_ALLOC_SIZE);
    if (!cw) {
        br->canvas_failed = true;
        return -1;
    }
    s_obj.cacheimg_ctor(cw);

    /* 3. 设置全屏被动穿透标记，避免抢占原厂触控命中区域（心跳直接由 LD_PRELOAD WidgetBase::onAnimate 驱动） */
    if (s_obj.widget_set_passive) {
        s_obj.widget_set_passive(cw, true);
    }

    s_obj.widget_set_layer(cw, &lid);
    const float xy[2] = { 0.0f, 0.0f };
    s_obj.widget_set_pos(cw, xy);
    s_obj.widget_set_size(cw, (float)ZVP_SCREEN_WIDTH, (float)ZVP_SCREEN_HEIGHT);
    s_obj.cacheimg_set_size(cw, (float)ZVP_SCREEN_WIDTH, (float)ZVP_SCREEN_HEIGHT);
    *((uint8_t *)cw + ZVP_CACHEIMG_OFF_INIT_FLAG1) = 1u;

    /* 4. 创建 640x480 RGBA4444 (fmt=7) 显存图像并绑定 Sprite */
    uint32_t param[16];
    memset(param, 0, sizeof(param));
    s_obj.create_param_ctor(param, ZVP_SCREEN_WIDTH, ZVP_SCREEN_HEIGHT, ZVP_PIXEL_FMT_RGBA4444);
    if (s_obj.create_param_arena && s_obj.widget_get_arena) {
        s_obj.create_param_arena(param, s_obj.widget_get_arena(cw));
    }

    void *img_data = (uint8_t *)cw + ZVP_CACHEIMG_OFF_IMGDATA;
    int created = s_obj.resmgr_create_img(param, img_data);
    if (!created && s_obj.create_param_arena) {
        memset(param, 0, sizeof(param));
        s_obj.create_param_ctor(param, ZVP_SCREEN_WIDTH, ZVP_SCREEN_HEIGHT, ZVP_PIXEL_FMT_RGBA4444);
        created = s_obj.resmgr_create_img(param, img_data);
    }
    if (!created) {
        zvp_logf("ResourceManager::createImage(640x480, fmt=7) 失败");
        br->canvas_failed = true;
        return -1;
    }

    void *gfx_img = s_obj.img_sys_get(img_data);
    void *bmp = gfx_img ? s_obj.gfx_get_internal(gfx_img) : NULL;
    if (!bmp) {
        zvp_logf("sys_getInternalObject 返回空 bmp");
        br->canvas_failed = true;
        return -1;
    }

    uint32_t rid = s_obj.img_get_resid(img_data);
    void *sprite = (uint8_t *)cw + ZVP_CACHEIMG_OFF_SPRITE;
    if (s_obj.sprite_set_img) {
        s_obj.sprite_set_img(sprite, rid, 0x80u);
    } else if (s_obj.cacheimg_clear) {
        /* 备用途径：clearImage 内部同样会调用 sprite_set_img */
        s_obj.cacheimg_clear(cw, 0u);
    }
    *((uint8_t *)cw + ZVP_CACHEIMG_OFF_INIT_DONE) = 1u;
    *((uint8_t *)cw + ZVP_CACHEIMG_OFF_INIT_FLAG2) = 1u;

    br->canvas_widget = cw;
    br->bmp_obj = bmp;
    br->gfx_img = gfx_img;
    br->res_id = rid;
    br->canvas_ready = true;

    zvp_bridge_clear_canvas(br);
    /* 默认隐身，心跳统一由常驻 ticker 驱动 */
    s_obj.cacheimg_set_size(cw, 0.0f, 0.0f);
    s_obj.widget_set_anim(cw, false);
    if (s_obj.sprite_invalidate) {
        s_obj.sprite_invalidate(sprite);
    }

    zvp_logf("GEN_CacheInsImg 640x480 RGBA4444 画布初始化完成: rid=0x%x bmp=%p",
             (unsigned)rid, bmp);
    return 0;
}

void zvp_bridge_set_overlay_visible(zvp_native_bridge_t *br, bool visible)
{
    if (!br || !br->canvas_ready || !br->canvas_widget || !br->layer_obj) {
        return;
    }
    if (visible) {
        s_obj.cacheimg_set_size(br->canvas_widget,
                                (float)ZVP_SCREEN_WIDTH,
                                (float)ZVP_SCREEN_HEIGHT);
        s_obj.layer_set_active(br->layer_obj, true);
        if (s_obj.layer_move_last) {
            s_obj.layer_move_last(br->layer_obj);
        }
        if (s_obj.widget_move_last) {
            s_obj.widget_move_last(br->canvas_widget);
        }
    } else {
        s_obj.cacheimg_set_size(br->canvas_widget, 0.0f, 0.0f);
        s_obj.layer_set_active(br->layer_obj, false);
    }
    if (s_obj.sprite_invalidate) {
        s_obj.sprite_invalidate((uint8_t *)br->canvas_widget + ZVP_CACHEIMG_OFF_SPRITE);
    }
}

void zvp_bridge_clear_canvas(zvp_native_bridge_t *br)
{
    if (!br || !br->canvas_ready || !br->bmp_obj) {
        return;
    }
    void *bits = NULL;
    if (s_obj.grm_lock_bits(br->bmp_obj, -1, &bits) != 0 || !bits) {
        return;
    }
    uint16_t row_px = ZVP_SCREEN_WIDTH;
    if (s_obj.grm_row_pixels) {
        uint16_t rp = 0;
        if (s_obj.grm_row_pixels(br->bmp_obj, &rp) == 0 && rp > 0) {
            row_px = rp;
        }
    }
    memset(bits, 0, (size_t)row_px * (size_t)ZVP_SCREEN_HEIGHT * 2u);
    s_obj.grm_unlock_bits(br->bmp_obj);
}

static inline uint16_t argb8888_to_rgba4444(uint32_t px)
{
    return (uint16_t)(((px >> 8)  & 0xF000u) |
                      ((px >> 4)  & 0x0F00u) |
                      ( px        & 0x00F0u) |
                      ((px >> 28) & 0x000Fu));
}

void zvp_bridge_blit_argb8888(zvp_native_bridge_t *br,
                              int32_t x1, int32_t y1,
                              int32_t x2, int32_t y2,
                              const uint32_t *argb_pixels,
                              int32_t buf_stride_px,
                              bool rot180)
{
    if (!br || !br->canvas_ready || !br->bmp_obj || !argb_pixels) {
        return;
    }
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 >= ZVP_SCREEN_WIDTH)  x2 = ZVP_SCREEN_WIDTH - 1;
    if (y2 >= ZVP_SCREEN_HEIGHT) y2 = ZVP_SCREEN_HEIGHT - 1;
    if (x2 < x1 || y2 < y1) {
        return;
    }

    static void *s_cached_bmp_obj = NULL;
    static int16_t s_cached_pitch = (int16_t)(ZVP_SCREEN_WIDTH * 2);
    if (s_cached_bmp_obj != br->bmp_obj) {
        int16_t detected_pitch = (int16_t)(ZVP_SCREEN_WIDTH * 2);
        uintptr_t *bmp_vt = *(uintptr_t **)br->bmp_obj;
        if (bmp_vt && bmp_vt[0x20u / sizeof(uintptr_t)]) {
            typedef int (*fn_bmp_rowbytes_t)(void *bmp, int16_t *out_bytes);
            fn_bmp_rowbytes_t fn_rb = (fn_bmp_rowbytes_t)bmp_vt[0x20u / sizeof(uintptr_t)];
            int16_t rb = 0;
            if (fn_rb(br->bmp_obj, &rb) == 0 && rb > 0) {
                detected_pitch = rb;
            }
        }
        s_cached_pitch = detected_pitch;
        s_cached_bmp_obj = br->bmp_obj;
    }
    int16_t pitch_bytes = s_cached_pitch;

    void *bits = NULL;
    int lock_rc = s_obj.grm_lock_bits(br->bmp_obj, -1, &bits);
    static uint32_t s_blit_logs = 0;
    if (s_blit_logs < 6u) {
        s_blit_logs++;
        zvp_logf("blit #%u: rect=(%d,%d)-(%d,%d) lock_rc=%d bits=%p pitch=%d",
                 (unsigned)s_blit_logs, (int)x1, (int)y1, (int)x2, (int)y2,
                 lock_rc, bits, (int)pitch_bytes);
    }
    if (lock_rc != 0 || !bits) {
        return;
    }

    int is32 = (pitch_bytes >= (int16_t)(ZVP_SCREEN_WIDTH * 4));
    int32_t w = x2 - x1 + 1;
    int32_t h = y2 - y1 + 1;
    uint32_t non_zero = 0;
    bool count_nz = (s_blit_logs <= 2u);

    for (int32_t row = 0; row < h; ++row) {
        const uint32_t *src_row = argb_pixels + row * buf_stride_px;
        int32_t dst_y = rot180 ? (ZVP_SCREEN_HEIGHT - 1 - (y1 + row)) : (y1 + row);
        uint8_t *dst_row_bytes = (uint8_t *)bits + (size_t)dst_y * (size_t)pitch_bytes;

        if (is32) {
            uint32_t *dst_row32 = (uint32_t *)dst_row_bytes;
            if (!rot180) {
                memcpy(dst_row32 + x1, src_row, (size_t)w * sizeof(uint32_t));
                if (count_nz) {
                    for (int32_t col = 0; col < w; ++col) {
                        if ((src_row[col] >> 24) != 0u) non_zero++;
                    }
                }
            } else {
                for (int32_t col = 0; col < w; ++col) {
                    uint32_t px = src_row[col];
                    if (count_nz && (px >> 24) != 0u) non_zero++;
                    dst_row32[ZVP_SCREEN_WIDTH - 1 - (x1 + col)] = px;
                }
            }
        } else if (!rot180) {
            uint16_t *dst_ptr = (uint16_t *)dst_row_bytes + x1;
            int32_t col = 0;
            if (col < w && (((uintptr_t)dst_ptr & 3u) != 0u)) {
                uint16_t c = argb8888_to_rgba4444(src_row[col++]);
                if (count_nz && c != 0u) non_zero++;
                *dst_ptr++ = c;
            }
            for (; col + 1 < w; col += 2) {
                uint32_t s0 = src_row[col];
                uint32_t s1 = src_row[col + 1];
                if ((s0 | s1) == 0u) {
                    *(uint32_t *)dst_ptr = 0u;
                    dst_ptr += 2;
                    continue;
                }
                uint32_t c0 = argb8888_to_rgba4444(s0);
                uint32_t c1 = argb8888_to_rgba4444(s1);
                if (count_nz) {
                    if (c0 != 0u) non_zero++;
                    if (c1 != 0u) non_zero++;
                }
                *(uint32_t *)dst_ptr = (c1 << 16) | c0;
                dst_ptr += 2;
            }
            if (col < w) {
                uint16_t c = argb8888_to_rgba4444(src_row[col]);
                if (count_nz && c != 0u) non_zero++;
                *dst_ptr = c;
            }
        } else {
            uint16_t *dst_row16 = (uint16_t *)dst_row_bytes;
            for (int32_t col = 0; col < w; ++col) {
                uint16_t rgba4444 = argb8888_to_rgba4444(src_row[col]);
                if (count_nz && rgba4444 != 0u) non_zero++;
                dst_row16[ZVP_SCREEN_WIDTH - 1 - (x1 + col)] = rgba4444;
            }
        }
    }

    s_obj.grm_unlock_bits(br->bmp_obj);
    if (count_nz) {
        zvp_logf("blit #%u done: non_zero=%u is32=%d spr_set=%p spr_inv=%p",
                 (unsigned)s_blit_logs, (unsigned)non_zero, is32,
                 (void *)s_obj.sprite_set_img, (void *)s_obj.sprite_invalidate);
    }
}

void zvp_bridge_commit_sprite(zvp_native_bridge_t *br)
{
    if (!br || !br->canvas_ready || !br->canvas_widget) {
        return;
    }
    void *sprite = (uint8_t *)br->canvas_widget + ZVP_CACHEIMG_OFF_SPRITE;
    if (br->gfx_img && s_obj.gfximg_set_dirty && s_obj.element_mark_dirty && s_obj.element_invalidate) {
        /* 置位 GraphicsImage dirty (+0x22)、Element dirty (+0x8 bit0) 与全局 Engine invalidation，
         * 避免每帧执行 sprite_invalidate(0x624eb4) 重载 ResourceManager 资源 */
        s_obj.gfximg_set_dirty(br->gfx_img);
        s_obj.element_mark_dirty(sprite);
        s_obj.element_invalidate(sprite, 0);
        return;
    }
    if (s_obj.sprite_set_img) {
        s_obj.sprite_set_img(sprite, br->res_id, 0x80u);
    }
    if (s_obj.sprite_invalidate) {
        s_obj.sprite_invalidate(sprite);
    }
}

/* ============================================================================
 * 2K cRAW 平台桥接 (/dev/mem + DmmAccess + Fsys 零拷贝直写)
 * ========================================================================== */

typedef uint32_t (*zvp_fn_fsys_mounts_t)(void);
typedef int      (*zvp_fn_fsys_find_first_t)(const char *pattern, uint32_t attr_mask, void *find_info);
typedef int      (*zvp_fn_fsys_find_next_t)(void *find_info);
typedef int      (*zvp_fn_fsys_read_t)(int handle, void *buf, uint32_t size);
typedef int      (*zvp_fn_fsys_write_t)(int hdl, const void *buf, int size);
typedef int      (*zvp_fn_fsys_seek_t)(int fh, int64_t offset, int whence, int64_t *out_pos);
typedef int      (*zvp_fn_fsys_wdirect_t)(const char *path, const void *time24,
                                          uint32_t filesize, const zvp_craw_extent_t *exts,
                                          uint32_t count);
typedef int      (*zvp_fn_fsys_get_free_t)(int drv_char, uint32_t *out_info);
typedef int      (*zvp_fn_fsys_remove_t)(const char *path);
typedef int      (*zvp_fn_mcmn_set_dir_t)(uint32_t filesize, uint32_t align_size,
                                          const zvp_craw_extent_t *exts, uint32_t count,
                                          uint32_t *out_token, uint32_t *out_aligned_size);
typedef int      (*zvp_fn_mcmn_clr_dir_t)(uint32_t token);

typedef int      (*zvp_fn_dmm_close_free_t)(uint32_t unit_handle);
typedef int      (*zvp_fn_osal_dyn_id_t)(uint32_t op, uint32_t arg1, uintptr_t arg2);
typedef int      (*zvp_fn_osal_valloc_t)(uint32_t msg_id, void **pp_msg, uint32_t size, uint32_t wait);
typedef int      (*zvp_fn_osal_snd_t)(uint32_t msg_id, void *msg);
typedef int      (*zvp_fn_osal_rcv_tmo_t)(uint32_t que_id, void **pp_msg, uint32_t tmo_ms);
typedef int      (*zvp_fn_osal_free_t)(uint32_t msg_id, void *msg);

static zvp_fn_fsys_find_next_t  s_fsys_find_next    = NULL;
static zvp_fn_fsys_read_t       s_fsys_read         = NULL;
static zvp_fn_fsys_write_t      s_craw_fsys_write   = NULL;
static zvp_fn_fsys_seek_t       s_craw_fsys_seek    = NULL;
static zvp_fn_fsys_wdirect_t    s_craw_fsys_wdirect = NULL;
static zvp_fn_fsys_get_free_t   s_craw_fsys_free    = NULL;
static zvp_fn_mcmn_set_dir_t    s_craw_mcmn_set     = NULL;
static zvp_fn_mcmn_clr_dir_t    s_craw_mcmn_clr     = NULL;

static zvp_fn_dmm_close_free_t  s_craw_dmm_free     = NULL;
static zvp_fn_osal_dyn_id_t     s_osal_dyn_id       = NULL;
static zvp_fn_osal_valloc_t     s_osal_valloc       = NULL;
static zvp_fn_osal_snd_t        s_osal_snd          = NULL;
static zvp_fn_osal_rcv_tmo_t    s_osal_rcv_tmo      = NULL;
static zvp_fn_osal_free_t       s_osal_free         = NULL;

static int craw_phys_rw(uint32_t pa, void *rw_buf, size_t len, bool is_write)
{
    if (len == 0u) {
        return 0;
    }
    if (!rw_buf) {
        return -1;
    }
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) {
        return -2;
    }

    size_t done = 0u;
    uint8_t *p = (uint8_t *)rw_buf;
    int rc = 0;
    while (done < len) {
        uint32_t cur_pa = pa + (uint32_t)done;
        uint32_t page_pa = cur_pa & ~0xFFFu;
        uint32_t page_off = cur_pa & 0xFFFu;
        size_t chunk = 4096u - page_off;
        if (chunk > (len - done)) {
            chunk = len - done;
        }
        void *va = mmap(NULL, 4096u, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)page_pa);
        if (va == MAP_FAILED) {
            rc = -3;
            break;
        }
        volatile uint8_t *vptr = (volatile uint8_t *)va + page_off;
        if (is_write) {
            __sync_synchronize();
            if (chunk == 4u && (cur_pa & 3u) == 0u) {
                uint32_t v32 = 0u;
                memcpy(&v32, p + done, 4u);
                *(volatile uint32_t *)(uintptr_t)vptr = v32;
            } else {
                memcpy((void *)(uintptr_t)vptr, p + done, chunk);
            }
            __sync_synchronize();
        } else {
            if (chunk == 4u && (cur_pa & 3u) == 0u) {
                uint32_t v32 = *(volatile uint32_t *)(uintptr_t)vptr;
                memcpy(p + done, &v32, 4u);
            } else {
                memcpy(p + done, (const void *)(uintptr_t)vptr, chunk);
            }
        }
        munmap(va, 4096u);
        done += chunk;
    }
    close(fd);
    return rc;
}

static int craw_phys_read(uint32_t pa, void *out_buf, size_t len)
{
    return craw_phys_rw(pa, out_buf, len, false);
}

static int craw_phys_write(uint32_t pa, const void *buf, size_t len)
{
    return craw_phys_rw(pa, (void *)(uintptr_t)buf, len, true);
}

#define ZVP_DMM_OSAL_QUEUE_ID   0x0061003Cu
#define ZVP_DMM_ALLOC_TMO_MS    500u

static void *craw_resolve_osal_sym(const char *name)
{
    void *sym = dlsym(RTLD_NEXT, name);
    if (!sym) {
        sym = dlsym(RTLD_DEFAULT, name);
    }
    return sym;
}

static void craw_resolve_dmm_syms(void)
{
    if (!s_craw_dmm_free) s_craw_dmm_free = (zvp_fn_dmm_close_free_t)dlsym(RTLD_DEFAULT, "_ZN9DmmAccess15DmmCloseAndFreeEj");
    /* 必须优先使用 RTLD_NEXT 跳过本插件内 zvp_capture_probe 的同名拦截符号 */
    if (!s_osal_dyn_id)   s_osal_dyn_id   = (zvp_fn_osal_dyn_id_t)craw_resolve_osal_sym("osal_dynamic_id");
    if (!s_osal_valloc)   s_osal_valloc   = (zvp_fn_osal_valloc_t)craw_resolve_osal_sym("osal_valloc_msg_wait");
    if (!s_osal_snd)      s_osal_snd      = (zvp_fn_osal_snd_t)craw_resolve_osal_sym("osal_snd_msg");
    if (!s_osal_rcv_tmo)  s_osal_rcv_tmo  = (zvp_fn_osal_rcv_tmo_t)craw_resolve_osal_sym("osal_rcv_msg_tmo");
    if (!s_osal_free)     s_osal_free     = (zvp_fn_osal_free_t)craw_resolve_osal_sym("osal_free_msg");
}

static int craw_dmm_alloc(uint32_t unit_type, uint16_t *out_uhdl, uint32_t *out_pa, uint32_t *out_sz)
{
    craw_resolve_dmm_syms();
    if (!s_craw_dmm_free || !s_osal_dyn_id || !s_osal_valloc ||
        !s_osal_snd || !s_osal_rcv_tmo || !s_osal_free) {
        zvp_logf("[craw] ipc_dmm sym missing free=%p dyn=%p val=%p snd=%p rcv=%p fmsg=%p",
                 (void *)s_craw_dmm_free, (void *)s_osal_dyn_id, (void *)s_osal_valloc,
                 (void *)s_osal_snd, (void *)s_osal_rcv_tmo, (void *)s_osal_free);
        return -1;
    }

    uint32_t res_que = 0u;
    int qrc = s_osal_dyn_id(0x2Au, 0xC7u, (uintptr_t)&res_que);
    if (qrc != 0 || res_que == 0u) {
        zvp_logf("[craw] ipc_dmm dyn_id failed qrc=%d", qrc);
        return -2;
    }

    void *msg = NULL;
    int vrc = s_osal_valloc(ZVP_DMM_OSAL_QUEUE_ID, &msg, 24u, 1u);
    if (vrc != 0 || !msg) {
        zvp_logf("[craw] ipc_dmm valloc failed vrc=%d", vrc);
        (void)s_osal_dyn_id(0x4Au, 0u, (uintptr_t)res_que);
        return -3;
    }

    /* 对齐 libmprctrl.so (0x205fc & 0x1fdd2)：timeout=0 非阻塞 + open=1 + reply queue 在 msg-4 */
    memset(msg, 0, 24u);
    uint8_t *m = (uint8_t *)msg;
    *(uint16_t *)(m + 0)  = 1u;         /* AllocUnitNew */
    *(uint32_t *)(m + 4)  = unit_type;
    *(uint32_t *)(m + 12) = 0u;         /* timeout=0：若被占用则 dmm.ko 立即返回错误，绝不阻塞 */
    *(uint32_t *)(m - 4)  = res_que;    /* OSAL 消息头回包队列 ID */
    *(uint16_t *)(m + 20) = 0u;
    *(uint16_t *)(m + 22) = 1u;         /* open_flag=1 */

    int src = s_osal_snd(ZVP_DMM_OSAL_QUEUE_ID, msg);
    if (src != 0) {
        zvp_logf("[craw] ipc_dmm snd failed ut=0x%x src=%d", (unsigned)unit_type, src);
        (void)s_osal_dyn_id(0x4Au, 0u, (uintptr_t)res_que);
        return -4;
    }

    void *reply = NULL;
    int rrc = s_osal_rcv_tmo(res_que, &reply, ZVP_DMM_ALLOC_TMO_MS);
    if (rrc != 0 || !reply) {
        zvp_logf("[craw] ipc_dmm rcv timeout/err ut=0x%x rrc=%d", (unsigned)unit_type, rrc);
        (void)s_osal_dyn_id(0x4Au, 0u, (uintptr_t)res_que);
        return -5;
    }

    const uint8_t *rp = (const uint8_t *)reply;
    uint16_t r_id  = *(const uint16_t *)(rp + 0);
    int16_t  r_ret = *(const int16_t  *)(rp + 2);
    uint16_t uh    = *(const uint16_t *)(rp + 4);
    uint16_t ec    = *(const uint16_t *)(rp + 8);
    uint32_t pa    = (ec > 0u) ? *(const uint32_t *)(rp + 16) : 0u;
    uint32_t sz    = (ec > 0u) ? *(const uint32_t *)(rp + 20) : 0u;

    (void)s_osal_free(ZVP_DMM_OSAL_QUEUE_ID, reply);
    (void)s_osal_dyn_id(0x4Au, 0u, (uintptr_t)res_que);

    zvp_logf("[craw] ipc_dmm ut=0x%x msg=0x%x ret=%d uh=0x%x ec=%u pa=0x%08x sz=0x%x",
             (unsigned)unit_type, (unsigned)r_id, (int)r_ret,
             (unsigned)uh, (unsigned)ec, (unsigned)pa, (unsigned)sz);

    if (r_id < 0x8001u || r_id > 0x8005u || r_ret != 0 || ec == 0u || pa == 0u || sz == 0u) {
        if (uh != 0u) {
            (void)s_craw_dmm_free((uint32_t)uh);
        }
        return (r_ret != 0) ? ((int)r_ret - 10) : -6;
    }

    if (out_uhdl) *out_uhdl = uh;
    if (out_pa)   *out_pa = pa;
    if (out_sz)   *out_sz = sz;
    return 0;
}

static int craw_dmm_free(uint16_t uhdl)
{
    craw_resolve_dmm_syms();
    if (!s_craw_dmm_free) {
        return -1;
    }
    return s_craw_dmm_free((uint32_t)uhdl);
}

static void craw_resolve_fsys_syms(void)
{
    if (!s_fsys_mounts)       s_fsys_mounts       = (zvp_fn_fsys_mounts_t)dlsym(RTLD_DEFAULT, "Fsys_GetMountDrives");
    if (!s_fsys_find_first)   s_fsys_find_first   = (zvp_fn_fsys_find_first_t)dlsym(RTLD_DEFAULT, "Fsys_FindFirst");
    if (!s_fsys_find_next)    s_fsys_find_next    = (zvp_fn_fsys_find_next_t)dlsym(RTLD_DEFAULT, "Fsys_FindNext");
    if (!s_fsys_open)         s_fsys_open         = (zvp_fn_fsys_open_t)dlsym(RTLD_DEFAULT, "Fsys_Open");
    if (!s_fsys_read)         s_fsys_read         = (zvp_fn_fsys_read_t)dlsym(RTLD_DEFAULT, "Fsys_Read");
    if (!s_fsys_close)        s_fsys_close        = (zvp_fn_fsys_close_t)dlsym(RTLD_DEFAULT, "Fsys_Close");
    if (!s_craw_fsys_write)   s_craw_fsys_write   = (zvp_fn_fsys_write_t)dlsym(RTLD_DEFAULT, "Fsys_Write");
    if (!s_craw_fsys_seek)    s_craw_fsys_seek    = (zvp_fn_fsys_seek_t)dlsym(RTLD_DEFAULT, "Fsys_Seek");
    if (!s_craw_fsys_wdirect) s_craw_fsys_wdirect = (zvp_fn_fsys_wdirect_t)dlsym(RTLD_DEFAULT, "Fsys_WriteDirectFile");
    if (!s_craw_fsys_free)    s_craw_fsys_free    = (zvp_fn_fsys_get_free_t)dlsym(RTLD_DEFAULT, "Fsys_GetFreeSpace");
    if (!s_craw_mcmn_set)     s_craw_mcmn_set     = (zvp_fn_mcmn_set_dir_t)dlsym(RTLD_DEFAULT, "mcmn_buf_SetDirectFileArea");
    if (!s_craw_mcmn_clr)     s_craw_mcmn_clr     = (zvp_fn_mcmn_clr_dir_t)dlsym(RTLD_DEFAULT, "mcmn_buf_ClearDirectFileArea");
}

static int craw_fsys_seek(int fh, uint64_t offset, int whence)
{
    craw_resolve_fsys_syms();
    if (!s_craw_fsys_seek) {
        return -1;
    }
    int64_t new_pos = 0;
    return s_craw_fsys_seek(fh, (int64_t)offset, whence, &new_pos);
}

static int craw_fsys_open_direct(const char *path, int *out_fh)
{
    craw_resolve_fsys_syms();
    if (!s_fsys_open || !path || !out_fh) {
        return -1;
    }
    int fh = -1;
    int rc = s_fsys_open(path, &fh, 0x26);
    if (rc != 0 || fh < 0) {
        return rc ? rc : -2;
    }
    *out_fh = fh;
    return 0;
}

static int craw_fsys_write_direct(int fh, uint32_t align_sz,
                                  const zvp_craw_extent_t *exts, uint32_t count,
                                  uint32_t total_bytes)
{
    craw_resolve_fsys_syms();
    if (!s_craw_mcmn_set || !s_craw_mcmn_clr || !s_craw_fsys_write ||
        !exts || count == 0u || count > 8u || total_bytes == 0u) {
        return -1;
    }
    uint32_t tok = 0u;
    uint32_t aligned_sz = 0u;
    int sdc = s_craw_mcmn_set(total_bytes, align_sz, exts, count, &tok, &aligned_sz);
    if (sdc != 0 || tok == 0u) {
        return sdc ? sdc : -2;
    }
    int wr = s_craw_fsys_write(fh, (const void *)(uintptr_t)tok, (int)aligned_sz);
    (void)s_craw_mcmn_clr(tok);
    return wr;
}

static int craw_fsys_close(int fh)
{
    craw_resolve_fsys_syms();
    if (!s_fsys_close) {
        return -1;
    }
    return s_fsys_close(fh);
}

static int craw_fsys_write_file_direct(const char *path, uint32_t total_bytes,
                                       const zvp_craw_extent_t *exts, uint32_t count)
{
    craw_resolve_fsys_syms();
    if (!s_craw_fsys_wdirect || !path || !exts || count == 0u || count > 8u || total_bytes == 0u) {
        return -1;
    }
    uint8_t fsys_time[24];
    memset(fsys_time, 0, sizeof(fsys_time));
    return s_craw_fsys_wdirect(path, fsys_time, total_bytes, exts, count);
}

static int craw_fsys_get_free_mb_drv(int drv_char, uint32_t *out_free_mb)
{
    craw_resolve_fsys_syms();
    if (!s_craw_fsys_free || !out_free_mb) {
        return -1;
    }
    uint32_t info[10];
    memset(info, 0, sizeof(info));
    int rc = s_craw_fsys_free(drv_char, info);
    if (rc != 0 || info[3] == 0u || info[4] == 0u) {
        return rc ? rc : -2;
    }
    uint64_t bytes = (uint64_t)info[1] * (uint64_t)info[3] * (uint64_t)info[4];
    *out_free_mb = (uint32_t)(bytes / 1048576ull);
    return 0;
}

static int craw_fsys_get_free_mb(uint32_t *out_free_mb)
{
    return craw_fsys_get_free_mb_drv('A', out_free_mb);
}

/* 仅定点清理此前误写入相机内置小盘 B:/ 的测试残留，绝不触碰 INFO/LICENSE 原厂目录 */
void zvp_bridge_cleanup_internal_drive_b(void)
{
    zvp_fn_fsys_remove_t fn_remove =
        (zvp_fn_fsys_remove_t)dlsym(RTLD_DEFAULT, "Fsys_Remove");
    if (!fn_remove) {
        zvp_logf("[cleanup] B:/ Fsys_Remove 不可用，跳过");
        return;
    }

    static const char *const k_b_targets[] = {
        "B:/ZVC00001.RAW",
        "B:/ZVC00001.WAV",
        "B:/ZVC00002.RAW",
        "B:/ZVC00002.WAV",
        "B:/ZVPD07.BIN"
    };

    uint32_t before_mb = 0u, after_mb = 0u;
    int has_before = (craw_fsys_get_free_mb_drv('B', &before_mb) == 0);
    uint32_t removed = 0u;

    for (size_t i = 0; i < sizeof(k_b_targets) / sizeof(k_b_targets[0]); ++i) {
        if (plat_file_exists(k_b_targets[i])) {
            int rrc = fn_remove(k_b_targets[i]);
            zvp_logf("[cleanup] Fsys_Remove(%s) rc=%d", k_b_targets[i], rrc);
            if (rrc == 0) {
                removed++;
            }
        }
    }

    if (removed > 0u) {
        int has_after = (craw_fsys_get_free_mb_drv('B', &after_mb) == 0);
        zvp_logf("[cleanup] B:/ 清理完成: deleted=%u free_mb=%u->%u",
                 (unsigned)removed,
                 has_before ? (unsigned)before_mb : 0u,
                 has_after ? (unsigned)after_mb : 0u);
    } else if (has_before) {
        zvp_logf("[cleanup] B:/ 已干净 (无残留测试文件, free_mb=%u)", (unsigned)before_mb);
    }
}

static void craw_log_msg(const char *msg)
{
    if (msg) {
        zvp_logf("%s", msg);
    }
}

int zvp_bridge_init_craw_ops(zvp_craw_platform_ops_t *out_craw_ops)
{
    if (!out_craw_ops) {
        return -1;
    }
    memset(out_craw_ops, 0, sizeof(*out_craw_ops));
    out_craw_ops->phys_read              = craw_phys_read;
    out_craw_ops->phys_write             = craw_phys_write;
    out_craw_ops->dmm_alloc              = craw_dmm_alloc;
    out_craw_ops->dmm_free               = craw_dmm_free;
    out_craw_ops->fsys_open_direct       = craw_fsys_open_direct;
    out_craw_ops->fsys_write_direct      = craw_fsys_write_direct;
    out_craw_ops->fsys_close             = craw_fsys_close;
    out_craw_ops->fsys_seek              = craw_fsys_seek;
    out_craw_ops->fsys_write_file_direct = craw_fsys_write_file_direct;
    out_craw_ops->fsys_get_free_mb       = craw_fsys_get_free_mb;
    out_craw_ops->mono_ms                = zvp_monotonic_ms;
    out_craw_ops->log_msg                = craw_log_msg;
    return 0;
}

/* ============================================================================
 * 净室色彩引擎平台桥接 (LIRO / Ping-Pong SHM 物理内存 + viewUnified2刷新 + .zplook扫盘)
 * ========================================================================== */

static int lut_plat_read_file(const char *path, void *buf, size_t cap, size_t *out_len)
{
    if (!path || !buf || cap == 0u) {
        return -EINVAL;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        return -(errno > 0 ? errno : ENOENT);
    }
    size_t total = 0u;
    int err = 0;
    while (total < cap) {
        ssize_t n = read(fd, (uint8_t *)buf + total, cap - total);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            err = -(errno > 0 ? errno : EIO);
            break;
        }
        if (n == 0) {
            break;
        }
        total += (size_t)n;
    }
    if (err == 0 && total == cap) {
        uint8_t extra = 0u;
        ssize_t n;
        do {
            n = read(fd, &extra, 1u);
        } while (n < 0 && errno == EINTR);
        if (n > 0) {
            err = -EFBIG;
        }
    }
    close(fd);
    if (err == 0 && out_len) {
        *out_len = total;
    }
    return err;
}

static int lut_plat_atomic_write_file(const char *dir, const char *path, const void *buf, size_t len)
{
    if (zvp_runtime_is_power_quiescing()) {
        return 0;
    }
    if (!dir || !path || !buf || len == 0u) {
        return -EINVAL;
    }
    if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
        int err = -(errno > 0 ? errno : EIO);
        zvp_logf("[lut] mkdir(%s) failed rc=%d", dir, err);
        return err;
    }
    char tmp[256];
    int pn = snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (pn <= 0 || (size_t)pn >= sizeof(tmp)) {
        return -ENAMETOOLONG;
    }
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return -(errno > 0 ? errno : EIO);
    }
    size_t done = 0u;
    int err = 0;
    while (done < len) {
        ssize_t n = write(fd, (const uint8_t *)buf + done, len - done);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            err = -(errno > 0 ? errno : EIO);
            break;
        }
        if (n == 0) {
            err = -EIO;
            break;
        }
        done += (size_t)n;
    }
    if (err == 0 && fsync(fd) != 0) {
        err = -(errno > 0 ? errno : EIO);
    }
    if (close(fd) != 0 && err == 0) {
        err = -(errno > 0 ? errno : EIO);
    }
    if (err == 0 && rename(tmp, path) != 0) {
        err = -(errno > 0 ? errno : EIO);
    }
    if (err != 0) {
        (void)unlink(tmp);
        return err;
    }
    int dfd = open(dir, O_RDONLY);
    if (dfd >= 0) {
        (void)fsync(dfd);
        close(dfd);
    }
    return 0;
}

static int lut_plat_refresh_preview(int8_t req_sharpness,
                                    int8_t *io_native_sharpness,
                                    zvp_lut_preview_info_t *out_info)
{
    zvp_lut_preview_info_t local;
    memset(&local, 0, sizeof(local));

    uintptr_t vb = plat_find_module_base("viewUnified2.so");
    if (!vb) {
        local.rc = -ENODEV;
        if (out_info) *out_info = local;
        return local.rc;
    }

    static const uint8_t k_sig_get[4]    = { 0x2du, 0xe9u, 0xf0u, 0x43u };
    static const uint8_t k_sig_submit[4] = { 0x2du, 0xe9u, 0xf0u, 0x41u };
    const void *p_get    = (const void *)(vb + 0x005C03F4u);
    const void *p_submit = (const void *)(vb + 0x005C0468u);
    if (memcmp(p_get, k_sig_get, 4u) != 0 || memcmp(p_submit, k_sig_submit, 4u) != 0) {
        local.rc = -EFAULT;
        zvp_logf("[lut] viewUnified2.so 签名校验失败 vb=0x%08x", (unsigned)vb);
        if (out_info) *out_info = local;
        return local.rc;
    }

    typedef int (*fn_get_stock_t)(uintptr_t, uintptr_t,
                                  int32_t *, int32_t *, int32_t *, int32_t *, int32_t *,
                                  int32_t, int32_t);
    typedef int (*fn_submit_t)(uintptr_t, uintptr_t,
                               int32_t, int32_t, int32_t, int32_t, int32_t);

    fn_get_stock_t fn_get    = (fn_get_stock_t)(vb + 0x005C03F5u);
    fn_submit_t    fn_submit = (fn_submit_t)(vb + 0x005C0469u);

    int32_t style = 0, box = 0, contrast = 0, saturation = 0, stock_sharp = 0;
    int rc = fn_get(0u, 0u, &style, &box, &contrast, &saturation, &stock_sharp, 0, 0);
    local.style = style;
    local.box = box;
    local.contrast = contrast;
    local.saturation = saturation;
    local.stock_sharpness = stock_sharp;

    static uint64_t s_last_err_log_ms = 0u;
    static int32_t  s_last_err_rc = 0x7fffffff;
    static uint64_t s_last_ok_log_ms = 0u;
    static int32_t  s_last_ok_rc = 0x7fffffff;
    uint64_t log_now = zvp_monotonic_ms();

    if (rc != 0 || (uint32_t)style > 19u) {
        local.rc = (rc != 0) ? rc : -EINVAL;
        if (local.rc != s_last_err_rc || log_now < s_last_err_log_ms ||
            (log_now - s_last_err_log_ms) >= 2000u) {
            s_last_err_rc = local.rc;
            s_last_err_log_ms = log_now;
            zvp_logf("[lut] preview get_stock failed rc=%d style=%d", rc, (int)style);
        }
        if (out_info) *out_info = local;
        return local.rc;
    }

    if (io_native_sharpness && zvp_lut_sharpness_valid(stock_sharp)) {
        *io_native_sharpness = (int8_t)stock_sharp;
    }

    int32_t eff_sharp = req_sharpness;
    if (eff_sharp == ZVP_LUT_SHARPNESS_NATIVE) {
        eff_sharp = stock_sharp;
    }
    if (eff_sharp < ZVP_LUT_SHARPNESS_MIN) eff_sharp = ZVP_LUT_SHARPNESS_MIN;
    if (eff_sharp > ZVP_LUT_SHARPNESS_MAX) eff_sharp = ZVP_LUT_SHARPNESS_MAX;
    local.applied_sharpness = eff_sharp;

    int src = fn_submit(0u, 0u, style, box, contrast, saturation, eff_sharp);
    local.rc = src;
    if (src != s_last_ok_rc || log_now < s_last_ok_log_ms ||
        (log_now - s_last_ok_log_ms) >= 2000u) {
        s_last_ok_rc = src;
        s_last_ok_log_ms = log_now;
        zvp_logf("[lut] preview submit rc=%d style=%d box=%d c=%d s=%d sharp=%d->%d",
                 src, (int)style, (int)box, (int)contrast, (int)saturation,
                 (int)stock_sharp, (int)eff_sharp);
    }
    if (out_info) *out_info = local;
    return src;
}

static bool lut_is_fsys_drive(const char *p)
{
    return p && (p[0] >= 'A' && p[0] <= 'Z') && p[1] == ':' && p[2] == '/';
}

static bool lut_ends_with_zplook_ci(const char *name)
{
    if (!name) return false;
    size_t len = strlen(name);
    if (len < 7u) return false;
    const char *ext = name + len - 7u;
    return ext[0] == '.' &&
           (ext[1] == 'z' || ext[1] == 'Z') &&
           (ext[2] == 'p' || ext[2] == 'P') &&
           (ext[3] == 'l' || ext[3] == 'L') &&
           (ext[4] == 'o' || ext[4] == 'O') &&
           (ext[5] == 'o' || ext[5] == 'O') &&
           (ext[6] == 'k' || ext[6] == 'K');
}

static int lut_read_fsys_file(const char *path, void *buf, size_t cap, size_t *out_len)
{
    craw_resolve_fsys_syms();
    if (!s_fsys_open || !s_fsys_read || !s_fsys_close || !path || !buf || cap == 0u) {
        return -ENOSYS;
    }
    int fh = -1;
    int rc = s_fsys_open(path, &fh, 0);
    if (rc != 0 || fh < 0) {
        return rc ? rc : -ENOENT;
    }
    size_t total = 0u;
    int err = 0;
    while (total < cap) {
        size_t want = cap - total;
        if (want > 16384u) want = 16384u;
        int rd = s_fsys_read(fh, (uint8_t *)buf + total, (uint32_t)want);
        if (rd < 0) {
            err = rd;
            break;
        }
        if (rd == 0) {
            break;
        }
        total += (size_t)rd;
    }
    if (err == 0 && total == cap) {
        uint8_t extra = 0u;
        int rd = s_fsys_read(fh, &extra, 1u);
        if (rd > 0) {
            err = -EFBIG;
        }
    }
    (void)s_fsys_close(fh);
    if (err == 0 && out_len) {
        *out_len = total;
    }
    return err;
}

static int lut_plat_read_sd_file(const char *path, void *buf, size_t cap, size_t *out_len)
{
    if (lut_is_fsys_drive(path)) {
        return lut_read_fsys_file(path, buf, cap, out_len);
    }
    return lut_plat_read_file(path, buf, cap, out_len);
}

static void lut_try_add_sd_bundle(zvp_lut_sd_item_t *items,
                                  uint32_t max_items,
                                  uint32_t *io_count,
                                  uint8_t *scratch_buf,
                                  const char *name,
                                  const char *full_path)
{
    if (!items || !io_count || *io_count >= max_items || !scratch_buf || !name || !full_path) {
        return;
    }
    for (uint32_t i = 0u; i < *io_count; i++) {
        if (strcmp(items[i].path, full_path) == 0) {
            return;
        }
    }
    size_t got = 0u;
    int rrc = lut_plat_read_sd_file(full_path, scratch_buf, ZVP_LUT_BUNDLE_MAX_BYTES, &got);
    if (rrc != 0) {
        zvp_logf("[lut] sd read(%s) skip rc=%d", full_path, rrc);
        return;
    }
    uint32_t lcnt = 0u;
    int vrc = zvp_lut_validate_bundle(scratch_buf, got, &lcnt, NULL);
    if (vrc != 0) {
        zvp_logf("[lut] sd validate(%s len=%u) skip rc=%d", full_path, (unsigned)got, vrc);
        return;
    }
    zvp_lut_sd_item_t *it = &items[(*io_count)++];
    memset(it, 0, sizeof(*it));
    snprintf(it->name, sizeof(it->name), "%s", name);
    snprintf(it->path, sizeof(it->path), "%s", full_path);
    it->size = (uint32_t)got;
    it->look_count = (uint8_t)lcnt;
    it->is_embedded = false;
    zvp_logf("[lut] sd 发现有效包: %s (%u款, %uB)", full_path, (unsigned)lcnt, (unsigned)got);
}

static void lut_scan_fsys_dir(const char *dir_path,
                              zvp_lut_sd_item_t *items,
                              uint32_t max_items,
                              uint32_t *io_count,
                              uint8_t *scratch_buf)
{
    if (!lut_is_fsys_drive(dir_path) || !s_fsys_find_first || !s_fsys_find_next || *io_count >= max_items) {
        return;
    }
    static const char *const k_globs[] = { "*.ZPL*", "*.zpl*", "*.*" };
    uint8_t *find_info = (uint8_t *)calloc(1u, 2088u);
    if (!find_info) return;

    int rc = -1;
    for (size_t g = 0u; g < sizeof(k_globs) / sizeof(k_globs[0]); g++) {
        char pat[ZVP_LUT_SD_PATH_LEN];
        int pn = snprintf(pat, sizeof(pat), "%s/%s", dir_path, k_globs[g]);
        if (pn <= 0 || (size_t)pn >= sizeof(pat)) continue;
        memset(find_info, 0, 2088u);
        rc = s_fsys_find_first(pat, 0x80u, find_info);
        if (rc == 0) break;
    }
    if (rc == 0) {
        do {
            const char *fname = NULL;
            memcpy(&fname, find_info + 0u, sizeof(fname));
            uint8_t attr = find_info[38u];
            if (fname && fname[0] && fname[0] != '.' && (attr & 0x10u) == 0u && lut_ends_with_zplook_ci(fname)) {
                char full[ZVP_LUT_SD_PATH_LEN];
                int fn = snprintf(full, sizeof(full), "%s/%s", dir_path, fname);
                if (fn > 0 && (size_t)fn < sizeof(full)) {
                    lut_try_add_sd_bundle(items, max_items, io_count, scratch_buf, fname, full);
                }
            }
        } while (*io_count < max_items && s_fsys_find_next(find_info) == 0);
    }
    free(find_info);
}

static void lut_scan_posix_dir(const char *dir_path,
                               zvp_lut_sd_item_t *items,
                               uint32_t max_items,
                               uint32_t *io_count,
                               uint8_t *scratch_buf)
{
    if (!dir_path || *io_count >= max_items) return;
    DIR *d = opendir(dir_path);
    if (!d) return;
    struct dirent *ent;
    while (*io_count < max_items && (ent = readdir(d)) != NULL) {
        if (ent->d_name[0] != '.' && lut_ends_with_zplook_ci(ent->d_name)) {
            char full[ZVP_LUT_SD_PATH_LEN];
            int n = snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name);
            if (n > 0 && (size_t)n < sizeof(full)) {
                lut_try_add_sd_bundle(items, max_items, io_count, scratch_buf, ent->d_name, full);
            }
        }
    }
    closedir(d);
}

static int lut_plat_scan_sd_bundles(zvp_lut_sd_item_t *out_items, uint32_t max_items, uint32_t *out_count)
{
    if (out_count) *out_count = 0u;
    if (!out_items || max_items == 0u) return -EINVAL;

    uint8_t *scratch = (uint8_t *)malloc(ZVP_LUT_BUNDLE_MAX_BYTES);
    if (!scratch) return -ENOMEM;

    craw_resolve_fsys_syms();
    uint32_t count = 0u;

    if (s_fsys_mounts && s_fsys_find_first && s_fsys_find_next) {
        uint32_t drives = s_fsys_mounts();
        static const char *const k_sub_dirs[] = { "ZVP", "PRIVATE/SONY/PRO/LUT" };
        /* 优先扫 B:..Z:（真机 SD 卡多位于 B:），再扫 A: */
        for (uint32_t pass = 0u; pass < 2u && count < max_items; pass++) {
            uint32_t start = (pass == 0u) ? 1u : 0u;
            uint32_t end = (pass == 0u) ? 26u : 1u;
            for (uint32_t d = start; d < end && count < max_items; d++) {
                if ((drives & (1u << d)) == 0u) continue;
                for (size_t s = 0u; s < sizeof(k_sub_dirs) / sizeof(k_sub_dirs[0]); s++) {
                    char dir_buf[ZVP_LUT_SD_PATH_LEN];
                    snprintf(dir_buf, sizeof(dir_buf), "%c:/%s", (char)('A' + d), k_sub_dirs[s]);
                    lut_scan_fsys_dir(dir_buf, out_items, max_items, &count, scratch);
                }
            }
        }
    }

    static const char *const k_posix_dirs[] = {
        "/mnt/sd/ZVP", "/mnt/sd/PRIVATE/SONY/PRO/LUT", "/tmp/zvp_import"
    };
    for (size_t i = 0u; i < sizeof(k_posix_dirs) / sizeof(k_posix_dirs[0]) && count < max_items; i++) {
        lut_scan_posix_dir(k_posix_dirs[i], out_items, max_items, &count, scratch);
    }

    free(scratch);
    if (out_count) *out_count = count;
    zvp_logf("[lut] SD扫盘完成: found=%u", (unsigned)count);
    return 0;
}

/* ============================================================================
 * 电影颗粒 (YAP PA 0x044aaaa6) 与 黑柔滤镜 (dcv_psf bind mount) 硬件执行层
 * ========================================================================== */

#define ZVP_YAP_BASE_PA         0x044aaaa6u
#define ZVP_YAP_BLOCK_SIZE      0x190u
#define ZVP_DCV_TARGET_PATH     "/usr/sabin/dcv_psf_table_still.bin"
#define ZVP_DCV_HEADER_BYTES    248u
#define ZVP_DCV_NUM_SLOTS       360u
#define ZVP_DCV_SLOT_WORDS      80u
#define ZVP_DCV_TOTAL_BYTES     (ZVP_DCV_HEADER_BYTES + ZVP_DCV_NUM_SLOTS * ZVP_DCV_SLOT_WORDS * 2u)
#define ZVP_DCV_TMP_NET_PATH    "/tmp_network/zvp_dcv_still.bin"
#define ZVP_DCV_TMP_FALLBACK    "/tmp/zvp_dcv_still.bin"

static pthread_mutex_t s_yap_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t s_dcv_lock = PTHREAD_MUTEX_INITIALIZER;
static bool s_dcv_header_cached = false;
static uint8_t s_dcv_header[ZVP_DCV_HEADER_BYTES];

typedef struct {
    uint16_t apgain;
    uint8_t  apc_mask[4];
    uint8_t  yld_base;
} zvp_yap_level_cfg_t;

/* 5 档胶片颗粒标定表（Lv 4 对应实机 A/B 验证通过的 Profile D 黄金基准） */
static const zvp_yap_level_cfg_t k_yap_levels[5] = {
    { 100u, { 0x08u, 0x10u, 0x08u, 0x10u }, 144u }, /* Lv 1: 轻柔微粒 */
    { 140u, { 0x10u, 0x18u, 0x10u, 0x18u }, 156u }, /* Lv 2: 细腻 */
    { 180u, { 0x14u, 0x20u, 0x14u, 0x20u }, 168u }, /* Lv 3: 均衡 */
    { 220u, { 0x18u, 0x24u, 0x18u, 0x24u }, 176u }, /* Lv 4: Profile D 实机标定 */
    { 256u, { 0x1eu, 0x2au, 0x1eu, 0x2au }, 192u }, /* Lv 5: 强颗粒 */
};

static bool check_repeated_le16(const uint8_t *buf, size_t count, uint16_t expected)
{
    uint8_t lo = (uint8_t)(expected & 0xFFu);
    uint8_t hi = (uint8_t)((expected >> 8) & 0xFFu);
    for (size_t i = 0u; i < count; i++) {
        if (buf[i * 2u] != lo || buf[i * 2u + 1u] != hi) {
            return false;
        }
    }
    return true;
}

static void fill_repeated_le16(uint8_t *buf, size_t count, uint16_t val)
{
    uint8_t lo = (uint8_t)(val & 0xFFu);
    uint8_t hi = (uint8_t)((val >> 8) & 0xFFu);
    for (size_t i = 0u; i < count; i++) {
        buf[i * 2u] = lo;
        buf[i * 2u + 1u] = hi;
    }
}

static bool verify_yap_signature(const uint8_t *b)
{
    if (b[0x26] != 0x01u || b[0x27] != 0x01u) return false; /* apc_lpf */
    if (b[0x2c] != 0x01u || b[0x2d] != 0x01u) return false; /* apc_mask tail */
    if (!check_repeated_le16(b + 0x0be, 11u, 0x0000u)) return false; /* yld_slope_l */
    if (!check_repeated_le16(b + 0x0e4, 11u, 0x0008u)) return false; /* yld_slope_h */
    if (!check_repeated_le16(b + 0x110, 11u, 0x0040u)) return false; /* yld_ofst_l */
    if (!check_repeated_le16(b + 0x13c, 11u, 0x00d5u)) return false; /* yld_sofst_h */
    if (!check_repeated_le16(b + 0x15c,  6u, 0x0001u)) return false; /* acmpm_6 */
    return true;
}

static int yap_write_region_verify(uint32_t offset, const void *data, size_t len)
{
    uint32_t pa = ZVP_YAP_BASE_PA + offset;
    int rc = craw_phys_write(pa, data, len);
    if (rc != 0) {
        return rc;
    }
    uint8_t rb[32];
    if (len > sizeof(rb)) {
        return -EINVAL;
    }
    rc = craw_phys_read(pa, rb, len);
    if (rc != 0) {
        return rc;
    }
    return (memcmp(rb, data, len) == 0) ? 0 : -EIO;
}

static int lut_plat_apply_yap_grain(uint8_t level)
{
    static const uint8_t k_orig_apc_mask[6]     = { 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x01u };
    static const uint8_t k_orig_coring_p0[22]   = {
        0x02u, 0u, 0x02u, 0u, 0x02u, 0u, 0x03u, 0u, 0x04u, 0u, 0x04u, 0u,
        0x05u, 0u, 0x06u, 0u, 0x08u, 0u, 0x0cu, 0u, 0x0cu, 0u
    };
    static const uint8_t k_orig_coring_p12[4]   = { 0x10u, 0u, 0x18u, 0u };

    if (level > 5u) {
        return -EINVAL;
    }

    pthread_mutex_lock(&s_yap_lock);

    uint8_t cur[ZVP_YAP_BLOCK_SIZE];
    int rc = craw_phys_read(ZVP_YAP_BASE_PA, cur, sizeof(cur));
    if (rc != 0) {
        zvp_logf("[lut] YAP phys_read 失败 rc=%d", rc);
        pthread_mutex_unlock(&s_yap_lock);
        return rc;
    }
    if (!verify_yap_signature(cur)) {
        zvp_logf("[lut] YAP 基线签名校验失败，拒绝写入 PA 0x%08x", (unsigned)ZVP_YAP_BASE_PA);
        pthread_mutex_unlock(&s_yap_lock);
        return -EFAULT;
    }

    uint8_t apgain[22];
    uint8_t apc_mask[6];
    uint8_t vcoring_p0[22];
    uint8_t vcoring_p12[4];
    uint8_t yld_base;
    uint8_t acmpp[12];

    if (level == 0u) {
        fill_repeated_le16(apgain, 11u, 0x0040u);
        memcpy(apc_mask, k_orig_apc_mask, sizeof(apc_mask));
        memcpy(vcoring_p0, k_orig_coring_p0, sizeof(vcoring_p0));
        memcpy(vcoring_p12, k_orig_coring_p12, sizeof(vcoring_p12));
        yld_base = 0x80u;
        fill_repeated_le16(acmpp, 6u, 0x0002u);
    } else {
        const zvp_yap_level_cfg_t *cfg = &k_yap_levels[level - 1u];
        fill_repeated_le16(apgain, 11u, cfg->apgain);
        memcpy(apc_mask, cfg->apc_mask, 4u);
        apc_mask[4] = 0x01u;
        apc_mask[5] = 0x01u;
        memset(vcoring_p0, 0, sizeof(vcoring_p0));
        memset(vcoring_p12, 0, sizeof(vcoring_p12));
        yld_base = cfg->yld_base;
        fill_repeated_le16(acmpp, 6u, 0x0001u);
    }

    struct {
        uint32_t off;
        const void *ptr;
        size_t len;
    } ops[8] = {
        { 0x000u, apgain,      sizeof(apgain)      },
        { 0x028u, apc_mask,    sizeof(apc_mask)    },
        { 0x03cu, vcoring_p0,  sizeof(vcoring_p0)  },
        { 0x06cu, vcoring_p12, sizeof(vcoring_p12) },
        { 0x07cu, vcoring_p0,  sizeof(vcoring_p0)  }, /* hcoring_p0 与 vcoring_p0 相同 */
        { 0x0a0u, vcoring_p12, sizeof(vcoring_p12) }, /* hcoring_p12 与 vcoring_p12 相同 */
        { 0x0b4u, &yld_base,   1u                  },
        { 0x17au, acmpp,       sizeof(acmpp)       },
    };

    bool wrote_any = false;
    for (size_t i = 0u; i < sizeof(ops) / sizeof(ops[0]); i++) {
        if (memcmp(cur + ops[i].off, ops[i].ptr, ops[i].len) != 0) {
            rc = yap_write_region_verify(ops[i].off, ops[i].ptr, ops[i].len);
            if (rc != 0) {
                zvp_logf("[lut] YAP write/verify off=0x%03x 失败 rc=%d", (unsigned)ops[i].off, rc);
                pthread_mutex_unlock(&s_yap_lock);
                return rc;
            }
            wrote_any = true;
        }
    }

    if (wrote_any) {
        zvp_logf("[lut] YAP grain level=%u 已生效", (unsigned)level);
    }
    pthread_mutex_unlock(&s_yap_lock);
    return 0;
}

static int write_all_fd(int fd, const uint8_t *buf, size_t len)
{
    size_t done = 0u;
    while (done < len) {
        ssize_t n = write(fd, buf + done, len - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -(errno > 0 ? errno : EIO);
        }
        if (n == 0) {
            return -EIO;
        }
        done += (size_t)n;
    }
    return 0;
}

static int dcv_ensure_stock_header_locked(void)
{
    if (s_dcv_header_cached) {
        return 0;
    }
    /* 先尝试卸载可能遗留的测试 bind mount，确保读取的是 ROM 原厂文件头 */
    (void)umount2(ZVP_DCV_TARGET_PATH, MNT_DETACH);

    int fd = open(ZVP_DCV_TARGET_PATH, O_RDONLY);
    if (fd < 0) {
        return -(errno > 0 ? errno : ENOENT);
    }
    off_t sz = lseek(fd, 0, SEEK_END);
    if (sz != (off_t)ZVP_DCV_TOTAL_BYTES || lseek(fd, 0, SEEK_SET) != 0) {
        int err = (sz >= 0 && sz != (off_t)ZVP_DCV_TOTAL_BYTES) ? -EFAULT : -(errno > 0 ? errno : EIO);
        close(fd);
        return err;
    }
    size_t got = 0u;
    while (got < sizeof(s_dcv_header)) {
        ssize_t n = read(fd, s_dcv_header + got, sizeof(s_dcv_header) - got);
        if (n < 0) {
            if (errno == EINTR) continue;
            int err = -(errno > 0 ? errno : EIO);
            close(fd);
            return err;
        }
        if (n == 0) {
            close(fd);
            return -EIO;
        }
        got += (size_t)n;
    }
    close(fd);
    s_dcv_header_cached = true;
    return 0;
}

static int lut_plat_apply_dcv_mode(uint8_t mode)
{
    static const int16_t k_softmist_kernel[7][11] = {
        { 15,  31,  54,  81, 103,   112, 103,  81,  54,  31,  15 },
        { 23,  46,  81, 121, 154,   167, 154, 121,  81,  46,  23 },
        { 29,  59, 103, 154, 195,   212, 195, 154, 103,  59,  29 },
        { 31,  64, 112, 167, 212, -7150, 212, 167, 112,  64,  31 },
        { 29,  59, 103, 154, 195,   212, 195, 154, 103,  59,  29 },
        { 23,  46,  81, 121, 154,   167, 154, 121,  81,  46,  23 },
        { 15,  31,  54,  81, 103,   112, 103,  81,  54,  31,  15 },
    };

    if (mode > 2u) {
        return -EINVAL;
    }

    pthread_mutex_lock(&s_dcv_lock);

    if (mode == 0u) {
        if (umount2(ZVP_DCV_TARGET_PATH, MNT_DETACH) != 0 && errno != EINVAL && errno != ENOENT) {
            int err = -(errno > 0 ? errno : EIO);
            zvp_logf("[lut] dcv_psf umount2 失败 rc=%d", err);
            pthread_mutex_unlock(&s_dcv_lock);
            return err;
        }
        (void)unlink(ZVP_DCV_TMP_NET_PATH);
        (void)unlink(ZVP_DCV_TMP_FALLBACK);
        zvp_logf("[lut] dcv_psf 已恢复原厂");
        pthread_mutex_unlock(&s_dcv_lock);
        return 0;
    }

    int hrc = dcv_ensure_stock_header_locked();
    if (hrc != 0) {
        zvp_logf("[lut] dcv_psf 原厂文件头读取失败 rc=%d", hrc);
        pthread_mutex_unlock(&s_dcv_lock);
        return hrc;
    }

    uint8_t *blob = (uint8_t *)malloc(ZVP_DCV_TOTAL_BYTES);
    if (!blob) {
        pthread_mutex_unlock(&s_dcv_lock);
        return -ENOMEM;
    }
    memcpy(blob, s_dcv_header, ZVP_DCV_HEADER_BYTES);

    int16_t slot[ZVP_DCV_SLOT_WORDS];
    memset(slot, 0, sizeof(slot));
    if (mode == 1u) {
        /* NaturalSmooth (去白边柔边) */
        slot[3 * 11 + 5] = 1920;
        slot[3 * 11 + 4] = -320;
        slot[3 * 11 + 6] = -320;
        slot[2 * 11 + 5] = -320;
        slot[4 * 11 + 5] = -320;
        slot[2 * 11 + 4] = -160;
        slot[2 * 11 + 6] = -160;
        slot[4 * 11 + 4] = -160;
        slot[4 * 11 + 6] = -160;
    } else {
        /* SoftMist Max (黑柔滤镜) */
        for (int r = 0; r < 7; r++) {
            for (int c = 0; c < 11; c++) {
                slot[r * 11 + c] = k_softmist_kernel[r][c];
            }
        }
    }

    uint8_t slot_le[ZVP_DCV_SLOT_WORDS * 2u];
    for (size_t i = 0u; i < ZVP_DCV_SLOT_WORDS; i++) {
        uint16_t u = (uint16_t)slot[i];
        slot_le[i * 2u]      = (uint8_t)(u & 0xFFu);
        slot_le[i * 2u + 1u] = (uint8_t)((u >> 8) & 0xFFu);
    }
    for (size_t s = 0u; s < ZVP_DCV_NUM_SLOTS; s++) {
        memcpy(blob + ZVP_DCV_HEADER_BYTES + s * sizeof(slot_le), slot_le, sizeof(slot_le));
    }

    const char *tmp_path = (access("/tmp_network", W_OK | X_OK) == 0)
                               ? ZVP_DCV_TMP_NET_PATH
                               : ZVP_DCV_TMP_FALLBACK;

    /* 避免重复叠加 bind mount */
    (void)umount2(ZVP_DCV_TARGET_PATH, MNT_DETACH);

    int fd = open(tmp_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        int err = -(errno > 0 ? errno : EIO);
        free(blob);
        zvp_logf("[lut] dcv_psf 创建临时表 %s 失败 rc=%d", tmp_path, err);
        pthread_mutex_unlock(&s_dcv_lock);
        return err;
    }
    int wrc = write_all_fd(fd, blob, ZVP_DCV_TOTAL_BYTES);
    if (wrc == 0 && fsync(fd) != 0) {
        wrc = -(errno > 0 ? errno : EIO);
    }
    if (close(fd) != 0 && wrc == 0) {
        wrc = -(errno > 0 ? errno : EIO);
    }
    free(blob);
    if (wrc != 0) {
        (void)unlink(tmp_path);
        zvp_logf("[lut] dcv_psf 写入失败 rc=%d", wrc);
        pthread_mutex_unlock(&s_dcv_lock);
        return wrc;
    }

    if (mount(tmp_path, ZVP_DCV_TARGET_PATH, NULL, MS_BIND, NULL) != 0) {
        int err = -(errno > 0 ? errno : EIO);
        (void)unlink(tmp_path);
        zvp_logf("[lut] dcv_psf bind mount 失败 rc=%d (%s -> %s)", err, tmp_path, ZVP_DCV_TARGET_PATH);
        pthread_mutex_unlock(&s_dcv_lock);
        return err;
    }

    zvp_logf("[lut] dcv_psf mode=%u 已挂载 (%s)", (unsigned)mode, tmp_path);
    pthread_mutex_unlock(&s_dcv_lock);
    return 0;
}

static int plat_remove_file(const char *path)
{
    if (!path || !path[0]) {
        return -EINVAL;
    }
    if (unlink(path) != 0 && errno != ENOENT) {
        return -(errno > 0 ? errno : EIO);
    }
    return 0;
}

int zvp_bridge_init_lut_ops(zvp_lut_platform_ops_t *out_lut_ops)
{
    if (!out_lut_ops) {
        return -1;
    }
    memset(out_lut_ops, 0, sizeof(*out_lut_ops));
    out_lut_ops->phys_read           = craw_phys_read;
    out_lut_ops->phys_write          = craw_phys_write;
    out_lut_ops->read_file           = lut_plat_read_file;
    out_lut_ops->atomic_write_file   = lut_plat_atomic_write_file;
    out_lut_ops->refresh_preview     = lut_plat_refresh_preview;
    out_lut_ops->scan_sd_bundles     = lut_plat_scan_sd_bundles;
    out_lut_ops->read_sd_file        = lut_plat_read_sd_file;
    out_lut_ops->hook_blob_data      = g_zvp_color_hook_blob;
    out_lut_ops->hook_blob_len       = ZVP_COLOR_BLOB_SIZE;
    out_lut_ops->default_bundle_data = g_zvp_zplook_default_blob;
    out_lut_ops->default_bundle_len  = G_ZVP_ZPLOOK_DEFAULT_BLOB_SIZE;
    out_lut_ops->fuji12_bundle_data  = g_zvp_zplook_fuji12_blob;
    out_lut_ops->fuji12_bundle_len   = G_ZVP_ZPLOOK_FUJI12_BLOB_SIZE;
    out_lut_ops->arri10_bundle_data  = g_zvp_zplook_arri10_blob;
    out_lut_ops->arri10_bundle_len   = G_ZVP_ZPLOOK_ARRI10_BLOB_SIZE;
    out_lut_ops->remove_file         = plat_remove_file;
    out_lut_ops->apply_yap_grain     = lut_plat_apply_yap_grain;
    out_lut_ops->apply_dcv_mode      = lut_plat_apply_dcv_mode;
    return 0;
}

typedef int (*zvp_fn_get_model_info_t)(int model_id, int info_id, void *out_list, const void *in_list);
typedef int (*zvp_fn_req_model_exec_t)(int model_id, unsigned long exec_id, void *list);
typedef void *(*zvp_fn_param_list_ctor_t)(void *self, uint32_t reserve);
typedef void *(*zvp_fn_param_list_dtor_t)(void *self);
typedef void (*zvp_fn_param_list_add_t)(void *self, unsigned long key, void *param);
typedef void *(*zvp_fn_param_list_get_t)(const void *self, unsigned long key, unsigned long type);
typedef void *(*zvp_fn_op_new_t)(size_t sz);
typedef void (*zvp_fn_cache_update_i_t)(int item_id, int val);

#define ZVP_SONY_MODEL_DISPLAY       6
#define ZVP_SONY_INFO_MANUAL_BRIGHT  10
#define ZVP_SONY_INFO_OUTDOOR_BRIGHT 11
#define ZVP_SONY_EXEC_MANUAL_BRIGHT  17u
#define ZVP_SONY_EXEC_AUTO_BRIGHT    18u
#define ZVP_SONY_EXEC_OUTDOOR_BRIGHT 44u
#define ZVP_SONY_PKEY_OUTDOOR_AUTO   0x12006010u
#define ZVP_SONY_PKEY_MANUAL_LEVEL   0x12006011u
#define ZVP_SONY_PARAM_TYPE_INT      1u
#define ZVP_SONY_CACHE_ITEM_MODE     0x3b8
#define ZVP_SONY_CACHE_ITEM_LEVEL    0x99

static struct {
    bool                     probed;
    bool                     ready;
    zvp_fn_get_model_info_t  get_model_info;
    zvp_fn_req_model_exec_t  req_model_exec;
    zvp_fn_param_list_ctor_t plist_ctor;
    zvp_fn_param_list_dtor_t plist_dtor;
    zvp_fn_param_list_add_t  plist_add;
    zvp_fn_param_list_get_t  plist_get;
    zvp_fn_op_new_t          op_new;
    zvp_fn_cache_update_i_t  cache_update_i;
} s_bright_syms;

static void *bright_find_sym(const char *sym_name, const char *fallback_so)
{
    void *p = dlsym(RTLD_DEFAULT, sym_name);
    if (p) {
        return p;
    }
    if (fallback_so) {
        void *h = dlopen(fallback_so, RTLD_NOLOAD | RTLD_LAZY);
        if (h) {
            p = dlsym(h, sym_name);
        }
    }
    return p;
}

static bool bright_ensure_syms(void)
{
    if (s_bright_syms.ready) {
        return true;
    }
    if (!s_bright_syms.get_model_info) {
        s_bright_syms.get_model_info = (zvp_fn_get_model_info_t)bright_find_sym(
            "_ZN21CmnViewModelIfWrapper12getModelInfoEiiP9ParamListPKS0_", "/usr/lib/viewUnified2.so");
    }
    if (!s_bright_syms.req_model_exec) {
        s_bright_syms.req_model_exec = (zvp_fn_req_model_exec_t)bright_find_sym(
            "_ZN21CmnViewModelIfWrapper19requestModelExecuteEimP9ParamList", "/usr/lib/viewUnified2.so");
    }
    if (!s_bright_syms.plist_ctor) {
        s_bright_syms.plist_ctor = (zvp_fn_param_list_ctor_t)bright_find_sym(
            "_ZN9ParamListC1Ej", "/usr/lib/libObj.so");
    }
    if (!s_bright_syms.plist_dtor) {
        s_bright_syms.plist_dtor = (zvp_fn_param_list_dtor_t)bright_find_sym(
            "_ZN9ParamListD1Ev", "/usr/lib/libObj.so");
    }
    if (!s_bright_syms.plist_add) {
        s_bright_syms.plist_add = (zvp_fn_param_list_add_t)bright_find_sym(
            "_ZN9ParamList3addEmP9ParamBase", "/usr/lib/libObj.so");
    }
    if (!s_bright_syms.plist_get) {
        s_bright_syms.plist_get = (zvp_fn_param_list_get_t)bright_find_sym(
            "_ZNK9ParamList3getEmm", "/usr/lib/libObj.so");
    }
    if (!s_bright_syms.op_new) {
        s_bright_syms.op_new = (zvp_fn_op_new_t)dlsym(RTLD_DEFAULT, "_Znwj");
    }
    if (!s_bright_syms.cache_update_i) {
        s_bright_syms.cache_update_i = (zvp_fn_cache_update_i_t)bright_find_sym(
            "_ZN22CmnViewCacheMgrSetSave28updateStructValAtValueChangeENS_7ITEM_IDEi", "/usr/lib/viewUnified2.so");
    }
    s_bright_syms.ready = (s_bright_syms.get_model_info != NULL &&
                           s_bright_syms.req_model_exec != NULL &&
                           s_bright_syms.plist_ctor != NULL &&
                           s_bright_syms.plist_dtor != NULL &&
                           s_bright_syms.plist_add != NULL &&
                           s_bright_syms.plist_get != NULL &&
                           s_bright_syms.op_new != NULL);
    if (!s_bright_syms.ready && !s_bright_syms.probed) {
        s_bright_syms.probed = true;
        zvp_logf("[cal_br] bright syms partial: gi=%d re=%d pc=%d pd=%d pa=%d pg=%d new=%d",
                 s_bright_syms.get_model_info != NULL,
                 s_bright_syms.req_model_exec != NULL,
                 s_bright_syms.plist_ctor != NULL,
                 s_bright_syms.plist_dtor != NULL,
                 s_bright_syms.plist_add != NULL,
                 s_bright_syms.plist_get != NULL,
                 s_bright_syms.op_new != NULL);
    }
    return s_bright_syms.ready;
}

static bool bright_query_model_int(int info_id, unsigned long key, int *out_val)
{
    if (!bright_ensure_syms() || !out_val) {
        return false;
    }
    uint32_t list_buf[8];
    memset(list_buf, 0, sizeof(list_buf));
    s_bright_syms.plist_ctor(list_buf, 0u);
    int rc = s_bright_syms.get_model_info(ZVP_SONY_MODEL_DISPLAY, info_id, list_buf, NULL);
    void *p = NULL;
    bool ok = false;
    if (rc != 0) {
        p = s_bright_syms.plist_get(list_buf, key, ZVP_SONY_PARAM_TYPE_INT);
        if (p) {
            *out_val = *(const int *)((const uint8_t *)p + 16);
            ok = true;
        }
    }
    s_bright_syms.plist_dtor(list_buf);
    if (!ok) {
        static uint32_t s_qerr_cnt = 0u;
        if (s_qerr_cnt < 6u) {
            s_qerr_cnt++;
            zvp_logf("[cal_br] query info=%d key=0x%lx rc=%d p=%p", info_id, key, rc, p);
        }
    }
    return ok;
}

static int bright_exec_model_int(unsigned long exec_id, int sample_info_id,
                                 unsigned long key, int val)
{
    if (!bright_ensure_syms()) {
        return -ENOSYS;
    }

    /* 通过只读 getModelInfo 获取原生 ParamInt 样本并克隆，避免硬编码未导出 vtable 偏移 */
    uint32_t sample_list[8];
    memset(sample_list, 0, sizeof(sample_list));
    s_bright_syms.plist_ctor(sample_list, 0u);
    void *cloned = NULL;
    if (s_bright_syms.get_model_info(ZVP_SONY_MODEL_DISPLAY, sample_info_id, sample_list, NULL) != 0) {
        void *sample = s_bright_syms.plist_get(sample_list, key, ZVP_SONY_PARAM_TYPE_INT);
        if (sample && *(void **)sample) {
            typedef void *(*fn_clone_t)(const void *);
            void **vptr = *(void ***)sample;
            fn_clone_t clone_fn = (fn_clone_t)vptr[0];
            if (clone_fn) {
                cloned = clone_fn(sample);
            }
        }
    }
    s_bright_syms.plist_dtor(sample_list);
    if (!cloned) {
        return -EIO;
    }

    *(int *)((uint8_t *)cloned + 16) = val;
    void *exec_list = s_bright_syms.op_new(20u);
    if (!exec_list) {
        typedef void (*fn_dtor_del_t)(void *);
        void **vptr = *(void ***)cloned;
        if (vptr && vptr[2]) {
            ((fn_dtor_del_t)vptr[2])(cloned);
        }
        return -ENOMEM;
    }
    s_bright_syms.plist_ctor(exec_list, 0u);
    s_bright_syms.plist_add(exec_list, key, cloned);
    /* requestModelExecute 接管 heap ParamList 生命周期，此处不得再行释放 */
    int rc = s_bright_syms.req_model_exec(ZVP_SONY_MODEL_DISPLAY, exec_id, exec_list);
    return (rc != 0) ? 0 : -EIO;
}

static int cal_get_bright_level(uint8_t *out_level)
{
    if (!out_level) {
        return -EINVAL;
    }
    int outdoor = 0;
    if (bright_query_model_int(ZVP_SONY_INFO_OUTDOOR_BRIGHT, ZVP_SONY_PKEY_OUTDOOR_AUTO, &outdoor) &&
        outdoor != 0) {
        *out_level = (uint8_t)ZVP_CAL_BRIGHT_SUNNY;
        return 0;
    }
    int manual = -1;
    if (bright_query_model_int(ZVP_SONY_INFO_MANUAL_BRIGHT, ZVP_SONY_PKEY_MANUAL_LEVEL, &manual) &&
        manual >= 0 && manual <= 4) {
        *out_level = (uint8_t)manual;
        return 0;
    }
    return -EIO;
}

static int cal_set_bright_level(uint8_t level)
{
    if (level >= ZVP_CAL_BRIGHT_COUNT) {
        return -EINVAL;
    }
    int rc;
    if (level == ZVP_CAL_BRIGHT_SUNNY) {
        rc = bright_exec_model_int(ZVP_SONY_EXEC_AUTO_BRIGHT, ZVP_SONY_INFO_OUTDOOR_BRIGHT,
                                   ZVP_SONY_PKEY_OUTDOOR_AUTO, 0);
        if (rc != 0) {
            return rc;
        }
        rc = bright_exec_model_int(ZVP_SONY_EXEC_OUTDOOR_BRIGHT, ZVP_SONY_INFO_OUTDOOR_BRIGHT,
                                   ZVP_SONY_PKEY_OUTDOOR_AUTO, 1);
        if (rc != 0) {
            return rc;
        }
        if (s_bright_syms.cache_update_i) {
            s_bright_syms.cache_update_i(ZVP_SONY_CACHE_ITEM_MODE, 2);
        }
        return 0;
    }

    rc = bright_exec_model_int(ZVP_SONY_EXEC_MANUAL_BRIGHT, ZVP_SONY_INFO_MANUAL_BRIGHT,
                               ZVP_SONY_PKEY_MANUAL_LEVEL, (int)level);
    if (rc != 0) {
        return rc;
    }
    rc = bright_exec_model_int(ZVP_SONY_EXEC_AUTO_BRIGHT, ZVP_SONY_INFO_OUTDOOR_BRIGHT,
                               ZVP_SONY_PKEY_OUTDOOR_AUTO, 0);
    if (rc != 0) {
        return rc;
    }
    rc = bright_exec_model_int(ZVP_SONY_EXEC_OUTDOOR_BRIGHT, ZVP_SONY_INFO_OUTDOOR_BRIGHT,
                               ZVP_SONY_PKEY_OUTDOOR_AUTO, 0);
    if (rc != 0) {
        return rc;
    }
    if (s_bright_syms.cache_update_i) {
        s_bright_syms.cache_update_i(ZVP_SONY_CACHE_ITEM_MODE, 1);
        s_bright_syms.cache_update_i(ZVP_SONY_CACHE_ITEM_LEVEL, 3 + (int)level);
    }
    return 0;
}

int zvp_bridge_init_color_cal_ops(zvp_color_cal_platform_ops_t *out_ops)
{
    if (!out_ops) {
        return -1;
    }
    memset(out_ops, 0, sizeof(*out_ops));
    out_ops->phys_read         = craw_phys_read;
    out_ops->phys_write        = craw_phys_write;
    out_ops->read_file         = lut_plat_read_file;
    out_ops->atomic_write_file = lut_plat_atomic_write_file;
    out_ops->remove_file       = plat_remove_file;
    out_ops->get_bright_level  = cal_get_bright_level;
    out_ops->set_bright_level  = cal_set_bright_level;
    return 0;
}

int zvp_bridge_init_menu_touch_ops(zvp_menu_touch_ops_t *out_ops)
{
    if (!out_ops) {
        return -1;
    }
    memset(out_ops, 0, sizeof(*out_ops));
    out_ops->find_module_base = plat_find_module_base;
    out_ops->read_mem         = plat_read_mem;
    out_ops->write_mem        = plat_write_mem;
    out_ops->should_handle_fn = zvp_runtime_should_handle_native_touch;
    return 0;
}

int zvp_bridge_init_hires_ops(zvp_hires_platform_ops_t *out_ops)
{
    if (!out_ops) {
        return -1;
    }
    memset(out_ops, 0, sizeof(*out_ops));
    out_ops->phys_read  = craw_phys_read;
    out_ops->phys_write = craw_phys_write;
    return 0;
}

typedef int   (*zvp_fn_mwrap_bk_read_t)(int bkid, void *buf);
typedef int   (*zvp_fn_mwrap_bk_write_t)(int bkid, const void *buf);
typedef int   (*zvp_fn_bkup_read_t)(int bkid, void *buf);
typedef int   (*zvp_fn_bkup_write_t)(int bkid, const void *buf);
typedef void *(*zvp_fn_wrap_util_ctor_t)(void *self);
typedef void *(*zvp_fn_wrap_util_dtor_t)(void *self);
typedef int   (*zvp_fn_wrap_util_is_rec_t)(void *self, void *view_product);
typedef void *(*zvp_fn_tree_get_inst_t)(void);
typedef int   (*zvp_fn_tree_is_mr_t)(void *self);

#define ZVP_BKID_MV_TV_SYS       0x010704FD
#define ZVP_BKID_MV_FMT_MAIN     0x01070087
#define ZVP_BKID_MV_FMT_SPEC     0x01071452
#define ZVP_BKID_MV_SZ           0x01070CA0
#define ZVP_BKID_MV_REC_SPEC_4K  0x01071454
#define ZVP_BKID_MV_REC_SPEC_HD  0x01071455
#define ZVP_BKID_MV_4K_FPS_PRI   0x01071459
#define ZVP_BKID_MV_4K_FPS_SEC   0x01070CD9
#define ZVP_BKID_MV_HD_FPS_PRI   0x01071469
#define ZVP_BKID_MV_HD_FPS_SEC   0x01071468

static struct {
    bool                    probed;
    bool                    ready;
    zvp_fn_mwrap_bk_read_t  mwrap_bk_read;
    zvp_fn_mwrap_bk_write_t mwrap_bk_write;
    zvp_fn_bkup_read_t      bkup_read;
    zvp_fn_bkup_write_t     bkup_write;
    zvp_fn_wrap_util_ctor_t wrap_ctor;
    zvp_fn_wrap_util_dtor_t wrap_dtor;
    zvp_fn_wrap_util_is_rec_t is_rec;
    zvp_fn_tree_get_inst_t  tree_inst;
    zvp_fn_tree_is_mr_t     tree_is_mr;
} s_movie_syms;

typedef struct {
    uint32_t bkid;
    uint16_t cache_item_id;
    bool     non_mr_only;
} zvp_movie_bk_desc_t;

typedef struct {
    uint32_t bkid;
    uint16_t cache_item_id;
    uint8_t  val;
    bool     non_mr_only;
} zvp_movie_bk_entry_t;

/* 索尼录制格式与设置全量 Backup 描述表（用于原厂快照与安全还原） */
static const zvp_movie_bk_desc_t k_movie_bk_desc[] = {
    { 0x01070087u, 0x03A3u, false }, /* fmt_main: 9=XAVC S */
    { 0x01071452u, 0x016Cu, true  }, /* fmt_spec: 11=4K, 10=HD */
    { 0x01071459u, 0x03AFu, false }, /* 4K fps/rate primary */
    { 0x01070CD9u, 0x018Cu, false }, /* 4K fps/rate secondary */
    { 0x01071469u, 0x0182u, false }, /* HD fps/rate primary */
    { 0x01071468u, 0x0183u, false }, /* HD fps/rate secondary */
    { 0x01070C9Eu, 0x0184u, false }, /* active fps/rate primary */
    { 0x01070C9Au, 0x0185u, false }, /* active fps/rate secondary */
    { 0x01070C9Cu, 0x0186u, false }, /* stream flags */
    { 0x01070C98u, 0x0187u, false },
    { 0x01070C96u, 0x0188u, false },
    { 0x01070CA0u, 0x0189u, false }, /* size: 4=4K, 0=1080p */
    { 0x0107119Du, 0x018Au, false }, /* proxy/sub flag */
    { 0x010709C6u, 0x0074u, false },
    { 0x01071454u, 0x018Du, true  }, /* 4K rec spec */
    { 0x01071455u, 0x018Bu, true  }, /* HD rec spec */
    { 0x010714B4u, 0x0172u, true  }, /* HD sub spec */
};

#define ZVP_MOVIE_SNAP_CNT (sizeof(k_movie_bk_desc) / sizeof(k_movie_bk_desc[0]))
static bool    s_movie_orig_captured = false;
static uint8_t s_movie_orig_vals[ZVP_MOVIE_SNAP_CNT];
static bool    s_movie_orig_valid[ZVP_MOVIE_SNAP_CNT];

static bool movie_ensure_syms(void)
{
    if (s_movie_syms.ready) {
        return true;
    }
    (void)bright_ensure_syms();
    if (!s_movie_syms.mwrap_bk_read) {
        s_movie_syms.mwrap_bk_read = (zvp_fn_mwrap_bk_read_t)bright_find_sym(
            "_ZN21CmnViewModelIfWrapper10backupReadEiPv", "/usr/lib/viewUnified2.so");
    }
    if (!s_movie_syms.mwrap_bk_write) {
        s_movie_syms.mwrap_bk_write = (zvp_fn_mwrap_bk_write_t)bright_find_sym(
            "_ZN21CmnViewModelIfWrapper11backupWriteEiPKv", "/usr/lib/viewUnified2.so");
    }
    if (!s_movie_syms.bkup_read) {
        s_movie_syms.bkup_read = (zvp_fn_bkup_read_t)bright_find_sym(
            "_ZN13BackupManager9Bkup_ReadEiPv", "/usr/lib/libObj.so");
    }
    if (!s_movie_syms.bkup_write) {
        s_movie_syms.bkup_write = (zvp_fn_bkup_write_t)bright_find_sym(
            "_ZN13BackupManager10Bkup_WriteEiPKv", "/usr/lib/libObj.so");
    }
    if (!s_movie_syms.wrap_ctor) {
        s_movie_syms.wrap_ctor = (zvp_fn_wrap_util_ctor_t)bright_find_sym(
            "_ZN18WrapperSettingUtilC1Ev", "/usr/lib/viewUnified2.so");
    }
    if (!s_movie_syms.wrap_dtor) {
        s_movie_syms.wrap_dtor = (zvp_fn_wrap_util_dtor_t)bright_find_sym(
            "_ZN18WrapperSettingUtilD1Ev", "/usr/lib/viewUnified2.so");
    }
    if (!s_movie_syms.is_rec) {
        s_movie_syms.is_rec = (zvp_fn_wrap_util_is_rec_t)bright_find_sym(
            "_ZN18WrapperSettingUtil16isMovieRecordingEP15ViewBaseProduct", "/usr/lib/viewUnified2.so");
    }
    if (!s_movie_syms.tree_inst) {
        s_movie_syms.tree_inst = (zvp_fn_tree_get_inst_t)bright_find_sym(
            "_ZN17CmnModelAndTreeId11getInstanceEv", "/usr/lib/viewUnified2.so");
    }
    if (!s_movie_syms.tree_is_mr) {
        s_movie_syms.tree_is_mr = (zvp_fn_tree_is_mr_t)bright_find_sym(
            "_ZN17CmnModelAndTreeId8isModeMREv", "/usr/lib/viewUnified2.so");
    }
    s_movie_syms.ready = (s_movie_syms.mwrap_bk_read != NULL &&
                          s_movie_syms.mwrap_bk_write != NULL &&
                          s_movie_syms.bkup_read != NULL &&
                          s_movie_syms.bkup_write != NULL);
    if (!s_movie_syms.ready && !s_movie_syms.probed) {
        s_movie_syms.probed = true;
        zvp_logf("[movie_sync] syms partial: mr=%d mw=%d br=%d bw=%d cu=%d",
                 s_movie_syms.mwrap_bk_read != NULL,
                 s_movie_syms.mwrap_bk_write != NULL,
                 s_movie_syms.bkup_read != NULL,
                 s_movie_syms.bkup_write != NULL,
                 s_bright_syms.cache_update_i != NULL);
    }
    return s_movie_syms.ready;
}

static bool movie_is_recording(void)
{
    if (!s_movie_syms.wrap_ctor || !s_movie_syms.wrap_dtor || !s_movie_syms.is_rec) {
        return false;
    }
    uint8_t util_buf[32];
    memset(util_buf, 0, sizeof(util_buf));
    s_movie_syms.wrap_ctor(util_buf);
    int rec = s_movie_syms.is_rec(util_buf, NULL);
    s_movie_syms.wrap_dtor(util_buf);
    return rec != 0;
}

static bool movie_is_mr_mode(void)
{
    if (!s_movie_syms.tree_inst || !s_movie_syms.tree_is_mr) {
        return false;
    }
    void *inst = s_movie_syms.tree_inst();
    return inst ? (s_movie_syms.tree_is_mr(inst) != 0) : false;
}

static bool movie_read_u8(uint32_t bkid, bool non_mr_only, uint8_t *out_val)
{
    if (!out_val) return false;
    uint32_t tmp = 0u;
    int rc = non_mr_only ? s_movie_syms.bkup_read((int)bkid, &tmp)
                         : s_movie_syms.mwrap_bk_read((int)bkid, &tmp);
    *out_val = (uint8_t)(tmp & 0xFFu);
    return rc == 0;
}

static int movie_write_entry(uint32_t bkid, uint16_t cache_item_id, uint8_t val, bool non_mr_only, bool is_mr)
{
    if (non_mr_only && is_mr) {
        return 0;
    }
    uint32_t tmp = (uint32_t)val;
    int rc = non_mr_only ? s_movie_syms.bkup_write((int)bkid, &tmp)
                         : s_movie_syms.mwrap_bk_write((int)bkid, &tmp);
    if (s_bright_syms.cache_update_i && cache_item_id != 0u) {
        s_bright_syms.cache_update_i((int)cache_item_id, (int)val);
    }
    /* Bkup_Write 与 backupWrite 在非 MR 下均写同区：写后立即回读验证确保真生效 */
    uint8_t rb = 0u;
    if (!movie_read_u8(bkid, non_mr_only, &rb) || rb != val) {
        zvp_logf("[movie_sync] verify fail bkid=0x%08x want=%u got=%u rc=%d",
                 (unsigned)bkid, (unsigned)val, (unsigned)rb, rc);
        return -EIO;
    }
    return 0;
}

static void movie_capture_orig_snapshot(void)
{
    if (s_movie_orig_captured) {
        return;
    }
    for (size_t i = 0; i < ZVP_MOVIE_SNAP_CNT; ++i) {
        uint8_t v = 0u;
        s_movie_orig_valid[i] = movie_read_u8(k_movie_bk_desc[i].bkid, k_movie_bk_desc[i].non_mr_only, &v);
        s_movie_orig_vals[i] = v;
    }
    s_movie_orig_captured = true;
    zvp_logf("[movie_sync] orig snapshot: fmt=%u spec52=%u sz=%u 4k=%u/%u/%u hd=%u/%u/%u",
             (unsigned)s_movie_orig_vals[0], (unsigned)s_movie_orig_vals[1], (unsigned)s_movie_orig_vals[11],
             (unsigned)s_movie_orig_vals[2], (unsigned)s_movie_orig_vals[3], (unsigned)s_movie_orig_vals[14],
             (unsigned)s_movie_orig_vals[4], (unsigned)s_movie_orig_vals[5], (unsigned)s_movie_orig_vals[15]);
}

static bool movie_already_at_spec(zvp_movie_spec_t spec, bool is_mr)
{
    uint8_t fmt = 0u, sz = 0u, sp52 = 0u;
    if (!movie_read_u8(ZVP_BKID_MV_FMT_MAIN, false, &fmt) ||
        !movie_read_u8(ZVP_BKID_MV_SZ, false, &sz)) {
        return false;
    }
    if (fmt != 9u) {
        return false;
    }
    if (spec == ZVP_MOVIE_SPEC_4K_30P) {
        uint8_t p4k = 0u, s4k = 0u, r54 = 0u;
        if (sz != 4u) return false;
        if (!is_mr && (!movie_read_u8(ZVP_BKID_MV_FMT_SPEC, true, &sp52) || sp52 != 11u)) return false;
        if (!movie_read_u8(ZVP_BKID_MV_4K_FPS_PRI, false, &p4k) || p4k != 14u) return false;
        if (!movie_read_u8(ZVP_BKID_MV_4K_FPS_SEC, false, &s4k) || s4k != 2u) return false;
        if (!is_mr && (!movie_read_u8(ZVP_BKID_MV_REC_SPEC_4K, true, &r54) || r54 != 14u)) return false;
        return true;
    }
    if (spec == ZVP_MOVIE_SPEC_HD_24P || spec == ZVP_MOVIE_SPEC_HD_30P) {
        uint8_t want_sl = (spec == ZVP_MOVIE_SPEC_HD_24P) ? 3u : 2u;
        uint8_t want_r55 = (spec == ZVP_MOVIE_SPEC_HD_24P) ? 2u : 1u;
        uint8_t phd = 0u, shd = 0u, r55 = 0u;
        if (sz != 0u) return false;
        if (!is_mr && (!movie_read_u8(ZVP_BKID_MV_FMT_SPEC, true, &sp52) || sp52 != 10u)) return false;
        if (!movie_read_u8(ZVP_BKID_MV_HD_FPS_PRI, false, &phd) || phd != 10u) return false;
        if (!movie_read_u8(ZVP_BKID_MV_HD_FPS_SEC, false, &shd) || shd != want_sl) return false;
        if (!is_mr && (!movie_read_u8(ZVP_BKID_MV_REC_SPEC_HD, true, &r55) || r55 != want_r55)) return false;
        return true;
    }
    return false;
}

int zvp_bridge_sync_movie_rec_preset(zvp_movie_spec_t spec)
{
    if (spec == ZVP_MOVIE_SPEC_STOCK) {
        return zvp_bridge_restore_movie_rec_snapshot();
    }
    if (spec < ZVP_MOVIE_SPEC_4K_30P || spec > ZVP_MOVIE_SPEC_HD_30P) {
        return -EINVAL;
    }
    if (!movie_ensure_syms()) {
        return -ENOSYS;
    }
    if (movie_is_recording()) {
        zvp_logf("[movie_sync] skip spec=%u: camera is recording", (unsigned)spec);
        return -EBUSY;
    }

    movie_capture_orig_snapshot();

    uint8_t tv_sys = 0u;
    (void)movie_read_u8(ZVP_BKID_MV_TV_SYS, true, &tv_sys);
    bool is_ntsc = (tv_sys == 1u);
    bool is_mr   = movie_is_mr_mode();

    if (movie_already_at_spec(spec, is_mr)) {
        zvp_logf("[movie_sync] already matched spec=%u (%s, mr=%d)",
                 (unsigned)spec, is_ntsc ? "NTSC" : "PAL", is_mr ? 1 : 0);
        return 0;
    }

    static const zvp_movie_bk_entry_t k_4k_30p_tbl[] = {
        { 0x01070087u, 0x03A3u, 9u,  false },
        { 0x01071452u, 0x016Cu, 11u, true  },
        { 0x01071459u, 0x03AFu, 14u, false },
        { 0x01070CD9u, 0x018Cu, 2u,  false },
        { 0x01070C9Eu, 0x0184u, 14u, false },
        { 0x01070C9Au, 0x0185u, 2u,  false },
        { 0x01070C9Cu, 0x0186u, 6u,  false },
        { 0x01070C98u, 0x0187u, 1u,  false },
        { 0x01070C96u, 0x0188u, 1u,  false },
        { 0x01070CA0u, 0x0189u, 4u,  false },
        { 0x0107119Du, 0x018Au, 0u,  false },
        { 0x010709C6u, 0x0074u, 0u,  false },
        { 0x01071454u, 0x018Du, 14u, true  },
    };
    const uint8_t hd_sl  = (spec == ZVP_MOVIE_SPEC_HD_24P) ? 3u : 2u;
    const uint8_t hd_r55 = (spec == ZVP_MOVIE_SPEC_HD_24P) ? 2u : 1u;
    const zvp_movie_bk_entry_t k_hd_tbl[] = {
        { 0x01070087u, 0x03A3u, 9u,     false },
        { 0x01071452u, 0x016Cu, 10u,    true  },
        { 0x01071469u, 0x0182u, 10u,    false },
        { 0x01071468u, 0x0183u, hd_sl,  false },
        { 0x01070C9Eu, 0x0184u, 10u,    false },
        { 0x01070C9Au, 0x0185u, hd_sl,  false },
        { 0x01070C9Cu, 0x0186u, 1u,     false },
        { 0x01070C98u, 0x0187u, 1u,     false },
        { 0x01070C96u, 0x0188u, 1u,     false },
        { 0x01070CA0u, 0x0189u, 0u,     false },
        { 0x0107119Du, 0x018Au, 0u,     false },
        { 0x010709C6u, 0x0074u, 0u,     false },
        { 0x01071455u, 0x018Bu, hd_r55, true  },
        { 0x010714B4u, 0x0172u, 0u,     true  },
    };

    const zvp_movie_bk_entry_t *tbl = (spec == ZVP_MOVIE_SPEC_4K_30P) ? k_4k_30p_tbl : k_hd_tbl;
    size_t count = (spec == ZVP_MOVIE_SPEC_4K_30P) ? (sizeof(k_4k_30p_tbl) / sizeof(k_4k_30p_tbl[0]))
                                                   : (sizeof(k_hd_tbl) / sizeof(k_hd_tbl[0]));
    int last_err = 0;
    for (size_t i = 0; i < count; ++i) {
        int wrc = movie_write_entry(tbl[i].bkid, tbl[i].cache_item_id, tbl[i].val, tbl[i].non_mr_only, is_mr);
        if (wrc != 0 && last_err == 0) {
            last_err = wrc;
        }
    }
    zvp_logf("[movie_sync] switched spec=%u (%s, mr=%d, cu=%d) rc=%d",
             (unsigned)spec, is_ntsc ? "NTSC" : "PAL", is_mr ? 1 : 0,
             s_bright_syms.cache_update_i != NULL, last_err);
    return last_err;
}

int zvp_bridge_restore_movie_rec_snapshot(void)
{
    if (!s_movie_orig_captured) {
        return 0;
    }
    if (!movie_ensure_syms()) {
        return -ENOSYS;
    }
    if (movie_is_recording()) {
        zvp_logf("[movie_sync] skip restore: camera is recording");
        return -EBUSY;
    }
    bool is_mr = movie_is_mr_mode();
    int last_err = 0;
    for (size_t i = 0; i < ZVP_MOVIE_SNAP_CNT; ++i) {
        if (!s_movie_orig_valid[i]) {
            continue;
        }
        int wrc = movie_write_entry(k_movie_bk_desc[i].bkid,
                                    k_movie_bk_desc[i].cache_item_id,
                                    s_movie_orig_vals[i],
                                    k_movie_bk_desc[i].non_mr_only,
                                    is_mr);
        if (wrc != 0 && last_err == 0) {
            last_err = wrc;
        }
    }
    if (last_err == 0) {
        s_movie_orig_captured = false;
    }
    zvp_logf("[movie_sync] restored orig snapshot (mr=%d) rc=%d", is_mr ? 1 : 0, last_err);
    return last_err;
}

int zvp_bridge_init_opengate_ops(zvp_opengate_platform_ops_t *out_ops)
{
    if (!out_ops) {
        return -1;
    }
    memset(out_ops, 0, sizeof(*out_ops));
    out_ops->phys_read  = craw_phys_read;
    out_ops->phys_write = craw_phys_write;
    return 0;
}
