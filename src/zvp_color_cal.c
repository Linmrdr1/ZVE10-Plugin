#include "zvp_color_cal.h"
#include "zvp_i18n.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(zvp_cal_params_t) == 8, "zvp_cal_params_t must be 8 bytes");
_Static_assert(sizeof(zvp_cal_profile_t) == 12, "zvp_cal_profile_t must be 12 bytes");
_Static_assert(sizeof(zvp_cal_cfg_disk_v1_t) == 24, "zvp_cal_cfg_disk_v1_t must be 24 bytes");
_Static_assert(sizeof(zvp_cal_cfg_disk_t) == 88, "zvp_cal_cfg_disk_t must be 88 bytes");
#endif

#define ZVP_CAL_CFG_SAVE_DEBOUNCE_MS   600u
#define ZVP_CAL_BOOT_RETRY_MS          500u
#define ZVP_CAL_SETTLE_DELAY_MS         80u

typedef struct zvp_cal_bright_label_info {
    const char *full_name;
    const char *short_name;
} zvp_cal_bright_label_info_t;

static const zvp_cal_bright_label_info_t s_bright_labels[ZVP_CAL_BRIGHT_COUNT] = {
    { ZVP_TR("亮度 -2",  "Bright -2", "Sáng -2"), "-2" },
    { ZVP_TR("亮度 -1",  "Bright -1", "Sáng -1"), "-1" },
    { ZVP_TR("标准  0",  "Std   0", "Chuẩn 0"),   "0" },
    { ZVP_TR("亮度 +1",  "Bright +1", "Sáng +1"), "+1" },
    { ZVP_TR("亮度 +2",  "Bright +2", "Sáng +2"), "+2" },
    { ZVP_TR("晴朗天气", "Sunny Wx", "Ngoài nắng"),  ZVP_TR("晴天", "Sunny", "Nắng") },
};

static const zvp_cal_preset_info_t s_cal_presets[ZVP_CAL_PRESET_COUNT] = {
    { ZVP_TR("自定义调节", "Custom Adjust", "Tự chỉnh"),     ZVP_TR("自定义", "Custom", "Tùy chỉnh"),   { {   0,   0,   0,   0,   0,   0,   0,   0 } } },
    { ZVP_TR("D65 标准中性", "D65 Standard", "Chuẩn D65"),    ZVP_TR("D65标准", "D65 Std", "D65"), { {   6,   2,   0,   2,   0,   0,   0,   0 } } },
    { ZVP_TR("苹果 P3 倾向", "Apple P3 Tone", "Tông Apple P3"),   ZVP_TR("苹果风", "Apple P3", "Apple P3"), { {  10,   3,   5,   4,   4,   0,   0,   0 } } },
    { ZVP_TR("清晰冷白监看", "Crisp Cool White", "Trắng lạnh"),ZVP_TR("冷白", "Cool", "Lạnh"),       { {  -8,   0,   4,   6,   2,   0,   0,   0 } } },
    { ZVP_TR("户外高反差", "Outdoor Hi-Con", "Tương phản cao ngoài trời"),    ZVP_TR("高对比", "Hi-Con", "T.phản cao"),   { {   2,   0,   6,  12,   5,   0,   0,   0 } } },
    { ZVP_TR("低饱和灰度向", "Low-Sat Neutral", "Trung tính ít bão hòa"), ZVP_TR("低饱和", "Low-Sat", "Ít bão hòa"),  { {   0,   0, -14,   2,   0,   0,   0,   0 } } },
};

uint32_t zvp_cal_crc32(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t c = ~0u;
    for (size_t i = 0u; i < len; i++) {
        c ^= p[i];
        for (uint32_t j = 0u; j < 8u; j++) {
            c = (c >> 1) ^ ((0u - (c & 1u)) & 0xedb88320u);
        }
    }
    return ~c;
}

int8_t zvp_cal_clamp_param(int val)
{
    if (val < ZVP_CAL_PARAM_MIN) return (int8_t)ZVP_CAL_PARAM_MIN;
    if (val > ZVP_CAL_PARAM_MAX) return (int8_t)ZVP_CAL_PARAM_MAX;
    return (int8_t)val;
}

const zvp_cal_preset_info_t *zvp_cal_get_presets(size_t *out_count)
{
    if (out_count) {
        *out_count = ZVP_CAL_PRESET_COUNT;
    }
    return s_cal_presets;
}

const zvp_cal_preset_info_t *zvp_cal_get_preset(uint8_t idx)
{
    if (idx >= ZVP_CAL_PRESET_COUNT) {
        return &s_cal_presets[0];
    }
    return &s_cal_presets[idx];
}

const char *zvp_cal_bright_label(uint8_t level, bool short_fmt)
{
    uint8_t idx = (level < ZVP_CAL_BRIGHT_COUNT) ? level : (uint8_t)ZVP_CAL_BRIGHT_0;
    return short_fmt ? s_bright_labels[idx].short_name : s_bright_labels[idx].full_name;
}

static void sync_active_profile_to_ctx(zvp_color_cal_ctx_t *ctx)
{
    if (!ctx) return;
    if (ctx->active_bright >= ZVP_CAL_BRIGHT_COUNT) {
        ctx->active_bright = ZVP_CAL_BRIGHT_0;
    }
    const zvp_cal_profile_t *prof = &ctx->profiles[ctx->active_bright];
    ctx->preset_idx = (prof->preset_idx < ZVP_CAL_PRESET_COUNT) ? prof->preset_idx : ZVP_CAL_PRESET_CUSTOM;
    for (uint32_t i = 0u; i < ZVP_CAL_PARAM_COUNT; i++) {
        ctx->params.vals[i] = zvp_cal_clamp_param(prof->params.vals[i]);
    }
}

static void save_ctx_to_active_profile(zvp_color_cal_ctx_t *ctx)
{
    if (!ctx) return;
    if (ctx->active_bright >= ZVP_CAL_BRIGHT_COUNT) {
        ctx->active_bright = ZVP_CAL_BRIGHT_0;
    }
    zvp_cal_profile_t *prof = &ctx->profiles[ctx->active_bright];
    prof->preset_idx = (ctx->preset_idx < ZVP_CAL_PRESET_COUNT) ? ctx->preset_idx : ZVP_CAL_PRESET_CUSTOM;
    memset(prof->reserved, 0, sizeof(prof->reserved));
    for (uint32_t i = 0u; i < ZVP_CAL_PARAM_COUNT; i++) {
        prof->params.vals[i] = zvp_cal_clamp_param(ctx->params.vals[i]);
    }
}

static void reset_all_profiles(zvp_color_cal_ctx_t *ctx)
{
    if (!ctx) return;
    memset(ctx->profiles, 0, sizeof(ctx->profiles));
    for (uint32_t i = 0u; i < ZVP_CAL_BRIGHT_COUNT; i++) {
        ctx->profiles[i].preset_idx = ZVP_CAL_PRESET_CUSTOM;
        zvp_cal_params_zero(&ctx->profiles[i].params);
    }
    ctx->preset_idx = ZVP_CAL_PRESET_CUSTOM;
    zvp_cal_params_zero(&ctx->params);
}

void zvp_cal_params_zero(zvp_cal_params_t *out_p)
{
    if (out_p) {
        memset(out_p, 0, sizeof(*out_p));
    }
}

static void init_default_linear_payload(zvp_cal_hw_payload_t *out_p)
{
    memset(out_p, 0, sizeof(*out_p));
    for (uint32_t ch = 0u; ch < 3u; ch++) {
        out_p->mtx_a[ch * 3u + ch] = (uint16_t)ZVP_CAL_MTX_UNIT_Q9;
        for (uint32_t i = 0u; i < ZVP_CAL_LUT_POINTS; i++) {
            uint32_t v = (i == ZVP_CAL_LUT_POINTS - 1u) ? ZVP_CAL_LUT_MAX_VAL : (i * 64u);
            out_p->lut_ch[ch][i] = (uint16_t)v;
        }
    }
}

static int16_t sign_ext_11bit(uint16_t raw)
{
    uint16_t v = raw & 0x7FFu;
    if (v & 0x400u) {
        return (int16_t)((int32_t)v - 2048);
    }
    return (int16_t)v;
}

static double clamp01(double v)
{
    if (v < 0.0) return 0.0;
    if (v > 1.0) return 1.0;
    return v;
}

static int32_t cal_round_i32(double v)
{
    return (v >= 0.0) ? (int32_t)(v + 0.5) : (int32_t)(v - 0.5);
}

/* 零 libm 外部符号依赖的高精度 exp(x), 避免引入 pow@GLIBC_2.29 等高版本符号 */
static double cal_exp(double x)
{
    static const double k_ln2 = 0.69314718055994530942;
    if (x < -20.0) return 0.0;
    if (x > 20.0) x = 20.0;

    int32_t k = cal_round_i32(x / k_ln2);
    double r = x - (double)k * k_ln2;
    double term = 1.0;
    double sum = 1.0;
    for (int32_t n = 1; n <= 12; n++) {
        term *= r / (double)n;
        sum += term;
    }
    while (k > 0) {
        sum *= 2.0;
        k--;
    }
    while (k < 0) {
        sum *= 0.5;
        k++;
    }
    return sum;
}

static double cal_ln(double x)
{
    static const double k_ln2 = 0.69314718055994530942;
    if (x <= 0.0) return -20.0;
    int32_t e = 0;
    while (x >= 1.4142135623730951) {
        x *= 0.5;
        e++;
    }
    while (x < 0.7071067811865475) {
        x *= 2.0;
        e--;
    }
    double u = (x - 1.0) / (x + 1.0);
    double u2 = u * u;
    double p = u;
    double sum = 0.0;
    for (int32_t n = 1; n <= 15; n += 2) {
        sum += p / (double)n;
        p *= u2;
    }
    return 2.0 * sum + (double)e * k_ln2;
}

double zvp_cal_pow(double base, double exp_v)
{
    if (base <= 0.0) return 0.0;
    if (base == 1.0 || exp_v == 0.0) return 1.0;
    return cal_exp(exp_v * cal_ln(base));
}

static uint16_t pack_11bit_signed(double val_f)
{
    int32_t q = cal_round_i32(val_f * (double)ZVP_CAL_MTX_UNIT_Q9);
    if (q < -1024) q = -1024;
    if (q > 1023)  q = 1023;
    return (uint16_t)((uint32_t)q & 0x7FFu);
}

/*
 * 结合出厂原厂基准 (Matrix A + 3x33 1D LUT) 叠加用户实时校色参数：
 * 1) 1D LUT 负责 Gamma 幂次 + 平滑 S 曲线对比度（保留出厂非线性基准）；
 * 2) 3x3 CCM (Matrix A) 负责 BT.601 饱和度矩阵与亮度归一化 RGB 增益/色温/色调。
 */
void zvp_cal_build_payload(const zvp_cal_hw_payload_t *factory_base,
                           const zvp_cal_params_t *params,
                           zvp_cal_hw_payload_t *out_payload)
{
    if (!out_payload) {
        return;
    }

    zvp_cal_hw_payload_t base;
    if (factory_base) {
        base = *factory_base;
    } else {
        init_default_linear_payload(&base);
    }

    zvp_cal_params_t p;
    if (params) {
        p = *params;
    } else {
        zvp_cal_params_zero(&p);
    }

    bool all_zero = true;
    for (uint32_t i = 0u; i < ZVP_CAL_PARAM_COUNT; i++) {
        if (p.vals[i] != 0) {
            all_zero = false;
            break;
        }
    }
    if (all_zero) {
        *out_payload = base;
        return;
    }

    /* --- 1. 构造 1D LUT 曲线映射 (Gamma + Contrast)，叠加以出厂原厂曲线为输入 --- */
    double gamma_val = (double)zvp_cal_clamp_param(p.vals[ZVP_CAL_PARAM_GAMMA]);
    double contrast_val = (double)zvp_cal_clamp_param(p.vals[ZVP_CAL_PARAM_CONTRAST]);
    double gamma_exp = zvp_cal_pow(2.0, -gamma_val * 0.015);
    double contrast_k = contrast_val * 0.035; /* 正值 S 曲线拉大反差，负值压低反差 */

    for (uint32_t hw_ch = 0u; hw_ch < 3u; hw_ch++) {
        for (uint32_t i = 0u; i < ZVP_CAL_LUT_POINTS; i++) {
            double x = (double)(base.lut_ch[hw_ch][i] & ZVP_CAL_LUT_MAX_VAL) / (double)ZVP_CAL_LUT_MAX_VAL;
            x = clamp01(x);

            /* 保持绝对黑位与最大白位连续的同时施加 Gamma */
            double y = zvp_cal_pow(x, gamma_exp);

            /* 围绕 0.5 中灰的连续平滑反差曲线：y + k * (y - 0.5) * 4 * y * (1 - y) */
            if (contrast_k >= 0.0) {
                double s_term = 4.0 * y * (1.0 - y) * (y - 0.5);
                y = y + contrast_k * s_term;
            } else {
                /* 负对比度平滑向 0.5 收敛 */
                double blend = -contrast_val / 45.0; /* 最大约 0.67 柔和收敛 */
                y = y * (1.0 - blend) + 0.5 * blend;
            }

            y = clamp01(y);
            int32_t q = cal_round_i32(y * (double)ZVP_CAL_LUT_MAX_VAL);
            if (q < 0) q = 0;
            if (q > (int32_t)ZVP_CAL_LUT_MAX_VAL) q = (int32_t)ZVP_CAL_LUT_MAX_VAL;
            out_payload->lut_ch[hw_ch][i] = (uint16_t)q;
        }
    }

    /* --- 2. 构造逻辑 RGB 线性校色矩阵：Gain(Temp/Tint/RGB) * Saturation * OrigMtxA --- */
    double temp = (double)zvp_cal_clamp_param(p.vals[ZVP_CAL_PARAM_TEMP]);
    double tint = (double)zvp_cal_clamp_param(p.vals[ZVP_CAL_PARAM_TINT]);
    double sat  = 1.0 + (double)zvp_cal_clamp_param(p.vals[ZVP_CAL_PARAM_SAT]) * 0.025;
    double gr   = 1.0 + (double)zvp_cal_clamp_param(p.vals[ZVP_CAL_PARAM_GAIN_R]) * 0.012;
    double gg   = 1.0 + (double)zvp_cal_clamp_param(p.vals[ZVP_CAL_PARAM_GAIN_G]) * 0.012;
    double gb   = 1.0 + (double)zvp_cal_clamp_param(p.vals[ZVP_CAL_PARAM_GAIN_B]) * 0.012;

    double w_r = gr * (1.0 + temp * 0.011 + tint * 0.004);
    double w_g = gg * (1.0 - tint * 0.010);
    double w_b = gb * (1.0 - temp * 0.011 + tint * 0.004);

    if (w_r < 0.25) w_r = 0.25;
    if (w_g < 0.25) w_g = 0.25;
    if (w_b < 0.25) w_b = 0.25;

    /* 当用户未独立大幅调高某色时，按人眼亮度权重保持色温/色调偏置后画面整体亮度恒定；
     * 若显式调整 R/G/B 增益，保留增益与色温叠加后的相对比值并防止 Q2.9 溢出 [0.2, 1.85] */
    double luma_norm = 0.299 * w_r + 0.587 * w_g + 0.114 * w_b;
    double avg_gain = 0.299 * gr + 0.587 * gg + 0.114 * gb;
    if (luma_norm > 0.01) {
        double corr = avg_gain / luma_norm;
        w_r *= corr;
        w_g *= corr;
        w_b *= corr;
    }

    static const double k_luma_w[3] = { 0.299, 0.587, 0.114 };
    const double gains[3] = { w_r, w_g, w_b };
    double user_rgb[3][3];
    for (uint32_t r = 0u; r < 3u; r++) {
        for (uint32_t c = 0u; c < 3u; c++) {
            double sat_term = (1.0 - sat) * k_luma_w[c] + ((r == c) ? sat : 0.0);
            user_rgb[r][c] = gains[r] * sat_term;
        }
    }

    /* 经真机实测确认：VPH Matrix A 硬件 3x3 系数采用转置布局（行代表输入通道 c、列代表输出通道 r，
     * 即 out[r] = sum_c mtx_a[c * 3 + r] * in[c]）。因此此处按 [k_hw_map[c] * 3 + k_hw_map[r]] 读写。 */
    static const uint32_t k_hw_map[3] = { ZVP_CAL_HW_CH_R, ZVP_CAL_HW_CH_G, ZVP_CAL_HW_CH_B };
    double orig_rgb[3][3];
    for (uint32_t r = 0u; r < 3u; r++) {
        for (uint32_t c = 0u; c < 3u; c++) {
            uint16_t raw = base.mtx_a[k_hw_map[c] * 3u + k_hw_map[r]];
            orig_rgb[r][c] = (double)sign_ext_11bit(raw) / (double)ZVP_CAL_MTX_UNIT_Q9;
        }
    }

    /* out_rgb = user_rgb * orig_rgb，按硬件转置布局写入 [R, G, B] */
    for (uint32_t r = 0u; r < 3u; r++) {
        for (uint32_t c = 0u; c < 3u; c++) {
            double acc = 0.0;
            for (uint32_t k = 0u; k < 3u; k++) {
                acc += user_rgb[r][k] * orig_rgb[k][c];
            }
            out_payload->mtx_a[k_hw_map[c] * 3u + k_hw_map[r]] = pack_11bit_signed(acc);
        }
    }
}

typedef struct zvp_vph_src_pair {
    uint32_t mtx_pa; /* 112B Matrix 结构体 PA (MatrixA 位于 +0x2a) */
    uint32_t lut_pa; /* 256B LUT 结构体 PA (3x33 点位于 +0x00/+0x50/+0xa0) */
} zvp_vph_src_pair_t;

/* 源自 av-cam.bin (vph_slot_copy @ 0x63a6e8d8) 与真机 DRAM 实测确认的 16 对活跃源模板 */
static const zvp_vph_src_pair_t s_vph_src_pairs[ZVP_CAL_VPH_SRC_COUNT] = {
    { 0x044BC9F4u, 0x044B93C0u }, /* #00 */
    { 0x044BCA64u, 0x044BFE4Au }, /* #01 */
    { 0x044BCAD4u, 0x044BFF4Au }, /* #02 */
    { 0x044BCB44u, 0x044C004Au }, /* #03 */
    { 0x044BF364u, 0x044B94C2u }, /* #04 */
    { 0x044BF3D4u, 0x044C014Au }, /* #05 */
    { 0x044BFCFAu, 0x044C024Au }, /* #06 */
    { 0x044BFD6Au, 0x044C034Au }, /* #07 */
    { 0x044BFDDAu, 0x044C044Au }, /* #08 */
    { 0x044C054Au, 0x044C07EAu }, /* #09 */
    { 0x044C05BAu, 0x044B9726u }, /* #10 */
    { 0x044BDE9Cu, 0x044C08EAu }, /* #11 */
    { 0x044C062Au, 0x044C09EAu }, /* #12 */
    { 0x044C069Au, 0x044C0AEAu }, /* #13 */
    { 0x044C070Au, 0x044C0BEAu }, /* #14 */
    { 0x044C077Au, 0x044C0CEAu }, /* #15 */
};

static int read_hw_payload_at(const zvp_color_cal_platform_ops_t *ops,
                              uint32_t mtx_pa, uint32_t lut_pa,
                              zvp_cal_hw_payload_t *out_p)
{
    if (!ops || !ops->phys_read || !out_p) {
        return -EINVAL;
    }
    int rc = ops->phys_read(mtx_pa + 0x2au, out_p->mtx_a, ZVP_CAL_MTXA_BYTES);
    if (rc != 0) {
        return rc;
    }
    for (uint32_t ch = 0u; ch < 3u; ch++) {
        rc = ops->phys_read(lut_pa + ch * ZVP_CAL_LUT_CH_STRIDE,
                            out_p->lut_ch[ch], ZVP_CAL_LUT_CH_BYTES);
        if (rc != 0) {
            return rc;
        }
    }
    return 0;
}

static int write_hw_payload_at(const zvp_color_cal_platform_ops_t *ops,
                               uint32_t mtx_pa, uint32_t lut_pa,
                               const zvp_cal_hw_payload_t *p)
{
    if (!ops || !ops->phys_write || !p) {
        return -EINVAL;
    }
    int rc = ops->phys_write(mtx_pa + 0x2au, p->mtx_a, ZVP_CAL_MTXA_BYTES);
    if (rc != 0) {
        return rc;
    }
    for (uint32_t ch = 0u; ch < 3u; ch++) {
        rc = ops->phys_write(lut_pa + ch * ZVP_CAL_LUT_CH_STRIDE,
                             p->lut_ch[ch], ZVP_CAL_LUT_CH_BYTES);
        if (rc != 0) {
            return rc;
        }
    }
    return 0;
}

static int write_slot0_and_trigger(const zvp_color_cal_platform_ops_t *ops, const zvp_cal_hw_payload_t *p)
{
    int rc = write_hw_payload_at(ops, ZVP_CAL_VPH_PA_SLOT0_MTX, ZVP_CAL_VPH_PA_SLOT0_LUT, p);
    if (rc != 0) {
        return rc;
    }

    /* 同步写 dirty slot=0 并置位 dirty flag=1，由 VPH 主循环 0x63a5e118 -> 0x63dcbecc 原生写入硬件 */
    uint32_t slot = 0u;
    uint8_t dirty = 1u;
    rc = ops->phys_write(ZVP_CAL_VPH_PA_DIRTY_SLOT, &slot, sizeof(slot));
    if (rc != 0) {
        return rc;
    }
    return ops->phys_write(ZVP_CAL_VPH_PA_DIRTY_FLAG, &dirty, sizeof(dirty));
}

static bool is_valid_src_factory_payload(const zvp_cal_hw_payload_t *p)
{
    if (!p) {
        return false;
    }
    /* 出厂源模板 MatrixA 严格为单位矩阵 (Q2.9 0x200)，防止跨版本偏移误写 */
    for (uint32_t r = 0u; r < 3u; r++) {
        for (uint32_t c = 0u; c < 3u; c++) {
            uint16_t expect = (r == c) ? (uint16_t)ZVP_CAL_MTX_UNIT_Q9 : 0u;
            if (p->mtx_a[r * 3u + c] != expect) {
                return false;
            }
        }
    }
    for (uint32_t ch = 0u; ch < 3u; ch++) {
        uint16_t first = p->lut_ch[ch][0];
        uint16_t mid = p->lut_ch[ch][ZVP_CAL_LUT_POINTS / 2u];
        uint16_t last = p->lut_ch[ch][ZVP_CAL_LUT_POINTS - 1u];
        if (first != 0u || mid == 0u || last < 1024u || last > ZVP_CAL_LUT_MAX_VAL || mid >= last) {
            return false;
        }
    }
    return true;
}

static void probe_and_capture_sources(zvp_color_cal_ctx_t *ctx)
{
    if (!ctx || ctx->src_probed || !ctx->ops.phys_read) {
        return;
    }
    uint8_t active_cnt = 0u;
    for (uint32_t i = 0u; i < ZVP_CAL_VPH_SRC_COUNT; i++) {
        zvp_cal_hw_payload_t snap;
        if (read_hw_payload_at(&ctx->ops, s_vph_src_pairs[i].mtx_pa,
                               s_vph_src_pairs[i].lut_pa, &snap) == 0 &&
            is_valid_src_factory_payload(&snap)) {
            ctx->src_factory[i] = snap;
            ctx->src_applied[i] = snap;
            ctx->src_active[i] = 1u;
            active_cnt++;
        } else {
            ctx->src_active[i] = 0u;
        }
    }
    ctx->src_active_count = active_cnt;
    if (active_cnt > 0u) {
        ctx->src_probed = true;
    }
}

static void sync_source_templates(zvp_color_cal_ctx_t *ctx, bool apply_cal)
{
    if (!ctx || !ctx->ops.phys_write || ctx->src_active_count == 0u) {
        if (ctx) {
            ctx->src_patched = false;
        }
        return;
    }
    uint8_t ok_cnt = 0u;
    for (uint32_t i = 0u; i < ZVP_CAL_VPH_SRC_COUNT; i++) {
        if (!ctx->src_active[i]) {
            continue;
        }
        zvp_cal_hw_payload_t pay;
        if (apply_cal) {
            zvp_cal_build_payload(&ctx->src_factory[i], &ctx->params, &pay);
        } else {
            pay = ctx->src_factory[i];
        }
        if (ctx->has_applied && ctx->src_patched == apply_cal &&
            memcmp(&ctx->src_applied[i], &pay, sizeof(pay)) == 0) {
            ok_cnt++;
            continue;
        }
        if (write_hw_payload_at(&ctx->ops, s_vph_src_pairs[i].mtx_pa,
                                s_vph_src_pairs[i].lut_pa, &pay) == 0) {
            ctx->src_applied[i] = pay;
            ok_cnt++;
        }
    }
    ctx->src_patched = (apply_cal && ok_cnt > 0u);
}

static bool slot0_matches_payload(const uint16_t cur_mtx[ZVP_CAL_MTX_ELEMS],
                                    uint16_t cur_ch0_pt1,
                                    const zvp_cal_hw_payload_t *expected)
{
    return memcmp(cur_mtx, expected->mtx_a, sizeof(expected->mtx_a)) == 0 &&
           cur_ch0_pt1 == expected->lut_ch[0][1];
}

static bool slot0_matches_any_expected(const zvp_color_cal_ctx_t *ctx,
                                         const uint16_t cur_mtx[ZVP_CAL_MTX_ELEMS],
                                         uint16_t cur_ch0_pt1)
{
    if (slot0_matches_payload(cur_mtx, cur_ch0_pt1, &ctx->applied_slot0)) {
        return true;
    }
    if (ctx->src_patched) {
        for (uint32_t i = 0u; i < ZVP_CAL_VPH_SRC_COUNT; i++) {
            if (ctx->src_active[i] &&
                slot0_matches_payload(cur_mtx, cur_ch0_pt1, &ctx->src_applied[i])) {
                return true;
            }
        }
    }
    return false;
}

static bool poll_hw_bright(const zvp_color_cal_ctx_t *ctx, uint8_t *out_lvl)
{
    if (!ctx || !ctx->ops.get_bright_level || !out_lvl) {
        return false;
    }
    uint8_t lv = ZVP_CAL_BRIGHT_0;
    if (ctx->ops.get_bright_level(&lv) == 0 && lv < ZVP_CAL_BRIGHT_COUNT) {
        *out_lvl = lv;
        return true;
    }
    return false;
}

static void resolve_active_base_payload(const zvp_color_cal_ctx_t *ctx, zvp_cal_hw_payload_t *out_base)
{
    if (!ctx || !out_base) {
        return;
    }
    uint32_t sel_idx = ZVP_CAL_VPH_SRC_COUNT;
    if (ctx->ops.phys_read &&
        ctx->ops.phys_read(ZVP_CAL_VPH_PA_SRC_SEL, &sel_idx, sizeof(sel_idx)) == 0 &&
        sel_idx < ZVP_CAL_VPH_SRC_COUNT &&
        ctx->src_active[sel_idx]) {
        *out_base = ctx->src_factory[sel_idx];
        return;
    }
    *out_base = ctx->factory_slot0;
}

void zvp_color_cal_init(zvp_color_cal_ctx_t *ctx, const zvp_color_cal_platform_ops_t *ops)
{
    if (!ctx) {
        return;
    }
    memset(ctx, 0, sizeof(*ctx));
    if (ops) {
        ctx->ops = *ops;
    }
    init_default_linear_payload(&ctx->factory_slot0);
    ctx->active_bright = ZVP_CAL_BRIGHT_0;
    reset_all_profiles(ctx);
    ctx->initialized = true;
    snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s",
             ZVP_TR("未开启 · 使用出厂面板校准", "OFF · Factory panel cal", "Tắt · Màu LCD gốc"));
}

int zvp_color_cal_capture_factory(zvp_color_cal_ctx_t *ctx)
{
    if (!ctx) {
        return -EINVAL;
    }
    if (!ctx->has_hw_bright) {
        uint8_t hw_lv = ZVP_CAL_BRIGHT_0;
        if (poll_hw_bright(ctx, &hw_lv)) {
            ctx->active_bright = hw_lv;
            ctx->has_hw_bright = true;
            sync_active_profile_to_ctx(ctx);
        }
    }
    if (ctx->factory_captured) {
        return 0;
    }
    if (!ctx->ops.phys_read) {
        return -ENOSYS;
    }
    zvp_cal_hw_payload_t snap;
    int rc = read_hw_payload_at(&ctx->ops, ZVP_CAL_VPH_PA_SLOT0_MTX,
                                ZVP_CAL_VPH_PA_SLOT0_LUT, &snap);
    if (rc == 0) {
        /* 仅当读出数据为有效 11-bit 单调曲线且非全零时锁定为出厂基准 */
        if (snap.lut_ch[0][ZVP_CAL_LUT_POINTS - 1u] >= 1024u &&
            snap.lut_ch[1][ZVP_CAL_LUT_POINTS - 1u] >= 1024u &&
            snap.lut_ch[2][ZVP_CAL_LUT_POINTS - 1u] >= 1024u) {
            ctx->factory_slot0 = snap;
            ctx->factory_captured = true;
            probe_and_capture_sources(ctx);
        } else {
            rc = -EILSEQ;
        }
    }
    return rc;
}

static int apply_internal(zvp_color_cal_ctx_t *ctx, uint64_t now_ms)
{
    if (!ctx) {
        return -EINVAL;
    }
    if (!ctx->factory_captured) {
        int crc = zvp_color_cal_capture_factory(ctx);
        if (crc != 0) {
            ctx->last_apply_rc = crc;
            snprintf(ctx->last_msg, sizeof(ctx->last_msg),
                     ZVP_TR("读取原厂 Slot0 失败 (%d)", "Read Slot0 failed (%d)", "Lỗi đọc ô 0 (%d)"), crc);
            return crc;
        }
    } else if (!ctx->src_probed) {
        probe_and_capture_sources(ctx);
    }

    sync_active_profile_to_ctx(ctx);
    bool apply_cal = (ctx->enabled && !ctx->compare_original);

    zvp_cal_hw_payload_t base_pay;
    resolve_active_base_payload(ctx, &base_pay);

    zvp_cal_hw_payload_t target;
    if (apply_cal) {
        zvp_cal_build_payload(&base_pay, &ctx->params, &target);
    } else {
        target = base_pay;
    }

    int rc = write_slot0_and_trigger(&ctx->ops, &target);
    /* 先更新 Slot0 并触发脏标，再同步源模板，缩短与 VPH 主循环的竞态窗口 */
    sync_source_templates(ctx, apply_cal);
    ctx->last_apply_rc = rc;
    if (rc == 0) {
        ctx->applied_slot0 = target;
        ctx->has_applied = true;
        /* 单次短延迟写补刷：防止与 VPH 主循环清脏标并发吞触发，不增加稳态读轮询 */
        ctx->settle_pending = true;
        ctx->settle_due_ms = (now_ms > 0u) ? (now_ms + ZVP_CAL_SETTLE_DELAY_MS) : 0u;
        const char *blbl = zvp_cal_bright_label(ctx->active_bright, true);
        if (!ctx->enabled) {
            snprintf(ctx->last_msg, sizeof(ctx->last_msg),
                     ZVP_TR("已关闭 [%s] · 还原出厂校色", "OFF [%s] · Factory cal", "Tắt [%s] · Màu gốc"), blbl);
        } else if (ctx->compare_original) {
            snprintf(ctx->last_msg, sizeof(ctx->last_msg),
                     ZVP_TR("对比原色 [%s] · 出厂色彩", "Compare [%s] · Stock", "So sánh [%s] · Màu gốc"), blbl);
        } else {
            snprintf(ctx->last_msg, sizeof(ctx->last_msg),
                     ZVP_TR("已生效 [%s] · %s", "Active [%s] · %s", "Đang dùng [%s] · %s"),
                     blbl, zvp_cal_get_preset(ctx->preset_idx)->name);
        }
    } else {
        snprintf(ctx->last_msg, sizeof(ctx->last_msg),
                 ZVP_TR("下发 VPH 槽位失败 (%d)", "Write VPH failed (%d)", "Lỗi ghi VPH (%d)"), rc);
    }
    return rc;
}

static bool load_cfg_buffer(zvp_color_cal_ctx_t *ctx, const uint8_t *raw, size_t rlen, bool *out_migrated_v1)
{
    if (out_migrated_v1) {
        *out_migrated_v1 = false;
    }
    if (rlen == sizeof(zvp_cal_cfg_disk_t)) {
        const zvp_cal_cfg_disk_t *cfg = (const zvp_cal_cfg_disk_t *)raw;
        if (cfg->magic != ZVP_CAL_CFG_MAGIC || cfg->version != ZVP_CAL_CFG_VERSION) {
            return false;
        }
        uint32_t expect_crc = zvp_cal_crc32(cfg, offsetof(zvp_cal_cfg_disk_t, crc32));
        if (cfg->crc32 != expect_crc) {
            snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s",
                     ZVP_TR("配置 CRC 校验失败，已忽略", "Cfg CRC error, ignored", "Bỏ qua cấu hình lỗi CRC"));
            return false;
        }
        ctx->enabled = (cfg->enabled != 0u);
        ctx->active_bright = (cfg->active_bright < ZVP_CAL_BRIGHT_COUNT)
                                 ? cfg->active_bright
                                 : (uint8_t)ZVP_CAL_BRIGHT_0;
        for (uint32_t b = 0u; b < ZVP_CAL_BRIGHT_COUNT; b++) {
            ctx->profiles[b].preset_idx = (cfg->profiles[b].preset_idx < ZVP_CAL_PRESET_COUNT)
                                              ? cfg->profiles[b].preset_idx
                                              : (uint8_t)ZVP_CAL_PRESET_CUSTOM;
            memset(ctx->profiles[b].reserved, 0, sizeof(ctx->profiles[b].reserved));
            for (uint32_t i = 0u; i < ZVP_CAL_PARAM_COUNT; i++) {
                ctx->profiles[b].params.vals[i] = zvp_cal_clamp_param(cfg->profiles[b].params.vals[i]);
            }
        }
        return true;
    }

    if (rlen == sizeof(zvp_cal_cfg_disk_v1_t)) {
        const zvp_cal_cfg_disk_v1_t *v1 = (const zvp_cal_cfg_disk_v1_t *)raw;
        if (v1->magic != ZVP_CAL_CFG_MAGIC || v1->version != ZVP_CAL_CFG_VERSION_V1) {
            return false;
        }
        uint32_t expect_crc = zvp_cal_crc32(v1, offsetof(zvp_cal_cfg_disk_v1_t, crc32));
        if (v1->crc32 != expect_crc) {
            snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s",
                     ZVP_TR("配置 CRC 校验失败，已忽略", "Cfg CRC error, ignored", "Bỏ qua cấu hình lỗi CRC"));
            return false;
        }
        ctx->enabled = (v1->enabled != 0u);
        uint8_t p_idx = (v1->preset_idx < ZVP_CAL_PRESET_COUNT)
                            ? v1->preset_idx
                            : (uint8_t)ZVP_CAL_PRESET_CUSTOM;
        zvp_cal_params_t migrated;
        for (uint32_t i = 0u; i < ZVP_CAL_PARAM_COUNT; i++) {
            migrated.vals[i] = zvp_cal_clamp_param(v1->params.vals[i]);
        }
        for (uint32_t b = 0u; b < ZVP_CAL_BRIGHT_COUNT; b++) {
            ctx->profiles[b].preset_idx = p_idx;
            memset(ctx->profiles[b].reserved, 0, sizeof(ctx->profiles[b].reserved));
            ctx->profiles[b].params = migrated;
        }
        if (out_migrated_v1) {
            *out_migrated_v1 = true;
        }
        return true;
    }

    return false;
}

int zvp_color_cal_boot_activate(zvp_color_cal_ctx_t *ctx)
{
    if (!ctx) {
        return -EINVAL;
    }
    (void)zvp_color_cal_capture_factory(ctx);

    if (!ctx->ops.read_file) {
        return 0;
    }

    uint8_t raw[sizeof(zvp_cal_cfg_disk_t)];
    size_t rlen = 0u;
    memset(raw, 0, sizeof(raw));
    int rc = ctx->ops.read_file(ZVP_CAL_CFG_PATH, raw, sizeof(raw), &rlen);
    if (rc != 0 || rlen == 0u) {
        /* 首次运行尚未落盘 cal.cfg 属正常态，保持默认未开启 */
        return 0;
    }

    ctx->last_msg[0] = '\0';
    bool migrated_v1 = false;
    if (!load_cfg_buffer(ctx, raw, rlen, &migrated_v1)) {
        if (ctx->last_msg[0] == '\0') {
            snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s",
                     ZVP_TR("配置格式异常，已忽略", "Invalid cfg format, ignored", "Bỏ qua cấu hình sai định dạng"));
        }
        return -EBADMSG;
    }

    ctx->compare_original = false;
    /* 若真机亮度接口可用，以机身当前原生亮度档位为准，自动加载该档位专属校色 */
    uint8_t hw_lv = ZVP_CAL_BRIGHT_0;
    if (poll_hw_bright(ctx, &hw_lv)) {
        ctx->active_bright = hw_lv;
        ctx->has_hw_bright = true;
    }
    sync_active_profile_to_ctx(ctx);
    ctx->cfg_dirty = migrated_v1;
    ctx->cfg_dirty_ms = 0u;

    if (ctx->enabled) {
        return apply_internal(ctx, 0u);
    }
    snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s",
             ZVP_TR("已读取配置 · 当前未开启", "Cfg loaded · Currently OFF", "Đã nạp cấu hình · Đang tắt"));
    return 0;
}

int zvp_color_cal_apply(zvp_color_cal_ctx_t *ctx, bool persist_cfg, uint64_t now_ms)
{
    if (!ctx) {
        return -EINVAL;
    }
    int rc = apply_internal(ctx, now_ms);
    if (persist_cfg) {
        ctx->cfg_dirty = true;
        ctx->cfg_dirty_ms = now_ms;
    }
    return rc;
}

int zvp_color_cal_set_enabled(zvp_color_cal_ctx_t *ctx, bool enable, bool persist_cfg, uint64_t now_ms)
{
    if (!ctx) {
        return -EINVAL;
    }
    ctx->enabled = enable;
    if (!enable) {
        ctx->compare_original = false;
    }
    int rc = apply_internal(ctx, now_ms);
    if (persist_cfg) {
        ctx->cfg_dirty = true;
        ctx->cfg_dirty_ms = now_ms;
        (void)zvp_color_cal_flush_cfg(ctx);
    }
    return rc;
}

int zvp_color_cal_toggle_compare(zvp_color_cal_ctx_t *ctx, uint64_t now_ms)
{
    if (!ctx) {
        return -EINVAL;
    }
    if (!ctx->enabled) {
        /* 关闭状态下按“对比原色”直接开启校色方便即时对比 */
        ctx->enabled = true;
        ctx->compare_original = false;
        ctx->cfg_dirty = true;
        ctx->cfg_dirty_ms = now_ms;
    } else {
        ctx->compare_original = !ctx->compare_original;
    }
    return apply_internal(ctx, now_ms);
}

int zvp_color_cal_select_preset(zvp_color_cal_ctx_t *ctx, uint8_t preset_idx, bool persist_cfg, uint64_t now_ms)
{
    if (!ctx || preset_idx >= ZVP_CAL_PRESET_COUNT) {
        return -EINVAL;
    }
    ctx->preset_idx = preset_idx;
    if (preset_idx != ZVP_CAL_PRESET_CUSTOM) {
        ctx->params = s_cal_presets[preset_idx].params;
    }
    save_ctx_to_active_profile(ctx);
    ctx->enabled = true;
    ctx->compare_original = false;
    int rc = apply_internal(ctx, now_ms);
    if (persist_cfg) {
        ctx->cfg_dirty = true;
        ctx->cfg_dirty_ms = now_ms;
    }
    return rc;
}

int zvp_color_cal_select_bright(zvp_color_cal_ctx_t *ctx, uint8_t level, bool set_hw, bool persist_cfg, uint64_t now_ms)
{
    if (!ctx || level >= ZVP_CAL_BRIGHT_COUNT) {
        return -EINVAL;
    }
    save_ctx_to_active_profile(ctx);
    if (set_hw && ctx->ops.set_bright_level) {
        int hw_rc = ctx->ops.set_bright_level(level);
        if (hw_rc < 0) {
            snprintf(ctx->last_msg, sizeof(ctx->last_msg),
                     ZVP_TR("切换原生亮度失败 (%d)", "Set bright failed (%d)", "Lỗi đặt độ sáng (%d)"), hw_rc);
            return hw_rc;
        }
    }
    ctx->active_bright = level;
    if (set_hw || !ctx->has_hw_bright) {
        ctx->has_hw_bright = (ctx->ops.get_bright_level != NULL || ctx->ops.set_bright_level != NULL);
    }
    sync_active_profile_to_ctx(ctx);
    ctx->compare_original = false;
    int rc = 0;
    if (ctx->enabled || ctx->factory_captured) {
        rc = apply_internal(ctx, now_ms);
    } else {
        snprintf(ctx->last_msg, sizeof(ctx->last_msg),
                 ZVP_TR("亮度已切至 %s · 校色未开启", "Bright %s · Cal OFF", "Sáng %s · Tắt cân màu"),
                 zvp_cal_bright_label(level, true));
    }
    if (persist_cfg) {
        ctx->cfg_dirty = true;
        ctx->cfg_dirty_ms = now_ms;
    }
    return rc;
}

int zvp_color_cal_step_bright(zvp_color_cal_ctx_t *ctx, int delta, bool persist_cfg, uint64_t now_ms)
{
    if (!ctx) {
        return -EINVAL;
    }
    int cur = (ctx->active_bright < ZVP_CAL_BRIGHT_COUNT) ? (int)ctx->active_bright : (int)ZVP_CAL_BRIGHT_0;
    int cnt = (int)ZVP_CAL_BRIGHT_COUNT;
    int next = ((cur + delta) % cnt + cnt) % cnt;
    return zvp_color_cal_select_bright(ctx, (uint8_t)next, true, persist_cfg, now_ms);
}

bool zvp_color_cal_sync_external_bright(zvp_color_cal_ctx_t *ctx, uint64_t now_ms)
{
    uint8_t hw_lv = ZVP_CAL_BRIGHT_0;
    if (!poll_hw_bright(ctx, &hw_lv)) {
        return false;
    }
    if (ctx->has_hw_bright && hw_lv == ctx->active_bright) {
        return false;
    }
    save_ctx_to_active_profile(ctx);
    ctx->active_bright = hw_lv;
    ctx->has_hw_bright = true;
    sync_active_profile_to_ctx(ctx);
    ctx->cfg_dirty = true;
    ctx->cfg_dirty_ms = now_ms;
    if (ctx->enabled && !ctx->compare_original && ctx->factory_captured) {
        if (apply_internal(ctx, now_ms) == 0) {
            ctx->reapply_count++;
        }
    }
    return true;
}

int zvp_color_cal_step_param(zvp_color_cal_ctx_t *ctx, zvp_cal_param_t param, int delta, uint64_t now_ms)
{
    if (!ctx || (uint32_t)param >= ZVP_CAL_PARAM_COUNT) {
        return -EINVAL;
    }
    ctx->params.vals[param] = zvp_cal_clamp_param((int)ctx->params.vals[param] + delta);
    ctx->preset_idx = ZVP_CAL_PRESET_CUSTOM;
    save_ctx_to_active_profile(ctx);
    ctx->enabled = true;
    ctx->compare_original = false;
    ctx->cfg_dirty = true;
    ctx->cfg_dirty_ms = now_ms;
    return apply_internal(ctx, now_ms);
}

int zvp_color_cal_reset_params(zvp_color_cal_ctx_t *ctx, bool persist_cfg, uint64_t now_ms)
{
    if (!ctx) {
        return -EINVAL;
    }
    zvp_cal_params_zero(&ctx->params);
    ctx->preset_idx = ZVP_CAL_PRESET_CUSTOM;
    save_ctx_to_active_profile(ctx);
    ctx->compare_original = false;
    int rc = apply_internal(ctx, now_ms);
    if (persist_cfg) {
        ctx->cfg_dirty = true;
        ctx->cfg_dirty_ms = now_ms;
        (void)zvp_color_cal_flush_cfg(ctx);
    }
    return rc;
}

int zvp_color_cal_verify_once(zvp_color_cal_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized) {
        return 0;
    }
    bool bright_switched = zvp_color_cal_sync_external_bright(ctx, ctx->cfg_dirty_ms);
    if (!ctx->enabled || ctx->compare_original) {
        return 0;
    }
    if (bright_switched && ctx->has_applied) {
        return 1;
    }
    if (!ctx->factory_captured || !ctx->has_applied) {
        int rc = apply_internal(ctx, 0u);
        if (rc == 0) {
            ctx->reapply_count++;
            return 1;
        }
        return rc;
    }
    if (!ctx->ops.phys_read) {
        return -ENOSYS;
    }
    uint16_t cur_mtx[ZVP_CAL_MTX_ELEMS];
    uint16_t cur_ch0_pt1 = 0u;
    int rc = ctx->ops.phys_read(ZVP_CAL_VPH_PA_SLOT0_MTXA, cur_mtx, sizeof(cur_mtx));
    if (rc != 0) {
        return rc;
    }
    rc = ctx->ops.phys_read(ZVP_CAL_VPH_PA_SLOT0_LUT + 2u, &cur_ch0_pt1, sizeof(cur_ch0_pt1));
    if (rc != 0) {
        return rc;
    }
    if (slot0_matches_any_expected(ctx, cur_mtx, cur_ch0_pt1)) {
        return 0;
    }
    if (ctx->src_patched) {
        sync_source_templates(ctx, true);
    }
    zvp_cal_hw_payload_t target;
    zvp_cal_hw_payload_t base_pay;
    resolve_active_base_payload(ctx, &base_pay);
    zvp_cal_build_payload(&base_pay, &ctx->params, &target);
    rc = write_slot0_and_trigger(&ctx->ops, &target);
    if (rc == 0) {
        ctx->applied_slot0 = target;
        ctx->reapply_count++;
        return 1;
    }
    return rc;
}

bool zvp_color_cal_needs_fast_tick(const zvp_color_cal_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized) {
        return false;
    }
    if (ctx->cfg_dirty) {
        return true;
    }
    if (!ctx->has_hw_bright && ctx->ops.get_bright_level != NULL && ctx->bright_probe_tries < 20u) {
        return true;
    }
    if (ctx->enabled && !ctx->compare_original && (!ctx->factory_captured || !ctx->has_applied)) {
        return true;
    }
    return false;
}

void zvp_color_cal_tick(zvp_color_cal_ctx_t *ctx, uint64_t now_ms)
{
    if (!ctx || !ctx->initialized) {
        return;
    }

    if (ctx->cfg_dirty && now_ms >= ctx->cfg_dirty_ms &&
        (now_ms - ctx->cfg_dirty_ms) >= ZVP_CAL_CFG_SAVE_DEBOUNCE_MS) {
        (void)zvp_color_cal_flush_cfg(ctx);
    }

    if (ctx->settle_pending && ctx->has_applied) {
        if (ctx->settle_due_ms == 0u) {
            ctx->settle_due_ms = now_ms + ZVP_CAL_SETTLE_DELAY_MS;
        } else if (now_ms >= ctx->settle_due_ms) {
            (void)write_slot0_and_trigger(&ctx->ops, &ctx->applied_slot0);
            ctx->settle_pending = false;
            ctx->settle_due_ms = 0u;
        }
    }

    bool need_hw_br = (!ctx->has_hw_bright && ctx->ops.get_bright_level != NULL && ctx->bright_probe_tries < 20u);
    bool need_vph = (ctx->enabled && !ctx->compare_original &&
                     (!ctx->factory_captured || !ctx->has_applied));
    /* 仅在开机早期 VPH/亮度模型尚未就绪时做有界按需补刷，就绪并固化后平时 0 轮询 */
    if (need_hw_br || need_vph) {
        if (ctx->last_retry_ms == 0u ||
            (now_ms >= ctx->last_retry_ms &&
             (now_ms - ctx->last_retry_ms) >= ZVP_CAL_BOOT_RETRY_MS)) {
            ctx->last_retry_ms = now_ms;
            if (need_hw_br) {
                ctx->bright_probe_tries++;
                (void)zvp_color_cal_sync_external_bright(ctx, now_ms);
            }
            if (ctx->enabled && !ctx->compare_original &&
                (!ctx->factory_captured || !ctx->has_applied)) {
                if (apply_internal(ctx, now_ms) == 0) {
                    ctx->reapply_count++;
                }
            }
        }
    }
}

int zvp_color_cal_flush_cfg(zvp_color_cal_ctx_t *ctx)
{
    if (!ctx) {
        return -EINVAL;
    }
    ctx->cfg_dirty = false;
    if (!ctx->ops.atomic_write_file) {
        return -ENOSYS;
    }

    save_ctx_to_active_profile(ctx);
    zvp_cal_cfg_disk_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.magic = ZVP_CAL_CFG_MAGIC;
    cfg.version = ZVP_CAL_CFG_VERSION;
    cfg.enabled = ctx->enabled ? 1u : 0u;
    cfg.active_bright = (ctx->active_bright < ZVP_CAL_BRIGHT_COUNT) ? ctx->active_bright : (uint8_t)ZVP_CAL_BRIGHT_0;
    for (uint32_t b = 0u; b < ZVP_CAL_BRIGHT_COUNT; b++) {
        cfg.profiles[b].preset_idx = (ctx->profiles[b].preset_idx < ZVP_CAL_PRESET_COUNT)
                                         ? ctx->profiles[b].preset_idx
                                         : (uint8_t)ZVP_CAL_PRESET_CUSTOM;
        for (uint32_t i = 0u; i < ZVP_CAL_PARAM_COUNT; i++) {
            cfg.profiles[b].params.vals[i] = zvp_cal_clamp_param(ctx->profiles[b].params.vals[i]);
        }
    }
    cfg.crc32 = zvp_cal_crc32(&cfg, offsetof(zvp_cal_cfg_disk_t, crc32));
    return ctx->ops.atomic_write_file(ZVP_CAL_CFG_DIR, ZVP_CAL_CFG_PATH, &cfg, sizeof(cfg));
}

int zvp_color_cal_shutdown_reset(zvp_color_cal_ctx_t *ctx, bool delete_cfg)
{
    if (!ctx) {
        return -EINVAL;
    }
    ctx->enabled = false;
    ctx->compare_original = false;
    ctx->cfg_dirty = false;
    ctx->settle_pending = false;
    ctx->settle_due_ms = 0u;
    ctx->last_retry_ms = 0u;
    ctx->reapply_count = 0u;
    reset_all_profiles(ctx);
    snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s",
             ZVP_TR("未开启 · 使用出厂面板校准", "OFF · Factory panel cal", "Tắt · Màu LCD gốc"));

    int rc = 0;
    sync_source_templates(ctx, false);
    if (ctx->factory_captured) {
        zvp_cal_hw_payload_t base_pay;
        resolve_active_base_payload(ctx, &base_pay);
        rc = write_slot0_and_trigger(&ctx->ops, &base_pay);
        ctx->applied_slot0 = base_pay;
        ctx->has_applied = (rc == 0);
    }
    if (delete_cfg && ctx->ops.remove_file) {
        (void)ctx->ops.remove_file(ZVP_CAL_CFG_PATH);
    }
    return rc;
}
