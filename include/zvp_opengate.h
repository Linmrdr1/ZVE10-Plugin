#ifndef ZVP_OPENGATE_H
#define ZVP_OPENGATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief ZV-E10 2.03 RAM-only Open Gate (3:2 片门) 控制器。
 *
 * Portions derived from mods/open_gate/open_gate.c in https://github.com/ivica00/bionz-x-research:
 *
 * MIT License
 *
 * Copyright (c) 2026 ivica00
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 *
 * 两种已实机反汇编+Unicorn 仿真验证的路线（共享 Mode 10 / ExlHelper / Timing 底层状态机）：
 *   - 5.1K / 4.1K 真 3:2 (ZVP_OPENGATE_MODE_51K_32)：
 *     仅改写 ExlHelper 4 个输出宽高比位点 (output_aspect = 0, 3:2)，保留原厂高像素读出：
 *     24p/25p 为 5064×3376 超采 (横裁 6000×3376，零裁高)，30p 为 4140×2760。
 *   - 全幅 2K 3:2 片门 24p / 25p30p (Mode 10 = 0x44, 1.00x 全视野 APS-C 3:2)：
 *     改写 ExlHelper 4 位点 + SEL24/25/30 13 位点 (0x44) + CamCore 0x44 解裁切 (1600×1188 -> 1996×1332)
 *     + CamCore 0x44 +0x2F0 设为 3:2；24p 模式额外调 Mode 10 V=2425 (~23.98p)。
 *   - 合并采样 16:9 低果冻 24p / 25p30p (ZVP_OPENGATE_MODE_BINNING_24P / 30P)：
 *     保持 ExlHelper 与 CamCore +0x2F0 为原厂 16:9，仅启用 SEL24/25/30 -> Mode 10 (1996×1332
 *     12-bit 3×3 真硬件合并) + CamCore 0x44 解裁切，由前端居中裁出 1996×1122 1.00x 全幅视角，
 *     显著减轻 4.9K/6K 超采果冻效应并保留完整 16:9 封装（支持机内直接回放）。
 *
 * 安全策略：
 *   - 每次写入前强校验 av-cam.bin ORIL v4 头与 .data VA/Size 指纹；
 *   - 写入前只读 preflight 全量核对，任何位点不符合 stock/patched 即 abort；
 *   - 写后立即回读校验；若中途出错自动回滚已写位点；
 *   - 关机/OFF/恢复出厂时全部 54 个位点恢复原厂指令、描述符与时序。
 */

#define ZVP_OPENGATE_AVCAM_PA_BASE   0x035C6000u
#define ZVP_OPENGATE_ORIL_MAGIC_0    0xEA00000Au
#define ZVP_OPENGATE_ORIL_MAGIC_1    0x4C49524Fu /* "ORIL" */
#define ZVP_OPENGATE_ORIL_VERSION    0x00000004u
#define ZVP_OPENGATE_ORIL_DATA_VA    0x64560700u /* ZV-E10 2.02/2.03 av-cam.bin */
#define ZVP_OPENGATE_ORIL_DATA_SZ    0x000D7A20u

#define ZVP_OPENGATE_SITE_COUNT      42u
#define ZVP_OPENGATE_PAGE_OPT_COUNT  4u /* 片门专属页显示 0..3 (关闭 / 5.1K / 全幅2K 24p / 30p) */
#define ZVP_OPENGATE_MAX_SITE_BYTES  4u

typedef enum zvp_opengate_mode {
    ZVP_OPENGATE_MODE_OFF = 0,          /* 关闭 (原厂 16:9) */
    ZVP_OPENGATE_MODE_51K_32 = 1,       /* 5.1K / 4.1K 真 3:2 片门 (ExlHelper 3:2) */
    ZVP_OPENGATE_MODE_2K_FULL_24P = 2,  /* 全幅 2K 3:2 片门 24p (Mode 10 + Uncrop + 3:2 + V=2425) */
    ZVP_OPENGATE_MODE_2K_FULL_30P = 3,  /* 全幅 2K 3:2 片门 25/30p (Mode 10 + Uncrop + 3:2) */
    ZVP_OPENGATE_MODE_BINNING_24P = 4,  /* 16:9 合并采样 24p (Mode 10 + Uncrop + 16:9 + V=2425) */
    ZVP_OPENGATE_MODE_BINNING_30P = 5,  /* 16:9 合并采样 25/30p (Mode 10 + Uncrop + 16:9) */
    ZVP_OPENGATE_MODE_COUNT
} zvp_opengate_mode_t;

typedef enum zvp_opengate_group {
    ZVP_OPENGATE_GRP_EXL = 0,        /* Group A: ExlHelper 3:2 (5.1K + 全幅 2K 启用) */
    ZVP_OPENGATE_GRP_MODE10 = 1,     /* Group B: SEL24/25/30 -> 0x44 (全幅 2K + 合并采样启用) */
    ZVP_OPENGATE_GRP_TIMING24P = 2,  /* Group C: Mode 10 V=2425 (2K 24p + 合并采样 24p 启用) */
    ZVP_OPENGATE_GRP_UNCROP = 3,     /* Group D: CamCore 0x44 前段水平解裁切 1600->1996 (保持高度<=1192避免S1/防抖重启) */
    ZVP_OPENGATE_GRP_M10_ASPECT = 4  /* Group E: CamCore 0x44 +0x2F0 output_aspect 1->0 (仅全幅 2K 3:2) */
} zvp_opengate_group_t;

typedef enum zvp_opengate_err {
    ZVP_OPENGATE_ERR_NONE = 0,
    ZVP_OPENGATE_ERR_NO_OPS = 1,
    ZVP_OPENGATE_ERR_ORIL_HDR = 2,
    ZVP_OPENGATE_ERR_PREFLIGHT = 3,
    ZVP_OPENGATE_ERR_WRITE_ROLLED = 4,
    ZVP_OPENGATE_ERR_ROLLBACK_FAIL = 5
} zvp_opengate_err_t;

typedef struct zvp_opengate_site {
    uint32_t pa;
    uint8_t  len;
    uint8_t  group; /* zvp_opengate_group_t */
    uint8_t  stock[ZVP_OPENGATE_MAX_SITE_BYTES];
    uint8_t  patched[ZVP_OPENGATE_MAX_SITE_BYTES];
} zvp_opengate_site_t;

typedef struct zvp_opengate_platform_ops {
    int (*phys_read)(uint32_t pa, void *out_buf, size_t len);
    int (*phys_write)(uint32_t pa, const void *in_buf, size_t len);
} zvp_opengate_platform_ops_t;

typedef struct zvp_opengate_ctx {
    bool initialized;
    zvp_opengate_mode_t mode;
    zvp_opengate_err_t  last_err;
    int32_t  last_err_site; /* 出错位点索引 (0..20), 无错为 -1 */
    uint32_t last_written;  /* 最近一次实际发生字节改写的位点数 */
    uint32_t apply_count;
    char     status_msg[96];
    zvp_opengate_platform_ops_t ops;
} zvp_opengate_ctx_t;

/**
 * @brief 获取 Open Gate 3:2 补丁位点只读表（供校验与宿主单元测试使用）。
 */
const zvp_opengate_site_t *zvp_opengate_get_sites(uint32_t *out_count);

/**
 * @brief 初始化 Open Gate 上下文（默认 ZVP_OPENGATE_MODE_OFF，初始化阶段不改写 RAM）。
 */
void zvp_opengate_init(zvp_opengate_ctx_t *ctx, const zvp_opengate_platform_ops_t *ops);

/**
 * @brief 切换片门模式，执行 ORIL 指纹 + 全位点 preflight + 写回校验。
 * @return 0 成功；负值失败（此时 ctx->last_err / status_msg 含明确诊断信息）。
 */
int zvp_opengate_set_mode(zvp_opengate_ctx_t *ctx, zvp_opengate_mode_t mode);

/**
 * @brief 卸载/退出前还原为原厂 16:9 字节。
 * @return 0 成功；负值表示写入恢复失败。
 */
int zvp_opengate_shutdown(zvp_opengate_ctx_t *ctx);

static inline bool zvp_opengate_is_enabled(const zvp_opengate_ctx_t *ctx)
{
    return ctx && ctx->mode != ZVP_OPENGATE_MODE_OFF;
}

#ifdef __cplusplus
}
#endif

#endif /* ZVP_OPENGATE_H */
