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
 * 两种已实机反汇编+Unicorn 仿真验证的 3:2 片门路线：
 *   - 5.1K / 4.1K 真 3:2 (ZVP_OPENGATE_MODE_51K_32)：
 *     仅改写 ExlHelper 4 个输出宽高比位点 (output_aspect = 0, 3:2)，保留原厂高像素读出：
 *     24p/25p 为 5064×3376 超采 (横裁 6000×3376，零裁高)，30p 为 4140×2760。
 *   - 全幅 2K 24p / 25p30p (Mode 10 = 0x44, 1.00x 全视野 APS-C 3:2)：
 *     同时改写 ExlHelper 4 位点 + ModeControl SEL24/25/30 的 13 个 4K/HD 返回分支为 0x44 (Mode 10, 1996×1332)；
 *     24p 模式额外将 Mode 10 NTSC/PAL 行场时序 V 从 1940/2325 调至 2425 (精确 ~23.98p)。
 *
 * 安全策略：
 *   - 每次写入前强校验 av-cam.bin ORIL v4 头与 .data VA/Size 指纹；
 *   - 写入前只读 preflight 全量核对，任何位点不符合 stock/patched 即 abort；
 *   - 写后立即回读校验；若中途出错自动回滚已写位点；
 *   - 关机/OFF/恢复出厂时全部 21 个位点恢复原厂指令与时序。
 */

#define ZVP_OPENGATE_AVCAM_PA_BASE   0x035C6000u
#define ZVP_OPENGATE_ORIL_MAGIC_0    0xEA00000Au
#define ZVP_OPENGATE_ORIL_MAGIC_1    0x4C49524Fu /* "ORIL" */
#define ZVP_OPENGATE_ORIL_VERSION    0x00000004u
#define ZVP_OPENGATE_ORIL_DATA_VA    0x64560700u /* ZV-E10 2.02/2.03 av-cam.bin */
#define ZVP_OPENGATE_ORIL_DATA_SZ    0x000D7A20u

#define ZVP_OPENGATE_SITE_COUNT      21u
#define ZVP_OPENGATE_MAX_SITE_BYTES  4u

typedef enum zvp_opengate_mode {
    ZVP_OPENGATE_MODE_OFF = 0,          /* 关闭 (原厂 16:9) */
    ZVP_OPENGATE_MODE_51K_32 = 1,       /* 5.1K / 4.1K 真 3:2 片门 (ExlHelper 3:2) */
    ZVP_OPENGATE_MODE_2K_FULL_24P = 2,  /* 全幅 2K 片门 24p (Mode 10 + V=2425) */
    ZVP_OPENGATE_MODE_2K_FULL_30P = 3,  /* 全幅 2K 片门 25/30p (Mode 10 + 原厂 V) */
    ZVP_OPENGATE_MODE_COUNT
} zvp_opengate_mode_t;

typedef enum zvp_opengate_group {
    ZVP_OPENGATE_GRP_EXL = 0,       /* Group A: ExlHelper 3:2 (5.1K + 2K 均启用) */
    ZVP_OPENGATE_GRP_MODE10 = 1,    /* Group B: SEL24/25/30 -> 0x44 (2K 24p/30p 启用) */
    ZVP_OPENGATE_GRP_TIMING24P = 2  /* Group C: Mode 10 V=2425 (仅 2K 24p 启用) */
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
