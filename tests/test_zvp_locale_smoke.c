#include "zvp_core.h"
#include "zvp_aspect.h"
#include "zvp_color_cal.h"
#include "zvp_craw.h"
#include "zvp_hires.h"
#include "zvp_opengate.h"
#include "zvp_lut.h"
#include "zvp_zplook_builtins.h"
#include "zvp_palette.h"
#include "zvp_i18n.h"
#include "zvp_sound.h"

#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static bool has_cjk_utf8(const char *s)
{
    if (!s) return false;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        if (p[0] >= 0xE4u && p[0] <= 0xE9u && p[1] >= 0x80u && p[2] >= 0x80u) {
            return true;
        }
        p++;
    }
    return false;
}

int main(void)
{
    /* 1. Aspect */
    assert(!has_cjk_utf8(zvp_aspect_style_name(ZVP_ASPECT_STYLE_DIM_45)));
    assert(!has_cjk_utf8(zvp_aspect_guide_name(ZVP_ASPECT_GUIDE_THIRDS)));
    assert(!has_cjk_utf8(zvp_aspect_par_mode_name(ZVP_ASPECT_PAR_AUTO)));
    size_t acnt = 0u;
    const zvp_aspect_preset_t *ap = zvp_aspect_get_presets(&acnt);
    assert(acnt == ZVP_ASPECT_PRESET_COUNT);
    for (size_t i = 0; i < acnt; ++i) {
        assert(!has_cjk_utf8(ap[i].desc));
    }

    /* 2. Color Cal */
    zvp_color_cal_ctx_t cal;
    zvp_color_cal_init(&cal, NULL);
    assert(!has_cjk_utf8(cal.last_msg));
    for (uint32_t i = 0u; i < ZVP_CAL_PRESET_COUNT; ++i) {
        const zvp_cal_preset_info_t *pi = zvp_cal_get_preset(i);
        assert(pi != NULL);
        assert(!has_cjk_utf8(pi->name));
        assert(!has_cjk_utf8(pi->short_name));
    }

    /* 3. WiFi 5G & Recovery */
    zvp_wifi5g_ctx_t wifi;
    zvp_wifi5g_init(&wifi, NULL);
#ifdef ZVP_LANG_VI
    assert(strcmp(wifi.last_msg, "Chờ (2.4GHz gốc)") == 0);
#else
    assert(strcmp(wifi.last_msg, "Standby (Stock 2.4GHz)") == 0);
#endif
    assert(!has_cjk_utf8(wifi.last_msg));

    zvp_recovery_ctx_t rec;
    zvp_recovery_init(&rec);
    assert(!has_cjk_utf8(rec.status_text));

    /* 4. Sound */
    zvp_sound_mgr_t sm;
    zvp_sound_init(&sm);
    snprintf(sm.override_dir, sizeof(sm.override_dir), "/tmp/nonexistent_zvp_en_dir");
    zvp_sound_scan(&sm);
    assert(sm.count >= 2u);
    assert(strcmp(sm.items[0].name, ZVP_TR("", "Built-in: Suha", "Có sẵn: Suha")) == 0);
    assert(strcmp(sm.items[1].name, ZVP_TR("", "Built-in: BurstKing", "Có sẵn: BurstKing")) == 0);
    assert(!has_cjk_utf8(sm.last_source_label));

    /* 5. LUT */
    zvp_lut_ctx_t lut;
    zvp_lut_platform_ops_t lops;
    memset(&lops, 0, sizeof(lops));
    lops.default_bundle_data = g_zvp_zplook_default_blob;
    lops.default_bundle_len = G_ZVP_ZPLOOK_DEFAULT_BLOB_SIZE;
    lops.fuji12_bundle_data = g_zvp_zplook_fuji12_blob;
    lops.fuji12_bundle_len = G_ZVP_ZPLOOK_FUJI12_BLOB_SIZE;
    lops.arri10_bundle_data = g_zvp_zplook_arri10_blob;
    lops.arri10_bundle_len = G_ZVP_ZPLOOK_ARRI10_BLOB_SIZE;
    zvp_lut_init(&lut, &lops);
    assert(strcmp(lut.look_names[0], ZVP_TR("", "Filter OFF (Stock)", "Tắt lọc (màu gốc)")) == 0);
    assert(!has_cjk_utf8(lut.last_msg));
    assert(zvp_lut_load_bundle_and_cfg(&lut) == 0);
    assert(!has_cjk_utf8(lut.last_msg));

    zvp_lut_sd_item_t sd_items[8];
    uint32_t sd_cnt = 0u;
    zvp_lut_scan_sd_bundles(&lut, sd_items, 8u, &sd_cnt);
    assert(sd_cnt >= 3u);
    for (uint32_t i = 0u; i < sd_cnt; ++i) {
        assert(!has_cjk_utf8(sd_items[i].name));
    }

    /* 6. cRAW & HiRes */
    zvp_craw_ctx_t craw;
    zvp_craw_init(&craw, NULL);
    assert(strcmp(craw.status_msg, ZVP_TR("", "OFF (Safe Bypass)", "Tắt (chế độ an toàn)")) == 0);
    assert(!has_cjk_utf8(craw.status_msg));

    zvp_hires_ctx_t hires;
    zvp_hires_init(&hires, NULL);
    assert(!has_cjk_utf8(hires.status_msg));

    zvp_opengate_ctx_t opengate;
    zvp_opengate_init(&opengate, NULL);
    assert(!has_cjk_utf8(opengate.status_msg));
    assert(zvp_opengate_set_mode(&opengate, ZVP_OPENGATE_MODE_51K_32) < 0);
    assert(!has_cjk_utf8(opengate.status_msg));

    assert(strcmp(zvp_zoom_func_label(ZVP_ZOOM_FUNC_WB, ZVP_LABEL_VI), "Cân bằng trắng") == 0);
    assert(strcmp(zvp_zoom_func_label(ZVP_ZOOM_FUNC_STOCK, ZVP_LABEL_EN), "Stock (Zoom)") == 0);

    /* 7. Palette & UI i18n check */
    zvp_palette_ctx_t pal;
    zvp_palette_init(&pal);
    assert(!pal.enabled && pal.mode == ZVP_PALETTE_MODE_STYLE);
    assert(!has_cjk_utf8(ZVP_TR("取景调色盘悬浮窗", "Live Color Pad", "Bảng chỉnh màu")));
    assert(!has_cjk_utf8(ZVP_TR("调色盘", "Style", "Tông")));
    assert(!has_cjk_utf8(ZVP_TR("白平衡", "WB", "WB")));
    assert(!has_cjk_utf8(ZVP_TR("原厂", "Stock", "Gốc")));

    printf("[PASS] locale smoke tests passed\n");
    return 0;
}
