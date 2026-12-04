#ifndef ZVP_HIRES_H
#define ZVP_HIRES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * ZV-E10 4.9K 超采 1080p + 10-bit 4:2:2 + 147M RAM-only 控制模块
 *
 * 工作原理：
 *   在相机处于 XAVC S 4K 30p (29.97p, 100M) 档位时，前端保持 4.9K (4896x2760)
 *   无合并读出，仅对 av-cam.bin 内存映像的 11 个核对位点执行可逆热切换：
 *   1. SSYC 0x2d7 缓存池设为未压缩 (comp=0) + Sequence_Movie 跳过 APL0；
 *   2. 触发原厂 1920x1080 自动钳位并切换 VFX 传输为未压缩 UYVY 4:2:2；
 *   3. IMOLA 编码器输入改为交错 UYVY 且 InputBufferWidth 翻倍 (3840)；
 *   4. config_start_param_avc 4K 30p 100M 行及其副表切换为 High 4:2:2 10-bit，
 *      同时把目标/峰值码率提升至 145.5M / 150M（实录 ~147 Mbps）。
 *
 * 安全约束：
 *   - 每次写入前均强制校验 av-cam.bin ORIL v4 头与 .data VA/Size 指纹；
 *   - 全位点只读 preflight：任一位点既非原厂字节也非目标字节即刻中止；
 *   - 写入后逐字节回读核验，任一位点失败自动回滚全部位点至原厂字节；
 *   - 关闭 (OFF) 与全量复位时 100% 字节级还原，不写入任何机身闪存。
 * ========================================================================== */

#define ZVP_HIRES_AVCAM_PA_BASE   0x035C6000u
#define ZVP_HIRES_ORIL_MAGIC_0    0xEA00000Au
#define ZVP_HIRES_ORIL_MAGIC_1    0x4C49524Fu /* "ORIL" */
#define ZVP_HIRES_ORIL_VERSION    0x00000004u
#define ZVP_HIRES_ORIL_DATA_VA    0x64560700u /* ZV-E10 2.02/2.03 av-cam.bin */
#define ZVP_HIRES_ORIL_DATA_SZ    0x000D7A20u

#define ZVP_HIRES_SITE_COUNT      11u
#define ZVP_HIRES_MAX_SITE_BYTES  26u

typedef enum {
    ZVP_HIRES_MODE_OFF = 0,
    ZVP_HIRES_MODE_49K_100M = 1,
    ZVP_HIRES_MODE_49K_150M = 2,
    ZVP_HIRES_MODE_49K_4K_150M = 3,
    ZVP_HIRES_MODE_49K_200M = 4,
    ZVP_HIRES_MODE_49K_8B_100M = 5,
    ZVP_HIRES_MODE_49K_8B_150M = 6,
    ZVP_HIRES_MODE_49K_8B_200M = 7,
    ZVP_HIRES_MODE_COUNT
} zvp_hires_mode_t;

typedef enum {
    ZVP_HIRES_ERR_NONE = 0,
    ZVP_HIRES_ERR_NO_OPS = 1,
    ZVP_HIRES_ERR_ORIL_HDR = 2,
    ZVP_HIRES_ERR_PREFLIGHT = 3,
    ZVP_HIRES_ERR_WRITE_ROLLED = 4,
    ZVP_HIRES_ERR_ROLLBACK_FAIL = 5
} zvp_hires_err_t;

typedef struct zvp_hires_site {
    uint32_t pa;
    uint8_t  len;
    uint8_t  stock[ZVP_HIRES_MAX_SITE_BYTES];
    uint8_t  patched[ZVP_HIRES_MAX_SITE_BYTES];
} zvp_hires_site_t;

typedef struct zvp_hires_platform_ops {
    int (*phys_read)(uint32_t pa, void *out_buf, size_t len);
    int (*phys_write)(uint32_t pa, const void *in_buf, size_t len);
} zvp_hires_platform_ops_t;

typedef struct zvp_hires_ctx {
    bool initialized;
    zvp_hires_mode_t mode;
    zvp_hires_err_t  last_err;
    int32_t  last_err_site; /* 出错位点索引 (0..10), 无错为 -1 */
    uint32_t last_written;  /* 最近一次实际发生字节改写的位点数 */
    uint32_t apply_count;
    char     status_msg[96];
    zvp_hires_platform_ops_t ops;
} zvp_hires_ctx_t;

/**
 * @brief 获取 4.9K 超采 1080p + 10-bit 4:2:2 + 147M 补丁位点只读表（供校验与测试）。
 */
const zvp_hires_site_t *zvp_hires_get_sites(uint32_t *out_count);

/**
 * @brief 初始化超采模块上下文（纯内存状态置为 OFF，不修改物理内存）。
 */
void zvp_hires_init(zvp_hires_ctx_t *ctx, const zvp_hires_platform_ops_t *ops);

/**
 * @brief 切换超采模式，执行 ORIL 指纹 + 全位点 preflight + 写回校验。
 * @return 0 成功；负值失败（若写失败已自动回滚至原厂字节）。
 */
int zvp_hires_set_mode(zvp_hires_ctx_t *ctx, zvp_hires_mode_t mode);

/**
 * @brief 关闭超采并强制还原全部分支为原厂字节（供退出或全量复位调用）。
 * @return 0 成功；负值表示写入恢复失败。
 */
int zvp_hires_shutdown(zvp_hires_ctx_t *ctx);

/**
 * @brief 获取当前模式（供 UI 展示与状态判断）。
 */
static inline bool zvp_hires_is_enabled(const zvp_hires_ctx_t *ctx)
{
    return ctx && ctx->mode != ZVP_HIRES_MODE_OFF;
}

#ifdef __cplusplus
}
#endif

#endif /* ZVP_HIRES_H */
