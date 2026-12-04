#include "zvp_lut.h"
#include "zvp_i18n.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(zvp_lut_adjust_t) == 6, "zvp_lut_adjust_t must be 6 bytes");
_Static_assert(sizeof(zvp_lut_cfg_look_t) == 38, "zvp_lut_cfg_look_t must be 38 bytes");
_Static_assert(offsetof(zvp_lut_cfg_disk_v2_t, sharpness) == 40u + ZVP_LUT_VISIBLE_LOOKS * 38u, "v2 cfg sharpness offset mismatch");
_Static_assert(offsetof(zvp_lut_cfg_disk_v2_t, crc32) == 40u + ZVP_LUT_VISIBLE_LOOKS * 39u, "v2 cfg crc32 offset mismatch");
_Static_assert(sizeof(zvp_lut_cfg_disk_v2_t) == 44u + ZVP_LUT_VISIBLE_LOOKS * 39u, "v2 cfg size mismatch");
_Static_assert(offsetof(zvp_lut_cfg_disk_v3_t, sharpness) == 40u + ZVP_LUT_VISIBLE_LOOKS * 38u, "v3 cfg sharpness offset mismatch");
_Static_assert(offsetof(zvp_lut_cfg_disk_v3_t, grain) == 40u + ZVP_LUT_VISIBLE_LOOKS * 39u, "v3 cfg grain offset mismatch");
_Static_assert(offsetof(zvp_lut_cfg_disk_v3_t, soft) == 40u + ZVP_LUT_VISIBLE_LOOKS * 40u, "v3 cfg soft offset mismatch");
_Static_assert(offsetof(zvp_lut_cfg_disk_v3_t, crc32) == 40u + ZVP_LUT_VISIBLE_LOOKS * 41u, "v3 cfg crc32 offset mismatch");
_Static_assert(sizeof(zvp_lut_cfg_disk_v3_t) == 44u + ZVP_LUT_VISIBLE_LOOKS * 41u, "v3 cfg size mismatch");
_Static_assert(offsetof(zvp_lut_cfg_disk_t, sharpness) == 40u + ZVP_LUT_VISIBLE_LOOKS * 38u, "cfg sharpness offset mismatch");
_Static_assert(offsetof(zvp_lut_cfg_disk_t, grain) == 40u + ZVP_LUT_VISIBLE_LOOKS * 39u, "cfg grain offset mismatch");
_Static_assert(offsetof(zvp_lut_cfg_disk_t, soft) == 40u + ZVP_LUT_VISIBLE_LOOKS * 40u, "cfg soft offset mismatch");
_Static_assert(offsetof(zvp_lut_cfg_disk_t, favorite_ids) == 40u + ZVP_LUT_VISIBLE_LOOKS * 41u, "cfg favorite_ids offset mismatch");
_Static_assert(offsetof(zvp_lut_cfg_disk_t, crc32) == 44u + ZVP_LUT_VISIBLE_LOOKS * (41u + ZVP_LUT_ID_BYTES), "cfg crc32 offset mismatch");
_Static_assert(sizeof(zvp_lut_cfg_disk_t) == 48u + ZVP_LUT_VISIBLE_LOOKS * (41u + ZVP_LUT_ID_BYTES), "zvp_lut_cfg_disk_t size mismatch");
#endif

/* ZV-E10 原厂 Standard 6500K 8-Coef 实机标定基准（供 strength10 插值归零） */
static const int16_t k_stock_coef8_6500k[8] = {
    -30, -45, -107, 11, 95, 90, 141, 89,
};

/*
 * ZV-E10 原厂 Standard (got_4c44_tbl 槽位 0) 24-Coef 色度斜率与 6500K 参照增量：
 *   base = {29, -40, -31, 9, -34, -9, 20, -35}
 *   dyn_ref_offset = k_stock_coef8_6500k - base = corr_6500k + interp(d1, d2; 337,0,0,256,0)
 */
static const int16_t k_st_chroma_d1[8] = {
    -20, 21, -33, 26, 1, -22, -5, -3,
};
static const int16_t k_st_chroma_d2[8] = {
    -34, 22, -11, -18, 20, -33, 6, -11,
};
static const int16_t k_st_dyn_ref_6500k[8] = {
    -59, -5, -76, 2, 129, 99, 121, 124,
};

static char ascii_lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static bool ascii_contains_ci(const char *haystack, const char *needle)
{
    if (!haystack || !needle || !needle[0]) {
        return false;
    }
    for (size_t i = 0u; haystack[i] != '\0'; i++) {
        size_t j = 0u;
        while (needle[j] != '\0' && haystack[i + j] != '\0' &&
               ascii_lower(haystack[i + j]) == needle[j]) {
            j++;
        }
        if (needle[j] == '\0') {
            return true;
        }
    }
    return false;
}

static bool ascii_has_token_ci(const char *str, const char *tok)
{
    if (!str || !tok || !tok[0]) {
        return false;
    }
    size_t tlen = strlen(tok);
    for (size_t i = 0u; str[i] != '\0'; i++) {
        size_t j = 0u;
        while (j < tlen && str[i + j] != '\0' && ascii_lower(str[i + j]) == tok[j]) {
            j++;
        }
        if (j == tlen) {
            bool left_ok = (i == 0u) || (str[i - 1u] == '-' || str[i - 1u] == '_' || str[i - 1u] == ' ');
            char rc = str[i + tlen];
            bool right_ok = (rc == '\0') || (rc == '-' || rc == '_' || rc == ' ');
            if (left_ok && right_ok) {
                return true;
            }
        }
    }
    return false;
}

bool zvp_lut_look_is_monochrome(const char *look_id, const int16_t photo_mat[9])
{
    if (look_id && look_id[0] != '\0') {
        if (ascii_contains_ci(look_id, "mono") ||
            ascii_contains_ci(look_id, "sepia") ||
            ascii_has_token_ci(look_id, "bw") ||
            ascii_has_token_ci(look_id, "se")) {
            return true;
        }
    }
    if (photo_mat) {
        int32_t max_row_diff = 0;
        for (uint32_t c = 0u; c < 3u; c++) {
            int32_t r0 = photo_mat[c];
            int32_t r1 = photo_mat[3u + c];
            int32_t r2 = photo_mat[6u + c];
            int32_t d01 = (r0 > r1) ? (r0 - r1) : (r1 - r0);
            int32_t d02 = (r0 > r2) ? (r0 - r2) : (r2 - r0);
            int32_t d12 = (r1 > r2) ? (r1 - r2) : (r2 - r1);
            if (d01 > max_row_diff) max_row_diff = d01;
            if (d02 > max_row_diff) max_row_diff = d02;
            if (d12 > max_row_diff) max_row_diff = d12;
        }
        /* 三条输出通道权重几乎重合（<~4.7% Q10 色度分离）即判定为黑白/单色调风格 */
        if (max_row_diff <= 48) {
            return true;
        }
    }
    return false;
}

static int32_t dyn_asr8(int32_t v)
{
    return (v >= 0) ? (v >> 8) : -(((-v) + 255) >> 8);
}

static void fill_default_dyn_chroma_params(zvp_lut_slot_packet_t *pkt)
{
    memcpy(pkt->dyn_d1, k_st_chroma_d1, sizeof(pkt->dyn_d1));
    memcpy(pkt->dyn_d2, k_st_chroma_d2, sizeof(pkt->dyn_d2));
    memcpy(pkt->dyn_ref_offset, k_st_dyn_ref_6500k, sizeof(pkt->dyn_ref_offset));
    pkt->dyn_sat_mul_q10 = 1024u;
    pkt->dyn_pad = 0u;
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int16_t rd_le16s(const uint8_t *p)
{
    uint16_t u = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
    return (int16_t)u;
}

static double clamp_d(double v, double lo, double hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int32_t round_i32(double v)
{
    return (v >= 0.0) ? (int32_t)(v + 0.5) : (int32_t)(v - 0.5);
}

static bool id_equal(const char *a, const char *b)
{
    for (size_t i = 0u; i < ZVP_LUT_ID_BYTES; i++) {
        if (a[i] != b[i]) {
            return false;
        }
        if (a[i] == '\0') {
            return true;
        }
    }
    return false;
}

static uint8_t detect_embed_kind(const zvp_lut_ctx_t *ctx, const uint8_t *bytes, size_t size)
{
    if (!ctx || !bytes || size == 0u) {
        return 0u;
    }
    if (ctx->ops.default_bundle_data && ctx->ops.default_bundle_len == size &&
        memcmp(ctx->ops.default_bundle_data, bytes, size) == 0) {
        return 1u;
    }
    if (ctx->ops.fuji12_bundle_data && ctx->ops.fuji12_bundle_len == size &&
        memcmp(ctx->ops.fuji12_bundle_data, bytes, size) == 0) {
        return 2u;
    }
    if (ctx->ops.arri10_bundle_data && ctx->ops.arri10_bundle_len == size &&
        memcmp(ctx->ops.arri10_bundle_data, bytes, size) == 0) {
        return 3u;
    }
    return 0u;
}

static int validate_utf8_cstr(const uint8_t *src, size_t cap, char *out_name, size_t out_cap)
{
    size_t i = 0u;
    size_t used = 0u;
    while (i < cap && src[i] != 0u) {
        uint8_t first = src[i];
        size_t n = (first >= 0x20u && first < 0x7fu) ? 1u :
                   (first >= 0xc2u && first <= 0xdfu) ? 2u :
                   (first >= 0xe0u && first <= 0xefu) ? 3u :
                   (first >= 0xf0u && first <= 0xf4u) ? 4u : 0u;
        if (n == 0u || i + n >= cap) {
            return -EINVAL;
        }
        for (size_t j = 1u; j < n; j++) {
            if ((src[i + j] & 0xc0u) != 0x80u) {
                return -EINVAL;
            }
        }
        if ((first == 0xe0u && src[i + 1] < 0xa0u) ||
            (first == 0xedu && src[i + 1] >= 0xa0u) ||
            (first == 0xf0u && src[i + 1] < 0x90u) ||
            (first == 0xf4u && src[i + 1] >= 0x90u)) {
            return -EINVAL;
        }
        if (out_name && out_cap > 1u && i + n < out_cap) {
            memcpy(out_name + i, src + i, n);
            used = i + n;
        }
        i += n;
    }
    if (i == 0u || i == cap) {
        return -EINVAL;
    }
    if (out_name && out_cap > 0u) {
        out_name[used] = '\0';
    }
    for (; i < cap; i++) {
        if (src[i] != 0u) {
            return -EINVAL;
        }
    }
    return 0;
}

uint32_t zvp_lut_crc32(const void *data, size_t len)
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

bool zvp_lut_adjust_valid(zvp_lut_adjust_t a)
{
    return a.contrast >= -9 && a.contrast <= 9 &&
           a.saturation >= -9 && a.saturation <= 9 &&
           a.highlights >= -9 && a.highlights <= 9 &&
           a.shadows >= -9 && a.shadows <= 9 &&
           a.fade <= 9u &&
           a.strength10 >= ZVP_LUT_STRENGTH_MIN &&
           a.strength10 <= ZVP_LUT_STRENGTH_MAX;
}

bool zvp_lut_sharpness_valid(int value)
{
    return value >= ZVP_LUT_SHARPNESS_MIN && value <= ZVP_LUT_SHARPNESS_MAX;
}

bool zvp_lut_grain_valid(int value)
{
    return value >= ZVP_LUT_GRAIN_MIN && value <= ZVP_LUT_GRAIN_MAX;
}

bool zvp_lut_soft_valid(int value)
{
    return value >= ZVP_LUT_SOFT_MIN && value <= ZVP_LUT_SOFT_MAX;
}

uint32_t zvp_lut_pack_adjust(zvp_lut_adjust_t a)
{
    return (uint32_t)(a.contrast + 9) |
           ((uint32_t)(a.saturation + 9) << 5) |
           ((uint32_t)(a.highlights + 9) << 10) |
           ((uint32_t)(a.shadows + 9) << 15) |
           ((uint32_t)a.fade << 20) |
           ((uint32_t)a.strength10 << 24);
}

zvp_lut_adjust_t zvp_lut_unpack_adjust(uint32_t bits)
{
    zvp_lut_adjust_t a;
    a.contrast   = (int8_t)((int)(bits & 31u) - 9);
    a.saturation = (int8_t)((int)((bits >> 5) & 31u) - 9);
    a.highlights = (int8_t)((int)((bits >> 10) & 31u) - 9);
    a.shadows    = (int8_t)((int)((bits >> 15) & 31u) - 9);
    a.fade       = (uint8_t)((bits >> 20) & 15u);
    a.strength10 = (uint8_t)((bits >> 24) & 31u);
    return a;
}

void zvp_lut_fill_stock_packet(zvp_lut_slot_packet_t *out_pkt)
{
    if (!out_pkt) {
        return;
    }
    memset(out_pkt, 0, sizeof(*out_pkt));
    out_pkt->ch_mask = ZVP_COLOR_CH_MATRIX | ZVP_COLOR_CH_COEF8 | ZVP_COLOR_CH_GAMMA96 | ZVP_COLOR_CH_LUT3D;
    out_pkt->flags = ZVP_COLOR_FLAG_MATRIX_MUL | ZVP_COLOR_FLAG_DYN_CHROMA;
    memcpy(out_pkt->photo_matrix, g_zvp_stock_identity_mat3x3, sizeof(out_pkt->photo_matrix));
    memcpy(out_pkt->live_matrix, g_zvp_stock_identity_mat3x3, sizeof(out_pkt->live_matrix));
    memcpy(out_pkt->photo_coef, k_stock_coef8_6500k, sizeof(out_pkt->photo_coef));
    memcpy(out_pkt->live_coef, k_stock_coef8_6500k, sizeof(out_pkt->live_coef));
    fill_default_dyn_chroma_params(out_pkt);
    out_pkt->lut_blend_y = 32u;
    out_pkt->lut_blend_c = 32u;
    out_pkt->lut_mode_flag = 1u;
    out_pkt->lut_bypass_hi = 0u;
    memcpy(out_pkt->ec_sub0_y96, g_zvp_stock_ec_gamma_sub0, sizeof(out_pkt->ec_sub0_y96));
    memcpy(out_pkt->ec_sub1_y96, g_zvp_stock_ec_gamma_sub1, sizeof(out_pkt->ec_sub1_y96));
    for (uint32_t i = 0u; i < 9u; i++) {
        out_pkt->ec_sub0_exps[i] = (uint8_t)g_zvp_stock_ec_gamma_sub0[96u + i];
        out_pkt->ec_sub1_exps[i] = (uint8_t)g_zvp_stock_ec_gamma_sub1[96u + i];
    }
}

static void decode_slot_packet(const uint8_t *e, uint32_t slot, zvp_lut_slot_packet_t *pkt)
{
    memset(pkt, 0, sizeof(*pkt));
    pkt->slot_idx = slot;
    pkt->ch_mask = rd_le32(e + 112);
    pkt->flags = rd_le32(e + 116);
    for (uint32_t i = 0u; i < 9u; i++) {
        pkt->photo_matrix[i] = rd_le16s(e + 120u + i * 2u);
        pkt->live_matrix[i] = rd_le16s(e + 138u + i * 2u);
    }
    for (uint32_t i = 0u; i < 8u; i++) {
        pkt->photo_coef[i] = rd_le16s(e + 156u + i * 2u);
        pkt->live_coef[i] = rd_le16s(e + 172u + i * 2u);
    }
    pkt->lut_blend_y = e[188];
    pkt->lut_blend_c = e[189];
    pkt->lut_mode_flag = e[190];
    pkt->lut_bypass_hi = e[191];
    for (uint32_t i = 0u; i < ZVP_COLOR_LUT3D_ENTRIES; i++) {
        pkt->grid1620[i] = rd_le32(e + 192u + i * 4u);
    }
    for (uint32_t i = 0u; i < 96u; i++) {
        pkt->ec_sub0_y96[i] = rd_le32(e + 1812u + i * 4u);
        pkt->ec_sub1_y96[i] = rd_le32(e + 2196u + i * 4u);
    }
    memcpy(pkt->ec_sub0_exps, e + 2580, 9u);
    memcpy(pkt->ec_sub1_exps, e + 2589, 9u);
    fill_default_dyn_chroma_params(pkt);
    if ((pkt->ch_mask & ZVP_COLOR_CH_COEF8) != 0u &&
        !zvp_lut_look_is_monochrome((const char *)e, pkt->photo_matrix)) {
        pkt->flags |= ZVP_COLOR_FLAG_DYN_CHROMA;
    } else {
        pkt->flags &= ~ZVP_COLOR_FLAG_DYN_CHROMA;
    }
}

static int validate_ec_exps(const uint8_t exps[9])
{
    uint32_t sum = 0u;
    for (uint32_t i = 0u; i < 9u; i++) {
        if (exps[i] > 6u) {
            return -EINVAL;
        }
        sum += (1u << exps[i]);
    }
    return (sum == 96u) ? 0 : -EINVAL;
}

int zvp_lut_validate_bundle(const uint8_t *bytes, size_t size, uint32_t *out_count, uint32_t *out_digest)
{
    if (!bytes || size < (size_t)(ZVP_LUT_BUNDLE_HEADER + 4u) || size > ZVP_LUT_BUNDLE_MAX_BYTES) {
        return -EINVAL;
    }
    if (memcmp(bytes, ZVP_LUT_BUNDLE_MAGIC, 8u) != 0) {
        return -EINVAL;
    }
    uint32_t ver = rd_le32(bytes + 8);
    uint32_t count = rd_le32(bytes + 12);
    uint32_t entry_sz = rd_le32(bytes + 16);
    if (ver != 1u || count == 0u || count > ZVP_LUT_VISIBLE_LOOKS ||
        entry_sz != ZVP_LUT_BUNDLE_ENTRY ||
        size != (size_t)ZVP_LUT_BUNDLE_HEADER + (size_t)count * ZVP_LUT_BUNDLE_ENTRY + 4u) {
        return -EINVAL;
    }
    uint32_t digest = rd_le32(bytes + size - 4u);
    if (zvp_lut_crc32(bytes, size - 4u) != digest) {
        return -EINVAL;
    }

    for (uint32_t i = 0u; i < count; i++) {
        const uint8_t *e = bytes + ZVP_LUT_BUNDLE_HEADER + i * ZVP_LUT_BUNDLE_ENTRY;
        if (zvp_lut_crc32(e, ZVP_LUT_BUNDLE_ENTRY - 4u) != rd_le32(e + ZVP_LUT_BUNDLE_ENTRY - 4u)) {
            return -EINVAL;
        }
        if (validate_utf8_cstr(e, ZVP_LUT_ID_BYTES, NULL, 0u) != 0 ||
            validate_utf8_cstr(e + 32, ZVP_LUT_NAME_BYTES, NULL, 0u) != 0 ||
            validate_utf8_cstr(e + 96, ZVP_LUT_SHORT_BYTES, NULL, 0u) != 0) {
            return -EINVAL;
        }
        if (e[110] != 0u || e[111] != 0u) {
            return -EINVAL;
        }
        for (uint32_t j = 0u; j < i; j++) {
            const uint8_t *ej = bytes + ZVP_LUT_BUNDLE_HEADER + j * ZVP_LUT_BUNDLE_ENTRY;
            if (id_equal((const char *)ej, (const char *)e)) {
                return -EINVAL;
            }
        }

        zvp_lut_adjust_t a;
        a.contrast   = (int8_t)e[104];
        a.saturation = (int8_t)e[105];
        a.highlights = (int8_t)e[106];
        a.shadows    = (int8_t)e[107];
        a.fade       = e[108];
        a.strength10 = e[109];
        if (!zvp_lut_adjust_valid(a)) {
            return -EINVAL;
        }

        zvp_lut_slot_packet_t pkt;
        decode_slot_packet(e, i, &pkt);
        if (pkt.ch_mask == 0u ||
            validate_ec_exps(pkt.ec_sub0_exps) != 0 ||
            validate_ec_exps(pkt.ec_sub1_exps) != 0) {
            return -EINVAL;
        }
        for (uint32_t j = 0u; j < 9u; j++) {
            if (pkt.photo_matrix[j] < -4096 || pkt.photo_matrix[j] > 4096 ||
                pkt.live_matrix[j] < -4096 || pkt.live_matrix[j] > 4096) {
                return -EINVAL;
            }
        }
        for (uint32_t j = 0u; j < 8u; j++) {
            int lo = (j < 4u) ? -127 : 0;
            if (pkt.photo_coef[j] < lo || pkt.photo_coef[j] > 255 ||
                pkt.live_coef[j] < lo || pkt.live_coef[j] > 255) {
                return -EINVAL;
            }
        }
        for (uint32_t j = 0u; j < 96u; j++) {
            if (pkt.ec_sub0_y96[j] > 65500u || pkt.ec_sub1_y96[j] > 65500u) {
                return -EINVAL;
            }
            if (j > 0u &&
                (pkt.ec_sub0_y96[j] < pkt.ec_sub0_y96[j - 1u] ||
                 pkt.ec_sub1_y96[j] < pkt.ec_sub1_y96[j - 1u])) {
                return -EINVAL;
            }
        }
        for (uint32_t j = 0u; j < ZVP_COLOR_LUT3D_ENTRIES; j++) {
            if ((pkt.grid1620[j] & ~0x007f7f7fu) != 0u) {
                return -EINVAL;
            }
        }
    }

    if (out_count) *out_count = count;
    if (out_digest) *out_digest = digest;
    return 0;
}

static int parse_bundle_into_ctx(zvp_lut_ctx_t *ctx, const uint8_t *bytes, size_t size)
{
    uint32_t count = 0u, digest = 0u;
    if (!ctx) {
        return -EINVAL;
    }
    int vrc = zvp_lut_validate_bundle(bytes, size, &count, &digest);
    if (vrc != 0) {
        return vrc;
    }

    memset(ctx->look_ids, 0, sizeof(ctx->look_ids));
    memset(ctx->look_names, 0, sizeof(ctx->look_names));
    memset(ctx->look_short_names, 0, sizeof(ctx->look_short_names));
    memset(ctx->default_adjust, 0, sizeof(ctx->default_adjust));
    memset(ctx->adjust, 0, sizeof(ctx->adjust));
    memset(ctx->grain, 0, sizeof(ctx->grain));
    memset(ctx->soft, 0, sizeof(ctx->soft));
    for (uint32_t i = 0u; i < ZVP_LUT_NUM_SLOTS; i++) {
        ctx->sharpness[i] = ZVP_LUT_SHARPNESS_NATIVE;
        ctx->default_adjust[i].strength10 = 10u;
        ctx->adjust[i].strength10 = 10u;
    }
    snprintf(ctx->look_names[0], sizeof(ctx->look_names[0]), "%s", ZVP_TR("关闭滤镜 (原厂)", "Filter OFF (Stock)", "Tắt lọc (màu gốc)"));
    snprintf(ctx->look_short_names[0], sizeof(ctx->look_short_names[0]), "%s", "OFF");

    for (uint32_t i = 1u; i <= count; i++) {
        const uint8_t *e = bytes + ZVP_LUT_BUNDLE_HEADER + (i - 1u) * ZVP_LUT_BUNDLE_ENTRY;
        memcpy(ctx->look_ids[i], e, ZVP_LUT_ID_BYTES);
        (void)validate_utf8_cstr(e + 32, ZVP_LUT_NAME_BYTES, ctx->look_names[i], sizeof(ctx->look_names[i]));
        (void)validate_utf8_cstr(e + 96, ZVP_LUT_SHORT_BYTES, ctx->look_short_names[i], sizeof(ctx->look_short_names[i]));

        zvp_lut_adjust_t a;
        a.contrast   = (int8_t)e[104];
        a.saturation = (int8_t)e[105];
        a.highlights = (int8_t)e[106];
        a.shadows    = (int8_t)e[107];
        a.fade       = e[108];
        a.strength10 = e[109];
        ctx->default_adjust[i] = a;
        ctx->adjust[i] = a;
    }

    if (bytes != ctx->bundle_bytes) {
        memcpy(ctx->bundle_bytes, bytes, size);
    }
    ctx->bundle_digest = digest;
    ctx->bundle_size = (uint32_t)size;
    ctx->num_slots = count + 1u;
    ctx->active_embed_kind = detect_embed_kind(ctx, bytes, size);
    ctx->bundle_ready = true;
    return 0;
}

static bool cfg_valid(const zvp_lut_cfg_disk_t *cfg)
{
    if (!cfg || cfg->magic != ZVP_LUT_CFG_MAGIC || cfg->version != ZVP_LUT_CFG_VERSION ||
        cfg->favorite_count > ZVP_LUT_VISIBLE_LOOKS) {
        return false;
    }
    return zvp_lut_crc32(cfg, sizeof(*cfg) - sizeof(cfg->crc32)) == cfg->crc32;
}

static bool cfg_valid_v3(const zvp_lut_cfg_disk_v3_t *cfg)
{
    if (!cfg || cfg->magic != ZVP_LUT_CFG_MAGIC || cfg->version != ZVP_LUT_CFG_VERSION_V3) {
        return false;
    }
    return zvp_lut_crc32(cfg, sizeof(*cfg) - sizeof(cfg->crc32)) == cfg->crc32;
}

static bool cfg_valid_v2(const zvp_lut_cfg_disk_v2_t *cfg)
{
    if (!cfg || cfg->magic != ZVP_LUT_CFG_MAGIC || cfg->version != 2u) {
        return false;
    }
    return zvp_lut_crc32(cfg, sizeof(*cfg) - sizeof(cfg->crc32)) == cfg->crc32;
}

static bool read_cfg_from_disk(const zvp_lut_ctx_t *ctx, zvp_lut_cfg_disk_t *out_cfg)
{
    if (!ctx || !ctx->ops.read_file || !out_cfg) {
        return false;
    }
    zvp_lut_cfg_disk_t *buf = (zvp_lut_cfg_disk_t *)calloc(1u, sizeof(zvp_lut_cfg_disk_t));
    if (!buf) {
        return false;
    }
    size_t got = 0u;
    bool ok = false;
    if (ctx->ops.read_file(ZVP_LUT_CFG_PATH, buf, sizeof(*buf), &got) == 0) {
        if (got == sizeof(*buf) && cfg_valid(buf)) {
            *out_cfg = *buf;
            ok = true;
        } else if (got == sizeof(zvp_lut_cfg_disk_v3_t)) {
            zvp_lut_cfg_disk_v3_t v3;
            memcpy(&v3, buf, sizeof(v3));
            if (cfg_valid_v3(&v3)) {
                memset(out_cfg, 0, sizeof(*out_cfg));
                out_cfg->magic = ZVP_LUT_CFG_MAGIC;
                out_cfg->version = ZVP_LUT_CFG_VERSION;
                memcpy(out_cfg->selected_id, v3.selected_id, sizeof(out_cfg->selected_id));
                memcpy(out_cfg->looks, v3.looks, sizeof(out_cfg->looks));
                memcpy(out_cfg->sharpness, v3.sharpness, sizeof(out_cfg->sharpness));
                memcpy(out_cfg->grain, v3.grain, sizeof(out_cfg->grain));
                memcpy(out_cfg->soft, v3.soft, sizeof(out_cfg->soft));
                ok = true;
            }
        } else if (got == sizeof(zvp_lut_cfg_disk_v2_t)) {
            zvp_lut_cfg_disk_v2_t v2;
            memcpy(&v2, buf, sizeof(v2));
            if (cfg_valid_v2(&v2)) {
                memset(out_cfg, 0, sizeof(*out_cfg));
                out_cfg->magic = ZVP_LUT_CFG_MAGIC;
                out_cfg->version = ZVP_LUT_CFG_VERSION;
                memcpy(out_cfg->selected_id, v2.selected_id, sizeof(out_cfg->selected_id));
                memcpy(out_cfg->looks, v2.looks, sizeof(out_cfg->looks));
                memcpy(out_cfg->sharpness, v2.sharpness, sizeof(out_cfg->sharpness));
                ok = true;
            }
        }
    }
    free(buf);
    return ok;
}

static void lut_refresh_favorite_flags(zvp_lut_ctx_t *ctx)
{
    if (!ctx) return;
    memset(ctx->favorite, 0, sizeof(ctx->favorite));
    uint32_t fcnt = (ctx->favorite_count <= ZVP_LUT_VISIBLE_LOOKS)
                        ? (uint32_t)ctx->favorite_count
                        : (uint32_t)ZVP_LUT_VISIBLE_LOOKS;
    for (uint32_t i = 1u; i < ctx->num_slots; i++) {
        const char *id = ctx->look_ids[i];
        if (!id[0]) continue;
        for (uint32_t f = 0u; f < fcnt; f++) {
            if (id_equal(id, ctx->favorite_ids[f])) {
                ctx->favorite[i] = true;
                break;
            }
        }
    }
}

static void load_cfg_from_disk(zvp_lut_ctx_t *ctx)
{
    ctx->active_sel = 0u;
    if (!ctx || !ctx->bundle_ready) {
        return;
    }

    zvp_lut_cfg_disk_t *cfg = (zvp_lut_cfg_disk_t *)calloc(1u, sizeof(zvp_lut_cfg_disk_t));
    if (!cfg) {
        lut_refresh_favorite_flags(ctx);
        return;
    }
    if (!read_cfg_from_disk(ctx, cfg)) {
        free(cfg);
        lut_refresh_favorite_flags(ctx);
        return;
    }

    uint32_t fcnt = (cfg->favorite_count <= ZVP_LUT_VISIBLE_LOOKS)
                        ? (uint32_t)cfg->favorite_count
                        : (uint32_t)ZVP_LUT_VISIBLE_LOOKS;
    memset(ctx->favorite_ids, 0, sizeof(ctx->favorite_ids));
    ctx->favorite_count = 0u;
    for (uint32_t f = 0u; f < fcnt; f++) {
        if (cfg->favorite_ids[f][0] != '\0') {
            memcpy(ctx->favorite_ids[ctx->favorite_count], cfg->favorite_ids[f], ZVP_LUT_ID_BYTES);
            ctx->favorite_ids[ctx->favorite_count][ZVP_LUT_ID_BYTES - 1u] = '\0';
            ctx->favorite_count++;
        }
    }

    for (uint32_t i = 1u; i < ctx->num_slots; i++) {
        const char *id = ctx->look_ids[i];
        if (id_equal(id, cfg->selected_id)) {
            ctx->active_sel = i;
        }
        for (uint32_t j = 0u; j < ZVP_LUT_VISIBLE_LOOKS; j++) {
            const zvp_lut_cfg_look_t *entry = &cfg->looks[j];
            if (id_equal(id, entry->id) && zvp_lut_adjust_valid(entry->adjust)) {
                ctx->adjust[i] = entry->adjust;
                if (zvp_lut_sharpness_valid(cfg->sharpness[j])) {
                    ctx->sharpness[i] = cfg->sharpness[j];
                }
                if (zvp_lut_grain_valid(cfg->grain[j])) {
                    ctx->grain[i] = cfg->grain[j];
                }
                if (zvp_lut_soft_valid(cfg->soft[j])) {
                    ctx->soft[i] = cfg->soft[j];
                }
                break;
            }
        }
    }
    free(cfg);
    lut_refresh_favorite_flags(ctx);
}

static int save_cfg_to_disk(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->ops.atomic_write_file || !ctx->bundle_ready) {
        return -ENOSYS;
    }

    zvp_lut_cfg_disk_t *cfg = (zvp_lut_cfg_disk_t *)calloc(1u, sizeof(zvp_lut_cfg_disk_t));
    if (!cfg) {
        return -ENOMEM;
    }
    cfg->magic = ZVP_LUT_CFG_MAGIC;
    cfg->version = ZVP_LUT_CFG_VERSION;
    if (ctx->active_sel > 0u && ctx->active_sel < ctx->num_slots) {
        memcpy(cfg->selected_id, ctx->look_ids[ctx->active_sel], ZVP_LUT_ID_BYTES);
    }
    uint32_t count = (ctx->num_slots > 1u) ? (ctx->num_slots - 1u) : 0u;
    if (count > ZVP_LUT_VISIBLE_LOOKS) {
        count = ZVP_LUT_VISIBLE_LOOKS;
    }
    for (uint32_t j = 0u; j < count; j++) {
        uint32_t slot = j + 1u;
        memcpy(cfg->looks[j].id, ctx->look_ids[slot], ZVP_LUT_ID_BYTES);
        cfg->looks[j].adjust = ctx->adjust[slot];
        cfg->sharpness[j] = ctx->sharpness[slot];
        cfg->grain[j] = ctx->grain[slot];
        cfg->soft[j] = ctx->soft[slot];
    }
    uint8_t fcnt = (ctx->favorite_count <= ZVP_LUT_VISIBLE_LOOKS) ? ctx->favorite_count : (uint8_t)ZVP_LUT_VISIBLE_LOOKS;
    cfg->favorite_count = fcnt;
    for (uint8_t f = 0u; f < fcnt; f++) {
        memcpy(cfg->favorite_ids[f], ctx->favorite_ids[f], ZVP_LUT_ID_BYTES);
    }
    cfg->crc32 = zvp_lut_crc32(cfg, sizeof(*cfg) - sizeof(cfg->crc32));

    int rc = ctx->ops.atomic_write_file(ZVP_LUT_DIR_PATH, ZVP_LUT_CFG_PATH, cfg, sizeof(*cfg));
    free(cfg);
    ctx->last_cfg_rc = rc;
    if (rc == 0) {
        ctx->cfg_dirty = false;
    }
    return rc;
}

static int8_t sign_ext7(uint32_t bits7)
{
    uint32_t v = bits7 & 0x7Fu;
    return (v & 0x40u) ? (int8_t)(v | 0xFFFFFF80u) : (int8_t)v;
}

static void apply_sat_to_matrix(double sat_mul, int16_t io_mat[9])
{
    const double lr = 0.299;
    const double lg = 0.587;
    const double lb = 0.114;
    double inv_s = 1.0 - sat_mul;
    double sm[3][3] = {
        { inv_s * lr + sat_mul, inv_s * lg,           inv_s * lb           },
        { inv_s * lr,           inv_s * lg + sat_mul, inv_s * lb           },
        { inv_s * lr,           inv_s * lg,           inv_s * lb + sat_mul }
    };
    double bm[3][3];
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            bm[r][c] = (double)io_mat[r * 3 + c] / 1024.0;
        }
    }
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) {
            double acc = sm[r][0] * bm[0][c] + sm[r][1] * bm[1][c] + sm[r][2] * bm[2][c];
            int32_t q = round_i32(acc * 1024.0);
            if (q < -4096) q = -4096;
            if (q > 4096) q = 4096;
            io_mat[r * 3 + c] = (int16_t)q;
        }
    }
}

static void apply_tone_curve_adj(uint32_t y96[96], zvp_lut_adjust_t adj)
{
    double c_w = (double)adj.contrast * 0.055;
    double h_w = (double)adj.highlights * 0.055;
    double d_w = (double)adj.shadows * 0.065;
    double fade_lift = (double)adj.fade * 0.015;
    uint32_t prev_g = 0u;

    for (uint32_t i = 0u; i < 96u; i++) {
        double u = clamp_d((double)y96[i] / 65500.0, 0.0, 1.0);
        double v = u;
        if (adj.contrast != 0) {
            double s_curve = v * v * (3.0 - 2.0 * v);
            v = clamp_d(v + (s_curve - v) * c_w * 1.4, 0.0, 1.0);
        }
        if (adj.highlights != 0) {
            v = clamp_d(v + (u * u) * (1.0 - u) * h_w, 0.0, 1.0);
        }
        if (adj.shadows != 0) {
            v = clamp_d(v + ((1.0 - u) * (1.0 - u)) * u * d_w, 0.0, 1.0);
        }
        if (adj.fade > 0u) {
            v = fade_lift + v * (1.0 - fade_lift);
        }
        int32_t q = round_i32(clamp_d(v, 0.0, 1.0) * 65500.0);
        if (q < 0) q = 0;
        if (q > 65500) q = 65500;
        if (i > 0u && (uint32_t)q < prev_g) {
            q = (int32_t)prev_g;
        }
        y96[i] = (uint32_t)q;
        prev_g = (uint32_t)q;
    }
}

void zvp_lut_apply_adjust_to_packet(const zvp_lut_slot_packet_t *src_pkt,
                                    zvp_lut_adjust_t adj,
                                    zvp_lut_slot_packet_t *out_pkt)
{
    if (!out_pkt) {
        return;
    }
    if (!src_pkt) {
        zvp_lut_fill_stock_packet(out_pkt);
        return;
    }
    memcpy(out_pkt, src_pkt, sizeof(*out_pkt));

    if (!zvp_lut_adjust_valid(adj)) {
        return;
    }

    double s = (double)adj.strength10 / 10.0;
    if (adj.strength10 != ZVP_LUT_STRENGTH_DEFAULT) {
        for (uint32_t i = 0u; i < 9u; i++) {
            int16_t id_m = g_zvp_stock_identity_mat3x3[i];
            int32_t pm = round_i32((double)id_m + ((double)src_pkt->photo_matrix[i] - (double)id_m) * s);
            int32_t lm = round_i32((double)id_m + ((double)src_pkt->live_matrix[i]  - (double)id_m) * s);
            if (pm < -4096) pm = -4096;
            if (pm > 4096) pm = 4096;
            if (lm < -4096) lm = -4096;
            if (lm > 4096) lm = 4096;
            out_pkt->photo_matrix[i] = (int16_t)pm;
            out_pkt->live_matrix[i]  = (int16_t)lm;
        }
        for (uint32_t i = 0u; i < 8u; i++) {
            int16_t st_c = k_stock_coef8_6500k[i];
            int32_t pc = round_i32((double)st_c + ((double)src_pkt->photo_coef[i] - (double)st_c) * s);
            int32_t lc = round_i32((double)st_c + ((double)src_pkt->live_coef[i]  - (double)st_c) * s);
            int32_t lo = (i < 4u) ? -127 : 0;
            out_pkt->photo_coef[i] = (int16_t)((pc < lo) ? lo : ((pc > 255) ? 255 : pc));
            out_pkt->live_coef[i]  = (int16_t)((lc < lo) ? lo : ((lc > 255) ? 255 : lc));
        }
        for (uint32_t i = 0u; i < ZVP_COLOR_LUT3D_ENTRIES; i++) {
            uint32_t w = src_pkt->grid1620[i];
            int32_t dy  = round_i32((double)sign_ext7(w >> 16) * s);
            int32_t dcb = round_i32((double)sign_ext7(w >> 8)  * s);
            int32_t dcr = round_i32((double)sign_ext7(w)       * s);
            if (dy < -64) dy = -64;
            if (dy > 63) dy = 63;
            if (dcb < -64) dcb = -64;
            if (dcb > 63) dcb = 63;
            if (dcr < -64) dcr = -64;
            if (dcr > 63) dcr = 63;
            out_pkt->grid1620[i] = (((uint32_t)dy & 0x7Fu) << 16) |
                                   (((uint32_t)dcb & 0x7Fu) << 8) |
                                   ((uint32_t)dcr & 0x7Fu);
        }
        for (uint32_t i = 0u; i < 96u; i++) {
            int32_t y0 = round_i32((double)g_zvp_stock_ec_gamma_sub0[i] +
                                   ((double)src_pkt->ec_sub0_y96[i] - (double)g_zvp_stock_ec_gamma_sub0[i]) * s);
            int32_t y1 = round_i32((double)g_zvp_stock_ec_gamma_sub1[i] +
                                   ((double)src_pkt->ec_sub1_y96[i] - (double)g_zvp_stock_ec_gamma_sub1[i]) * s);
            if (y0 < 0) y0 = 0;
            if (y0 > 65500) y0 = 65500;
            if (y1 < 0) y1 = 0;
            if (y1 > 65500) y1 = 65500;
            if (i > 0u && (uint32_t)y0 < out_pkt->ec_sub0_y96[i - 1u]) y0 = (int32_t)out_pkt->ec_sub0_y96[i - 1u];
            if (i > 0u && (uint32_t)y1 < out_pkt->ec_sub1_y96[i - 1u]) y1 = (int32_t)out_pkt->ec_sub1_y96[i - 1u];
            out_pkt->ec_sub0_y96[i] = (uint32_t)y0;
            out_pkt->ec_sub1_y96[i] = (uint32_t)y1;
        }
    }

    if (adj.saturation != 0) {
        double sat_mul = 1.0 + (double)adj.saturation * 0.04;
        if (sat_mul < 0.25) sat_mul = 0.25;
        apply_sat_to_matrix(sat_mul, out_pkt->photo_matrix);
        apply_sat_to_matrix(sat_mul, out_pkt->live_matrix);
        out_pkt->ch_mask |= ZVP_COLOR_CH_MATRIX;
    }

    if (adj.contrast != 0 || adj.highlights != 0 || adj.shadows != 0 || adj.fade > 0u) {
        apply_tone_curve_adj(out_pkt->ec_sub0_y96, adj);
        apply_tone_curve_adj(out_pkt->ec_sub1_y96, adj);
        out_pkt->ch_mask |= ZVP_COLOR_CH_GAMMA96;
    }
}

/* ============================================================================
 * 净室 LIRO + Ping-Pong SHM 物理内存操作
 * ========================================================================== */

static int phys_read32(const zvp_lut_ctx_t *ctx, uint32_t paddr, uint32_t *out_val)
{
    if (!ctx || !ctx->ops.phys_read || !out_val) {
        return -ENOSYS;
    }
    return ctx->ops.phys_read(paddr, out_val, sizeof(*out_val));
}

static int phys_write32_verify(const zvp_lut_ctx_t *ctx, uint32_t paddr, uint32_t val)
{
    if (!ctx || !ctx->ops.phys_write) {
        return -ENOSYS;
    }
    int rc = ctx->ops.phys_write(paddr, &val, sizeof(val));
    if (rc != 0) {
        return rc;
    }
    if (ctx->ops.phys_read) {
        uint32_t rb = ~val;
        rc = ctx->ops.phys_read(paddr, &rb, sizeof(rb));
        if (rc != 0) {
            return rc;
        }
        if (rb != val) {
            return -EIO;
        }
    }
    return 0;
}

static int phys_write_buf_verify(const zvp_lut_ctx_t *ctx, uint32_t paddr, const void *buf, size_t len)
{
    if (!ctx || !ctx->ops.phys_write || !buf || len == 0u) {
        return -EINVAL;
    }
    int rc = ctx->ops.phys_write(paddr, buf, len);
    if (rc != 0) {
        return rc;
    }
    if (ctx->ops.phys_read) {
        uint8_t *rb = (uint8_t *)malloc(len);
        if (!rb) {
            return -ENOMEM;
        }
        rc = ctx->ops.phys_read(paddr, rb, len);
        if (rc == 0 && memcmp(rb, buf, len) != 0) {
            rc = -EIO;
        }
        free(rb);
    }
    return rc;
}

static int parse_and_validate_hook_header(const zvp_lut_ctx_t *ctx, zvp_color_header_t *out_hdr)
{
    if (!ctx || !ctx->ops.hook_blob_data ||
        ctx->ops.hook_blob_len < sizeof(zvp_color_header_t) ||
        ctx->ops.hook_blob_len > ZVP_COLOR_CODE_SIZE) {
        return -EINVAL;
    }
    memcpy(out_hdr, ctx->ops.hook_blob_data, sizeof(*out_hdr));
    if (out_hdr->hdr_magic != ZVP_COLOR_HDR_MAGIC ||
        out_hdr->proto_ver != ZVP_COLOR_PROTO_VER ||
        out_hdr->code_vma != ZVP_COLOR_CODE_VMA ||
        out_hdr->shm_vma != ZVP_COLOR_SHM_VMA) {
        return -EINVAL;
    }
    uint32_t lo = ZVP_COLOR_CODE_VMA;
    uint32_t hi = ZVP_COLOR_CODE_VMA + (uint32_t)ctx->ops.hook_blob_len;
    if ((out_hdr->sync_ec_dir_fn & 1u) == 0u || out_hdr->sync_ec_dir_fn < lo || out_hdr->sync_ec_dir_fn >= hi) {
        return -EINVAL;
    }
    for (uint32_t i = 0u; i < ZVP_COLOR_CAP_ACTIVE_SLOTS; i++) {
        uint32_t fn = out_hdr->cap_thunks[i];
        if ((fn & 1u) == 0u || fn < lo || fn >= hi) {
            return -EINVAL;
        }
    }
    for (uint32_t i = 0u; i < ZVP_COLOR_LIVE_UNIQUE_FNS; i++) {
        uint32_t fn = out_hdr->live_thunks[i];
        if ((fn & 1u) == 0u || fn < lo || fn >= hi) {
            return -EINVAL;
        }
    }
    return 0;
}

static void packet_to_bank(const zvp_lut_slot_packet_t *pkt, uint32_t gen, zvp_color_bank_t *out_bank)
{
    memset(out_bank, 0, sizeof(*out_bank));
    out_bank->generation = gen;
    out_bank->ch_mask = pkt->ch_mask;
    out_bank->flags = pkt->flags;
    memcpy(out_bank->photo_mat3x3, pkt->photo_matrix, sizeof(out_bank->photo_mat3x3));
    memcpy(out_bank->live_mat3x3, pkt->live_matrix, sizeof(out_bank->live_mat3x3));
    memcpy(out_bank->photo_coef8, pkt->photo_coef, sizeof(out_bank->photo_coef8));
    memcpy(out_bank->live_coef8, pkt->live_coef, sizeof(out_bank->live_coef8));
    out_bank->lut_blend_y = pkt->lut_blend_y;
    out_bank->lut_blend_c = pkt->lut_blend_c;
    out_bank->lut_mode_flag = pkt->lut_mode_flag;
    out_bank->reserved0 = pkt->lut_bypass_hi;
    memcpy(out_bank->lut3d_hw, pkt->grid1620, sizeof(out_bank->lut3d_hw));

    memcpy(out_bank->ec_rec_sub0.y, pkt->ec_sub0_y96, sizeof(out_bank->ec_rec_sub0.y));
    memcpy(out_bank->ec_rec_sub1.y, pkt->ec_sub1_y96, sizeof(out_bank->ec_rec_sub1.y));
    for (uint32_t i = 0u; i < 9u; i++) {
        out_bank->ec_rec_sub0.exps[i] = (uint32_t)pkt->ec_sub0_exps[i];
        out_bank->ec_rec_sub1.exps[i] = (uint32_t)pkt->ec_sub1_exps[i];
    }
    out_bank->ec_rec_sub0.bit_depth = 12u;
    out_bank->ec_rec_sub0.flag0 = 0u;
    out_bank->ec_rec_sub0.flag1 = 1u;
    out_bank->ec_rec_sub0.flag2 = 1u;

    out_bank->ec_rec_sub1.bit_depth = 12u;
    out_bank->ec_rec_sub1.flag0 = 0u;
    out_bank->ec_rec_sub1.flag1 = 0u;
    out_bank->ec_rec_sub1.flag2 = 1u;

    memcpy(out_bank->dyn_d1, pkt->dyn_d1, sizeof(out_bank->dyn_d1));
    memcpy(out_bank->dyn_d2, pkt->dyn_d2, sizeof(out_bank->dyn_d2));
    memcpy(out_bank->dyn_ref_offset, pkt->dyn_ref_offset, sizeof(out_bank->dyn_ref_offset));
    out_bank->dyn_sat_mul_q10 = pkt->dyn_sat_mul_q10;
    if (zvp_lut_look_is_monochrome(NULL, pkt->photo_matrix)) {
        out_bank->flags &= ~ZVP_COLOR_FLAG_DYN_CHROMA;
    }
}

uint32_t zvp_lut_eval_dyn_coef8(const zvp_lut_slot_packet_t *pkt,
                                bool is_capture,
                                const int16_t corr[8],
                                const uint16_t weights[5],
                                int16_t out_coef[8])
{
    if (!pkt || !out_coef) {
        return 0u;
    }
    const int16_t *src = is_capture ? pkt->photo_coef : pkt->live_coef;
    if ((pkt->flags & ZVP_COLOR_FLAG_DYN_CHROMA) == 0u || !corr || !weights) {
        memcpy(out_coef, src, 8u * sizeof(int16_t));
        return 0u;
    }
    uint16_t r1 = weights[0];
    uint16_t w1 = weights[2];
    uint16_t w2 = weights[3];
    uint16_t blend = weights[4];
    if (r1 > 1024u || blend > 256u || ((uint32_t)w1 + (uint32_t)w2) > 256u) {
        memcpy(out_coef, src, 8u * sizeof(int16_t));
        return 0u;
    }
    for (uint32_t i = 0u; i < 8u; i++) {
        int32_t a_d = dyn_asr8((int32_t)pkt->dyn_d1[i] * (int32_t)r1);
        int32_t b_d = dyn_asr8((int32_t)pkt->dyn_d1[i] * (int32_t)w2 +
                               (int32_t)pkt->dyn_d2[i] * (int32_t)w1);
        int32_t interp = dyn_asr8((256 - (int32_t)blend) * a_d + (int32_t)blend * b_d);
        int32_t delta = (int32_t)corr[i] + interp - (int32_t)pkt->dyn_ref_offset[i];
        int32_t sat_q10 = (int32_t)pkt->dyn_sat_mul_q10;
        if (sat_q10 != 0 && sat_q10 != 1024) {
            delta = (delta * sat_q10 + (delta >= 0 ? 512 : -512)) / 1024;
        }
        int32_t val = (int32_t)src[i] + delta;
        int32_t lo = (i < 4u) ? -256 : 0;
        if (val < lo) val = lo;
        if (val > 255) val = 255;
        out_coef[i] = (int16_t)val;
    }
    return 1u;
}

static int publish_packet_to_shm(const zvp_lut_ctx_t *ctx, const zvp_lut_slot_packet_t *pkt, bool activate)
{
    uint32_t cur_magic = 0u;
    int rc = phys_read32(ctx, ZVP_COLOR_SHM_PA + (uint32_t)offsetof(zvp_color_shm_t, magic), &cur_magic);
    if (rc != 0) {
        return rc;
    }
    if (cur_magic != ZVP_COLOR_MAGIC) {
        return -EFAULT;
    }

    if (!activate) {
        return phys_write32_verify(ctx,
                                   ZVP_COLOR_SHM_PA + (uint32_t)offsetof(zvp_color_shm_t, mode),
                                   ZVP_COLOR_MODE_BYPASS);
    }

    uint32_t cur_bank = 0u;
    uint32_t cur_gen = 0u;
    rc = phys_read32(ctx, ZVP_COLOR_SHM_PA + (uint32_t)offsetof(zvp_color_shm_t, active_bank), &cur_bank);
    if (rc != 0) return rc;
    rc = phys_read32(ctx, ZVP_COLOR_SHM_PA + (uint32_t)offsetof(zvp_color_shm_t, generation), &cur_gen);
    if (rc != 0) return rc;

    uint32_t next_bank = (cur_bank ^ 1u) & 1u;
    uint32_t next_gen = cur_gen + 1u;

    zvp_color_bank_t bank;
    packet_to_bank(pkt, next_gen, &bank);

    uint32_t bank_pa = ZVP_COLOR_SHM_PA + (uint32_t)offsetof(zvp_color_shm_t, banks[0]) +
                       next_bank * (uint32_t)sizeof(zvp_color_bank_t);
    rc = phys_write_buf_verify(ctx, bank_pa, &bank, sizeof(bank));
    if (rc != 0) return rc;

    rc = phys_write32_verify(ctx,
                             ZVP_COLOR_SHM_PA + (uint32_t)offsetof(zvp_color_shm_t, active_bank),
                             next_bank);
    if (rc != 0) return rc;

    rc = phys_write32_verify(ctx,
                             ZVP_COLOR_SHM_PA + (uint32_t)offsetof(zvp_color_shm_t, generation),
                             next_gen);
    if (rc != 0) return rc;

    return phys_write32_verify(ctx,
                               ZVP_COLOR_SHM_PA + (uint32_t)offsetof(zvp_color_shm_t, mode),
                               ZVP_COLOR_MODE_ACTIVE);
}

static int sync_hw_effects(zvp_lut_ctx_t *ctx, uint8_t target_grain, uint8_t target_soft, bool force)
{
    if (!ctx) {
        return -EINVAL;
    }
    if (!zvp_lut_grain_valid(target_grain)) {
        target_grain = 0u;
    }
    if (!zvp_lut_soft_valid(target_soft)) {
        target_soft = 0u;
    }

    int first_err = 0;
    if (force || ctx->applied_grain != target_grain) {
        int rc = ctx->ops.apply_yap_grain ? ctx->ops.apply_yap_grain(target_grain) : 0;
        if (rc == 0) {
            ctx->applied_grain = target_grain;
        } else if (first_err == 0) {
            first_err = rc;
        }
    }
    if (force || ctx->applied_soft != target_soft) {
        int rc = ctx->ops.apply_dcv_mode ? ctx->ops.apply_dcv_mode(target_soft) : 0;
        if (rc == 0) {
            ctx->applied_soft = target_soft;
        } else if (first_err == 0) {
            first_err = rc;
        }
    }
    return first_err;
}

static int apply_kernel_selection(zvp_lut_ctx_t *ctx, uint32_t sel)
{
    if (!ctx || !ctx->bundle_ready || sel >= ctx->num_slots) {
        return -EINVAL;
    }

    int rc;
    if (sel == 0u) {
        rc = publish_packet_to_shm(ctx, NULL, false);
    } else {
        zvp_lut_slot_packet_t base_pkt;
        zvp_lut_slot_packet_t adj_pkt;
        if (!zvp_lut_get_base_slot_packet(ctx, sel, &base_pkt)) {
            return -EINVAL;
        }
        zvp_lut_apply_adjust_to_packet(&base_pkt, ctx->adjust[sel], &adj_pkt);
        rc = publish_packet_to_shm(ctx, &adj_pkt, true);
    }

    ctx->last_apply_rc = rc;
    if (rc == 0) {
        ctx->pal_override_active = false;
        ctx->kernel_catalog_digest = ctx->bundle_digest;
        uint8_t tg = (sel == 0u) ? 0u : ctx->grain[sel];
        uint8_t ts = (sel == 0u) ? 0u : ctx->soft[sel];
        (void)sync_hw_effects(ctx, tg, ts, false);
    }
    return rc;
}

static void refresh_preview_if_needed(zvp_lut_ctx_t *ctx, uint32_t sel)
{
    if (!ctx || !ctx->ops.refresh_preview || sel >= ctx->num_slots) {
        return;
    }
    zvp_lut_preview_info_t info;
    memset(&info, 0, sizeof(info));
    int rc = ctx->ops.refresh_preview(ctx->sharpness[sel], &ctx->native_sharpness, &info);
    if (info.rc == 0 && rc != 0) {
        info.rc = rc;
    }
    ctx->last_preview = info;
}

void zvp_lut_init(zvp_lut_ctx_t *ctx, const zvp_lut_platform_ops_t *ops)
{
    if (!ctx) {
        return;
    }
    memset(ctx, 0, sizeof(*ctx));
    if (ops) {
        ctx->ops = *ops;
    }
    ctx->native_sharpness = ZVP_LUT_SHARPNESS_NATIVE;
    ctx->num_slots = 1u;
    snprintf(ctx->look_names[0], sizeof(ctx->look_names[0]), "%s", ZVP_TR("关闭滤镜 (原厂)", "Filter OFF (Stock)", "Tắt lọc (màu gốc)"));
    snprintf(ctx->look_short_names[0], sizeof(ctx->look_short_names[0]), "%s", "OFF");
    for (uint32_t i = 0u; i < ZVP_LUT_NUM_SLOTS; i++) {
        ctx->sharpness[i] = ZVP_LUT_SHARPNESS_NATIVE;
        ctx->default_adjust[i].strength10 = 10u;
        ctx->adjust[i].strength10 = 10u;
    }
    snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s", ZVP_TR("待机 · 按需挂载色彩引擎", "Standby · Lazy load color engine", "Chờ · Nạp bộ xử lý màu khi cần"));
    ctx->initialized = true;
}

int zvp_lut_load_bundle_and_cfg(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized) {
        return -EINVAL;
    }

    bool disk_ok = false;
    size_t got = 0u;
    if (ctx->ops.read_file &&
        ctx->ops.read_file(ZVP_LUT_BUNDLE_PATH, ctx->bundle_bytes, sizeof(ctx->bundle_bytes), &got) == 0) {
        if (parse_bundle_into_ctx(ctx, ctx->bundle_bytes, got) == 0) {
            bool stale_builtin = false;
            for (uint32_t s = 1u; s < ctx->num_slots; s++) {
                if (strcmp(ctx->look_ids[s], "slog3-neutral") == 0) {
                    stale_builtin = true;
                    break;
                }
            }
            if (!stale_builtin && strcmp(ctx->look_ids[1], "zv1m2-st") == 0 &&
                ((ctx->num_slots == 54u && strcmp(ctx->look_ids[53], "arri-visionteal") == 0) ||
                 (ctx->num_slots == 55u && strcmp(ctx->look_ids[54], "hasselblad-natural") == 0) ||
                 (ctx->num_slots == 56u && strcmp(ctx->look_ids[55], "hasselblad-x2d") == 0) ||
                 (ctx->num_slots == 57u && strcmp(ctx->look_ids[56], "hasselblad-hncsf") == 0 &&
                  strcmp(ctx->look_short_names[56], "HNCSF") == 0))) {
                stale_builtin = true;
            }
            if (!stale_builtin) {
                disk_ok = true;
                ctx->bundle_from_embedded = false;
            }
        }
    }

    if (!disk_ok) {
        if (!ctx->ops.default_bundle_data || ctx->ops.default_bundle_len == 0u) {
            snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s", ZVP_TR("未找到有效 ZPLOOK01 滤镜包", "No valid ZPLOOK01 bundle", "Thiếu gói ZPLOOK01 hợp lệ"));
            return -ENOENT;
        }
        int prc = parse_bundle_into_ctx(ctx,
                                        (const uint8_t *)ctx->ops.default_bundle_data,
                                        ctx->ops.default_bundle_len);
        if (prc != 0) {
            snprintf(ctx->last_msg, sizeof(ctx->last_msg), ZVP_TR("内嵌滤镜包校验失败 rc=%d", "Embedded bundle invalid rc=%d", "Gói cài sẵn lỗi (%d)"), prc);
            return prc;
        }
        ctx->bundle_from_embedded = true;
        if (ctx->ops.atomic_write_file) {
            (void)ctx->ops.atomic_write_file(ZVP_LUT_DIR_PATH, ZVP_LUT_BUNDLE_PATH,
                                             ctx->bundle_bytes, ctx->bundle_size);
        }
    }

    load_cfg_from_disk(ctx);
    snprintf(ctx->last_msg, sizeof(ctx->last_msg), ZVP_TR("就绪 (%u款%s) · 当前: %s", "Ready (%u%s) · Cur: %s", "Sẵn sàng (%u%s) · %s"),
             (unsigned)(ctx->num_slots > 0u ? ctx->num_slots - 1u : 0u),
             ctx->bundle_from_embedded ? ZVP_TR("/内置", "/Built-in", "/Cài sẵn") : ZVP_TR("/闪存", "/Flash", "/Flash"),
             ctx->look_names[ctx->active_sel]);
    return 0;
}

static int restore_stock_vtable_slots(const zvp_lut_ctx_t *ctx)
{
    int rc = 0;
    for (uint32_t i = 0u; i < ZVP_COLOR_CAP_ACTIVE_SLOTS; i++) {
        int wrc = phys_write32_verify(ctx, ZVP_COLOR_VMA_TO_PA(g_zvp_stock_cap_slot_vas[i]), g_zvp_stock_cap_orig_fn[i]);
        if (rc == 0 && wrc != 0) rc = wrc;
    }
    for (uint32_t i = 0u; i < ZVP_COLOR_LIVE_ACTIVE_SLOTS; i++) {
        int wrc = phys_write32_verify(ctx, ZVP_COLOR_VMA_TO_PA(g_zvp_stock_live_slot_vas[i]), g_zvp_stock_live_slot_orig_fn[i]);
        if (rc == 0 && wrc != 0) rc = wrc;
    }
    return rc;
}

static int restore_stock_ec_dir_slots(const zvp_lut_ctx_t *ctx)
{
    int rc = 0;
    for (uint32_t i = 0u; i < ZVP_COLOR_EC_DIR_SLOTS; i++) {
        int wrc = phys_write32_verify(ctx, ZVP_COLOR_VMA_TO_PA(ZVP_COLOR_EC_DIR_VA + i * 4u), g_zvp_stock_ec_dir_orig[i]);
        if (rc == 0 && wrc != 0) rc = wrc;
    }
    return rc;
}

/* 快速抽检 VTable / Code / SHM 是否与当前激活预期一致（正常稳态仅少量物理读，零写入） */
int zvp_lut_probe_kernel_intact(zvp_lut_ctx_t *ctx, bool *out_intact)
{
    if (out_intact) {
        *out_intact = false;
    }
    if (!ctx || !ctx->initialized || !ctx->bundle_ready) {
        return -EINVAL;
    }
    if (!ctx->ops.phys_read) {
        return -ENOSYS;
    }

    zvp_color_header_t hdr;
    int hrc = parse_and_validate_hook_header(ctx, &hdr);
    if (hrc != 0) {
        return hrc;
    }

    uint32_t cap0 = 0u;
    uint32_t live0 = 0u;
    uint32_t code_hdr[2] = { 0u, 0u };
    uint32_t shm_hdr[5]  = { 0u, 0u, 0u, 0u, 0u };
    int rc = phys_read32(ctx, ZVP_COLOR_VMA_TO_PA(g_zvp_stock_cap_slot_vas[0]), &cap0);
    if (rc == 0) rc = phys_read32(ctx, ZVP_COLOR_VMA_TO_PA(g_zvp_stock_live_slot_vas[0]), &live0);
    if (rc == 0) rc = ctx->ops.phys_read(ZVP_COLOR_CODE_PA, code_hdr, sizeof(code_hdr));
    if (rc == 0) rc = ctx->ops.phys_read(ZVP_COLOR_SHM_PA, shm_hdr, sizeof(shm_hdr));
    if (rc != 0) {
        return rc;
    }

    bool vt_ok = (cap0 == hdr.cap_thunks[0]) &&
                 (live0 == hdr.live_thunks[g_zvp_stock_live_slot_hook_idx[0]]);
    bool code_ok = (code_hdr[0] == ZVP_COLOR_HDR_MAGIC) && (code_hdr[1] == ZVP_COLOR_PROTO_VER);
    bool shm_ok  = (shm_hdr[0] == ZVP_COLOR_MAGIC) && (shm_hdr[1] == ZVP_COLOR_PROTO_VER);
    bool active_expected = (ctx->active_sel > 0u) || ctx->pal_override_active;

    if (!active_expected) {
        if (ctx->hook_installed && (!vt_ok || !code_ok || !shm_ok)) {
            ctx->hook_installed = false;
        }
        if (out_intact) {
            *out_intact = true;
        }
        return 0;
    }

    bool active_ok = vt_ok && code_ok && shm_ok &&
                     (shm_hdr[2] == ZVP_COLOR_MODE_ACTIVE) &&
                     (shm_hdr[4] != 0u);
    if (!active_ok) {
        ctx->hook_installed = false;
    }
    if (out_intact) {
        *out_intact = active_ok;
    }
    return 0;
}

int zvp_lut_ensure_kernel_ready(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized) {
        return -EINVAL;
    }
    if (!ctx->bundle_ready) {
        int brc = zvp_lut_load_bundle_and_cfg(ctx);
        if (brc != 0) {
            return brc;
        }
    }
    if (!ctx->ops.phys_read || !ctx->ops.phys_write) {
        return -ENOSYS;
    }

    zvp_color_header_t hdr;
    int hrc = parse_and_validate_hook_header(ctx, &hdr);
    if (hrc != 0) {
        ctx->last_hook_rc = hrc;
        return hrc;
    }

    /* 检查 VTable A (7槽) 与 VTable B (16槽) 是原厂、已挂载还是第三方碰撞状态 */
    bool all_stock = true;
    bool all_hooked = true;
    bool all_ours = true;
    for (uint32_t i = 0u; i < ZVP_COLOR_CAP_ACTIVE_SLOTS; i++) {
        uint32_t v = 0u;
        int rrc = phys_read32(ctx, ZVP_COLOR_VMA_TO_PA(g_zvp_stock_cap_slot_vas[i]), &v);
        if (rrc != 0) {
            ctx->last_hook_rc = rrc;
            return rrc;
        }
        bool is_stock = (v == g_zvp_stock_cap_orig_fn[i]);
        bool is_hook  = (v == hdr.cap_thunks[i]);
        if (!is_stock) all_stock = false;
        if (!is_hook)  all_hooked = false;
        if (!is_stock && !is_hook) all_ours = false;
    }
    for (uint32_t i = 0u; i < ZVP_COLOR_LIVE_ACTIVE_SLOTS; i++) {
        uint32_t v = 0u;
        int rrc = phys_read32(ctx, ZVP_COLOR_VMA_TO_PA(g_zvp_stock_live_slot_vas[i]), &v);
        if (rrc != 0) {
            ctx->last_hook_rc = rrc;
            return rrc;
        }
        uint8_t hi = g_zvp_stock_live_slot_hook_idx[i];
        bool is_stock = (v == g_zvp_stock_live_slot_orig_fn[i]);
        bool is_hook  = (v == hdr.live_thunks[hi]);
        if (!is_stock) all_stock = false;
        if (!is_hook)  all_hooked = false;
        if (!is_stock && !is_hook) all_ours = false;
    }

    if (!all_ours) {
        ctx->last_hook_rc = -EBUSY;
        snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s", ZVP_TR("VTable 状态冲突 · 已中止挂载", "VTable mismatch · Hook aborted", "Sai VTable · Đã dừng"));
        return -EBUSY;
    }

    if (all_hooked) {
        uint32_t code_hdr[2] = { 0u, 0u };
        uint32_t shm_hdr[2]  = { 0u, 0u };
        int mrc = ctx->ops.phys_read(ZVP_COLOR_CODE_PA, code_hdr, sizeof(code_hdr));
        if (mrc == 0) mrc = ctx->ops.phys_read(ZVP_COLOR_SHM_PA, shm_hdr, sizeof(shm_hdr));
        if (mrc != 0) {
            ctx->last_hook_rc = mrc;
            return mrc;
        }
        if (code_hdr[0] == ZVP_COLOR_HDR_MAGIC && code_hdr[1] == ZVP_COLOR_PROTO_VER &&
            shm_hdr[0] == ZVP_COLOR_MAGIC && shm_hdr[1] == ZVP_COLOR_PROTO_VER) {
            ctx->hook_installed = true;
            ctx->last_hook_rc = 0;
            return 0;
        }
        /* 若 VTable 仍指向我方 thunk 但 Code/SHM 被清零，先撤回 VTable 再完整重建 */
    }

    if (!all_stock) {
        int rrc = restore_stock_vtable_slots(ctx);
        if (rrc != 0) {
            ctx->last_hook_rc = rrc;
            return rrc;
        }
    }

    /* 校验 72 项 EC_Dir：允许原厂值或我方 SHM 残留地址（恢复后重建），禁止未知第三方指针 */
    bool need_ec_restore = false;
    for (uint32_t i = 0u; i < ZVP_COLOR_EC_DIR_SLOTS; i++) {
        uint32_t ec_v = 0u;
        int erc = phys_read32(ctx, ZVP_COLOR_VMA_TO_PA(ZVP_COLOR_EC_DIR_VA + i * 4u), &ec_v);
        if (erc != 0) {
            ctx->last_hook_rc = erc;
            return erc;
        }
        if (ec_v != g_zvp_stock_ec_dir_orig[i]) {
            if (ec_v >= ZVP_COLOR_SHM_VMA && ec_v < (ZVP_COLOR_SHM_VMA + ZVP_COLOR_SHM_SIZE)) {
                need_ec_restore = true;
            } else {
                ctx->last_hook_rc = -EBUSY;
                snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s", ZVP_TR("EC目录状态异常 · 已中止挂载", "EC dir mismatch · Hook aborted", "Sai thư mục EC · Đã dừng"));
                return -EBUSY;
            }
        }
    }
    if (need_ec_restore) {
        int erc = restore_stock_ec_dir_slots(ctx);
        if (erc != 0) {
            ctx->last_hook_rc = erc;
            return erc;
        }
    }

    /* 1. 部署 Thumb-2 Hook 代码段 */
    int rc = phys_write_buf_verify(ctx, ZVP_COLOR_CODE_PA, ctx->ops.hook_blob_data, ctx->ops.hook_blob_len);
    if (rc != 0) {
        ctx->last_hook_rc = rc;
        return rc;
    }

    /* 2. 构建并写入 SHM 镜像，最后原子写入 magic */
    zvp_color_shm_t *shm = (zvp_color_shm_t *)calloc(1u, sizeof(*shm));
    if (!shm) {
        ctx->last_hook_rc = -ENOMEM;
        return -ENOMEM;
    }
    shm->magic = 0u;
    shm->proto_ver = ZVP_COLOR_PROTO_VER;
    shm->mode = ZVP_COLOR_MODE_BYPASS;
    shm->active_bank = 0u;
    shm->generation = 0u;
    memcpy(shm->orig_cap_fn, g_zvp_stock_cap_orig_fn, sizeof(shm->orig_cap_fn));
    memcpy(shm->orig_live_fn, g_zvp_stock_live_unique_orig, sizeof(shm->orig_live_fn));
    memcpy(shm->orig_ec_dir, g_zvp_stock_ec_dir_orig, sizeof(shm->orig_ec_dir));

    zvp_lut_slot_packet_t stock_pkt;
    zvp_lut_fill_stock_packet(&stock_pkt);
    packet_to_bank(&stock_pkt, 0u, &shm->banks[0]);
    packet_to_bank(&stock_pkt, 0u, &shm->banks[1]);

    rc = phys_write_buf_verify(ctx, ZVP_COLOR_SHM_PA, shm, sizeof(*shm));
    free(shm);
    if (rc == 0) {
        rc = phys_write32_verify(ctx, ZVP_COLOR_SHM_PA + (uint32_t)offsetof(zvp_color_shm_t, magic), ZVP_COLOR_MAGIC);
    }
    if (rc != 0) {
        ctx->last_hook_rc = rc;
        return rc;
    }

    /* 3. 安装 VTable A (7槽) 与 VTable B (16槽) */
    for (uint32_t i = 0u; i < ZVP_COLOR_CAP_ACTIVE_SLOTS; i++) {
        rc = phys_write32_verify(ctx, ZVP_COLOR_VMA_TO_PA(g_zvp_stock_cap_slot_vas[i]), hdr.cap_thunks[i]);
        if (rc != 0) {
            ctx->last_hook_rc = rc;
            return rc;
        }
    }
    for (uint32_t i = 0u; i < ZVP_COLOR_LIVE_ACTIVE_SLOTS; i++) {
        uint8_t hi = g_zvp_stock_live_slot_hook_idx[i];
        rc = phys_write32_verify(ctx, ZVP_COLOR_VMA_TO_PA(g_zvp_stock_live_slot_vas[i]), hdr.live_thunks[hi]);
        if (rc != 0) {
            ctx->last_hook_rc = rc;
            return rc;
        }
    }

    /* 内核重装通常意味着底层 RTOS 经历过启动或复位，此时物理 YAP 处于原厂 0 态 */
    ctx->applied_grain = 0u;
    ctx->hook_installed = true;
    ctx->last_hook_rc = 0;
    return 0;
}

int zvp_lut_boot_activate(zvp_lut_ctx_t *ctx)
{
    int rc = zvp_lut_load_bundle_and_cfg(ctx);
    if (rc != 0) {
        return rc;
    }
    if (ctx->active_sel == 0u) {
        return 0;
    }
    return zvp_lut_select_slot(ctx, ctx->active_sel, false, true);
}

int zvp_lut_select_slot(zvp_lut_ctx_t *ctx, uint32_t sel, bool persist_cfg, bool refresh_ui_preview)
{
    if (!ctx || !ctx->initialized) {
        return -EINVAL;
    }
    if (!ctx->bundle_ready) {
        int brc = zvp_lut_load_bundle_and_cfg(ctx);
        if (brc != 0) {
            return brc;
        }
    }
    if (sel >= ctx->num_slots) {
        return -EINVAL;
    }

    if (sel == 0u && !ctx->hook_installed) {
        (void)sync_hw_effects(ctx, 0u, 0u, false);
        ctx->active_sel = 0u;
        ctx->last_apply_rc = 0;
        if (persist_cfg) {
            (void)save_cfg_to_disk(ctx);
        } else {
            ctx->cfg_dirty = true;
        }
        snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s", ZVP_TR("已关闭滤镜 · 保持原厂成像", "Filter OFF · Stock look", "Tắt lọc · Màu gốc"));
        return 0;
    }

    int krc = zvp_lut_ensure_kernel_ready(ctx);
    if (krc != 0) {
        return krc;
    }

    int arc = apply_kernel_selection(ctx, sel);
    if (arc != 0) {
        snprintf(ctx->last_msg, sizeof(ctx->last_msg), ZVP_TR("应用滤镜[%u]失败 rc=%d", "Apply filter[%u] failed rc=%d", "Lỗi áp bộ lọc [%u] (%d)"), (unsigned)sel, arc);
        return arc;
    }

    ctx->active_sel = sel;
    if (refresh_ui_preview) {
        refresh_preview_if_needed(ctx, sel);
    }
    if (persist_cfg) {
        (void)save_cfg_to_disk(ctx);
    } else {
        ctx->cfg_dirty = true;
    }

    if (sel == 0u) {
        snprintf(ctx->last_msg, sizeof(ctx->last_msg), ZVP_TR("已关闭滤镜 (preview rc=%d)", "Filter OFF (preview rc=%d)", "Tắt lọc (xem thử %d)"), ctx->last_preview.rc);
    } else {
        snprintf(ctx->last_msg, sizeof(ctx->last_msg), ZVP_TR("已启用 [%u/%u] %s", "Active [%u/%u] %s", "Đang dùng [%u/%u] %s"),
                 (unsigned)sel, (unsigned)(ctx->num_slots - 1u), ctx->look_names[sel]);
    }
    return 0;
}

int zvp_lut_step_slot(zvp_lut_ctx_t *ctx, int delta, bool persist_cfg)
{
    if (!ctx || !ctx->bundle_ready || ctx->num_slots == 0u) {
        int brc = zvp_lut_load_bundle_and_cfg(ctx);
        if (brc != 0) {
            return brc;
        }
    }
    int32_t n = (int32_t)ctx->num_slots;
    int32_t next = ((int32_t)ctx->active_sel + delta) % n;
    if (next < 0) {
        next += n;
    }
    return zvp_lut_select_slot(ctx, (uint32_t)next, persist_cfg, true);
}

int zvp_lut_toggle_enable(zvp_lut_ctx_t *ctx, uint32_t *io_last_nonzero_sel, bool persist_cfg)
{
    if (!ctx) {
        return -EINVAL;
    }
    if (!ctx->bundle_ready) {
        int brc = zvp_lut_load_bundle_and_cfg(ctx);
        if (brc != 0) {
            return brc;
        }
    }
    if (ctx->active_sel > 0u) {
        if (io_last_nonzero_sel) {
            *io_last_nonzero_sel = ctx->active_sel;
        }
        return zvp_lut_select_slot(ctx, 0u, persist_cfg, true);
    }
    uint32_t target = (io_last_nonzero_sel && *io_last_nonzero_sel > 0u && *io_last_nonzero_sel < ctx->num_slots)
                          ? *io_last_nonzero_sel
                          : ((ctx->num_slots > 1u) ? 1u : 0u);
    return zvp_lut_select_slot(ctx, target, persist_cfg, true);
}

int zvp_lut_force_refresh(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized) {
        return -EINVAL;
    }
    if (!ctx->bundle_ready) {
        int brc = zvp_lut_load_bundle_and_cfg(ctx);
        if (brc != 0) {
            return brc;
        }
    }
    if (ctx->active_sel > 0u) {
        int rc = zvp_lut_ensure_kernel_ready(ctx);
        if (rc != 0) {
            return rc;
        }
        /* 若当前滤镜启用了胶片颗粒，强制校验物理 YAP（休眠/息屏唤醒时可能已随 RTOS 回退） */
        if (ctx->grain[ctx->active_sel] > 0u) {
            ctx->applied_grain = 0xFFu;
        }
        rc = apply_kernel_selection(ctx, ctx->active_sel);
        if (rc != 0) {
            return rc;
        }
    } else if (ctx->hook_installed) {
        (void)apply_kernel_selection(ctx, 0u);
    }
    refresh_preview_if_needed(ctx, ctx->active_sel);
    snprintf(ctx->last_msg, sizeof(ctx->last_msg), ZVP_TR("刷新预览完成 rc=%d (style=%d)", "Preview updated rc=%d (style=%d)", "Đã xem thử %d (kiểu=%d)"),
             ctx->last_preview.rc, ctx->last_preview.style);
    return ctx->last_preview.rc;
}

int zvp_lut_refresh_preview_only(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized || !ctx->bundle_ready || ctx->active_sel >= ctx->num_slots) {
        return -EINVAL;
    }
    refresh_preview_if_needed(ctx, ctx->active_sel);
    return ctx->last_preview.rc;
}

int zvp_lut_reset_current_adjust(zvp_lut_ctx_t *ctx, bool persist_cfg)
{
    if (!ctx || !ctx->bundle_ready || ctx->active_sel >= ctx->num_slots) {
        return -EINVAL;
    }
    uint32_t sel = ctx->active_sel;
    ctx->adjust[sel] = ctx->default_adjust[sel];
    ctx->sharpness[sel] = ZVP_LUT_SHARPNESS_NATIVE;
    ctx->grain[sel] = 0u;
    ctx->soft[sel] = 0u;
    if (sel == 0u && !ctx->hook_installed) {
        (void)sync_hw_effects(ctx, 0u, 0u, false);
        return 0;
    }
    return zvp_lut_select_slot(ctx, sel, persist_cfg, true);
}

bool zvp_lut_slot_is_modified(const zvp_lut_ctx_t *ctx, uint32_t sel)
{
    if (!ctx || sel == 0u || sel >= ctx->num_slots) {
        return false;
    }
    const zvp_lut_adjust_t *a = &ctx->adjust[sel];
    const zvp_lut_adjust_t *d = &ctx->default_adjust[sel];
    if (a->contrast != d->contrast || a->saturation != d->saturation ||
        a->highlights != d->highlights || a->shadows != d->shadows ||
        a->fade != d->fade || a->strength10 != d->strength10) {
        return true;
    }
    return ctx->sharpness[sel] != ZVP_LUT_SHARPNESS_NATIVE ||
           ctx->grain[sel] != 0u ||
           ctx->soft[sel] != 0u;
}

int zvp_lut_begin_fine_tune(zvp_lut_ctx_t *ctx, uint32_t sel)
{
    if (!ctx || !ctx->initialized) {
        return -EINVAL;
    }
    if (!ctx->bundle_ready) {
        int brc = zvp_lut_load_bundle_and_cfg(ctx);
        if (brc != 0) {
            return brc;
        }
    }
    if (sel == 0u || sel >= ctx->num_slots) {
        return -EINVAL;
    }
    if (ctx->active_sel != sel || !ctx->hook_installed) {
        int src = zvp_lut_select_slot(ctx, sel, false, true);
        if (src != 0) {
            return src;
        }
    }
    ctx->fine_editing = true;
    ctx->fine_sel = sel;
    ctx->fine_saved_adjust = ctx->adjust[sel];
    ctx->fine_saved_sharpness = ctx->sharpness[sel];
    ctx->fine_saved_grain = ctx->grain[sel];
    ctx->fine_saved_soft = ctx->soft[sel];
    return 0;
}

static int commit_adjust_param(zvp_lut_ctx_t *ctx, uint32_t sel, zvp_lut_adjust_t next)
{
    ctx->adjust[sel] = next;
    int rc = zvp_lut_ensure_kernel_ready(ctx);
    if (rc == 0) {
        rc = apply_kernel_selection(ctx, sel);
        if (rc == 0) {
            refresh_preview_if_needed(ctx, sel);
        }
    }
    return rc;
}

static int apply_sharpness_value(zvp_lut_ctx_t *ctx, uint32_t sel, int target)
{
    int8_t nv = (target < ZVP_LUT_SHARPNESS_MIN)
                    ? (int8_t)ZVP_LUT_SHARPNESS_NATIVE
                    : (int8_t)((target > ZVP_LUT_SHARPNESS_MAX) ? ZVP_LUT_SHARPNESS_MAX : target);
    if (ctx->sharpness[sel] == nv) {
        return 0;
    }
    ctx->sharpness[sel] = nv;
    refresh_preview_if_needed(ctx, sel);
    return ctx->last_preview.rc;
}

static int apply_grain_value(zvp_lut_ctx_t *ctx, uint32_t sel, int target)
{
    if (target < ZVP_LUT_GRAIN_MIN) target = ZVP_LUT_GRAIN_MIN;
    if (target > ZVP_LUT_GRAIN_MAX) target = ZVP_LUT_GRAIN_MAX;
    uint8_t nv = (uint8_t)target;
    if (ctx->grain[sel] == nv && ctx->applied_grain == nv) {
        return 0;
    }
    ctx->grain[sel] = nv;
    return sync_hw_effects(ctx, nv, ctx->soft[sel], false);
}

static int apply_soft_value(zvp_lut_ctx_t *ctx, uint32_t sel, int target)
{
    if (target < ZVP_LUT_SOFT_MIN) target = ZVP_LUT_SOFT_MIN;
    if (target > ZVP_LUT_SOFT_MAX) target = ZVP_LUT_SOFT_MAX;
    uint8_t nv = (uint8_t)target;
    if (ctx->soft[sel] == nv && ctx->applied_soft == nv) {
        return 0;
    }
    ctx->soft[sel] = nv;
    return sync_hw_effects(ctx, ctx->grain[sel], nv, false);
}

static void lut_param_meta(zvp_lut_param_t param, int *out_min, int *out_max, int *out_zero, bool *out_bipolar)
{
    switch (param) {
        case ZVP_LUT_PARAM_STRENGTH:
            *out_min = (int)ZVP_LUT_STRENGTH_MIN;
            *out_max = (int)ZVP_LUT_STRENGTH_MAX;
            *out_zero = (int)ZVP_LUT_STRENGTH_MIN;
            *out_bipolar = false;
            break;
        case ZVP_LUT_PARAM_FADE:
            *out_min = 0; *out_max = 9; *out_zero = 0; *out_bipolar = false;
            break;
        case ZVP_LUT_PARAM_SHARPNESS:
            /* 最底档 (MIN - 1 = -6) 映射为“原生”，-5..+5 线性映射，零点在 0 */
            *out_min = ZVP_LUT_SHARPNESS_MIN - 1; *out_max = ZVP_LUT_SHARPNESS_MAX; *out_zero = 0; *out_bipolar = true;
            break;
        case ZVP_LUT_PARAM_GRAIN:
            *out_min = ZVP_LUT_GRAIN_MIN; *out_max = ZVP_LUT_GRAIN_MAX; *out_zero = 0; *out_bipolar = false;
            break;
        case ZVP_LUT_PARAM_SOFT:
            *out_min = ZVP_LUT_SOFT_MIN; *out_max = ZVP_LUT_SOFT_MAX; *out_zero = 0; *out_bipolar = false;
            break;
        default:
            *out_min = -9; *out_max = 9; *out_zero = 0; *out_bipolar = true;
            break;
    }
}

int zvp_lut_get_param_bounds(const zvp_lut_ctx_t *ctx,
                             zvp_lut_param_t param,
                             int *out_cur,
                             int *out_min,
                             int *out_max,
                             int *out_zero,
                             bool *out_bipolar)
{
    if (!ctx || !ctx->bundle_ready || (uint32_t)param >= ZVP_LUT_PARAM_COUNT) {
        return -EINVAL;
    }
    uint32_t sel = ctx->fine_editing ? ctx->fine_sel : ctx->active_sel;
    if (sel == 0u || sel >= ctx->num_slots) {
        return -EINVAL;
    }

    int lo = 0, hi = 0, zero = 0;
    bool bipolar = false;
    lut_param_meta(param, &lo, &hi, &zero, &bipolar);

    int cur = 0;
    const zvp_lut_adjust_t *adj = &ctx->adjust[sel];
    switch (param) {
        case ZVP_LUT_PARAM_STRENGTH:   cur = (int)adj->strength10; break;
        case ZVP_LUT_PARAM_CONTRAST:   cur = (int)adj->contrast;   break;
        case ZVP_LUT_PARAM_HIGHLIGHTS: cur = (int)adj->highlights; break;
        case ZVP_LUT_PARAM_SHADOWS:    cur = (int)adj->shadows;    break;
        case ZVP_LUT_PARAM_FADE:       cur = (int)adj->fade;       break;
        case ZVP_LUT_PARAM_SATURATION: cur = (int)adj->saturation; break;
        case ZVP_LUT_PARAM_SHARPNESS:
            cur = (ctx->sharpness[sel] == ZVP_LUT_SHARPNESS_NATIVE) ? lo : (int)ctx->sharpness[sel];
            break;
        case ZVP_LUT_PARAM_GRAIN:      cur = (int)ctx->grain[sel]; break;
        case ZVP_LUT_PARAM_SOFT:       cur = (int)ctx->soft[sel];  break;
        default:
            return -EINVAL;
    }
    if (cur < lo) cur = lo;
    if (cur > hi) cur = hi;

    if (out_cur) *out_cur = cur;
    if (out_min) *out_min = lo;
    if (out_max) *out_max = hi;
    if (out_zero) *out_zero = zero;
    if (out_bipolar) *out_bipolar = bipolar;
    return 0;
}

int zvp_lut_set_param_value(zvp_lut_ctx_t *ctx, zvp_lut_param_t param, int target_val)
{
    if (!ctx || !ctx->bundle_ready || (uint32_t)param >= ZVP_LUT_PARAM_COUNT) {
        return -EINVAL;
    }
    uint32_t sel = ctx->fine_editing ? ctx->fine_sel : ctx->active_sel;
    if (sel == 0u || sel >= ctx->num_slots) {
        return -EINVAL;
    }

    int lo = 0, hi = 0, zero = 0;
    bool bipolar = false;
    lut_param_meta(param, &lo, &hi, &zero, &bipolar);
    int clamped = target_val;
    if (clamped < lo) clamped = lo;
    if (clamped > hi) clamped = hi;

    if (param == ZVP_LUT_PARAM_SHARPNESS) {
        return apply_sharpness_value(ctx, sel, clamped);
    }
    if (param == ZVP_LUT_PARAM_GRAIN) {
        return apply_grain_value(ctx, sel, clamped);
    }
    if (param == ZVP_LUT_PARAM_SOFT) {
        return apply_soft_value(ctx, sel, clamped);
    }

    zvp_lut_adjust_t next = ctx->adjust[sel];
    switch (param) {
        case ZVP_LUT_PARAM_STRENGTH:
            if ((int)next.strength10 == clamped) return 0;
            next.strength10 = (uint8_t)clamped;
            break;
        case ZVP_LUT_PARAM_CONTRAST:
            if ((int)next.contrast == clamped) return 0;
            next.contrast = (int8_t)clamped;
            break;
        case ZVP_LUT_PARAM_HIGHLIGHTS:
            if ((int)next.highlights == clamped) return 0;
            next.highlights = (int8_t)clamped;
            break;
        case ZVP_LUT_PARAM_SHADOWS:
            if ((int)next.shadows == clamped) return 0;
            next.shadows = (int8_t)clamped;
            break;
        case ZVP_LUT_PARAM_FADE:
            if ((int)next.fade == clamped) return 0;
            next.fade = (uint8_t)clamped;
            break;
        case ZVP_LUT_PARAM_SATURATION:
            if ((int)next.saturation == clamped) return 0;
            next.saturation = (int8_t)clamped;
            break;
        default:
            return -EINVAL;
    }
    return commit_adjust_param(ctx, sel, next);
}

int zvp_lut_adjust_param_step(zvp_lut_ctx_t *ctx, zvp_lut_param_t param, int delta)
{
    if (!ctx || !ctx->bundle_ready || delta == 0) {
        return -EINVAL;
    }
    uint32_t sel = ctx->fine_editing ? ctx->fine_sel : ctx->active_sel;
    if (sel == 0u || sel >= ctx->num_slots) {
        return -EINVAL;
    }

    if (param == ZVP_LUT_PARAM_SHARPNESS) {
        int8_t cur = ctx->sharpness[sel];
        int32_t target;
        if (cur == ZVP_LUT_SHARPNESS_NATIVE) {
            int32_t ref = (ctx->native_sharpness != ZVP_LUT_SHARPNESS_NATIVE)
                              ? (int32_t)ctx->native_sharpness
                              : 0;
            target = ref + delta;
            if (target < ZVP_LUT_SHARPNESS_MIN) target = ZVP_LUT_SHARPNESS_MIN;
            if (target > ZVP_LUT_SHARPNESS_MAX) target = ZVP_LUT_SHARPNESS_MAX;
        } else {
            target = (int32_t)cur + delta;
        }
        return apply_sharpness_value(ctx, sel, target);
    }

    int cur = 0;
    if (zvp_lut_get_param_bounds(ctx, param, &cur, NULL, NULL, NULL, NULL) != 0) {
        return -EINVAL;
    }
    return zvp_lut_set_param_value(ctx, param, cur + delta);
}

int zvp_lut_reset_fine_tune_draft(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->bundle_ready) {
        return -EINVAL;
    }
    uint32_t sel = ctx->fine_editing ? ctx->fine_sel : ctx->active_sel;
    if (sel == 0u || sel >= ctx->num_slots) {
        return -EINVAL;
    }
    ctx->adjust[sel] = ctx->default_adjust[sel];
    ctx->sharpness[sel] = ZVP_LUT_SHARPNESS_NATIVE;
    ctx->grain[sel] = 0u;
    ctx->soft[sel] = 0u;
    return zvp_lut_select_slot(ctx, sel, false, true);
}

int zvp_lut_commit_fine_tune(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->bundle_ready) {
        return -EINVAL;
    }
    uint32_t sel = ctx->fine_editing ? ctx->fine_sel : ctx->active_sel;
    if (sel > 0u && sel < ctx->num_slots) {
        int rc = zvp_lut_select_slot(ctx, sel, true, false);
        if (rc != 0) {
            return rc;
        }
    } else {
        (void)save_cfg_to_disk(ctx);
    }
    ctx->fine_editing = false;
    ctx->fine_sel = 0u;
    return ctx->last_cfg_rc;
}

int zvp_lut_cancel_fine_tune(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->bundle_ready) {
        return -EINVAL;
    }
    if (!ctx->fine_editing) {
        return 0;
    }
    uint32_t sel = ctx->fine_sel;
    if (sel > 0u && sel < ctx->num_slots) {
        ctx->adjust[sel] = ctx->fine_saved_adjust;
        ctx->sharpness[sel] = ctx->fine_saved_sharpness;
        ctx->grain[sel] = ctx->fine_saved_grain;
        ctx->soft[sel] = ctx->fine_saved_soft;
        if (ctx->hook_installed) {
            (void)apply_kernel_selection(ctx, sel);
            refresh_preview_if_needed(ctx, sel);
        } else {
            (void)sync_hw_effects(ctx, ctx->grain[sel], ctx->soft[sel], false);
        }
    }
    ctx->fine_editing = false;
    ctx->fine_sel = 0u;
    return 0;
}

int zvp_lut_flush_pending_cfg(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized || !ctx->bundle_ready || !ctx->cfg_dirty) {
        return 0;
    }
    if (ctx->fine_editing) {
        return 0;
    }
    return save_cfg_to_disk(ctx);
}

static int lut_reset_kernel_to_stock(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized) {
        return 0;
    }
    ctx->fine_editing = false;
    ctx->cfg_dirty = false;
    if (!ctx->hook_installed) {
        (void)sync_hw_effects(ctx, 0u, 0u, false);
        ctx->active_sel = 0u;
        ctx->pal_override_active = false;
        return 0;
    }
    int rc = apply_kernel_selection(ctx, 0u);
    ctx->active_sel = 0u;
    refresh_preview_if_needed(ctx, 0u);
    return rc;
}

int zvp_lut_shutdown_reset(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized) {
        return 0;
    }
    int rc = lut_reset_kernel_to_stock(ctx);
    if (ctx->ops.atomic_write_file) {
        (void)save_cfg_to_disk(ctx);
    }
    return rc;
}

static int unhook_tables_if_installed(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->hook_installed || !ctx->ops.phys_read || !ctx->ops.phys_write) {
        return 0;
    }
    int rc = restore_stock_vtable_slots(ctx);
    int erc = restore_stock_ec_dir_slots(ctx);
    if (rc == 0 && erc != 0) rc = erc;
    (void)phys_write32_verify(ctx, ZVP_COLOR_SHM_PA + (uint32_t)offsetof(zvp_color_shm_t, magic), 0u);
    ctx->hook_installed = false;
    return rc;
}

int zvp_lut_full_reset(zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized) {
        return 0;
    }
    int rc = lut_reset_kernel_to_stock(ctx);
    int fxrc = sync_hw_effects(ctx, 0u, 0u, true);
    if (rc == 0 && fxrc != 0) {
        rc = fxrc;
    }
    int urc = unhook_tables_if_installed(ctx);
    if (rc == 0 && urc != 0) {
        rc = urc;
    }

    if (ctx->ops.default_bundle_data && ctx->ops.default_bundle_len >= ZVP_LUT_BUNDLE_HEADER) {
        if (parse_bundle_into_ctx(ctx, (const uint8_t *)ctx->ops.default_bundle_data,
                                  ctx->ops.default_bundle_len) == 0) {
            ctx->bundle_from_embedded = true;
            ctx->active_embed_kind = 1u;
        }
    }

    for (uint32_t i = 0u; i < ZVP_LUT_NUM_SLOTS; i++) {
        ctx->adjust[i] = ctx->default_adjust[i];
        ctx->sharpness[i] = ZVP_LUT_SHARPNESS_NATIVE;
        ctx->grain[i] = 0u;
        ctx->soft[i] = 0u;
        ctx->favorite[i] = false;
    }
    memset(ctx->favorite_ids, 0, sizeof(ctx->favorite_ids));
    ctx->favorite_count = 0u;
    ctx->active_sel = 0u;
    ctx->fine_editing = false;
    ctx->fine_sel = 0u;
    ctx->cfg_dirty = false;
    ctx->pal_override_active = false;
    ctx->kernel_catalog_digest = 0u;

    if (ctx->ops.remove_file) {
        (void)ctx->ops.remove_file(ZVP_LUT_CFG_PATH);
        (void)ctx->ops.remove_file(ZVP_LUT_BUNDLE_PATH);
    }
    snprintf(ctx->last_msg, sizeof(ctx->last_msg), "%s", ZVP_TR("已恢复出厂滤镜与默认包", "Filters & bundle reset to stock", "Đã khôi phục bộ lọc và gói gốc"));
    return rc;
}

static void find_saved_adjust_for_id(const zvp_lut_ctx_t *ctx, const char *id, zvp_lut_adjust_t *io_adj)
{
    if (!ctx || !id || !id[0] || !io_adj) {
        return;
    }
    for (uint32_t i = 1u; i < ctx->num_slots; i++) {
        if (id_equal(id, ctx->look_ids[i]) && zvp_lut_adjust_valid(ctx->adjust[i])) {
            *io_adj = ctx->adjust[i];
            return;
        }
    }
    zvp_lut_cfg_disk_t cfg;
    if (!read_cfg_from_disk(ctx, &cfg)) {
        return;
    }
    for (uint32_t j = 0u; j < ZVP_LUT_VISIBLE_LOOKS; j++) {
        if (id_equal(id, cfg.looks[j].id) && zvp_lut_adjust_valid(cfg.looks[j].adjust)) {
            *io_adj = cfg.looks[j].adjust;
            return;
        }
    }
}

static void append_embedded_item(const zvp_lut_ctx_t *ctx,
                                 zvp_lut_sd_item_t *out_items,
                                 uint32_t max_items,
                                 uint32_t *io_cnt,
                                 const void *data,
                                 size_t len,
                                 const char *name,
                                 const char *path,
                                 uint8_t embed_kind)
{
    if (!out_items || !io_cnt || *io_cnt >= max_items || !data || len < ZVP_LUT_BUNDLE_HEADER) {
        return;
    }
    uint32_t cnt = rd_le32((const uint8_t *)data + 12u);
    if (cnt > ZVP_LUT_VISIBLE_LOOKS) cnt = ZVP_LUT_VISIBLE_LOOKS;
    zvp_lut_sd_item_t *it = &out_items[(*io_cnt)++];
    snprintf(it->name, sizeof(it->name), "%s", name);
    snprintf(it->path, sizeof(it->path), "%s", path);
    it->size = (uint32_t)len;
    it->look_count = (uint8_t)cnt;
    it->is_embedded = true;
    it->is_current = (ctx && ctx->bundle_ready && ctx->active_embed_kind == embed_kind);
}

int zvp_lut_scan_sd_bundles(zvp_lut_ctx_t *ctx,
                            zvp_lut_sd_item_t *out_items,
                            uint32_t max_items,
                            uint32_t *out_count)
{
    if (out_count) *out_count = 0u;
    if (!ctx || !ctx->initialized || !out_items || max_items == 0u) {
        return -EINVAL;
    }
    memset(out_items, 0, sizeof(zvp_lut_sd_item_t) * max_items);

    bool has_fuji12 = (ctx->ops.fuji12_bundle_data && ctx->ops.fuji12_bundle_len >= ZVP_LUT_BUNDLE_HEADER);
    bool has_arri10 = (ctx->ops.arri10_bundle_data && ctx->ops.arri10_bundle_len >= ZVP_LUT_BUNDLE_HEADER);
    uint32_t reserve = 1u + (has_fuji12 ? 1u : 0u) + (has_arri10 ? 1u : 0u);
    uint32_t sd_cnt = 0u;
    uint32_t cap_for_sd = (max_items > reserve) ? (max_items - reserve) : 0u;
    int scan_rc = 0;
    if (ctx->ops.scan_sd_bundles && cap_for_sd > 0u) {
        scan_rc = ctx->ops.scan_sd_bundles(out_items, cap_for_sd, &sd_cnt);
        if (sd_cnt > cap_for_sd) {
            sd_cnt = cap_for_sd;
        }
    }

    uint32_t total = sd_cnt;
    append_embedded_item(ctx, out_items, max_items, &total,
                         ctx->ops.default_bundle_data, ctx->ops.default_bundle_len,
                         ZVP_TR("内置默认", "Built-in Def", "Gói mặc định"), ZVP_LUT_EMBED_DEFAULT_PATH, 1u);
    if (has_fuji12) {
        append_embedded_item(ctx, out_items, max_items, &total,
                             ctx->ops.fuji12_bundle_data, ctx->ops.fuji12_bundle_len,
                             ZVP_TR("内置富士12", "Built-in F12", "Gói Fuji 12"), ZVP_LUT_EMBED_FUJI12_PATH, 2u);
    }
    if (has_arri10) {
        append_embedded_item(ctx, out_items, max_items, &total,
                             ctx->ops.arri10_bundle_data, ctx->ops.arri10_bundle_len,
                             ZVP_TR("内置阿莱10", "Built-in A10", "Gói ARRI 10"), ZVP_LUT_EMBED_ARRI10_PATH, 3u);
    }

    if (out_count) *out_count = total;
    return scan_rc;
}

int zvp_lut_hot_import_bytes(zvp_lut_ctx_t *ctx,
                             const uint8_t *bytes,
                             size_t size,
                             int32_t preferred_sel,
                             bool is_embedded)
{
    if (!ctx || !ctx->initialized || !bytes) {
        return -EINVAL;
    }
    uint32_t new_count = 0u, new_digest = 0u;
    int vrc = zvp_lut_validate_bundle(bytes, size, &new_count, &new_digest);
    if (vrc != 0) {
        snprintf(ctx->last_msg, sizeof(ctx->last_msg), ZVP_TR("滤镜包校验失败 rc=%d", "Bundle verify failed rc=%d", "Gói không hợp lệ (%d)"), vrc);
        return vrc;
    }

    /* 仅当字节内容完全一致时才跳过重载 */
    if (ctx->bundle_ready && ctx->bundle_digest == new_digest &&
        ctx->bundle_size == (uint32_t)size &&
        memcmp(ctx->bundle_bytes, bytes, size) == 0) {
        uint32_t sel = (preferred_sel >= 0 && (uint32_t)preferred_sel <= new_count)
                           ? (uint32_t)preferred_sel
                           : ((ctx->active_sel > 0u && ctx->active_sel <= new_count) ? ctx->active_sel : 1u);
        ctx->bundle_from_embedded = is_embedded;
        if (ctx->ops.atomic_write_file) {
            (void)ctx->ops.atomic_write_file(ZVP_LUT_DIR_PATH, ZVP_LUT_BUNDLE_PATH,
                                             ctx->bundle_bytes, ctx->bundle_size);
        }
        return zvp_lut_select_slot(ctx, sel, true, true);
    }

    char prev_id[ZVP_LUT_ID_BYTES];
    memset(prev_id, 0, sizeof(prev_id));
    if (ctx->active_sel > 0u && ctx->active_sel < ctx->num_slots) {
        memcpy(prev_id, ctx->look_ids[ctx->active_sel], sizeof(prev_id));
    }

    uint32_t next_sel = 1u;
    if (preferred_sel >= 0 && (uint32_t)preferred_sel <= new_count) {
        next_sel = (uint32_t)preferred_sel;
    } else if (prev_id[0] != '\0') {
        for (uint32_t i = 1u; i <= new_count; i++) {
            const uint8_t *e = bytes + ZVP_LUT_BUNDLE_HEADER + (i - 1u) * ZVP_LUT_BUNDLE_ENTRY;
            if (id_equal((const char *)e, prev_id)) {
                next_sel = i;
                break;
            }
        }
    }

    zvp_lut_adjust_t saved_adj;
    memset(&saved_adj, 0, sizeof(saved_adj));
    saved_adj.strength10 = 10u;
    bool has_saved = false;
    if (next_sel > 0u && next_sel <= new_count) {
        const uint8_t *e = bytes + ZVP_LUT_BUNDLE_HEADER + (next_sel - 1u) * ZVP_LUT_BUNDLE_ENTRY;
        saved_adj.contrast   = (int8_t)e[104];
        saved_adj.saturation = (int8_t)e[105];
        saved_adj.highlights = (int8_t)e[106];
        saved_adj.shadows    = (int8_t)e[107];
        saved_adj.fade       = e[108];
        saved_adj.strength10 = e[109];
        find_saved_adjust_for_id(ctx, (const char *)e, &saved_adj);
        has_saved = true;
    }

    int prc = parse_bundle_into_ctx(ctx, bytes, size);
    if (prc != 0) {
        return prc;
    }
    ctx->bundle_from_embedded = is_embedded;
    ctx->fine_editing = false;
    ctx->fine_sel = 0u;
    load_cfg_from_disk(ctx);
    ctx->active_sel = next_sel;
    if (has_saved && next_sel > 0u && next_sel < ctx->num_slots) {
        ctx->adjust[next_sel] = saved_adj;
    }

    if (ctx->ops.atomic_write_file) {
        (void)ctx->ops.atomic_write_file(ZVP_LUT_DIR_PATH, ZVP_LUT_BUNDLE_PATH,
                                         ctx->bundle_bytes, ctx->bundle_size);
    }
    (void)save_cfg_to_disk(ctx);

    int src = zvp_lut_select_slot(ctx, next_sel, true, true);
    if (src != 0) {
        return src;
    }

    const char *src_tag = (ctx->active_embed_kind == 3u) ? ZVP_TR("内置阿莱10", "Built-in A10", "Gói ARRI 10") :
                          (ctx->active_embed_kind == 2u) ? ZVP_TR("内置富士12", "Built-in F12", "Gói Fuji 12") :
                          (is_embedded ? ZVP_TR("内置默认", "Built-in Def", "Gói mặc định") : ZVP_TR("SD卡", "SD", "SD"));
    snprintf(ctx->last_msg, sizeof(ctx->last_msg), ZVP_TR("已热导入 %u 款 (%s)", "Imported %u (%s)", "Đã nhập %u (%s)"),
             (unsigned)new_count, src_tag);
    return 0;
}

int zvp_lut_hot_import_item(zvp_lut_ctx_t *ctx, const zvp_lut_sd_item_t *item)
{
    if (!ctx || !ctx->initialized || !item) {
        return -EINVAL;
    }
    if (item->is_embedded) {
        const void *bdata = ctx->ops.default_bundle_data;
        size_t blen = ctx->ops.default_bundle_len;
        if (strcmp(item->path, ZVP_LUT_EMBED_FUJI12_PATH) == 0) {
            bdata = ctx->ops.fuji12_bundle_data;
            blen = ctx->ops.fuji12_bundle_len;
        } else if (strcmp(item->path, ZVP_LUT_EMBED_ARRI10_PATH) == 0) {
            bdata = ctx->ops.arri10_bundle_data;
            blen = ctx->ops.arri10_bundle_len;
        }
        if (!bdata || blen == 0u) {
            return -ENOENT;
        }
        return zvp_lut_hot_import_bytes(ctx, (const uint8_t *)bdata, blen, -1, true);
    }

    int (*reader)(const char *, void *, size_t, size_t *) =
        ctx->ops.read_sd_file ? ctx->ops.read_sd_file : ctx->ops.read_file;
    if (!reader || !item->path[0]) {
        return -ENOSYS;
    }

    uint8_t *tmp = (uint8_t *)malloc(ZVP_LUT_BUNDLE_MAX_BYTES);
    if (!tmp) {
        return -ENOMEM;
    }
    size_t got = 0u;
    int rrc = reader(item->path, tmp, ZVP_LUT_BUNDLE_MAX_BYTES, &got);
    if (rrc != 0) {
        free(tmp);
        snprintf(ctx->last_msg, sizeof(ctx->last_msg), ZVP_TR("读取失败 rc=%d", "Read failed rc=%d", "Lỗi đọc (%d)"), rrc);
        return rrc;
    }
    int irc = zvp_lut_hot_import_bytes(ctx, tmp, got, -1, false);
    free(tmp);
    return irc;
}

const char *zvp_lut_short_display_name(const char *look_id, const char *raw_name)
{
    static const struct {
        const char *id;
        const char *name;
        const char *short_name;
    } k_short_map[] = {
        { "zv1m2-st",         "M2_ST",         "ST2"  },
        { "zv1m2-vv",         "M2_VV",         "VV"   },
        { "zv1m2-vv2",        "M2_VV2",        "VV2"  },
        { "zv1m2-nt",         "M2_NT",         "NT"   },
        { "zv1m2-pt",         "M2_PT",         "PT"   },
        { "zv1m2-fl",         "M2_FL",         "FL"   },
        { "zv1m2-fl2",        "M2_FL2",        "FL2"  },
        { "zv1m2-fl3",        "M2_FL3",        "FL3"  },
        { "zv1m2-in",         "M2_IN",         "IN"   },
        { "zv1m2-sh",         "M2_SH",         "SH"   },
        { "zv1m2-bw",         "M2_BW",         "BW"   },
        { "zv1m2-se",         "M2_SE",         "SE"   },
        { "fuji-provia",      "Provia",        "PRV"  },
        { "fuji-velvia",      "Velvia",        "VLV"  },
        { "fuji-astia",       "Astia",         "AST"  },
        { "fuji-cc",          "ClassicChrome", "CC"   },
        { "fuji-pnstd",       "ProNegStd",     "PNS"  },
        { "fuji-pnhi",        "ProNegHi",      "PNH"  },
        { "fuji-eterna",      "Eterna",        "ET"   },
        { "fuji-reala",       "RealaAce",      "RA"   },
        { "fuji-nc",          "ClassicNeg",    "NC"   },
        { "fuji-nn",          "NostalgicNeg",  "NN"   },
        { "fuji-ebb",         "BleachBypass",  "EBB"  },
        { "ricoh-gr-std",     "GR_Standard",   "GRS"  },
        { "ricoh-gr-vivid",   "GR_Vivid",      "GRV"  },
        { "ricoh-gr-pos",     "GR_Positive",   "GR+"  },
        { "ricoh-gr-neg",     "GR_Negative",   "GR-"  },
        { "ricoh-gr-mono",    "GR_Monotone",   "GRM"  },
        { "ricoh-gr-smono",   "GR_SoftMono",   "GRMS" },
        { "ricoh-gr-hmono",   "GR_HardMono",   "GRMH" },
        { "g9m2-classic-neo", "G9_ClassicNeo", "G9N"  },
        { "g9m2-leica-mono",  "G9_LeicaMono",  "G9LM" },
        { "g9m2-mono-d",      "G9_MonoD",      "G9MD" },
        { "g9m2-mono-s",      "G9_MonoS",      "G9MS" },
        { "g9m2-cine-d2",     "G9_CineD2",     "CD2"  },
        { "g9m2-cine-v2",     "G9_CineV2",     "CV2"  },
        { "g9m2-flat",        "G9_Flat",       "FLT"  },
        { "pentax-bright",    "PX_Bright",     "PXB"  },
        { "pentax-landscape", "PX_Landscape",  "PXL"  },
        { "pentax-natural",   "PX_Natural",    "PXN"  },
        { "pentax-portrait",  "PX_Portrait",   "PXP"  },
        { "pentax-vibrant",   "PX_Vibrant",    "PXV"  },
        { "leica-m8",         "Leica_M8",      "M8"   },
    };
    const size_t n = sizeof(k_short_map) / sizeof(k_short_map[0]);
    if (look_id && look_id[0]) {
        for (size_t i = 0u; i < n; i++) {
            if (strcmp(look_id, k_short_map[i].id) == 0) {
                return k_short_map[i].short_name;
            }
        }
    }
    if (raw_name && raw_name[0]) {
        for (size_t i = 0u; i < n; i++) {
            if (k_short_map[i].name && strcmp(raw_name, k_short_map[i].name) == 0) {
                return k_short_map[i].short_name;
            }
        }
        return raw_name;
    }
    return "LUT";
}

bool zvp_lut_get_base_slot_packet(const zvp_lut_ctx_t *ctx,
                                  uint32_t sel,
                                  zvp_lut_slot_packet_t *out_pkt)
{
    if (!ctx || !ctx->bundle_ready || !out_pkt) {
        return false;
    }
    if (sel == 0u || sel >= ctx->num_slots) {
        return false;
    }
    uint32_t entry_idx = sel - 1u;
    size_t needed = ZVP_LUT_BUNDLE_HEADER + ((size_t)entry_idx + 1u) * ZVP_LUT_BUNDLE_ENTRY;
    if (needed > ctx->bundle_size) {
        return false;
    }
    const uint8_t *e = ctx->bundle_bytes + ZVP_LUT_BUNDLE_HEADER + (size_t)entry_idx * ZVP_LUT_BUNDLE_ENTRY;
    decode_slot_packet(e, entry_idx, out_pkt);
    return true;
}

int zvp_lut_apply_palette_override(zvp_lut_ctx_t *ctx,
                                    const zvp_lut_slot_packet_t *override_pkt,
                                    bool refresh_ui_preview)
{
    if (!ctx || !ctx->initialized) {
        return -EINVAL;
    }
    if (!ctx->bundle_ready) {
        int brc = zvp_lut_load_bundle_and_cfg(ctx);
        if (brc != 0) {
            return brc;
        }
    }

    if (!override_pkt) {
        bool was_override = ctx->pal_override_active;
        int rrc = 0;
        if (was_override && ctx->hook_installed) {
            rrc = apply_kernel_selection(ctx, ctx->active_sel);
        } else {
            ctx->pal_override_active = false;
            ctx->kernel_catalog_digest = ctx->bundle_digest;
        }
        if (rrc == 0 && was_override && refresh_ui_preview) {
            refresh_preview_if_needed(ctx, ctx->active_sel);
        }
        return rrc;
    }

    int krc = zvp_lut_ensure_kernel_ready(ctx);
    if (krc != 0) {
        return krc;
    }

    zvp_lut_slot_packet_t pkt = *override_pkt;
    if (ctx->active_sel >= 1u && ctx->active_sel < ctx->num_slots) {
        zvp_lut_adjust_t adj = ctx->adjust[ctx->active_sel];
        /* 若外层调色盘直接基于原始槽位包传入，可叠加独立微调，但防止重复衰减，此处先直写 SHM 并刷新 */
        (void)adj;
    }

    int prc = publish_packet_to_shm(ctx, &pkt, true);
    ctx->last_apply_rc = prc;
    if (prc != 0) {
        return prc;
    }

    uint8_t tg = (ctx->active_sel >= 1u && ctx->active_sel < ctx->num_slots) ? ctx->grain[ctx->active_sel] : 0u;
    uint8_t ts = (ctx->active_sel >= 1u && ctx->active_sel < ctx->num_slots) ? ctx->soft[ctx->active_sel] : 0u;
    (void)sync_hw_effects(ctx, tg, ts, false);

    ctx->pal_override_seq++;
    uint32_t pal_d = 0x50410000u ^ (ctx->bundle_digest * 2654435761u) ^ ctx->pal_override_seq;
    if (pal_d == ctx->bundle_digest || pal_d == 0u) {
        pal_d += 17u;
    }
    ctx->kernel_catalog_digest = pal_d;
    ctx->pal_override_active = true;

    if (refresh_ui_preview && ctx->active_sel < ctx->num_slots) {
        refresh_preview_if_needed(ctx, ctx->active_sel);
    }
    return 0;
}

bool zvp_lut_is_favorite(const zvp_lut_ctx_t *ctx, uint32_t slot)
{
    if (!ctx || !ctx->initialized || slot == 0u || slot >= ctx->num_slots || slot >= ZVP_LUT_NUM_SLOTS) {
        return false;
    }
    return ctx->favorite[slot];
}

uint32_t zvp_lut_favorite_count(const zvp_lut_ctx_t *ctx)
{
    if (!ctx || !ctx->initialized) {
        return 0u;
    }
    uint32_t n = 0u;
    for (uint32_t i = 1u; i < ctx->num_slots && i < ZVP_LUT_NUM_SLOTS; i++) {
        if (ctx->favorite[i]) {
            n++;
        }
    }
    return n;
}

int zvp_lut_toggle_favorite(zvp_lut_ctx_t *ctx, uint32_t slot, bool *out_fav)
{
    if (!ctx || !ctx->initialized || !ctx->bundle_ready) {
        return -EINVAL;
    }
    if (slot == 0u || slot >= ctx->num_slots || slot >= ZVP_LUT_NUM_SLOTS) {
        return -EINVAL;
    }
    const char *id = ctx->look_ids[slot];
    if (!id[0]) {
        return -EINVAL;
    }

    int found = -1;
    uint32_t fcnt = (ctx->favorite_count <= ZVP_LUT_VISIBLE_LOOKS)
                        ? (uint32_t)ctx->favorite_count
                        : (uint32_t)ZVP_LUT_VISIBLE_LOOKS;
    for (uint32_t f = 0u; f < fcnt; f++) {
        if (id_equal(id, ctx->favorite_ids[f])) {
            found = (int)f;
            break;
        }
    }

    bool next_fav = false;
    if (found >= 0) {
        for (uint32_t k = (uint32_t)found; k + 1u < fcnt; k++) {
            memcpy(ctx->favorite_ids[k], ctx->favorite_ids[k + 1u], ZVP_LUT_ID_BYTES);
        }
        if (fcnt > 0u) {
            memset(ctx->favorite_ids[fcnt - 1u], 0, ZVP_LUT_ID_BYTES);
            ctx->favorite_count = (uint8_t)(fcnt - 1u);
        }
        next_fav = false;
    } else {
        if (fcnt >= ZVP_LUT_VISIBLE_LOOKS) {
            return -ENOSPC;
        }
        memcpy(ctx->favorite_ids[fcnt], id, ZVP_LUT_ID_BYTES);
        ctx->favorite_ids[fcnt][ZVP_LUT_ID_BYTES - 1u] = '\0';
        ctx->favorite_count = (uint8_t)(fcnt + 1u);
        next_fav = true;
    }
    ctx->favorite[slot] = next_fav;
    if (out_fav) {
        *out_fav = next_fav;
    }

    if (ctx->ops.atomic_write_file) {
        int wrc = save_cfg_to_disk(ctx);
        if (wrc != 0) {
            return wrc;
        }
    }
    snprintf(ctx->last_msg, sizeof(ctx->last_msg),
             next_fav ? ZVP_TR("已收藏: %s", "Favorited: %s", "Đã lưu: %s")
                      : ZVP_TR("已取消收藏: %s", "Unfavorited: %s", "Đã bỏ lưu: %s"),
             ctx->look_names[slot]);
    return 0;
}
