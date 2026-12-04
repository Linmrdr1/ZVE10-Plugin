#include "zvp_hires.h"
#include "zvp_i18n.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

/* 11 个已在 ZV-E10 2.03 av-cam.bin (ORIL v4, DATA VA=0x64560700) 逐字节核对的补丁位点，
 * 所有位点均位于单 4KiB 物理页内部，不跨页。 */
static const zvp_hires_site_t k_hires_sites[ZVP_HIRES_SITE_COUNT] = {
    /* 0. SSYC 0x2d7 4K 缓冲表 comp=1 -> comp=0（保持 7.92MiB 池大小） */
    {
        0x03E934C4u, 4u,
        { 0x01u, 0x00u, 0x00u, 0x00u },
        { 0x00u, 0x00u, 0x00u, 0x00u }
    },
    /* 1. VFX 传输格式 1（压缩 4:2:0 -> 未压缩 UYVY 4:2:2） */
    {
        0x0395AED2u, 6u,
        { 0x04u, 0x22u, 0x12u, 0x92u, 0x03u, 0x32u },
        { 0x06u, 0x22u, 0x12u, 0x92u, 0x01u, 0x32u }
    },
    /* 2. VFX 传输格式 2（压缩 4:2:0 -> 未压缩 UYVY 4:2:2） */
    {
        0x0395AFECu, 6u,
        { 0x04u, 0x22u, 0x24u, 0x92u, 0x03u, 0x32u },
        { 0x06u, 0x22u, 0x24u, 0x92u, 0x01u, 0x32u }
    },
    /* 3. Sequence_Movie APL0 旁路（将 [r4, #0xe60] 置 1，触发原厂 1920x1080 自动钳位） */
    {
        0x039253ACu, 8u,
        { 0x01u, 0x3Bu, 0x04u, 0x2Bu, 0x1Au, 0xD8u, 0xE6u, 0x4Bu },
        { 0x00u, 0x2Bu, 0x1Bu, 0xD0u, 0x01u, 0x23u, 0x17u, 0xE0u }
    },
    /* 4. IMOLA input_image_chroma: 0 (4:2:0) -> 1 (交错 UYVY 4:2:2) */
    {
        0x0368C976u, 2u,
        { 0x00u, 0x23u },
        { 0x01u, 0x23u }
    },
    /* 5. IMOLA InputBufferWidth: 未压缩 UYVY 时自动翻倍 (1920 -> 3840) */
    {
        0x039FA568u, 26u,
        { 0x84u, 0xF8u, 0x20u, 0x60u, 0x84u, 0xF8u, 0x21u, 0x60u,
          0xE3u, 0x61u, 0x02u, 0x23u, 0x84u, 0xF8u, 0x22u, 0x60u,
          0x84u, 0xF8u, 0x23u, 0x30u, 0xD5u, 0xF8u, 0xB0u, 0x77u,
          0x00u, 0x2Fu },
        { 0x26u, 0x62u, 0xD5u, 0xF8u, 0xB0u, 0x77u, 0x00u, 0x2Fu,
          0x08u, 0xBFu, 0x5Bu, 0x00u, 0xE3u, 0x61u, 0x02u, 0x23u,
          0x84u, 0xF8u, 0x23u, 0x30u, 0x00u, 0x2Fu, 0x00u, 0xBFu,
          0x00u, 0xBFu }
    },
    /* 6. config_start_param_avc row 0 (4K 29.97p 100M) +0x25: High@L5.1 4:2:0 8-bit -> High422@L5.1 10-bit */
    {
        0x03E8A645u, 6u,
        { 0x64u, 0x33u, 0x01u, 0x00u, 0x05u, 0x07u },
        { 0x7Au, 0x33u, 0x02u, 0x01u, 0x04u, 0x06u }
    },
    /* 7. config_start_param_avc row 0 +0x38: target 97.0M -> 145.5M (实录 ~147M) */
    {
        0x03E8A658u, 4u,
        { 0x68u, 0x20u, 0x17u, 0x00u },
        { 0x9Cu, 0xB0u, 0x22u, 0x00u }
    },
    /* 8. config_start_param_avc row 0 +0x40: peak 100M -> 150M */
    {
        0x03E8A660u, 4u,
        { 0xAEu, 0x2Fu, 0x00u, 0x00u },
        { 0x85u, 0x47u, 0x00u, 0x00u }
    },
    /* 9. config_start_param_avc row 0 +0x48: CPB 104M -> 156M */
    {
        0x03E8A668u, 4u,
        { 0x74u, 0x19u, 0x03u, 0x00u },
        { 0x2Eu, 0xA6u, 0x04u, 0x00u }
    },
    /* 10. 第二张 AVC 副表 row 0 +0x1d (4K 29.97p 100M): 4:2:0 8-bit -> 4:2:2 10-bit */
    {
        0x03E8EFC0u, 6u,
        { 0x00u, 0x01u, 0x01u, 0x03u, 0x05u, 0x07u },
        { 0x01u, 0x02u, 0x01u, 0x03u, 0x04u, 0x06u }
    }
};

/* 200M 档位下位点 7/8/9 (target=194M / peak=200M / CPB=208M) 字节 */
static const uint8_t k_rate200m_site7[4] = { 0x11u, 0x41u, 0x2Eu, 0x00u };
static const uint8_t k_rate200m_site8[4] = { 0x5Du, 0x5Fu, 0x00u, 0x00u };
static const uint8_t k_rate200m_site9[4] = { 0xE9u, 0x32u, 0x06u, 0x00u };

/* 8-bit 4:2:2 (High 4:2:2 @ L5.1, BitDepth=0, EbcModeLD=5, EbcModeCD=7) 位点 6 与位点 10 字节 */
static const uint8_t k_8b422_site6[6]  = { 0x7Au, 0x33u, 0x02u, 0x00u, 0x05u, 0x07u };
static const uint8_t k_8b422_site10[6] = { 0x00u, 0x02u, 0x01u, 0x03u, 0x05u, 0x07u };

static const uint8_t *hires_rate200m_bytes(uint32_t idx)
{
    if (idx == 7u) return k_rate200m_site7;
    if (idx == 8u) return k_rate200m_site8;
    if (idx == 9u) return k_rate200m_site9;
    return NULL;
}

static const uint8_t *hires_8b422_bytes(uint32_t idx)
{
    if (idx == 6u) return k_8b422_site6;
    if (idx == 10u) return k_8b422_site10;
    return NULL;
}

static bool hires_is_1080_10bit_mode(zvp_hires_mode_t mode)
{
    return (mode == ZVP_HIRES_MODE_49K_100M ||
            mode == ZVP_HIRES_MODE_49K_150M ||
            mode == ZVP_HIRES_MODE_49K_200M);
}

static bool hires_is_1080_8bit_mode(zvp_hires_mode_t mode)
{
    return (mode == ZVP_HIRES_MODE_49K_8B_100M ||
            mode == ZVP_HIRES_MODE_49K_8B_150M ||
            mode == ZVP_HIRES_MODE_49K_8B_200M);
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static bool verify_oril_header(const zvp_hires_ctx_t *ctx)
{
    uint8_t hdr[0xC0];
    if (ctx->ops.phys_read(ZVP_HIRES_AVCAM_PA_BASE, hdr, sizeof(hdr)) != 0) {
        return false;
    }
    uint32_t m0 = rd_le32(hdr + 0x00u);
    uint32_t m1 = rd_le32(hdr + 0x04u);
    uint32_t ver = rd_le32(hdr + 0x08u);
    uint32_t dva = rd_le32(hdr + 0xB8u);
    uint32_t dsz = rd_le32(hdr + 0xBCu);
    return (m0 == ZVP_HIRES_ORIL_MAGIC_0 &&
            m1 == ZVP_HIRES_ORIL_MAGIC_1 &&
            ver == ZVP_HIRES_ORIL_VERSION &&
            dva == ZVP_HIRES_ORIL_DATA_VA &&
            dsz == ZVP_HIRES_ORIL_DATA_SZ);
}

static int preflight_sites(const zvp_hires_ctx_t *ctx, int32_t *out_bad_idx)
{
    uint8_t buf[ZVP_HIRES_MAX_SITE_BYTES];
    for (uint32_t i = 0u; i < ZVP_HIRES_SITE_COUNT; i++) {
        const zvp_hires_site_t *s = &k_hires_sites[i];
        if (s->len == 0u || s->len > ZVP_HIRES_MAX_SITE_BYTES) {
            if (out_bad_idx) *out_bad_idx = (int32_t)i;
            return -EINVAL;
        }
        if (ctx->ops.phys_read(s->pa, buf, s->len) != 0) {
            if (out_bad_idx) *out_bad_idx = (int32_t)i;
            return -EIO;
        }
        const uint8_t *r200 = hires_rate200m_bytes(i);
        const uint8_t *b8 = hires_8b422_bytes(i);
        if (memcmp(buf, s->stock, s->len) != 0 &&
            memcmp(buf, s->patched, s->len) != 0 &&
            (!r200 || memcmp(buf, r200, s->len) != 0) &&
            (!b8 || memcmp(buf, b8, s->len) != 0)) {
            if (out_bad_idx) *out_bad_idx = (int32_t)i;
            return -EFAULT;
        }
    }
    return 0;
}

static int write_and_verify_site(const zvp_hires_ctx_t *ctx,
                                 const zvp_hires_site_t *s,
                                 const uint8_t *want,
                                 bool *out_changed)
{
    uint8_t cur[ZVP_HIRES_MAX_SITE_BYTES];
    if (ctx->ops.phys_read(s->pa, cur, s->len) != 0) {
        return -EIO;
    }
    if (memcmp(cur, want, s->len) == 0) {
        if (out_changed) *out_changed = false;
        return 0;
    }
    if (ctx->ops.phys_write(s->pa, want, s->len) != 0) {
        return -EIO;
    }
    if (ctx->ops.phys_read(s->pa, cur, s->len) != 0 || memcmp(cur, want, s->len) != 0) {
        return -EFAULT;
    }
    if (out_changed) *out_changed = true;
    return 0;
}

const zvp_hires_site_t *zvp_hires_get_sites(uint32_t *out_count)
{
    if (out_count) {
        *out_count = ZVP_HIRES_SITE_COUNT;
    }
    return k_hires_sites;
}

void zvp_hires_init(zvp_hires_ctx_t *ctx, const zvp_hires_platform_ops_t *ops)
{
    if (!ctx) {
        return;
    }
    memset(ctx, 0, sizeof(*ctx));
    if (ops) {
        ctx->ops = *ops;
    }
    ctx->mode = ZVP_HIRES_MODE_OFF;
    ctx->last_err = ZVP_HIRES_ERR_NONE;
    ctx->last_err_site = -1;
    snprintf(ctx->status_msg, sizeof(ctx->status_msg), "%s",
             ZVP_TR("未开启 · 保持原厂 4K 30p", "Off · Stock 4K 30p", "Tắt · 4K 30p gốc"));
    ctx->initialized = true;
}

static const uint8_t *hires_want_bytes(const zvp_hires_site_t *s,
                                       uint32_t idx,
                                       zvp_hires_mode_t mode)
{
    if (mode == ZVP_HIRES_MODE_OFF) {
        return s->stock;
    }
    if (mode == ZVP_HIRES_MODE_49K_4K_150M) {
        /* 4K 150M 档保持 4.9K->4K 8-bit 4:2:0 原厂管线，仅写入码率/峰值/CPB 位点 7/8/9 */
        return (idx == 7u || idx == 8u || idx == 9u) ? s->patched : s->stock;
    }

    const bool is_1080_8b = hires_is_1080_8bit_mode(mode);
    const bool is_1080_10b = hires_is_1080_10bit_mode(mode);
    if (!is_1080_8b && !is_1080_10b) {
        return s->stock;
    }

    /* 位点 7/8/9 控制目标/峰值/CPB 码率，8-bit 与 10-bit 4:2:2 共用三档码率表 */
    if (idx == 7u || idx == 8u || idx == 9u) {
        if (mode == ZVP_HIRES_MODE_49K_200M || mode == ZVP_HIRES_MODE_49K_8B_200M) {
            const uint8_t *r200 = hires_rate200m_bytes(idx);
            return r200 ? r200 : s->patched;
        }
        if (mode == ZVP_HIRES_MODE_49K_150M || mode == ZVP_HIRES_MODE_49K_8B_150M) {
            return s->patched;
        }
        return s->stock;
    }

    /* 位点 6/10 区分 8-bit 4:2:2 与 10-bit 4:2:2 编码配置，其余位点 (0..5) 通用 */
    if (is_1080_8b) {
        const uint8_t *b8 = hires_8b422_bytes(idx);
        return b8 ? b8 : s->patched;
    }
    return s->patched;
}

int zvp_hires_set_mode(zvp_hires_ctx_t *ctx, zvp_hires_mode_t mode)
{
    if (!ctx || !ctx->initialized || (uint32_t)mode >= ZVP_HIRES_MODE_COUNT) {
        return -EINVAL;
    }
    if (!ctx->ops.phys_read || !ctx->ops.phys_write) {
        ctx->last_err = ZVP_HIRES_ERR_NO_OPS;
        ctx->last_err_site = -1;
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "%s",
                 ZVP_TR("内存读写接口未就绪", "Phys I/O not ready", "I/O vật lý chưa sẵn sàng"));
        return -ENODEV;
    }

    if (!verify_oril_header(ctx)) {
        ctx->last_err = ZVP_HIRES_ERR_ORIL_HDR;
        ctx->last_err_site = -1;
        snprintf(ctx->status_msg, sizeof(ctx->status_msg), "%s",
                 ZVP_TR("ORIL 版本指纹不匹配，已拒写", "ORIL mismatch, aborted", "Sai ORIL, đã dừng"));
        return -EINVAL;
    }

    int32_t bad_idx = -1;
    int prc = preflight_sites(ctx, &bad_idx);
    if (prc != 0) {
        ctx->last_err = ZVP_HIRES_ERR_PREFLIGHT;
        ctx->last_err_site = bad_idx;
        snprintf(ctx->status_msg, sizeof(ctx->status_msg),
                 ZVP_TR("预检字节不匹配 (#%d)，已拒写", "Preflight mismatch (#%d)", "Sai dữ liệu ban đầu (#%d)"),
                 (int)bad_idx);
        return prc;
    }

    uint32_t written = 0u;
    for (uint32_t i = 0u; i < ZVP_HIRES_SITE_COUNT; i++) {
        const zvp_hires_site_t *s = &k_hires_sites[i];
        const uint8_t *want = hires_want_bytes(s, i, mode);
        bool changed = false;
        int wrc = write_and_verify_site(ctx, s, want, &changed);
        if (wrc != 0) {
            bool rb_ok = true;
            for (uint32_t j = 0u; j <= i; j++) {
                if (write_and_verify_site(ctx, &k_hires_sites[j], k_hires_sites[j].stock, NULL) != 0) {
                    rb_ok = false;
                }
            }
            ctx->mode = ZVP_HIRES_MODE_OFF;
            ctx->last_err = rb_ok ? ZVP_HIRES_ERR_WRITE_ROLLED : ZVP_HIRES_ERR_ROLLBACK_FAIL;
            ctx->last_err_site = (int32_t)i;
            ctx->last_written = written;
            snprintf(ctx->status_msg, sizeof(ctx->status_msg),
                     rb_ok ? ZVP_TR("写入校验失败 (#%u)，已回滚", "Write fail (#%u), rolled back", "Lỗi ghi (#%u), đã hoàn tác")
                           : ZVP_TR("写入与回滚失败 (#%u)", "Write & rollback fail (#%u)", "Lỗi ghi và hoàn tác (#%u)"),
                     (unsigned)i);
            return wrc;
        }
        if (changed) {
            written++;
        }
    }

    ctx->mode = mode;
    ctx->last_err = ZVP_HIRES_ERR_NONE;
    ctx->last_err_site = -1;
    ctx->last_written = written;
    ctx->apply_count++;
    if (mode == ZVP_HIRES_MODE_49K_100M) {
        snprintf(ctx->status_msg, sizeof(ctx->status_msg),
                 ZVP_TR("已开启 1080p 10bit 422 100M (8/11)",
                        "Active 1080p 10bit 422 100M (8/11)", "Bật 1080p 10b 422 100M (8/11)"));
    } else if (mode == ZVP_HIRES_MODE_49K_150M) {
        snprintf(ctx->status_msg, sizeof(ctx->status_msg),
                 ZVP_TR("已开启 1080p 10bit 422 150M (11/11)",
                        "Active 1080p 10bit 422 150M (11/11)", "Bật 1080p 10b 422 150M (11/11)"));
    } else if (mode == ZVP_HIRES_MODE_49K_200M) {
        snprintf(ctx->status_msg, sizeof(ctx->status_msg),
                 ZVP_TR("已开启 1080p 10bit 422 200M (11/11)",
                        "Active 1080p 10bit 422 200M (11/11)", "Bật 1080p 10b 422 200M (11/11)"));
    } else if (mode == ZVP_HIRES_MODE_49K_8B_100M) {
        snprintf(ctx->status_msg, sizeof(ctx->status_msg),
                 ZVP_TR("已开启 1080p 8bit 422 100M (8/11)",
                        "Active 1080p 8bit 422 100M (8/11)", "Bật 1080p 8b 422 100M (8/11)"));
    } else if (mode == ZVP_HIRES_MODE_49K_8B_150M) {
        snprintf(ctx->status_msg, sizeof(ctx->status_msg),
                 ZVP_TR("已开启 1080p 8bit 422 150M (11/11)",
                        "Active 1080p 8bit 422 150M (11/11)", "Bật 1080p 8b 422 150M (11/11)"));
    } else if (mode == ZVP_HIRES_MODE_49K_8B_200M) {
        snprintf(ctx->status_msg, sizeof(ctx->status_msg),
                 ZVP_TR("已开启 1080p 8bit 422 200M (11/11)",
                        "Active 1080p 8bit 422 200M (11/11)", "Bật 1080p 8b 422 200M (11/11)"));
    } else if (mode == ZVP_HIRES_MODE_49K_4K_150M) {
        snprintf(ctx->status_msg, sizeof(ctx->status_msg),
                 ZVP_TR("已开启 4K 8bit 420 150M (3/11)",
                        "Active 4K 8bit 420 150M (3/11)", "Bật 4K 8b 420 150M (3/11)"));
    } else {
        snprintf(ctx->status_msg, sizeof(ctx->status_msg),
                 ZVP_TR("已关闭 · 已恢复原厂 4K 8bit 420", "Off · Stock 4K 8bit 420", "Tắt · Khôi phục 4K 8bit 420"));
    }
    return 0;
}

int zvp_hires_shutdown(zvp_hires_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized || ctx->mode == ZVP_HIRES_MODE_OFF) {
        return 0;
    }
    return zvp_hires_set_mode(ctx, ZVP_HIRES_MODE_OFF);
}
