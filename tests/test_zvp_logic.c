#include "zvp_core.h"
#include "zvp_abi.h"
#include "zvp_sound.h"
#include "zvp_aspect.h"
#include "zvp_craw.h"
#include "zvp_hires.h"
#include "zvp_opengate.h"
#include "zvp_liro_blob.h"
#include "zvp_lut.h"
#include "zvp_color_blob.h"
#include "zvp_zplook_builtins.h"
#include "zvp_palette.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

/* ============================================================================
 * Mock 硬件环境（模拟模块映射、只读/可写内存与 Sony Backup）
 * ========================================================================== */

static uint32_t g_mock_mounts = 0;
static bool g_mock_zvp_off_exists = false;
static uint32_t g_mock_sleep_calls = 0;

static uint8_t g_mock_netsvc_mem[64];
static uint8_t g_mock_caution_mem[64];
static bool g_mock_netsvc_loaded = false;
static bool g_mock_caution_loaded = false;

static uint8_t g_mock_bk_5g_enable = 0;
static uint8_t g_mock_bk_ap_pair[2] = { ZVP_WIFI_BAND_24G, 6 };
static uint8_t g_mock_bk_nvram_go = 0x09u;
static uint8_t g_mock_bk_nvram_sta = 0x09u;
static uint8_t g_mock_bk_band_menu = 0x00u;
static uint8_t g_mock_bk_zoom_vals[4] = { 0xFFu, 0xFFu, 0xFFu, 0xFFu };
static uint32_t g_mock_bk_fail_id = 0u;
static int g_mock_backup_write_count = 0;
static int g_mock_bk_5g_enable_write_count = 0;

static const char *g_mock_kill_path = NULL;

static uint32_t mock_get_mounts(void) { return g_mock_mounts; }
static int mock_file_exists(const char *path)
{
    if (!path) return 0;
    if (!g_mock_zvp_off_exists) {
        return 0;
    }
    const char *target = g_mock_kill_path ? g_mock_kill_path : ZVP_GATE_DISABLE_PATH_FSYS;
    if (strcmp(path, target) == 0) {
        return 1;
    }
    return 0;
}
static void mock_sleep(uint32_t ms) { (void)ms; g_mock_sleep_calls++; }

static uintptr_t mock_find_base(const char *name)
{
    if (strcmp(name, "libNetService.so") == 0 && g_mock_netsvc_loaded) {
        return (uintptr_t)0x10000000u;
    }
    if (strcmp(name, "CautionConfig.so") == 0 && g_mock_caution_loaded) {
        return (uintptr_t)0x20000000u;
    }
    return 0;
}

static int mock_read_mem(uintptr_t addr, void *out, size_t len)
{
    uintptr_t net_target = 0x10000000u + ZVP_OFF_NETSVC_ISVALID_5GHZ;
    uintptr_t cau_target = 0x20000000u + ZVP_OFF_CAUTION_WIFI_CASE;
    if (addr == net_target && len <= sizeof(g_mock_netsvc_mem)) {
        memcpy(out, g_mock_netsvc_mem, len);
        return 0;
    }
    if (addr == cau_target && len <= sizeof(g_mock_caution_mem)) {
        memcpy(out, g_mock_caution_mem, len);
        return 0;
    }
    return -1;
}

static int mock_write_mem(uintptr_t addr, const void *buf, size_t len)
{
    uintptr_t net_target = 0x10000000u + ZVP_OFF_NETSVC_ISVALID_5GHZ;
    uintptr_t cau_target = 0x20000000u + ZVP_OFF_CAUTION_WIFI_CASE;
    if (addr == net_target && len <= sizeof(g_mock_netsvc_mem)) {
        memcpy(g_mock_netsvc_mem, buf, len);
        return 0;
    }
    if (addr == cau_target && len <= sizeof(g_mock_caution_mem)) {
        memcpy(g_mock_caution_mem, buf, len);
        return 0;
    }
    return -1;
}

static int mock_backup_read(uint32_t bkid, void *buf)
{
    if (bkid == ZVP_BKID_WIFI_5G_ENABLE) {
        *(uint8_t *)buf = g_mock_bk_5g_enable;
        return 1;
    }
    if (bkid == ZVP_BKID_WIFI_AP_CH_BAND) {
        memcpy(buf, g_mock_bk_ap_pair, 2);
        return 2;
    }
    if (bkid == ZVP_BKID_WIFI_NVRAM_GO) {
        *(uint8_t *)buf = g_mock_bk_nvram_go;
        return 1;
    }
    if (bkid == ZVP_BKID_WIFI_NVRAM_STA) {
        *(uint8_t *)buf = g_mock_bk_nvram_sta;
        return 1;
    }
    if (bkid == ZVP_BKID_WIFI_BAND_MENU) {
        *(uint8_t *)buf = g_mock_bk_band_menu;
        return 1;
    }
    return -1;
}

static int mock_backup_write(uint32_t subsys, uint32_t bkid, const void *buf)
{
    assert(subsys == (bkid >> 16));
    g_mock_backup_write_count++;
    if (bkid == ZVP_BKID_WIFI_5G_ENABLE) {
        g_mock_bk_5g_enable_write_count++;
        g_mock_bk_5g_enable = *(const uint8_t *)buf;
        return 1;
    }
    if (bkid == ZVP_BKID_WIFI_AP_CH_BAND) {
        memcpy(g_mock_bk_ap_pair, buf, 2);
        return 2;
    }
    if (bkid == ZVP_BKID_WIFI_NVRAM_GO) {
        g_mock_bk_nvram_go = *(const uint8_t *)buf;
        return 1;
    }
    if (bkid == ZVP_BKID_WIFI_NVRAM_STA) {
        g_mock_bk_nvram_sta = *(const uint8_t *)buf;
        return 1;
    }
    if (bkid == ZVP_BKID_WIFI_BAND_MENU) {
        g_mock_bk_band_menu = *(const uint8_t *)buf;
        return 1;
    }
    if (bkid == g_mock_bk_fail_id && g_mock_bk_fail_id != 0u) {
        return -1;
    }
    if (bkid == ZVP_BKID_KEY_AEL_STILL) { g_mock_bk_zoom_vals[0] = (uint8_t)(*(const uint32_t *)buf); return 1; }
    if (bkid == ZVP_BKID_KEY_AEL_MOVIE) { g_mock_bk_zoom_vals[1] = (uint8_t)(*(const uint32_t *)buf); return 1; }
    if (bkid == ZVP_BKID_KEY_C4_STILL)  { g_mock_bk_zoom_vals[2] = (uint8_t)(*(const uint32_t *)buf); return 1; }
    if (bkid == ZVP_BKID_KEY_C4_MOVIE)  { g_mock_bk_zoom_vals[3] = (uint8_t)(*(const uint32_t *)buf); return 1; }
    return -1;
}

static void reset_mocks(void)
{
    g_mock_mounts = 0;
    g_mock_zvp_off_exists = false;
    g_mock_kill_path = NULL;
    g_mock_sleep_calls = 0;
    g_mock_netsvc_loaded = true;
    g_mock_caution_loaded = true;
    memcpy(g_mock_netsvc_mem, ZVP_ORIG_ISVALID_5GHZ, 4);
    g_mock_caution_mem[0] = ZVP_ORIG_CAUTION_BYTE;
    g_mock_bk_5g_enable = 0;
    g_mock_bk_ap_pair[0] = ZVP_WIFI_BAND_24G;
    g_mock_bk_ap_pair[1] = 6;
    g_mock_bk_nvram_go = 0x09u;
    g_mock_bk_nvram_sta = 0x09u;
    g_mock_bk_band_menu = 0x00u;
    memset(g_mock_bk_zoom_vals, 0xFF, sizeof(g_mock_bk_zoom_vals));
    g_mock_bk_fail_id = 0u;
    g_mock_backup_write_count = 0;
    g_mock_bk_5g_enable_write_count = 0;
}

/* ============================================================================
 * 测试用例集
 * ========================================================================== */

static void test_gate_logic(void)
{
    zvp_gate_ops_t ops = { mock_get_mounts, mock_file_exists, mock_sleep };

    /* 1. 仅存在机内虚拟 A: 盘 (bit 0) 模拟未插 SD 卡，应静默禁用 */
    reset_mocks();
    g_mock_mounts = ZVP_FSYS_DRIVE_A_BIT;
    assert(zvp_gate_evaluate_boot(&ops, 300, 100) == ZVP_GATE_DISABLED_NO_CARD);
    assert(g_mock_sleep_calls == 3);

    /* 2. 有 SD 卡 (B: bit 1) 但存在 B:/ZVP_OFF 应熔断禁用 */
    reset_mocks();
    g_mock_mounts = ZVP_FSYS_DRIVE_A_BIT | ZVP_FSYS_DRIVE_B_BIT;
    g_mock_zvp_off_exists = true;
    g_mock_kill_path = "B:/ZVP_OFF";
    assert(zvp_gate_evaluate_boot(&ops, 300, 100) == ZVP_GATE_DISABLED_KILL_FILE);

    /* 3. 兼容 Windows 新建空文件误存为 B:/ZVP_OFF.TXT 时同样应熔断禁用 */
    reset_mocks();
    g_mock_mounts = ZVP_FSYS_DRIVE_A_BIT | ZVP_FSYS_DRIVE_B_BIT;
    g_mock_zvp_off_exists = true;
    g_mock_kill_path = "B:/ZVP_OFF.TXT";
    assert(zvp_gate_evaluate_boot(&ops, 300, 100) == ZVP_GATE_DISABLED_KILL_FILE);

    /* 4. 存在 ZVP_UNINSTALL 时应优先判定彻底卸载模式 */
    reset_mocks();
    g_mock_mounts = ZVP_FSYS_DRIVE_A_BIT | ZVP_FSYS_DRIVE_B_BIT;
    g_mock_zvp_off_exists = true;
    g_mock_kill_path = "B:/ZVP_UNINSTALL";
    assert(zvp_gate_evaluate_boot(&ops, 300, 100) == ZVP_GATE_DISABLED_UNINSTALL);

    /* 5. 有 SD 卡 (A: + B:) 且无禁用文件应允许加载 */
    reset_mocks();
    g_mock_mounts = ZVP_FSYS_DRIVE_A_BIT | ZVP_FSYS_DRIVE_B_BIT;
    g_mock_zvp_off_exists = false;
    assert(zvp_gate_evaluate_boot(&ops, 300, 100) == ZVP_GATE_ALLOW);
}

static void test_wifi5g_cn_lazy_patch_and_recovery(void)
{
    reset_mocks();
    zvp_wifi5g_platform_ops_t pops = {
        mock_find_base, mock_read_mem, mock_write_mem, mock_backup_read, mock_backup_write
    };
    zvp_wifi5g_ctx_t wifi;
    zvp_wifi5g_init(&wifi, &pops);

    /* 模拟 libNetService.so 懒加载场景，默认固定中国区 XR76/143 + Auto 信道 */
    g_mock_netsvc_loaded = false;
    assert(zvp_wifi5g_set_enabled(&wifi, true) == 0);
    assert(wifi.state == ZVP_PATCH_WAIT_NETSVC);
    assert(!wifi.net_patched && wifi.caution_patched);
    assert(g_mock_bk_ap_pair[0] == ZVP_WIFI_BAND_5G);
    assert(g_mock_bk_ap_pair[1] == ZVP_WIFI_CH_AUTO);
    assert(g_mock_bk_nvram_go == ZVP_WIFI_NVRAM_CN_GO);
    assert(g_mock_bk_nvram_sta == ZVP_WIFI_NVRAM_CN_STA);
    assert(g_mock_bk_band_menu == 0x01u);
    assert(g_mock_bk_5g_enable_write_count == 0);

    /* libNetService.so 加载后 poll 自动补齐补丁 */
    g_mock_netsvc_loaded = true;
    zvp_wifi5g_poll(&wifi);
    assert(wifi.state == ZVP_PATCH_ACTIVE);
    assert(wifi.net_patched);
    assert(memcmp(g_mock_netsvc_mem, ZVP_PATCH_ISVALID_5GHZ, 4) == 0);
    assert(g_mock_caution_mem[0] == ZVP_PATCH_CAUTION_BYTE);

    /* 关闭 5GHz 后再开启：先验证恢复至原厂 2.4GHz {1, 6} 及原厂 NVRAM 0x09/0x09/0x00 */
    assert(zvp_wifi5g_set_enabled(&wifi, false) == 0);
    assert(g_mock_bk_ap_pair[0] == ZVP_WIFI_BAND_24G);
    assert(g_mock_bk_ap_pair[1] == 6);
    assert(g_mock_bk_nvram_go == 0x09u);
    assert(g_mock_bk_nvram_sta == 0x09u);
    assert(g_mock_bk_band_menu == 0x00u);
    assert(zvp_wifi5g_set_enabled(&wifi, true) == 0);
    assert(g_mock_bk_nvram_go == ZVP_WIFI_NVRAM_CN_GO);
    assert(g_mock_bk_nvram_sta == ZVP_WIFI_NVRAM_CN_STA);

    /* 安全复位两步确认：超时重设 + 3秒内二次点击回滚原字节 */
    zvp_recovery_ctx_t rec;
    zvp_recovery_init(&rec);
    assert(zvp_recovery_trigger(&rec, &wifi, 1000) == ZVP_REC_ARMED);
    zvp_recovery_tick(&rec, 4100);
    assert(rec.phase == ZVP_REC_IDLE);

    assert(zvp_recovery_trigger(&rec, &wifi, 5000) == ZVP_REC_ARMED);
    assert(zvp_recovery_trigger(&rec, &wifi, 6200) == ZVP_REC_DONE);
    assert(!wifi.enabled && wifi.state == ZVP_PATCH_IDLE);
    assert(memcmp(g_mock_netsvc_mem, ZVP_ORIG_ISVALID_5GHZ, 4) == 0);
    assert(g_mock_caution_mem[0] == ZVP_ORIG_CAUTION_BYTE);
    assert(g_mock_bk_ap_pair[0] == ZVP_WIFI_BAND_24G);
    assert(g_mock_bk_ap_pair[1] == 6);
    assert(g_mock_bk_nvram_go == 0x09u);
    assert(g_mock_bk_nvram_sta == 0x09u);
    assert(g_mock_bk_band_menu == 0x00u);
    assert(g_mock_bk_5g_enable_write_count == 0);
}

static void test_wifi5g_byte_mismatch_guard(void)
{
    reset_mocks();
    zvp_wifi5g_platform_ops_t pops = {
        mock_find_base, mock_read_mem, mock_write_mem, mock_backup_read, mock_backup_write
    };
    zvp_wifi5g_ctx_t wifi;
    zvp_wifi5g_init(&wifi, &pops);

    /* 破坏原机器码（模拟未知固件偏移），必须拒绝写入并返回错误 */
    g_mock_netsvc_mem[0] = 0xAA;
    assert(zvp_wifi5g_set_enabled(&wifi, true) != 0);
    assert(wifi.state == ZVP_PATCH_ERROR);
    assert(g_mock_netsvc_mem[0] == 0xAA);
}

static void test_input_c1_and_flip(void)
{
    zvp_input_state_t st;
    zvp_input_init(&st, ZVP_KEY_C1_DEFAULT);

    /* 1. 默认短按独占模式：按下立即切换并吞掉事件，伴生散焦码 0x15010310 同样被吞掉 */
    assert(st.c1_mode == ZVP_C1_MODE_SHORT_EXCLUSIVE);
    uint32_t act = zvp_input_process_key(&st, ZVP_KEY_C1_DEFAULT, true, 1000);
    assert((act & ZVP_ACT_TOGGLE_MENU) && (act & ZVP_ACT_CONSUME_SYS));
    assert(st.menu_visible);
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFOCUS_AUX, true, 1004) == ZVP_ACT_CONSUME_SYS);
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFAULT, false, 1050) == ZVP_ACT_CONSUME_SYS);
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFOCUS_AUX, false, 1054) == ZVP_ACT_CONSUME_SYS);

    /* 再按关闭菜单 */
    act = zvp_input_process_key(&st, ZVP_KEY_C1_DEFAULT, true, 1500);
    assert((act & ZVP_ACT_TOGGLE_MENU) && (act & ZVP_ACT_CONSUME_SYS));
    assert(!st.menu_visible);
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFAULT, false, 1550) == ZVP_ACT_CONSUME_SYS);

    /* 2. 切换至长按模式：短按(150ms) 按下期间主码与伴生散焦码均暂扣(DEFER)，松手触发回放(REPLAY)激活原厂 */
    zvp_input_set_c1_mode(&st, ZVP_C1_MODE_LONG_PRESS);
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFAULT, true, 1800) == (ZVP_ACT_DEFER_C1 | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFOCUS_AUX, true, 1802) == (ZVP_ACT_DEFER_C1 | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFAULT, false, 1950) == ZVP_ACT_REPLAY_C1);
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFOCUS_AUX, false, 1952) == ZVP_ACT_NONE);
    assert(!st.menu_visible);

    /* 3. 长按模式：按住超 500ms 由 tick 唤醒，松手事件及伴生散焦事件全被吞掉，绝不误触原厂 */
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFAULT, true, 2000) == (ZVP_ACT_DEFER_C1 | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFOCUS_AUX, true, 2002) == (ZVP_ACT_DEFER_C1 | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_tick(&st, 2499) == ZVP_ACT_NONE);
    act = zvp_input_tick(&st, 2500);
    assert((act & ZVP_ACT_TOGGLE_MENU) && (act & ZVP_ACT_CONSUME_SYS));
    assert(st.menu_visible);
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFAULT, false, 2600) == ZVP_ACT_CONSUME_SYS);
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFOCUS_AUX, false, 2602) == ZVP_ACT_CONSUME_SYS);

    /* 4. 菜单开启时拦截方向键、OK键、滚轮与触摸，且 MENU 键不关闭菜单（只用 C1 开关） */
    assert(zvp_input_process_key(&st, ZVP_KEY_DOWN, true, 2700) == (ZVP_ACT_NAV_DOWN | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_process_key(&st, ZVP_KEY_LEFT, true, 2702) == (ZVP_ACT_NAV_LEFT | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_process_key(&st, ZVP_KEY_RIGHT, true, 2704) == (ZVP_ACT_NAV_RIGHT | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_process_key(&st, ZVP_KEY_ENTER, true, 2706) == (ZVP_ACT_NAV_ENTER | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_process_key(&st, ZVP_KEY_MENU, true, 2710) == ZVP_ACT_CONSUME_SYS);
    assert(st.menu_visible);
    assert(zvp_input_process_key(&st, ZVP_KEY_LEGACY_MENU, true, 2720) == ZVP_ACT_CONSUME_SYS);
    assert(st.menu_visible);

    /* 4b. 菜单开启时按电源/关机键绝不消费（无 CONSUME_SYS），顺手关菜单刷盘并直通原厂关机 */
    act = zvp_input_process_key(&st, ZVP_KEY_POWER, true, 2730);
    assert(act == ZVP_ACT_CLOSE_MENU);
    assert((act & ZVP_ACT_CONSUME_SYS) == 0u);
    assert(!st.menu_visible);
    assert(zvp_input_process_key(&st, ZVP_KEY_POWER, false, 2740) == ZVP_ACT_NONE);
    assert(zvp_input_process_key(&st, 0x15010012u, true, 2745) == ZVP_ACT_NONE);

    /* 4c. 关机瞬态静默状态机：关机置位后传感器噪声/0码维持静默，电源复位或实体按键唤醒恢复 */
    volatile bool pwr_off_seen = false;
    assert(!zvp_input_step_power_state(&pwr_off_seen, 0x150780c0u, 1u));
    assert(!pwr_off_seen);
    assert(!zvp_input_step_power_state(&pwr_off_seen, ZVP_KEY_POWER, 1u));
    assert(pwr_off_seen);
    assert(!zvp_input_step_power_state(&pwr_off_seen, 0x150780c0u, 1u));
    assert(!zvp_input_step_power_state(&pwr_off_seen, 0u, 0u));
    assert(pwr_off_seen);
    assert(zvp_input_step_power_state(&pwr_off_seen, ZVP_KEY_C1_DEFAULT, 1u));
    assert(!pwr_off_seen);
    assert(!zvp_input_step_power_state(&pwr_off_seen, 0x15010012u, 1u));
    assert(pwr_off_seen);
    assert(zvp_input_step_power_state(&pwr_off_seen, 0x15010012u, 0u));
    assert(!pwr_off_seen);
    /* 重新按 C1 打开菜单继续后续滚轮与触摸测试 */
    assert((zvp_input_process_key(&st, ZVP_KEY_C1_DEFAULT, true, 2750) & ZVP_ACT_DEFER_C1) != 0u);
    assert((zvp_input_tick(&st, 3260) & ZVP_ACT_TOGGLE_MENU) != 0u);
    assert(zvp_input_process_key(&st, ZVP_KEY_C1_DEFAULT, false, 3300) == ZVP_ACT_CONSUME_SYS);
    assert(st.menu_visible);
    assert(zvp_input_process_dial(&st, ZVP_KEY_DIAL_WHEEL, 1) == (ZVP_ACT_DIAL_NEXT | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_process_dial(&st, ZVP_KEY_DIAL_TOP, -1) == (ZVP_ACT_DIAL_PREV | ZVP_ACT_CONSUME_SYS));
    zvp_input_update_flip(&st, true);
    assert(zvp_input_is_ui_rotated_180(&st));
    uint32_t tact = zvp_input_process_touch(&st, 100, 50, true);
    assert((tact & ZVP_ACT_TOUCH_DOWN) && (tact & ZVP_ACT_CONSUME_SYS));
    assert(st.touch_x == 539 && st.touch_y == 429);
    zvp_input_process_touch(&st, 100, 50, false);

    /* 取消翻转跟随，坐标应保持原样，并校验 w1 高16位=X / 低16位=Y 解包 */
    zvp_input_set_auto_flip(&st, false);
    assert(!zvp_input_is_ui_rotated_180(&st));
    uint32_t packed_w1 = ((uint32_t)550u << 16) | 75u; /* 右上角开关胶囊 (x=550, y=75) */
    assert(ZVP_TOUCH_UNPACK_X(packed_w1) == 550);
    assert(ZVP_TOUCH_UNPACK_Y(packed_w1) == 75);
    zvp_input_process_touch(&st, ZVP_TOUCH_UNPACK_X(packed_w1), ZVP_TOUCH_UNPACK_Y(packed_w1), true);
    assert(st.touch_x == 550 && st.touch_y == 75);
    assert(ZVP_EV_ENTER_PRESS == 0x15010042u);
    assert(ZVP_EV_ENTER_RELEASE == 0x15010041u);
}

static void test_wifi5g_dirty_backup_self_heal(void)
{
    reset_mocks();
    /* 模拟旧版插件遗留的脏数据 {0x00, 0x01} */
    g_mock_bk_ap_pair[0] = 0x00u;
    g_mock_bk_ap_pair[1] = 0x01u;
    zvp_wifi5g_platform_ops_t pops = {
        mock_find_base, mock_read_mem, mock_write_mem, mock_backup_read, mock_backup_write
    };
    zvp_wifi5g_ctx_t wifi;
    zvp_wifi5g_init(&wifi, &pops);

    /* 开机心跳 poll 自动把非法 {0x00, 0x01} 自愈回 {band=1, ch=0xFF} */
    zvp_wifi5g_poll(&wifi);
    assert(wifi.backup_initialized);
    assert(g_mock_bk_ap_pair[0] == ZVP_WIFI_BAND_24G);
    assert(g_mock_bk_ap_pair[1] == ZVP_WIFI_CH_AUTO);
    assert(g_mock_bk_5g_enable_write_count == 0);
}

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void test_mini_widget_touch_isolation(void)
{
    zvp_input_state_t st;
    zvp_input_init(&st, ZVP_KEY_C1_DEFAULT);
    assert(!st.menu_visible);

    /* 悬浮窗显示在左上角 (10, 10, 252x46) */
    zvp_input_set_mini_widget(&st, true, 10, 10, 252, 46);
    assert(zvp_input_point_in_mini(&st, 10, 10));
    assert(zvp_input_point_in_mini(&st, 261, 55));
    assert(!zvp_input_point_in_mini(&st, 262, 55));
    assert(!zvp_input_point_in_mini(&st, 320, 240));

    /* 1. 悬浮窗外点击：必须完全透传 ZVP_ACT_NONE 给索尼触摸对焦 */
    assert(zvp_input_process_touch(&st, 320, 240, true) == ZVP_ACT_NONE);
    assert(!st.mini_touch_active);
    assert(zvp_input_process_touch(&st, 320, 240, false) == ZVP_ACT_NONE);

    /* 2. 悬浮窗内点击：必须独占消费 DOWN -> MOVE -> UP */
    uint32_t d = zvp_input_process_touch(&st, 50, 30, true);
    assert((d & ZVP_ACT_CONSUME_SYS) && (d & ZVP_ACT_TOUCH_DOWN));
    assert(st.mini_touch_active && st.mini_suppress_release);
    assert(st.touch_x == 50 && st.touch_y == 30);

    uint32_t m = zvp_input_process_touch(&st, 55, 32, true);
    assert((m & ZVP_ACT_CONSUME_SYS) && (m & ZVP_ACT_TOUCH_MOVE));

    uint32_t u = zvp_input_process_touch(&st, 55, 32, false);
    assert((u & ZVP_ACT_CONSUME_SYS) && (u & ZVP_ACT_TOUCH_UP));
    assert(!st.mini_touch_active);
    assert(st.mini_suppress_release);

    /* 3. 开启 180 度翻转时，物理右下角 (620, 460) -> 逻辑 (19, 19)，命中悬浮窗 */
    zvp_input_update_flip(&st, true);
    uint32_t d_flip = zvp_input_process_touch(&st, 620, 460, true);
    assert((d_flip & ZVP_ACT_CONSUME_SYS) && (d_flip & ZVP_ACT_TOUCH_DOWN));
    assert(st.touch_x == 19 && st.touch_y == 19);
    (void)zvp_input_process_touch(&st, 620, 460, false);

    /* 4. 菜单关闭且未开启悬浮窗时，左上角也必须透传 */
    zvp_input_set_mini_widget(&st, false, 10, 10, 252, 46);
    assert(zvp_input_process_touch(&st, 620, 460, true) == ZVP_ACT_NONE);
}

static void test_sound_wav_and_f0_conversion(void)
{
    /* 1. 构造 44.1kHz Stereo 16-bit PCM WAV (441 帧 ≈ 10ms) */
    const uint32_t frames = 441u;
    const uint32_t data_bytes = frames * 4u;
    const uint32_t wav_bytes = 44u + data_bytes;
    uint8_t wav[44u + 441u * 4u];
    memset(wav, 0, sizeof(wav));
    memcpy(wav, "RIFF", 4);
    put_le32(wav + 4, wav_bytes - 8u);
    memcpy(wav + 8, "WAVE", 4);
    memcpy(wav + 12, "fmt ", 4);
    put_le32(wav + 16, 16u);
    put_le16(wav + 20, 1u);
    put_le16(wav + 22, 2u);
    put_le32(wav + 24, 44100u);
    put_le32(wav + 28, 44100u * 4u);
    put_le16(wav + 32, 4u);
    put_le16(wav + 34, 16u);
    memcpy(wav + 36, "data", 4);
    put_le32(wav + 40, data_bytes);
    for (uint32_t i = 0; i < frames; i++) {
        int16_t s = (int16_t)((i % 20u < 10u) ? 12000 : -12000);
        put_le16(wav + 44u + i * 4u, (uint16_t)s);
        put_le16(wav + 44u + i * 4u + 2u, (uint16_t)s);
    }

    zvp_wav_format_t fmt;
    assert(zvp_wav_parse(wav, sizeof(wav), &fmt) == 0);
    assert(fmt.channels == 2u && fmt.sample_rate == 44100u && fmt.bits_per_sample == 16u);
    assert(fmt.frames == frames);

    uint8_t f0[4096];
    size_t f0_len = 0u;
    assert(zvp_wav_to_f0(wav, sizeof(wav), f0, sizeof(f0), &f0_len) == 0);
    /* 10ms @ 24kHz = 240 samples -> ceil(240 / 31) = 8 blocks = 256 bytes */
    assert(f0_len == 8u * 32u);
    for (size_t b = 0; b < f0_len / 32u; b++) {
        assert(f0[b * 32u] <= 7u);
    }

    /* 2. 验证内置 F0 预设解码与 fopen 路径映射 */
    static uint8_t f0_builtin[32768];
    size_t b0 = zvp_sound_build_builtin_f0(0u, f0_builtin, sizeof(f0_builtin));
    /* 苏哈.WAV: 24kHz 4080 帧 -> ceil(4080 / 31) = 132 块 = 4224 字节 */
    assert(b0 == 132u * 32u);
    for (size_t b = 0; b < b0 / 32u; b++) {
        assert(f0_builtin[b * 32u] <= 7u);
    }
    size_t b1 = zvp_sound_build_builtin_f0(1u, f0_builtin, sizeof(f0_builtin));
    /* 传奇连拍王.wav: 24kHz 24000 帧 -> ceil(24000 / 31) = 775 块 = 24800 字节 */
    assert(b1 == 775u * 32u);
    for (size_t b = 0; b < b1 / 32u; b++) {
        assert(f0_builtin[b * 32u] <= 7u);
    }
    assert(strcmp(zvp_sound_remap_fopen_path("/usr/share/avsystemsound/zvp_slot_2d.bin"),
                  ZVP_SOUND_ACTIVE_BIN_PATH) == 0);
    assert(strcmp(zvp_sound_remap_fopen_path("/usr/share/avsystemsound/beeplist.txt"),
                  "/usr/share/avsystemsound/beeplist.txt") == 0);

    /* 3. 验证音频列表初始化、默认首位顺序（苏哈在前）、切换与写盘 */
    zvp_sound_mgr_t mgr;
    memset(&mgr, 0, sizeof(mgr));
    snprintf(mgr.override_dir, sizeof(mgr.override_dir), "/nonexistent_zvp_dir");
    snprintf(mgr.active_bin_path, sizeof(mgr.active_bin_path), "zvp_test_shutter.bin");
    zvp_sound_scan(&mgr);
    assert(mgr.count == 2u);
    assert(mgr.items[0].is_builtin && mgr.items[0].builtin_id == 0u);
    assert(mgr.items[1].is_builtin && mgr.items[1].builtin_id == 1u);
    assert(strcmp(mgr.items[0].name, "内置: 苏哈") == 0);
    assert(strcmp(mgr.items[1].name, "内置: 传奇连拍王") == 0);
    assert(strcmp(mgr.selected_name, "内置: 苏哈") == 0);
    assert(zvp_sound_select(&mgr, 0u));
    assert(mgr.prepared && mgr.last_f0_bytes == 132u * 32u);
    assert(zvp_sound_has_active_remap());
    zvp_sound_next(&mgr);
    assert(mgr.selected_idx == 1u);
    assert(mgr.prepared && mgr.last_f0_bytes == 775u * 32u);
    zvp_sound_prev(&mgr);
    assert(mgr.selected_idx == 0u);

    /* 4. 回归测试：SysSndData 布局 (ZVP_SYSSND_ADF_OFF == 10860) 与错位低地址指针防护 */
    static uint8_t mock_sys_snd[11248];
    memset(mock_sys_snd, 0, sizeof(mock_sys_snd));
    for (uint32_t sid = 0u; sid < 67u; sid++) {
        uint8_t *ent = mock_sys_snd + 140u + (size_t)sid * 160u;
        *(uint32_t *)(ent + 0u) = sid;
        snprintf((char *)(ent + 8u), 32u, "None");
    }
    /* 在旧错误偏移 10856 放入非指针小整数 2 (模拟 SoundTable[66].field_156)，并在 adfTable[0].isFixed 放 1 */
    *(uint32_t *)(mock_sys_snd + 10856u) = 2u;
    *(uint32_t *)(mock_sys_snd + 10860u + 12u) = 1u; /* adfTable[0].isFixed = 1 -> 旧代码在 i=1 时将其当指针 */
    *(uint32_t *)(mock_sys_snd + 10860u + 16u + 4u) = 0x100u; /* adfTable[1].unitHandle != 0 */
    /* adfTable[0] 指向 0x2d 槽位且 status=3，验证会安全跳过 0x2d 并选到 0x2e */
    uint8_t *slot2d = mock_sys_snd + 140u + (size_t)0x2du * 160u;
    memcpy(mock_sys_snd + 10860u + 0u, &slot2d, sizeof(slot2d));
    *(uint32_t *)(mock_sys_snd + 10860u + 8u) = 3u;
    /* adfTable[2] 放入越界野指针，验证边界防护不会解引用 */
    uintptr_t wild_ptr = 0x12345u;
    memcpy(mock_sys_snd + 10860u + 32u + 0u, &wild_ptr, sizeof(wild_ptr));
    *(uint32_t *)(mock_sys_snd + 10860u + 32u + 8u) = 3u;

    zvp_sound_on_sys_data(mock_sys_snd);
    mgr.slot_cursor = 0u;
    assert(zvp_sound_select(&mgr, 0u));
    assert(mgr.active_slot == 0x2eu);
    assert(strcmp((const char *)(mock_sys_snd + 140u + (size_t)0x2eu * 160u + 8u), "zvp_slot_2e.bin") == 0);
    assert(*(uint32_t *)(mock_sys_snd + 140u + (size_t)0x2eu * 160u + 4u) == 0x00070817u);
    assert(*(uint32_t *)(mock_sys_snd + 140u + (size_t)0x2eu * 160u + 136u) == 2u);

    /* 5. 测试 zvp_sound_play_prepared 非阻塞边界与主机端模拟播音计数 */
    mgr.prepared = false;
    assert(!zvp_sound_play_prepared(&mgr, 1000u));
    assert(zvp_sound_prepare_current(&mgr));
#ifdef _WIN32
    assert(zvp_sound_play_prepared(&mgr, 1000u));
    assert(mgr.play_count == 1u);
#endif

    /* 6. 校验整理后的 assets/sounds 全部示例 WAV 均可成功扫描与转码为 Sony F0，
     *    并模拟 4 个音效多轮回绕与 7 个音效（>4）淘汰 LRU 轮换不溢出、不阻塞 */
    const char *sample_dirs[] = { "assets/sounds", "../assets/sounds" };
    bool checked_samples = false;
    for (size_t d = 0u; d < 2u; d++) {
        zvp_sound_mgr_t smgr;
        memset(&smgr, 0, sizeof(smgr));
        snprintf(smgr.override_dir, sizeof(smgr.override_dir), "%s", sample_dirs[d]);
        snprintf(smgr.active_bin_path, sizeof(smgr.active_bin_path), "%s", "zvp_test_sample.bin");
        zvp_sound_scan(&smgr);
        if (smgr.count > 2u) {
            assert(smgr.count == 7u);
            /* 先在清理后的 mock_sys_snd 上测试 4 个音效多轮切换命中复用（绝不超 4 个且不淘汰） */
            memset(mock_sys_snd, 0, sizeof(mock_sys_snd));
            for (uint32_t sid = 0u; sid < 67u; sid++) {
                uint8_t *ent = mock_sys_snd + 140u + (size_t)sid * 160u;
                *(uint32_t *)(ent + 0u) = sid;
                snprintf((char *)(ent + 8u), 32u, "None");
            }
            zvp_sound_on_sys_data(mock_sys_snd);

            /* 连续切并模拟进入 adfTable (indices 8..11) 前 4 个，再切 8 轮(32次)验证始终命中原 4 槽位且零淘汰 */
            uint8_t round1_slots[4];
            for (uint32_t idx = 0u; idx < 4u; idx++) {
                assert(zvp_sound_select(&smgr, idx));
                round1_slots[idx] = smgr.active_slot;
                uint8_t *ent_addr = mock_sys_snd + 140u + (size_t)smgr.active_slot * 160u;
                uint8_t *adf_ent = mock_sys_snd + 10860u + (size_t)(8u + idx) * 16u;
                memcpy(adf_ent + 0u, &ent_addr, sizeof(ent_addr));
                if (sizeof(ent_addr) <= 4u) {
                    adf_ent[6u] = (uint8_t)(9u + idx);
                }
                *(uint32_t *)(adf_ent + 8u) = 3u;
            }
            assert(smgr.evict_count == 0u);
            for (uint32_t r = 0u; r < 8u; r++) {
                for (uint32_t idx = 0u; idx < 4u; idx++) {
                    assert(zvp_sound_select(&smgr, idx));
                    assert(smgr.active_slot == round1_slots[idx]);
                }
            }
            assert(smgr.evict_count == 0u);

            /* 场景 A: 4 槽均已进 adfTable 后，仅切不听连续切换第 5~7 个：
             * 仅第 5 个淘汰 1 个最旧槽位(evict_count=1)，第 6、7 个原地复用该未播槽位不再增加淘汰 */
            for (uint32_t idx = 4u; idx < smgr.count; idx++) {
                assert(zvp_sound_select(&smgr, idx));
                assert(smgr.prepared);
            }
            assert(smgr.evict_count == 1u);

            /* 场景 B: 模拟每次切换后真实播放(进 adfTable) 2 轮共 7 个音色，验证活跃 adf 始终 <= 4 */
            uint32_t evict_before_b = smgr.evict_count;
            for (uint32_t r = 0u; r < 2u; r++) {
                for (uint32_t idx = 0u; idx < smgr.count; idx++) {
                    assert(zvp_sound_select(&smgr, idx));
                    assert(smgr.prepared);
                    assert(smgr.last_f0_bytes > 0u && (smgr.last_f0_bytes % ZVP_SOUND_F0_BLOCK_BYTES) == 0u);
                    bool found_in_cache = false;
                    for (uint32_t c = 0u; c < ZVP_SOUND_CACHE_SLOTS; c++) {
                        if (smgr.slot_cache[c].occupied && smgr.slot_cache[c].slot == smgr.active_slot) {
                            found_in_cache = true;
                        }
                    }
                    assert(found_in_cache);

                    /* 模拟试听/快门播放将该槽位加载进 adfTable，并统计当前活跃 adf 数始终 <= 4 */
                    uint8_t *ent_addr = mock_sys_snd + 140u + (size_t)smgr.active_slot * 160u;
                    bool in_adf = false;
                    uint32_t free_adf = 99u;
                    uint32_t active_adf_cnt = 0u;
                    for (uint32_t a = 0u; a < 20u; a++) {
                        uint8_t *adf_ent = mock_sys_snd + 10860u + (size_t)a * 16u;
                        uint32_t st = *(uint32_t *)(adf_ent + 8u);
                        void *ptr = NULL;
                        memcpy(&ptr, adf_ent + 0u, sizeof(ptr));
                        if (st != 0u) {
                            active_adf_cnt++;
                            if (ptr == ent_addr) {
                                in_adf = true;
                            }
                        } else if (free_adf == 99u && a >= 8u) {
                            free_adf = a;
                        }
                    }
                    if (!in_adf) {
                        assert(free_adf < 20u);
                        uint8_t *adf_ent = mock_sys_snd + 10860u + (size_t)free_adf * 16u;
                        memcpy(adf_ent + 0u, &ent_addr, sizeof(ent_addr));
                        if (sizeof(ent_addr) <= 4u) {
                            adf_ent[6u] = (uint8_t)(free_adf + 1u);
                        }
                        *(uint32_t *)(adf_ent + 8u) = 3u;
                        active_adf_cnt++;
                    }
                    assert(active_adf_cnt <= 4u);
                }
            }
            assert(smgr.evict_count > evict_before_b);
            checked_samples = true;
            break;
        }
    }
    assert(checked_samples);
    zvp_sound_on_sys_data(mock_sys_snd);

    /* 6b. 模拟开关机/暖启动唤醒：在 adfTable[3] 放置系统固定槽位 0x02(isFixed=1)，
     *     在 adfTable[8] 放入插件当前占用的非固定槽位 0x2e 并删除缓存 bin，
     *     验证 zvp_sound_invalidate_for_resume() 只清理非固定插件槽、保留系统固定槽位、
     *     推进槽位游标并重建 zvp_test_shutter.bin */
    {
        uint8_t *sys02 = mock_sys_snd + 140u + (size_t)0x02u * 160u;
        uint8_t *adf3 = mock_sys_snd + 10860u + 3u * 16u;
        memcpy(adf3 + 0u, &sys02, sizeof(sys02));
        adf3[12u] = 1u; /* isFixed = 1 */
        *(uint32_t *)(adf3 + 8u) = 3u;

        uint8_t old_slot = mgr.active_slot;
        assert(old_slot == 0x2eu);
        uint8_t *old_ent = mock_sys_snd + 140u + (size_t)old_slot * 160u;
        uint8_t *adf8 = mock_sys_snd + 10860u + 8u * 16u;
        memcpy(adf8 + 0u, &old_ent, sizeof(old_ent));
        if (sizeof(old_ent) <= 4u) {
            adf8[6u] = 9u;
        }
        adf8[12u] = 0u; /* isFixed = 0 */
        *(uint32_t *)(adf8 + 8u) = 3u;
        remove("zvp_test_shutter.bin");

        zvp_sound_invalidate_for_resume(&mgr, true, "test_resume");
        assert(*(uint32_t *)(adf8 + 8u) == 0u);
        assert(*(uint32_t *)(adf3 + 8u) == 3u);
        assert(mgr.prepared);
        assert(mgr.active_slot != old_slot);
        assert(mgr.slot_cache[0].occupied);
        FILE *rebuilt = fopen("zvp_test_shutter.bin", "rb");
        assert(rebuilt != NULL);
        fclose(rebuilt);

        /* 验证先绑定后释放：当外部 WAV 读失败时，如果原 active_bin_path 仍在仍可安全恢复新槽，不致全静音 */
        zvp_sound_invalidate_for_resume(&mgr, false, "test_clear");
        assert(!mgr.prepared);
        assert(!mgr.slot_cache[0].occupied);
        assert(*(uint32_t *)(adf3 + 8u) == 3u);
    }

    /* 7. 验证 zvp_sound_reset() 还原 SoundTable 槽位、关闭重映射、重置选择并删除缓存文件 */
    zvp_sound_reset(&mgr);
    assert(!zvp_sound_has_active_remap());
    assert(!mgr.prepared);
    assert(mgr.play_count == 0u);
    assert(mgr.last_f0_bytes == 0u);
    assert(strcmp((const char *)(mock_sys_snd + 140u + (size_t)0x2eu * 160u + 8u), "None") == 0);
    assert(*(uint32_t *)(mock_sys_snd + 140u + (size_t)0x2eu * 160u + 4u) == 0u);
    assert(*(uint32_t *)(mock_sys_snd + 140u + (size_t)0x2eu * 160u + 136u) == 0u);
    assert(fopen("zvp_test_shutter.bin", "rb") == NULL);

    remove("zvp_test_sample.bin");
    remove("zvp_test_shutter.bin");
}

static bool g_mock_extra_reset_called = false;
static int mock_extra_reset_cb(void *user_data)
{
    int *flag = (int *)user_data;
    g_mock_extra_reset_called = true;
    if (flag) {
        *flag = 1;
    }
    return 0;
}

static void test_full_recovery_callback(void)
{
    reset_mocks();
    zvp_wifi5g_platform_ops_t pops = {
        mock_find_base, mock_read_mem, mock_write_mem, mock_backup_read, mock_backup_write
    };
    zvp_wifi5g_ctx_t wifi;
    zvp_wifi5g_init(&wifi, &pops);

    /* 即使未开启 5GHz，仅打开其他功能时触发全量安全复位，也应触发扩展全量回退并成功 */
    int extra_flag = 0;
    g_mock_extra_reset_called = false;
    zvp_recovery_ctx_t rec;
    zvp_recovery_init(&rec);
    zvp_recovery_set_full_reset_cb(&rec, mock_extra_reset_cb, &extra_flag);

    assert(zvp_recovery_trigger(&rec, &wifi, 1000) == ZVP_REC_ARMED);
    assert(!g_mock_extra_reset_called);
    assert(zvp_recovery_trigger(&rec, &wifi, 2000) == ZVP_REC_DONE);
    assert(g_mock_extra_reset_called);
    assert(extra_flag == 1);
    assert(wifi.state == ZVP_PATCH_IDLE);
}

static uint8_t g_bg_guard_buf[64];
static size_t  g_bg_guard_len = 0u;
static char    g_bg_dmode[16] = "3p\n";
static char    g_bg_preload[128] = "/usr/tool/libmcheckb.so:/tmp/libzve10plugin.so";

static int mock_bg_read(const char *path, void *buf, size_t cap, size_t *out_len)
{
    if (strcmp(path, "mock_guard") == 0 && g_bg_guard_len > 0u) {
        size_t n = (g_bg_guard_len < cap) ? g_bg_guard_len : cap;
        memcpy(buf, g_bg_guard_buf, n);
        if (out_len) *out_len = n;
        return 0;
    }
    return -1;
}

static int mock_bg_write(const char *path, const void *buf, size_t len)
{
    if (strcmp(path, "mock_guard") == 0 && len <= sizeof(g_bg_guard_buf)) {
        memcpy(g_bg_guard_buf, buf, len);
        g_bg_guard_len = len;
        return 0;
    }
    if (strcmp(path, "mock_dmode") == 0 && len < sizeof(g_bg_dmode)) {
        memcpy(g_bg_dmode, buf, len);
        g_bg_dmode[len] = '\0';
        return 0;
    }
    if (strcmp(path, "mock_preload") == 0 && len < sizeof(g_bg_preload)) {
        memcpy(g_bg_preload, buf, len);
        g_bg_preload[len] = '\0';
        return 0;
    }
    return -1;
}

static int mock_bg_unlink(const char *path)
{
    if (strcmp(path, "mock_guard") == 0) {
        g_bg_guard_len = 0u;
        return 0;
    }
    return -1;
}

static void test_boot_guard_and_backup_rollback(void)
{
    zvp_boot_guard_ops_t bg_ops = { mock_bg_read, mock_bg_write, mock_bg_unlink };
    zvp_boot_guard_state_t st;

    /* 1. 正常启动并在存活后清零：连续反复启动也不会触发熔断 */
    g_bg_guard_len = 0u;
    snprintf(g_bg_dmode, sizeof(g_bg_dmode), "3p\n");
    snprintf(g_bg_preload, sizeof(g_bg_preload), "/usr/tool/libmcheckb.so:/tmp/libzve10plugin.so");
    for (int i = 0; i < 4; i++) {
        assert(!zvp_boot_guard_enter(&bg_ops, "mock_guard", "mock_dmode", "mock_preload", 2u, &st));
        assert(st.fail_count == 1u && st.trip_count == 0u);
        zvp_boot_guard_mark_healthy(&bg_ops, "mock_guard");
    }
    assert(strcmp(g_bg_dmode, "3p\n") == 0);

    /* 2. 连续两次未完成健康清零（模拟开机崩溃/卡死重启），第 3 次必须自动熔断清 preload */
    assert(!zvp_boot_guard_enter(&bg_ops, "mock_guard", "mock_dmode", "mock_preload", 2u, &st));
    assert(st.fail_count == 1u);
    assert(!zvp_boot_guard_enter(&bg_ops, "mock_guard", "mock_dmode", "mock_preload", 2u, &st));
    assert(st.fail_count == 2u);
    assert(zvp_boot_guard_enter(&bg_ops, "mock_guard", "mock_dmode", "mock_preload", 2u, &st));
    assert(st.fail_count == 0u && st.trip_count == 1u);
    assert(strcmp(g_bg_dmode, "3\n") == 0);
    assert(strcmp(g_bg_preload, "\n") == 0);

    /* 3. 验证门禁还原 Backup 共用 helper 准确写回原厂 2.4GHz 与 NVRAM 参数 */
    reset_mocks();
    zvp_wifi5g_platform_ops_t pops = {
        mock_find_base, mock_read_mem, mock_write_mem, mock_backup_read, mock_backup_write
    };
    g_mock_bk_ap_pair[0] = ZVP_WIFI_BAND_5G;
    g_mock_bk_ap_pair[1] = 149u;
    g_mock_bk_nvram_go = ZVP_WIFI_NVRAM_CN_GO;
    g_mock_bk_nvram_sta = ZVP_WIFI_NVRAM_CN_STA;
    g_mock_bk_band_menu = 1u;
    uint8_t orig_pair[2] = { ZVP_WIFI_BAND_24G, 6u };
    assert(zvp_recovery_restore_backup_vals(&pops, true, 0x09u, 0x09u, 0x00u, orig_pair) == 0);
    assert(g_mock_bk_ap_pair[0] == ZVP_WIFI_BAND_24G && g_mock_bk_ap_pair[1] == 6u);
    assert(g_mock_bk_nvram_go == 0x09u && g_mock_bk_nvram_sta == 0x09u && g_mock_bk_band_menu == 0u);
}

static void test_aspect_ratio_layout_and_state(void)
{
    zvp_aspect_ctx_t ctx;
    zvp_aspect_init(&ctx);

    size_t pcnt = 0;
    const zvp_aspect_preset_t *presets = zvp_aspect_get_presets(&pcnt);
    assert(presets != NULL && pcnt == ZVP_ASPECT_PRESET_COUNT);
    assert(!ctx.enabled);
    assert(ctx.style == ZVP_ASPECT_STYLE_DIM_45);
    assert(ctx.guide == ZVP_ASPECT_GUIDE_BORDER);
    assert(ctx.par_mode == ZVP_ASPECT_PAR_AUTO);

    /* 1. 默认去底栏实际拍摄画面 (0, 0, 640, 428) 居中校验（绝不覆盖底部 52px 参数栏） */
    assert(ctx.layout.valid);
    assert(ctx.layout.view_rect.x == 0 && ctx.layout.view_rect.y == 0);
    assert(ctx.layout.view_rect.w == 640 && ctx.layout.view_rect.h == 428);
    /* 默认 21:9 (7:3)：640 * 3 / 7 = 274 -> y = (428 - 274)/2 = 77，上下黑边各 77 */
    assert(ctx.layout.frame_rect.x == 0 && ctx.layout.frame_rect.w == 640);
    assert(ctx.layout.frame_rect.y == 77 && ctx.layout.frame_rect.h == 274);
    assert(ctx.layout.bar_top.h == 77 && ctx.layout.bar_bottom.y == 351 && ctx.layout.bar_bottom.h == 77);

    /* 在 640x428 下 16:9 居中：640x360 -> y=34，底部 y=394 (<428)；1:1 正方形 -> 428x428 (左右各 106) */
    zvp_aspect_rect_t lv_3_2 = { 0, 0, 640, 428 };
    zvp_aspect_layout_t ly;
    zvp_aspect_compute_layout(&lv_3_2, 1, 1, 16, 9, false, &ly);
    assert(ly.frame_rect.x == 0 && ly.frame_rect.y == 34);
    assert(ly.frame_rect.w == 640 && ly.frame_rect.h == 360);
    assert(ly.bar_bottom.y + ly.bar_bottom.h == 428);

    zvp_aspect_compute_layout(&lv_3_2, 1, 1, 1, 1, false, &ly);
    assert(ly.frame_rect.x == 106 && ly.frame_rect.y == 0);
    assert(ly.frame_rect.w == 428 && ly.frame_rect.h == 428);
    assert(ly.bar_left.w == 106 && ly.bar_right.w == 106);

    /* 2. 16:9 物理面板映射验证及 180° 翻转时不重复倒置（由底层 blit 统一整屏翻转） */
    zvp_aspect_rect_t full = { 0, 0, 640, 480 };
    zvp_aspect_compute_layout(&full, 4, 3, 16, 9, false, &ly);
    assert(ly.frame_rect.w == 640 && ly.frame_rect.h == 480);

    zvp_aspect_compute_layout(&lv_3_2, 1, 1, 21, 9, true, &ly);
    assert(ly.view_rect.x == 0 && ly.view_rect.y == 0 && ly.view_rect.h == 428);
    assert(ly.frame_rect.y == 77 && ly.frame_rect.h == 274);

    /* 3. 四档取景基准切换验证：自动 -> 实拍去底栏 -> 全屏无底栏 -> 16:9 画面 */
    zvp_aspect_select_preset(&ctx, 5u); /* 16:9 */
    zvp_aspect_cycle_par_mode(&ctx, 1); /* 实拍去底栏 640x428 */
    zvp_aspect_recompute(&ctx, false);
    assert(ctx.layout.view_rect.h == 428 && ctx.layout.frame_rect.y == 34 && ctx.layout.frame_rect.h == 360);
    zvp_aspect_cycle_par_mode(&ctx, 1); /* 全屏无底栏 640x480 */
    zvp_aspect_recompute(&ctx, false);
    assert(ctx.layout.view_rect.h == 480 && ctx.layout.frame_rect.y == 60 && ctx.layout.frame_rect.h == 360);
    zvp_aspect_cycle_par_mode(&ctx, 1); /* 16:9 画面 (0,34,640,360) */
    zvp_aspect_select_preset(&ctx, 4u); /* 21:9 */
    zvp_aspect_recompute(&ctx, false);
    assert(ctx.layout.view_rect.y == 34 && ctx.layout.view_rect.h == 360);
    assert(ctx.layout.frame_rect.y == 77 && ctx.layout.frame_rect.h == 274);
    zvp_aspect_cycle_par_mode(&ctx, 1); /* 回到自动 */
    assert(ctx.par_mode == ZVP_ASPECT_PAR_AUTO);

    /* 4. 验证样式/辅助线/原厂 MENU/回放上下文隐藏隔离 */
    zvp_aspect_set_enabled(&ctx, true);
    zvp_aspect_update_camera_ui_state(&ctx, false, false);
    assert(zvp_aspect_should_display(&ctx, false));

    zvp_aspect_update_camera_ui_state(&ctx, true, false);
    assert(!zvp_aspect_should_display(&ctx, false));
    assert(zvp_aspect_should_display(&ctx, true)); /* 插件菜单打开允许底部实时预览 */

    zvp_aspect_update_camera_ui_state(&ctx, false, true);
    assert(!zvp_aspect_should_display(&ctx, false));

    zvp_aspect_cycle_style(&ctx, 1);
    assert(ctx.style == ZVP_ASPECT_STYLE_DIM_75);
    assert(zvp_aspect_style_opa(ZVP_ASPECT_STYLE_SOLID_BLACK) == 255u);
    zvp_aspect_cycle_guide(&ctx, -1);
    assert(ctx.guide == ZVP_ASPECT_GUIDE_NONE);
    zvp_aspect_cycle_par_mode(&ctx, 3);
    assert(ctx.par_mode == ZVP_ASPECT_PAR_4_3);

    /* 5. 安全复位后回到默认关闭，同时保留硬件面板探测快照 */
    zvp_aspect_update_vdf_rect(&ctx, 50, 0, 540, 480);
    zvp_aspect_update_panel_aspect(&ctx, true, 0u, 2u);
    zvp_aspect_reset_defaults(&ctx);
    assert(!ctx.enabled);
    assert(ctx.preset_idx == 4u);
    assert(ctx.style == ZVP_ASPECT_STYLE_DIM_45);
    assert(ctx.hw.vdf_rect_valid && ctx.hw.vdf_rect.w == 540);
    assert(ctx.hw.panel_aspect_valid && ctx.hw.panel_is_16_9);
}

/* ============================================================================
 * 2K cRAW Pure-RAM 控制器与 LIRO SHM/VTable 状态机单元测试
 * ========================================================================== */

static uint8_t  g_mock_craw_shm[ZVP_CRAW_SHM_REGION_SIZE];
static uint8_t  g_mock_craw_code[ZVP_CRAW_CODE_MAX_SIZE];
static uint8_t  g_mock_craw_dbg[ZVP_CRAW_DBG_SIZE];
static uint8_t  g_mock_craw_hdr_page[ZVP_CRAW_FILE_HDR_BYTES];
static uint8_t  g_mock_craw_wav_page[ZVP_CRAW_FILE_HDR_BYTES];
static uint32_t g_mock_slot_seq_movie  = ZVP_AVCAM_ORIG_SEQ_MOVIE;
static uint32_t g_mock_slot_rdcw0_s7   = ZVP_AVCAM_ORIG_RDCW0_S7;
static uint32_t g_mock_slot_camrdc_cfg = ZVP_AVCAM_ORIG_CAMRDC_CFG;
static uint32_t g_mock_slot_camaif_s4  = ZVP_AVCAM_ORIG_CAMAIF_S4;
static uint32_t g_mock_slot_ifmt_s4    = ZVP_AVCAM_ORIG_IFMT_S4;
static uint32_t g_mock_slot_ifmt_s10   = ZVP_AVCAM_ORIG_IFMT_S10;
static uint32_t g_mock_slot_dfe_rdc10  = ZVP_AVCAM_ORIG_DFE_RDC_S10;
static uint32_t g_mock_slot_dfe_rdccfg = ZVP_AVCAM_ORIG_DFE_RDC_CFG;
static uint32_t g_mock_slot_dfe_main   = ZVP_AVCAM_ORIG_DFE_MAIN;
static uint32_t g_mock_slot_state_hdl  = ZVP_AVCAM_ORIG_STATE_HDL;
static uint32_t g_mock_slot_dfe_rdcw0  = ZVP_AVCAM_ORIG_DFE_RDCW0;
static uint32_t g_mock_ext_rdcw1_s7    = ZVP_AVCAM_EXT_ORIG_RDCW1_S7;
static uint32_t g_mock_ext_rdcw1_s8    = ZVP_AVCAM_EXT_ORIG_RDCW1_S8;
static uint32_t g_mock_ext_spl_ee_s2   = ZVP_AVCAM_EXT_ORIG_SPL_EE_S2;
static uint32_t g_mock_ext_ee_s2       = ZVP_AVCAM_EXT_ORIG_EE_S2;
static uint32_t g_mock_ext_spl_ee_s17  = ZVP_AVCAM_EXT_ORIG_SPL_EE_S17;
static uint32_t g_mock_ext_ee_s17      = ZVP_AVCAM_EXT_ORIG_EE_S17;
static uint32_t g_mock_ext_spl_ee_s22  = ZVP_AVCAM_EXT_ORIG_SPL_EE_S22;
static uint32_t g_mock_ext_spl_cap_s23 = ZVP_AVCAM_EXT_ORIG_SPL_CAP_S23;

static uint16_t g_mock_dmm_next_uh = 100u;
static uint32_t g_mock_dmm_held_count = 0u;
static uint32_t g_mock_fsys_written_bytes = 0u;
static uint32_t g_mock_fsys_wdirect_calls = 0u;

static void *mock_craw_map_pa(uint32_t pa, size_t len, size_t *avail)
{
    if (pa >= ZVP_CRAW_SHM_PA && (pa + len) <= (ZVP_CRAW_SHM_PA + sizeof(g_mock_craw_shm))) {
        *avail = sizeof(g_mock_craw_shm) - (pa - ZVP_CRAW_SHM_PA);
        return &g_mock_craw_shm[pa - ZVP_CRAW_SHM_PA];
    }
    if (pa >= ZVP_CRAW_CODE_PA && (pa + len) <= (ZVP_CRAW_CODE_PA + sizeof(g_mock_craw_code))) {
        *avail = sizeof(g_mock_craw_code) - (pa - ZVP_CRAW_CODE_PA);
        return &g_mock_craw_code[pa - ZVP_CRAW_CODE_PA];
    }
    if (pa >= ZVP_CRAW_DBG_PA && (pa + len) <= (ZVP_CRAW_DBG_PA + sizeof(g_mock_craw_dbg))) {
        *avail = sizeof(g_mock_craw_dbg) - (pa - ZVP_CRAW_DBG_PA);
        return &g_mock_craw_dbg[pa - ZVP_CRAW_DBG_PA];
    }
    if (pa >= 0x1A000000u && (pa + len) <= (0x1A000000u + sizeof(g_mock_craw_hdr_page))) {
        *avail = sizeof(g_mock_craw_hdr_page) - (pa - 0x1A000000u);
        return &g_mock_craw_hdr_page[pa - 0x1A000000u];
    }
    if (pa >= 0x3E666000u && (pa + len) <= (0x3E666000u + sizeof(g_mock_craw_wav_page))) {
        *avail = sizeof(g_mock_craw_wav_page) - (pa - 0x3E666000u);
        return &g_mock_craw_wav_page[pa - 0x3E666000u];
    }
    struct { uint32_t pa; uint32_t *ptr; } slots[] = {
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_SLOT_SEQ_MOVIE),  &g_mock_slot_seq_movie },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_SLOT_RDCW0_S7),   &g_mock_slot_rdcw0_s7 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_SLOT_CAMRDC_CFG), &g_mock_slot_camrdc_cfg },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_SLOT_CAMAIF_S4),  &g_mock_slot_camaif_s4 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_SLOT_IFMT_S4),    &g_mock_slot_ifmt_s4 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_SLOT_IFMT_S10),   &g_mock_slot_ifmt_s10 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_SLOT_DFE_RDC_S10),&g_mock_slot_dfe_rdc10 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_SLOT_DFE_RDC_CFG),&g_mock_slot_dfe_rdccfg },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_SLOT_DFE_MAIN),   &g_mock_slot_dfe_main },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_SLOT_STATE_HDL),  &g_mock_slot_state_hdl },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_SLOT_DFE_RDCW0),  &g_mock_slot_dfe_rdcw0 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_EXT_RDCW1_S7),    &g_mock_ext_rdcw1_s7 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_EXT_RDCW1_S8),    &g_mock_ext_rdcw1_s8 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_EXT_SPL_EE_S2),   &g_mock_ext_spl_ee_s2 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_EXT_EE_S2),       &g_mock_ext_ee_s2 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_EXT_SPL_EE_S17),  &g_mock_ext_spl_ee_s17 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_EXT_EE_S17),      &g_mock_ext_ee_s17 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_EXT_SPL_EE_S22),  &g_mock_ext_spl_ee_s22 },
        { ZVP_AVCAM_VMA_TO_PA(ZVP_AVCAM_EXT_SPL_CAP_S23), &g_mock_ext_spl_cap_s23 },
    };
    for (size_t i = 0; i < sizeof(slots) / sizeof(slots[0]); ++i) {
        if (pa == slots[i].pa && len == sizeof(uint32_t)) {
            *avail = sizeof(uint32_t);
            return slots[i].ptr;
        }
    }
    return NULL;
}

static int mock_craw_phys_read(uint32_t pa, void *out_buf, size_t len)
{
    size_t avail = 0u;
    void *p = mock_craw_map_pa(pa, len, &avail);
    if (!p || avail < len) return -1;
    memcpy(out_buf, p, len);
    return 0;
}

static int mock_craw_phys_write(uint32_t pa, const void *buf, size_t len)
{
    size_t avail = 0u;
    void *p = mock_craw_map_pa(pa, len, &avail);
    if (!p || avail < len) return -1;
    memcpy(p, buf, len);
    return 0;
}

static int mock_craw_dmm_alloc(uint32_t unit_type, uint16_t *out_uhdl, uint32_t *out_pa, uint32_t *out_sz)
{
    uint32_t pa = 0u, sz = 0u;
    switch (unit_type) {
    case 0x0003c2u: pa = 0x1A000000u; sz = 29360128u; break;
    case 0x081227u: pa = 0x3E666000u; sz =   524288u; break;
    case 0x081228u: pa = 0x1ADD2000u; sz =  1048576u; break;
    case 0x081229u: pa = 0x1F900000u; sz =  1572864u; break;
    case 0x08122au: pa = 0x24984000u; sz =  2097152u; break;
    case 0x08122bu: pa = 0x25000000u; sz =  2621440u; break;
    case 0x08122cu: pa = 0x1AED2000u; sz =  3145728u; break;
    default: return -2;
    }
    *out_uhdl = g_mock_dmm_next_uh++;
    *out_pa = pa;
    *out_sz = sz;
    g_mock_dmm_held_count++;
    return 0;
}

static int mock_craw_dmm_free(uint16_t uhdl)
{
    (void)uhdl;
    if (g_mock_dmm_held_count > 0u) g_mock_dmm_held_count--;
    return 1;
}

static int mock_craw_fsys_open(const char *path, int *out_fh)
{
    (void)path;
    *out_fh = 77;
    return 0;
}

static int mock_craw_fsys_write(int fh, uint32_t align_sz,
                                const zvp_craw_extent_t *exts, uint32_t count,
                                uint32_t total_bytes)
{
    assert(fh == 77);
    assert(align_sz == ZVP_CRAW_DIRECT_ALIGN);
    assert(exts != NULL && count >= 1u);
    g_mock_fsys_written_bytes += total_bytes;
    return (int)total_bytes;
}

static int mock_craw_fsys_close(int fh)
{
    assert(fh == 77);
    return 0;
}

static int mock_craw_fsys_wdirect(const char *path, uint32_t total_bytes,
                                  const zvp_craw_extent_t *exts, uint32_t count)
{
    (void)path;
    assert(exts != NULL && count == 1u && total_bytes == 4096u);
    g_mock_fsys_wdirect_calls++;
    return 0;
}

static int mock_craw_fsys_free_mb(uint32_t *out_free_mb)
{
    *out_free_mb = 4096u;
    return 0;
}

static uint64_t mock_craw_mono_ms(void)
{
    return 1000ull;
}

static void test_craw_logic(void)
{
    /* 1. 帧步长、4KB 对齐与容器头格式验证 */
    assert(zvp_craw_calc_frame_bytes(1920u, 1088u, 2u) == 2088960u);
    assert((zvp_craw_calc_frame_bytes(1920u, 1088u, 2u) % ZVP_CRAW_PAGE_ALIGN) == 0u);
    assert((zvp_craw_calc_frame_bytes(1920u, 1080u, 2u) % ZVP_CRAW_PAGE_ALIGN) == 0u);

    uint8_t wav[44];
    zvp_craw_build_wav_header(wav, 48000u, 2u, 16u, 192000u);
    assert(memcmp(wav + 0, "RIFF", 4) == 0);
    assert(memcmp(wav + 8, "WAVEfmt ", 8) == 0);
    assert(memcmp(wav + 36, "data", 4) == 0);
    uint32_t byte_rate = 0u;
    memcpy(&byte_rate, wav + 28, 4);
    assert(byte_rate == 192000u);

    uint8_t raw_page[ZVP_CRAW_FILE_HDR_BYTES];
    zvp_craw_file_hdr_t fhdr = {
        .magic = ZVP_CRAW_FILE_HDR_MAGIC,
        .version = 1u,
        .width = 1920u,
        .height = 1088u,
        .bpp = 12u,
        .enc_type = 2u,
        .fps_num = 24000u,
        .fps_den = 1001u,
        .frame_bytes = 2088960u,
        .frame_count = 4u,
        .drop_count = 0u,
        .flags = 0u,
    };
    zvp_craw_build_raw_header(raw_page, sizeof(raw_page), &fhdr);
    assert(memcmp(raw_page, &fhdr, sizeof(fhdr)) == 0);
    assert(raw_page[ZVP_CRAW_FILE_HDR_BYTES - 1u] == 0u);

    char raw_p[32], wav_p[32];
    assert(zvp_craw_format_paths(3u, raw_p, sizeof(raw_p), wav_p, sizeof(wav_p)) == 0);
    assert(strcmp(raw_p, "A:/ZVC00003.RAW") == 0);
    assert(strcmp(wav_p, "A:/ZVC00003.WAV") == 0);

    /* 2. 初始化 Mock 环境 & 校验 VTable 不匹配保护 */
    memset(g_mock_craw_shm, 0, sizeof(g_mock_craw_shm));
    memset(g_mock_craw_dbg, 0, sizeof(g_mock_craw_dbg));
    memset(g_mock_craw_code, 0, sizeof(g_mock_craw_code));
    g_mock_slot_seq_movie  = 0x12345678u; /* 故意破坏原厂签名 */
    g_mock_slot_rdcw0_s7   = ZVP_AVCAM_ORIG_RDCW0_S7;
    g_mock_slot_camrdc_cfg = ZVP_AVCAM_ORIG_CAMRDC_CFG;
    g_mock_slot_camaif_s4  = ZVP_AVCAM_ORIG_CAMAIF_S4;
    g_mock_slot_ifmt_s4    = ZVP_AVCAM_ORIG_IFMT_S4;
    g_mock_slot_ifmt_s10   = ZVP_AVCAM_ORIG_IFMT_S10;
    g_mock_slot_dfe_rdc10  = ZVP_AVCAM_ORIG_DFE_RDC_S10;
    g_mock_slot_dfe_rdccfg = ZVP_AVCAM_ORIG_DFE_RDC_CFG;
    g_mock_slot_dfe_main   = ZVP_AVCAM_ORIG_DFE_MAIN;
    g_mock_slot_state_hdl  = ZVP_AVCAM_ORIG_STATE_HDL;
    g_mock_slot_dfe_rdcw0  = ZVP_AVCAM_ORIG_DFE_RDCW0;
    g_mock_ext_rdcw1_s7    = ZVP_AVCAM_EXT_ORIG_RDCW1_S7;
    g_mock_ext_rdcw1_s8    = ZVP_AVCAM_EXT_ORIG_RDCW1_S8;
    g_mock_ext_spl_ee_s2   = ZVP_AVCAM_EXT_ORIG_SPL_EE_S2;
    g_mock_ext_ee_s2       = ZVP_AVCAM_EXT_ORIG_EE_S2;
    g_mock_ext_spl_ee_s17  = ZVP_AVCAM_EXT_ORIG_SPL_EE_S17;
    g_mock_ext_ee_s17      = ZVP_AVCAM_EXT_ORIG_EE_S17;
    g_mock_ext_spl_ee_s22  = ZVP_AVCAM_EXT_ORIG_SPL_EE_S22;
    g_mock_ext_spl_cap_s23 = ZVP_AVCAM_EXT_ORIG_SPL_CAP_S23;
    g_mock_dmm_held_count = 0u;
    g_mock_fsys_written_bytes = 0u;
    g_mock_fsys_wdirect_calls = 0u;

    zvp_craw_platform_ops_t ops = {
        .phys_read = mock_craw_phys_read,
        .phys_write = mock_craw_phys_write,
        .dmm_alloc = mock_craw_dmm_alloc,
        .dmm_free = mock_craw_dmm_free,
        .fsys_open_direct = mock_craw_fsys_open,
        .fsys_write_direct = mock_craw_fsys_write,
        .fsys_close = mock_craw_fsys_close,
        .fsys_write_file_direct = mock_craw_fsys_wdirect,
        .fsys_get_free_mb = mock_craw_fsys_free_mb,
        .mono_ms = mock_craw_mono_ms,
    };

    zvp_craw_ctx_t ctx;
    zvp_craw_init(&ctx, &ops);
    assert(ctx.initialized && ctx.mode == ZVP_CRAW_LIRO_BYPASS);
    assert(zvp_craw_install_liro(&ctx) == -6);
    assert(!ctx.liro_installed);

    /* 3. 恢复原厂签名后热安装 LIRO + DMM 分配 + 模式循环 + 零拷贝快照 */
    g_mock_slot_seq_movie = ZVP_AVCAM_ORIG_SEQ_MOVIE;
    assert(zvp_craw_cycle_mode(&ctx) == 0);
    assert(ctx.mode == ZVP_CRAW_LIRO_SPY_ONLY);
    assert(ctx.liro_installed);
    assert(ctx.shm_snap.hook_installed_mask == 0x7FFu);

    zvp_liro_dispatch_header_t hdr;
    memcpy(&hdr, g_mock_craw_code, sizeof(hdr));
    assert(hdr.magic == ZVP_CRAW_SHM_MAGIC);
    assert(g_mock_slot_seq_movie  == hdr.entries[ZVP_LIRO_TBL_SEQ_MOVIE]);
    assert(g_mock_slot_rdcw0_s7   == hdr.entries[ZVP_LIRO_TBL_RDCW0_S7]);
    assert(g_mock_slot_camrdc_cfg == hdr.entries[ZVP_LIRO_TBL_CAMRDC_CFG]);
    assert(g_mock_slot_camaif_s4  == hdr.entries[ZVP_LIRO_TBL_CAMAIF_S4]);
    assert(g_mock_slot_ifmt_s4    == hdr.entries[ZVP_LIRO_TBL_IFMT_S4]);
    assert(g_mock_slot_ifmt_s10   == hdr.entries[ZVP_LIRO_TBL_IFMT_S10]);
    assert(g_mock_slot_dfe_rdc10  == hdr.entries[ZVP_LIRO_TBL_DFE_RDC_S10]);
    assert(g_mock_slot_dfe_rdccfg == hdr.entries[ZVP_LIRO_TBL_DFE_RDC_CFG]);
    assert(g_mock_slot_dfe_main   == hdr.entries[ZVP_LIRO_TBL_DFE_MAIN]);
    assert(g_mock_slot_state_hdl  == hdr.entries[ZVP_LIRO_TBL_STATE_HDL]);
    assert(g_mock_slot_dfe_rdcw0  == hdr.entries[ZVP_LIRO_TBL_DFE_RDCW0]);
    assert(g_mock_ext_rdcw1_s7    == hdr.ext_entries[ZVP_LIRO_EXT_RDCW1_S7]);
    assert(g_mock_ext_rdcw1_s8    == hdr.ext_entries[ZVP_LIRO_EXT_RDCW1_S8]);
    assert(g_mock_ext_spl_ee_s2   == hdr.ext_entries[ZVP_LIRO_EXT_SPL_EE_S2]);
    assert(g_mock_ext_ee_s2       == hdr.ext_entries[ZVP_LIRO_EXT_EE_S2]);
    assert(g_mock_ext_spl_ee_s17  == hdr.ext_entries[ZVP_LIRO_EXT_SPL_EE_S17]);
    assert(g_mock_ext_ee_s17      == hdr.ext_entries[ZVP_LIRO_EXT_EE_S17]);
    assert(g_mock_ext_spl_ee_s22  == hdr.ext_entries[ZVP_LIRO_EXT_SPL_EE_S22]);
    assert(g_mock_ext_spl_cap_s23 == hdr.ext_entries[ZVP_LIRO_EXT_SPL_CAP_S23]);
    zvp_craw_dbg_t live_dbg;
    memcpy(&live_dbg, g_mock_craw_dbg, sizeof(live_dbg));
    assert(live_dbg.v18_ext_installed_mask == 0xFFu);

    assert(zvp_craw_cycle_mode(&ctx) == 0);
    assert(ctx.mode == ZVP_CRAW_LIRO_ARM_2K);
    assert(ctx.pool_allocated && ctx.block_count == 7u);
    assert(ctx.pool_total_bytes == 40370176u);
    assert(ctx.total_slots == 14u);
    assert(g_mock_dmm_held_count == 7u);

    zvp_craw_shm_t live_shm;
    memcpy(&live_shm, g_mock_craw_shm, sizeof(live_shm));
    assert(live_shm.mode == ZVP_CRAW_LIRO_ARM_2K);
    assert(live_shm.ring_base_pa == 0x1A000000u);
    assert(live_shm.slot_count == 14u);

    assert(zvp_craw_dump_test_snapshot(&ctx) == 0);
    assert(g_mock_fsys_written_bytes == 8u * 1048576u);
    assert(g_mock_fsys_wdirect_calls == 1u);
    assert(ctx.clip_seq == 2u && ctx.free_sd_mb == 4096u);
    assert(memcmp(g_mock_craw_hdr_page, &fhdr, sizeof(uint32_t) * 6u) == 0);

    /* 3b. 模式循环继续进入 ZVP_CRAW_LIRO_RAW_W0 与归零回到 BYPASS */
    assert(zvp_craw_cycle_mode(&ctx) == 0);
    assert(ctx.mode == ZVP_CRAW_LIRO_RAW_W0);
    assert(ctx.frame_bytes == 4608u * 1024u);
    memcpy(&live_shm, g_mock_craw_shm, sizeof(live_shm));
    assert(live_shm.mode == ZVP_CRAW_LIRO_RAW_W0);
    assert(live_shm.frame_stride == 4608u * 1024u);
    assert(zvp_craw_cycle_mode(&ctx) == 0);
    assert(ctx.mode == ZVP_CRAW_LIRO_BYPASS);

    /* 4. 卸载恢复全部 VTable 与释放全部 DMM 句柄 */
    zvp_craw_shutdown(&ctx);
    assert(!ctx.liro_installed && !ctx.pool_allocated);
    assert(ctx.mode == ZVP_CRAW_LIRO_BYPASS);
    assert(g_mock_dmm_held_count == 0u);
    assert(g_mock_slot_seq_movie  == ZVP_AVCAM_ORIG_SEQ_MOVIE);
    assert(g_mock_slot_rdcw0_s7   == ZVP_AVCAM_ORIG_RDCW0_S7);
    assert(g_mock_slot_camrdc_cfg == ZVP_AVCAM_ORIG_CAMRDC_CFG);
    assert(g_mock_slot_camaif_s4  == ZVP_AVCAM_ORIG_CAMAIF_S4);
    assert(g_mock_slot_ifmt_s4    == ZVP_AVCAM_ORIG_IFMT_S4);
    assert(g_mock_slot_ifmt_s10   == ZVP_AVCAM_ORIG_IFMT_S10);
    assert(g_mock_slot_dfe_rdc10  == ZVP_AVCAM_ORIG_DFE_RDC_S10);
    assert(g_mock_slot_dfe_rdccfg == ZVP_AVCAM_ORIG_DFE_RDC_CFG);
    assert(g_mock_slot_dfe_main   == ZVP_AVCAM_ORIG_DFE_MAIN);
    assert(g_mock_slot_state_hdl  == ZVP_AVCAM_ORIG_STATE_HDL);
    assert(g_mock_slot_dfe_rdcw0  == ZVP_AVCAM_ORIG_DFE_RDCW0);
    assert(g_mock_ext_rdcw1_s7    == ZVP_AVCAM_EXT_ORIG_RDCW1_S7);
    assert(g_mock_ext_rdcw1_s8    == ZVP_AVCAM_EXT_ORIG_RDCW1_S8);
    assert(g_mock_ext_spl_ee_s2   == ZVP_AVCAM_EXT_ORIG_SPL_EE_S2);
    assert(g_mock_ext_ee_s2       == ZVP_AVCAM_EXT_ORIG_EE_S2);
    assert(g_mock_ext_spl_ee_s17  == ZVP_AVCAM_EXT_ORIG_SPL_EE_S17);
    assert(g_mock_ext_ee_s17      == ZVP_AVCAM_EXT_ORIG_EE_S17);
    assert(g_mock_ext_spl_ee_s22  == ZVP_AVCAM_EXT_ORIG_SPL_EE_S22);
    assert(g_mock_ext_spl_cap_s23 == ZVP_AVCAM_EXT_ORIG_SPL_CAP_S23);
    memcpy(&live_dbg, g_mock_craw_dbg, sizeof(live_dbg));
    assert(live_dbg.v18_ext_installed_mask == 0u);

    /* 5. 回归验证：热重启后 SHM 保留 "ZVCR" 魔数与衰减噪声，同时代码区被损坏时必须强刷重写 */
    zvp_craw_shm_t decayed_shm;
    memset(&decayed_shm, 0xA5, sizeof(decayed_shm));
    decayed_shm.magic = ZVP_CRAW_SHM_MAGIC;
    decayed_shm.orig_seq_movie = 0xDEADBEEFu;
    memcpy(g_mock_craw_shm, &decayed_shm, sizeof(decayed_shm));
    g_mock_craw_code[0] = 0x76u;
    g_mock_craw_code[1] = 0x47u;
    g_mock_craw_code[2] = 0x56u;
    g_mock_craw_code[3] = 0x5Eu; /* 损坏为 0x5E564776 */

    zvp_craw_ctx_t ctx2;
    zvp_craw_init(&ctx2, &ops);
    assert(zvp_craw_set_mode(&ctx2, ZVP_CRAW_LIRO_SPY_ONLY) == 0);
    assert(ctx2.liro_installed);
    assert(memcmp(g_mock_craw_code, zvp_liro_blob_bytes, ZVP_LIRO_BLOB_SIZE) == 0);
    assert(ctx2.shm_snap.orig_seq_movie == ZVP_AVCAM_ORIG_SEQ_MOVIE);
    assert(ctx2.shm_snap.seq_calls == 0u && ctx2.shm_snap.write_seq == 0u);
    zvp_craw_shutdown(&ctx2);
}

/* ============================================================================
 * 2K cRAW 连续录像排空状态机 (视频环跨尾 + 48kHz LPCM 环回绕 + Seek定稿) 单测
 * ========================================================================== */

#define MOCK_V2_RING_SLOTS   4u
#define MOCK_V2_STRIDE       4096u
#define MOCK_V2_RING_PA      0x1B000000u
#define MOCK_V2_STAGE_PA     0x3E700000u
#define MOCK_V2_STAGE_SIZE   65536u
#define MOCK_V2_ADF_PA       0x041FDD34u
#define MOCK_V2_LPCM_PA      0x3E842400u
#define MOCK_V2_LPCM_SIZE    16384u

static uint8_t  g_v2_ring_mem[MOCK_V2_RING_SLOTS * MOCK_V2_STRIDE];
static uint8_t  g_v2_stage_mem[MOCK_V2_STAGE_SIZE];
static uint8_t  g_v2_adf_mem[0x60];
static uint8_t  g_v2_lpcm_mem[MOCK_V2_LPCM_SIZE];
static uint8_t  g_v2_raw_disk[131072];
static uint8_t  g_v2_wav_disk[65536];
static uint32_t g_v2_raw_pos = 0u;
static uint32_t g_v2_raw_len = 0u;
static uint32_t g_v2_wav_pos = 0u;
static uint32_t g_v2_wav_len = 0u;
static uint32_t g_v2_wrap_ext2_seen = 0u;

static void *v2_map_pa(uint32_t pa, size_t len, size_t *avail)
{
    if (pa >= MOCK_V2_RING_PA && (pa + len) <= (MOCK_V2_RING_PA + sizeof(g_v2_ring_mem))) {
        *avail = sizeof(g_v2_ring_mem) - (pa - MOCK_V2_RING_PA);
        return &g_v2_ring_mem[pa - MOCK_V2_RING_PA];
    }
    if (pa >= MOCK_V2_STAGE_PA && (pa + len) <= (MOCK_V2_STAGE_PA + sizeof(g_v2_stage_mem))) {
        *avail = sizeof(g_v2_stage_mem) - (pa - MOCK_V2_STAGE_PA);
        return &g_v2_stage_mem[pa - MOCK_V2_STAGE_PA];
    }
    if (pa >= MOCK_V2_ADF_PA && (pa + len) <= (MOCK_V2_ADF_PA + sizeof(g_v2_adf_mem))) {
        *avail = sizeof(g_v2_adf_mem) - (pa - MOCK_V2_ADF_PA);
        return &g_v2_adf_mem[pa - MOCK_V2_ADF_PA];
    }
    if (pa >= MOCK_V2_LPCM_PA && (pa + len) <= (MOCK_V2_LPCM_PA + sizeof(g_v2_lpcm_mem))) {
        *avail = sizeof(g_v2_lpcm_mem) - (pa - MOCK_V2_LPCM_PA);
        return &g_v2_lpcm_mem[pa - MOCK_V2_LPCM_PA];
    }
    return mock_craw_map_pa(pa, len, avail);
}

static int v2_phys_read(uint32_t pa, void *out_buf, size_t len)
{
    size_t avail = 0u;
    void *p = v2_map_pa(pa, len, &avail);
    if (!p || avail < len) return -1;
    memcpy(out_buf, p, len);
    return 0;
}

static int v2_phys_write(uint32_t pa, const void *buf, size_t len)
{
    size_t avail = 0u;
    void *p = v2_map_pa(pa, len, &avail);
    if (!p || avail < len) return -1;
    memcpy(p, buf, len);
    return 0;
}

static int v2_dmm_alloc(uint32_t unit_type, uint16_t *out_uhdl, uint32_t *out_pa, uint32_t *out_sz)
{
    if (unit_type == 0x0003c2u) {
        *out_uhdl = 200u; *out_pa = MOCK_V2_RING_PA; *out_sz = sizeof(g_v2_ring_mem);
        return 0;
    }
    if (unit_type == 0x081227u) {
        *out_uhdl = 201u; *out_pa = MOCK_V2_STAGE_PA; *out_sz = sizeof(g_v2_stage_mem);
        return 0;
    }
    return -2;
}

static int v2_dmm_free(uint16_t uhdl) { (void)uhdl; return 0; }

static int v2_fsys_open(const char *path, int *out_fh)
{
    if (strstr(path, ".RAW")) { *out_fh = 101; return 0; }
    if (strstr(path, ".WAV")) { *out_fh = 102; return 0; }
    return -1;
}

static int v2_fsys_seek(int fh, uint64_t offset, int whence)
{
    assert(whence == 0);
    if (fh == 101) { g_v2_raw_pos = (uint32_t)offset; return 0; }
    if (fh == 102) { g_v2_wav_pos = (uint32_t)offset; return 0; }
    return -1;
}

static int v2_fsys_write(int fh, uint32_t align_sz,
                         const zvp_craw_extent_t *exts, uint32_t count,
                         uint32_t total_bytes)
{
    assert(align_sz == ZVP_CRAW_PAGE_ALIGN);
    assert((total_bytes % ZVP_CRAW_PAGE_ALIGN) == 0u);
    if (count == 2u && fh == 101) g_v2_wrap_ext2_seen++;

    uint8_t *dst = (fh == 101) ? g_v2_raw_disk : g_v2_wav_disk;
    uint32_t *pos = (fh == 101) ? &g_v2_raw_pos : &g_v2_wav_pos;
    uint32_t *len = (fh == 101) ? &g_v2_raw_len : &g_v2_wav_len;
    uint32_t cap = (fh == 101) ? (uint32_t)sizeof(g_v2_raw_disk) : (uint32_t)sizeof(g_v2_wav_disk);

    uint32_t sum = 0u;
    for (uint32_t i = 0; i < count; ++i) {
        assert((*pos + exts[i].size) <= cap);
        assert(v2_phys_read(exts[i].paddr, dst + *pos, exts[i].size) == 0);
        *pos += exts[i].size;
        if (*pos > *len) *len = *pos;
        sum += exts[i].size;
    }
    assert(sum == total_bytes);
    return (int)total_bytes;
}

static int v2_fsys_close(int fh)
{
    assert(fh == 101 || fh == 102);
    return 0;
}

static void test_craw_drainer_and_audio_ring(void)
{
    memset(g_mock_craw_shm, 0, sizeof(g_mock_craw_shm));
    memset(g_mock_craw_code, 0, sizeof(g_mock_craw_code));
    memset(g_v2_ring_mem, 0, sizeof(g_v2_ring_mem));
    memset(g_v2_stage_mem, 0, sizeof(g_v2_stage_mem));
    memset(g_v2_adf_mem, 0, sizeof(g_v2_adf_mem));
    memset(g_v2_lpcm_mem, 0, sizeof(g_v2_lpcm_mem));
    memset(g_v2_raw_disk, 0, sizeof(g_v2_raw_disk));
    memset(g_v2_wav_disk, 0, sizeof(g_v2_wav_disk));
    g_v2_raw_pos = 0u; g_v2_raw_len = 0u;
    g_v2_wav_pos = 0u; g_v2_wav_len = 0u;
    g_v2_wrap_ext2_seen = 0u;

    g_mock_slot_seq_movie  = ZVP_AVCAM_ORIG_SEQ_MOVIE;
    g_mock_slot_rdcw0_s7   = ZVP_AVCAM_ORIG_RDCW0_S7;
    g_mock_slot_camrdc_cfg = ZVP_AVCAM_ORIG_CAMRDC_CFG;
    g_mock_slot_camaif_s4  = ZVP_AVCAM_ORIG_CAMAIF_S4;
    g_mock_slot_ifmt_s4    = ZVP_AVCAM_ORIG_IFMT_S4;
    g_mock_slot_ifmt_s10   = ZVP_AVCAM_ORIG_IFMT_S10;
    g_mock_slot_dfe_rdc10  = ZVP_AVCAM_ORIG_DFE_RDC_S10;
    g_mock_slot_dfe_rdccfg = ZVP_AVCAM_ORIG_DFE_RDC_CFG;
    g_mock_slot_dfe_main   = ZVP_AVCAM_ORIG_DFE_MAIN;
    g_mock_slot_state_hdl  = ZVP_AVCAM_ORIG_STATE_HDL;
    g_mock_slot_dfe_rdcw0  = ZVP_AVCAM_ORIG_DFE_RDCW0;
    g_mock_ext_rdcw1_s7    = ZVP_AVCAM_EXT_ORIG_RDCW1_S7;
    g_mock_ext_rdcw1_s8    = ZVP_AVCAM_EXT_ORIG_RDCW1_S8;
    g_mock_ext_spl_ee_s2   = ZVP_AVCAM_EXT_ORIG_SPL_EE_S2;
    g_mock_ext_ee_s2       = ZVP_AVCAM_EXT_ORIG_EE_S2;
    g_mock_ext_spl_ee_s17  = ZVP_AVCAM_EXT_ORIG_SPL_EE_S17;
    g_mock_ext_ee_s17      = ZVP_AVCAM_EXT_ORIG_EE_S17;
    g_mock_ext_spl_ee_s22  = ZVP_AVCAM_EXT_ORIG_SPL_EE_S22;
    g_mock_ext_spl_cap_s23 = ZVP_AVCAM_EXT_ORIG_SPL_CAP_S23;

    zvp_craw_platform_ops_t ops = {
        .phys_read = v2_phys_read,
        .phys_write = v2_phys_write,
        .dmm_alloc = v2_dmm_alloc,
        .dmm_free = v2_dmm_free,
        .fsys_open_direct = v2_fsys_open,
        .fsys_write_direct = v2_fsys_write,
        .fsys_close = v2_fsys_close,
        .fsys_seek = v2_fsys_seek,
        .fsys_get_free_mb = mock_craw_fsys_free_mb,
        .mono_ms = mock_craw_mono_ms,
    };

    zvp_craw_ctx_t ctx;
    zvp_craw_init(&ctx, &ops);
    /* 用 4KB 单帧步长测试 4 槽环绕 */
    ctx.frame_bytes = MOCK_V2_STRIDE;
    assert(zvp_craw_set_mode(&ctx, ZVP_CRAW_LIRO_ARM_2K) == 0);
    assert(ctx.total_slots == MOCK_V2_RING_SLOTS);

    /* 准备 LPCM 环形内容：每字节 (idx & 0x7F) | 0x80，便于逐字节验真 */
    for (uint32_t i = 0; i < MOCK_V2_LPCM_SIZE; ++i) {
        g_v2_lpcm_mem[i] = (uint8_t)((i & 0x7Fu) | 0x80u);
    }
    uint32_t *adf = (uint32_t *)(void *)g_v2_adf_mem;
    adf[0x3Cu / 4u] = MOCK_V2_LPCM_PA;
    adf[0x40u / 4u] = MOCK_V2_LPCM_SIZE;
    adf[0x44u / 4u] = MOCK_V2_LPCM_PA + 12288u; /* 起始写指针在环尾部前方 */
    adf[0x48u / 4u] = 6144u;

    /* 模拟 0x0108 开录，写入前 3 帧 (slot 0,1,2) */
    zvp_craw_shm_t *shm = (zvp_craw_shm_t *)(void *)g_mock_craw_shm;
    shm->rec_state = 1u;
    shm->audio_ptr = MOCK_V2_LPCM_PA + 12288u;
    for (uint32_t f = 0; f < 3u; ++f) {
        memset(&g_v2_ring_mem[f * MOCK_V2_STRIDE], (int)(0xA0u + f), MOCK_V2_STRIDE);
    }
    shm->write_seq = 3u;
    /* 音频指针推进 +6144 -> 回绕至 LPCM_PA + 2048u */
    adf[0x44u / 4u] = MOCK_V2_LPCM_PA + 2048u;

    assert(zvp_craw_drainer_step(&ctx) == 0);
    assert(ctx.rec_clip_open);
    assert(ctx.clip_frames == 3u && shm->read_seq == 3u);
    assert(ctx.clip_audio_bytes == 6144u);

    /* 再写入第 3, 4, 5 帧 (slot 3 -> wrap to 0, 1)，一次跨尾排空 3 帧触发 ext_cnt==2 */
    for (uint32_t seq = 3u; seq < 6u; ++seq) {
        uint32_t slot = seq % MOCK_V2_RING_SLOTS;
        memset(&g_v2_ring_mem[slot * MOCK_V2_STRIDE], (int)(0xA0u + seq), MOCK_V2_STRIDE);
    }
    shm->write_seq = 6u;
    shm->drop_seq = 2u;
    /* 音频再推进 4096 B 至 LPCM_PA + 6144u (总音长 10240 B) */
    adf[0x44u / 4u] = MOCK_V2_LPCM_PA + 6144u;
    assert(zvp_craw_drainer_step(&ctx) == 0);
    assert(g_v2_wrap_ext2_seen == 1u);
    assert(ctx.clip_frames == 6u && shm->read_seq == 6u);
    assert(ctx.clip_audio_bytes == 10240u);

    /* 模拟 0x0109 停录，定稿 RAW & WAV 头 */
    shm->rec_state = 0u;
    assert(zvp_craw_drainer_step(&ctx) == 0);
    assert(!ctx.rec_clip_open);
    assert(ctx.clip_seq == 2u);

    /* 校验 RAW 文件头与 6 帧载荷 */
    zvp_craw_file_hdr_t out_fhdr;
    memcpy(&out_fhdr, g_v2_raw_disk, sizeof(out_fhdr));
    assert(out_fhdr.magic == ZVP_CRAW_FILE_HDR_MAGIC);
    assert(out_fhdr.frame_count == 6u);
    assert(out_fhdr.drop_count == 2u);
    assert(out_fhdr.frame_bytes == MOCK_V2_STRIDE);
    for (uint32_t f = 0; f < 6u; ++f) {
        uint32_t off = ZVP_CRAW_FILE_HDR_BYTES + f * MOCK_V2_STRIDE;
        assert(g_v2_raw_disk[off] == (uint8_t)(0xA0u + f));
        assert(g_v2_raw_disk[off + MOCK_V2_STRIDE - 1u] == (uint8_t)(0xA0u + f));
    }

    /* 校验 WAV 最终 44B 头及 offset 44 起全部 10240 B (跨 Seek(0) 覆盖后前导 4052 B 无损!) */
    uint32_t wav_riff_sz = 0u, wav_data_sz = 0u;
    memcpy(&wav_riff_sz, g_v2_wav_disk + 4, 4);
    memcpy(&wav_data_sz, g_v2_wav_disk + 40, 4);
    assert(memcmp(g_v2_wav_disk, "RIFF", 4) == 0);
    assert(wav_data_sz == 10240u);
    assert(wav_riff_sz == 36u + 10240u);
    for (uint32_t i = 0; i < 10240u; ++i) {
        uint32_t ring_off = (12288u + i) % MOCK_V2_LPCM_SIZE;
        uint8_t expect_b = (uint8_t)((ring_off & 0x7Fu) | 0x80u);
        assert(g_v2_wav_disk[44u + i] == expect_b);
    }

    zvp_craw_shutdown(&ctx);

    /* 校验 ZVP_CRAW_LIRO_RAW_W0 (16-bit uncompressed Bayer) 与 8B 对齐宽 (1161->1164) 头部透传 */
    g_mock_slot_seq_movie = ZVP_AVCAM_ORIG_SEQ_MOVIE;
    memset(g_mock_craw_shm, 0, sizeof(g_mock_craw_shm));
    memset(g_v2_raw_disk, 0, sizeof(g_v2_raw_disk));
    zvp_craw_init(&ctx, &ops);
    ctx.frame_bytes = MOCK_V2_STRIDE;
    assert(zvp_craw_set_mode(&ctx, ZVP_CRAW_LIRO_RAW_W0) == 0);
    assert(ctx.mode == ZVP_CRAW_LIRO_RAW_W0);
    /* 验证 target_enc_type=1 -> bpp=16 元数据透传与 16-bit RAW 头写出 */
    shm = (zvp_craw_shm_t *)(void *)g_mock_craw_shm;
    shm->frame_stride = MOCK_V2_STRIDE;
    shm->slot_count = MOCK_V2_RING_SLOTS;
    shm->target_w = (((1161u * 2u) + 7u) & ~7u) >> 1;
    shm->target_h = 504u;
    shm->target_enc_type = 1u;
    shm->rec_state = 1u;
    shm->write_seq = 1u;
    memset(&g_v2_ring_mem[0], 0x5Au, MOCK_V2_STRIDE);
    assert(zvp_craw_drainer_step(&ctx) == 0);
    assert(ctx.clip_frames == 1u);
    shm->rec_state = 0u;
    assert(zvp_craw_drainer_step(&ctx) == 0);
    memcpy(&out_fhdr, g_v2_raw_disk, sizeof(out_fhdr));
    assert(out_fhdr.width == 1164u && out_fhdr.height == 504u);
    assert(out_fhdr.bpp == 16u && out_fhdr.enc_type == 1u);
    zvp_craw_shutdown(&ctx);
}

/* ============================================================================
 * Custom LUT (LIRO Hook + Ping-Pong SHM + ZPLOOK01 + zvp_color.cfg) 阶段3 单元测试
 * ========================================================================== */

static uint32_t g_mock_cap_vt_raw[8];
static uint32_t g_mock_live_vt_raw[24];
static uint32_t g_mock_ec_dir[ZVP_COLOR_EC_DIR_SLOTS];
static zvp_color_shm_t g_mock_color_shm;
static uint8_t  g_mock_color_code[ZVP_COLOR_CODE_SIZE];

static int      g_mock_lut_phys_writes = 0;
static int      g_mock_lut_force_shm_err = 0;
static int      g_mock_lut_refresh_calls = 0;
static int32_t  g_mock_lut_last_sharp = 0;
static uint8_t  g_mock_lut_yap_grain = 0u;
static uint8_t  g_mock_lut_dcv_mode  = 0u;
static int      g_mock_lut_yap_calls = 0;
static int      g_mock_lut_dcv_calls = 0;

static uint8_t  g_mock_lut_bundle_disk[ZVP_LUT_BUNDLE_MAX_BYTES];
static size_t   g_mock_lut_bundle_disk_len = 0u;
static uint8_t  g_mock_lut_sd_disk[ZVP_LUT_BUNDLE_MAX_BYTES];
static size_t   g_mock_lut_sd_disk_len = 0u;
static uint8_t  g_mock_lut_cfg_disk[8192];
static size_t   g_mock_lut_cfg_disk_len = 0u;

static void reset_mock_lut_rtos_mem_only(void)
{
    memset(g_mock_cap_vt_raw, 0, sizeof(g_mock_cap_vt_raw));
    memset(g_mock_live_vt_raw, 0, sizeof(g_mock_live_vt_raw));
    for (uint32_t i = 0u; i < ZVP_COLOR_CAP_ACTIVE_SLOTS; i++) {
        uint32_t off_idx = (g_zvp_stock_cap_slot_vas[i] - ZVP_COLOR_VTABLE_A_VA) / 4u;
        g_mock_cap_vt_raw[off_idx] = g_zvp_stock_cap_orig_fn[i];
    }
    for (uint32_t i = 0u; i < ZVP_COLOR_LIVE_ACTIVE_SLOTS; i++) {
        uint32_t off_idx = (g_zvp_stock_live_slot_vas[i] - ZVP_COLOR_VTABLE_B_VA) / 4u;
        g_mock_live_vt_raw[off_idx] = g_zvp_stock_live_slot_orig_fn[i];
    }
    memcpy(g_mock_ec_dir, g_zvp_stock_ec_dir_orig, sizeof(g_mock_ec_dir));
    memset(&g_mock_color_shm, 0, sizeof(g_mock_color_shm));
    memset(g_mock_color_code, 0, sizeof(g_mock_color_code));
    g_mock_lut_yap_grain = 0u;
}

static void reset_mock_lut_hw_and_disk(void)
{
    reset_mock_lut_rtos_mem_only();

    g_mock_lut_phys_writes = 0;
    g_mock_lut_force_shm_err = 0;
    g_mock_lut_refresh_calls = 0;
    g_mock_lut_last_sharp = 0;
    g_mock_lut_dcv_mode  = 0u;
    g_mock_lut_yap_calls = 0;
    g_mock_lut_dcv_calls = 0;
    g_mock_lut_bundle_disk_len = 0u;
    g_mock_lut_sd_disk_len = 0u;
    g_mock_lut_cfg_disk_len = 0u;
}

static int mock_lut_phys_rw(uint32_t paddr, void *buf, size_t len, bool is_write)
{
    uint32_t cap_pa  = ZVP_COLOR_VMA_TO_PA(ZVP_COLOR_VTABLE_A_VA);
    uint32_t live_pa = ZVP_COLOR_VMA_TO_PA(ZVP_COLOR_VTABLE_B_VA);
    uint32_t ec_pa   = ZVP_COLOR_VMA_TO_PA(ZVP_COLOR_EC_DIR_VA);

    struct {
        uint32_t base;
        size_t   size;
        uint8_t *mem;
    } regions[5] = {
        { ZVP_COLOR_CODE_PA, sizeof(g_mock_color_code), g_mock_color_code },
        { ZVP_COLOR_SHM_PA,  sizeof(g_mock_color_shm),  (uint8_t *)&g_mock_color_shm },
        { cap_pa,            sizeof(g_mock_cap_vt_raw), (uint8_t *)g_mock_cap_vt_raw },
        { live_pa,           sizeof(g_mock_live_vt_raw),(uint8_t *)g_mock_live_vt_raw },
        { ec_pa,             sizeof(g_mock_ec_dir),     (uint8_t *)g_mock_ec_dir }
    };

    if (is_write && g_mock_lut_force_shm_err != 0 &&
        paddr >= ZVP_COLOR_SHM_PA + (uint32_t)offsetof(zvp_color_shm_t, banks[0]) &&
        paddr < ZVP_COLOR_SHM_PA + (uint32_t)sizeof(zvp_color_shm_t)) {
        return g_mock_lut_force_shm_err;
    }

    for (size_t i = 0u; i < 5u; i++) {
        if (paddr >= regions[i].base && paddr + len <= regions[i].base + regions[i].size) {
            size_t off = (size_t)(paddr - regions[i].base);
            if (is_write) {
                memcpy(regions[i].mem + off, buf, len);
                g_mock_lut_phys_writes++;
            } else {
                memcpy(buf, regions[i].mem + off, len);
            }
            return 0;
        }
    }
    return -14; /* -EFAULT */
}

static int mock_lut_phys_read(uint32_t paddr, void *buf, size_t len)
{
    return mock_lut_phys_rw(paddr, buf, len, false);
}

static int mock_lut_phys_write(uint32_t paddr, const void *buf, size_t len)
{
    return mock_lut_phys_rw(paddr, (void *)(uintptr_t)buf, len, true);
}

static int mock_lut_read_file(const char *path, void *buf, size_t cap, size_t *out_len)
{
    if (strcmp(path, ZVP_LUT_BUNDLE_PATH) == 0 && g_mock_lut_bundle_disk_len > 0u) {
        if (g_mock_lut_bundle_disk_len > cap) return -27;
        memcpy(buf, g_mock_lut_bundle_disk, g_mock_lut_bundle_disk_len);
        if (out_len) *out_len = g_mock_lut_bundle_disk_len;
        return 0;
    }
    if (strcmp(path, ZVP_LUT_CFG_PATH) == 0 && g_mock_lut_cfg_disk_len > 0u) {
        if (g_mock_lut_cfg_disk_len > cap) return -27;
        memcpy(buf, g_mock_lut_cfg_disk, g_mock_lut_cfg_disk_len);
        if (out_len) *out_len = g_mock_lut_cfg_disk_len;
        return 0;
    }
    return -2;
}

static int mock_lut_atomic_write(const char *dir, const char *path, const void *buf, size_t len)
{
    assert(strcmp(dir, ZVP_LUT_DIR_PATH) == 0);
    if (strcmp(path, ZVP_LUT_BUNDLE_PATH) == 0) {
        assert(len <= sizeof(g_mock_lut_bundle_disk));
        memcpy(g_mock_lut_bundle_disk, buf, len);
        g_mock_lut_bundle_disk_len = len;
        return 0;
    }
    if (strcmp(path, ZVP_LUT_CFG_PATH) == 0) {
        assert(len <= sizeof(g_mock_lut_cfg_disk));
        memcpy(g_mock_lut_cfg_disk, buf, len);
        g_mock_lut_cfg_disk_len = len;
        return 0;
    }
    return -22;
}

static int mock_lut_remove_file(const char *path)
{
    if (strcmp(path, ZVP_LUT_BUNDLE_PATH) == 0) {
        g_mock_lut_bundle_disk_len = 0u;
        return 0;
    }
    if (strcmp(path, ZVP_LUT_CFG_PATH) == 0) {
        g_mock_lut_cfg_disk_len = 0u;
        return 0;
    }
    return -2;
}

static int mock_lut_refresh_preview(int8_t req_sharpness,
                                    int8_t *io_native_sharpness,
                                    zvp_lut_preview_info_t *out_info)
{
    g_mock_lut_refresh_calls++;
    if (io_native_sharpness && *io_native_sharpness == ZVP_LUT_SHARPNESS_NATIVE) {
        *io_native_sharpness = 0;
    }
    g_mock_lut_last_sharp = (req_sharpness == ZVP_LUT_SHARPNESS_NATIVE) ? 0 : req_sharpness;
    if (out_info) {
        memset(out_info, 0, sizeof(*out_info));
        out_info->rc = 0;
        out_info->style = 0;
        out_info->stock_sharpness = 0;
        out_info->applied_sharpness = g_mock_lut_last_sharp;
    }
    return 0;
}

static int mock_lut_scan_sd(zvp_lut_sd_item_t *out_items, uint32_t max_items, uint32_t *out_count)
{
    if (out_count) *out_count = 0u;
    if (!out_items || max_items == 0u || g_mock_lut_sd_disk_len == 0u) return 0;
    uint32_t lcnt = 0u;
    if (zvp_lut_validate_bundle(g_mock_lut_sd_disk, g_mock_lut_sd_disk_len, &lcnt, NULL) != 0) return 0;
    snprintf(out_items[0].name, sizeof(out_items[0].name), "custom_pack.zplook");
    snprintf(out_items[0].path, sizeof(out_items[0].path), "B:/ZVP/custom_pack.zplook");
    out_items[0].size = (uint32_t)g_mock_lut_sd_disk_len;
    out_items[0].look_count = (uint8_t)lcnt;
    out_items[0].is_embedded = false;
    if (out_count) *out_count = 1u;
    return 0;
}

static int mock_lut_read_sd(const char *path, void *buf, size_t cap, size_t *out_len)
{
    if (strcmp(path, "B:/ZVP/custom_pack.zplook") == 0 && g_mock_lut_sd_disk_len > 0u) {
        if (g_mock_lut_sd_disk_len > cap) return -27;
        memcpy(buf, g_mock_lut_sd_disk, g_mock_lut_sd_disk_len);
        if (out_len) *out_len = g_mock_lut_sd_disk_len;
        return 0;
    }
    return -2;
}

static void wr_le32_test(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static size_t build_test_sd_bundle(uint8_t *out_buf)
{
    const uint32_t count = 3u;
    size_t total = ZVP_LUT_BUNDLE_HEADER + count * ZVP_LUT_BUNDLE_ENTRY + 4u;
    memcpy(out_buf, g_zvp_zplook_default_blob, ZVP_LUT_BUNDLE_HEADER);
    wr_le32_test(out_buf + 12u, count);

    /* 第 1 槽：自定义滤镜 "custom-2383" / "Kodak2383" / "K2383"；第 2 槽保留 "fuji-nc" (entry 20)；第 3 槽保留 "ricoh-gr-pos" (entry 25) */
    uint8_t *e0 = out_buf + ZVP_LUT_BUNDLE_HEADER;
    uint8_t *e1 = e0 + ZVP_LUT_BUNDLE_ENTRY;
    uint8_t *e2 = e1 + ZVP_LUT_BUNDLE_ENTRY;
    memcpy(e0, g_zvp_zplook_default_blob + ZVP_LUT_BUNDLE_HEADER + 0u * ZVP_LUT_BUNDLE_ENTRY, ZVP_LUT_BUNDLE_ENTRY);
    memcpy(e1, g_zvp_zplook_default_blob + ZVP_LUT_BUNDLE_HEADER + 20u * ZVP_LUT_BUNDLE_ENTRY, ZVP_LUT_BUNDLE_ENTRY);
    memcpy(e2, g_zvp_zplook_default_blob + ZVP_LUT_BUNDLE_HEADER + 25u * ZVP_LUT_BUNDLE_ENTRY, ZVP_LUT_BUNDLE_ENTRY);

    memset(e0, 0, 104u);
    snprintf((char *)e0, 32u, "custom-2383");
    snprintf((char *)(e0 + 32u), 64u, "Kodak2383");
    snprintf((char *)(e0 + 96u), 8u, "K2383");
    wr_le32_test(e0 + ZVP_LUT_BUNDLE_ENTRY - 4u, zvp_lut_crc32(e0, ZVP_LUT_BUNDLE_ENTRY - 4u));
    wr_le32_test(e1 + ZVP_LUT_BUNDLE_ENTRY - 4u, zvp_lut_crc32(e1, ZVP_LUT_BUNDLE_ENTRY - 4u));
    wr_le32_test(e2 + ZVP_LUT_BUNDLE_ENTRY - 4u, zvp_lut_crc32(e2, ZVP_LUT_BUNDLE_ENTRY - 4u));
    wr_le32_test(out_buf + total - 4u, zvp_lut_crc32(out_buf, total - 4u));
    return total;
}

static int mock_lut_apply_yap_grain(uint8_t level)
{
    g_mock_lut_yap_grain = level;
    g_mock_lut_yap_calls++;
    return 0;
}

static int mock_lut_apply_dcv_mode(uint8_t mode)
{
    g_mock_lut_dcv_mode = mode;
    g_mock_lut_dcv_calls++;
    return 0;
}

static void init_default_lut_ops(zvp_lut_platform_ops_t *ops)
{
    memset(ops, 0, sizeof(*ops));
    ops->phys_read           = mock_lut_phys_read;
    ops->phys_write          = mock_lut_phys_write;
    ops->read_file           = mock_lut_read_file;
    ops->atomic_write_file   = mock_lut_atomic_write;
    ops->refresh_preview     = mock_lut_refresh_preview;
    ops->scan_sd_bundles     = mock_lut_scan_sd;
    ops->read_sd_file        = mock_lut_read_sd;
    ops->remove_file         = mock_lut_remove_file;
    ops->apply_yap_grain     = mock_lut_apply_yap_grain;
    ops->apply_dcv_mode      = mock_lut_apply_dcv_mode;
    ops->hook_blob_data      = g_zvp_color_hook_blob;
    ops->hook_blob_len       = ZVP_COLOR_BLOB_SIZE;
    ops->default_bundle_data = g_zvp_zplook_default_blob;
    ops->default_bundle_len  = G_ZVP_ZPLOOK_DEFAULT_BLOB_SIZE;
}

static void test_lut_core_and_bundle(void)
{
    reset_mock_lut_hw_and_disk();

    zvp_lut_platform_ops_t ops;
    init_default_lut_ops(&ops);

    zvp_lut_ctx_t ctx;
    zvp_lut_init(&ctx, &ops);

    /* 1. 首次开机默认关闭 LUT: 释放内置 56 款 ZPLOOK01 至闪存，延迟安装 LIRO Hook */
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(ctx.bundle_ready && ctx.bundle_from_embedded);
    assert(ctx.num_slots == 57u);
    assert(ctx.active_sel == 0u);
    assert(!ctx.hook_installed && g_mock_lut_phys_writes == 0);
    assert(g_mock_lut_bundle_disk_len == G_ZVP_ZPLOOK_DEFAULT_BLOB_SIZE);

    /* 2. 损坏闪存包首字节或 CRC 测试时应回退使用内嵌默认包 */
    g_mock_lut_bundle_disk[100] ^= 0x5Au;
    assert(zvp_lut_load_bundle_and_cfg(&ctx) == 0);
    assert(ctx.bundle_from_embedded);
    assert(ctx.num_slots == 57u);

    /* 3. 选中第 21 款 ClassicNeg: 触发按需安装 LIRO Hook + 写入 Ping-Pong SHM + 预览刷新 + 写 zvp_color.cfg */
    assert(strcmp(ctx.look_ids[21], "fuji-nc") == 0);
    assert(zvp_lut_select_slot(&ctx, 21u, true, true) == 0);
    assert(ctx.hook_installed);
    assert(g_mock_color_shm.magic == ZVP_COLOR_MAGIC);
    assert(g_mock_color_shm.mode == ZVP_COLOR_MODE_ACTIVE);
    assert(g_mock_color_shm.active_bank == 1u);
    assert(g_mock_color_shm.generation == 1u);
    assert(g_mock_lut_refresh_calls == 1);
    assert(g_mock_lut_cfg_disk_len == sizeof(zvp_lut_cfg_disk_t));
    assert(memcmp(g_mock_color_code, g_zvp_color_hook_blob, ZVP_COLOR_BLOB_SIZE) == 0);

    zvp_color_header_t hdr;
    memcpy(&hdr, g_zvp_color_hook_blob, sizeof(hdr));
    for (uint32_t i = 0u; i < ZVP_COLOR_CAP_ACTIVE_SLOTS; i++) {
        uint32_t off_idx = (g_zvp_stock_cap_slot_vas[i] - ZVP_COLOR_VTABLE_A_VA) / 4u;
        assert(g_mock_cap_vt_raw[off_idx] == hdr.cap_thunks[i]);
    }
    for (uint32_t i = 0u; i < ZVP_COLOR_LIVE_ACTIVE_SLOTS; i++) {
        uint32_t off_idx = (g_zvp_stock_live_slot_vas[i] - ZVP_COLOR_VTABLE_B_VA) / 4u;
        assert(g_mock_live_vt_raw[off_idx] == hdr.live_thunks[g_zvp_stock_live_slot_hook_idx[i]]);
    }

    /* 4. 模拟软件重启 (重置 ctx 状态，但保留物理内存 Hook 与闪存配置/包) */
    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(!ctx.bundle_from_embedded);
    assert(ctx.active_sel == 21u);
    assert(ctx.hook_installed);
    assert(g_mock_color_shm.mode == ZVP_COLOR_MODE_ACTIVE);
    assert(g_mock_color_shm.active_bank == 0u);
    assert(g_mock_color_shm.generation == 2u);

    /* 5. 安全关闭与卸载复位应切至 BYPASS 并将 active_sel=0 落盘 */
    assert(zvp_lut_shutdown_reset(&ctx) == 0);
    assert(ctx.active_sel == 0u);
    assert(g_mock_color_shm.mode == ZVP_COLOR_MODE_BYPASS);
    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(ctx.active_sel == 0u);
    assert(zvp_lut_select_slot(&ctx, 21u, true, true) == 0);
    ctx.hook_installed = false;
    assert(zvp_lut_shutdown_reset(&ctx) == 0);
    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(ctx.active_sel == 0u);

    /* 6. 进程白名单过滤断言（防止误注入 sh/busybox 等非 im.elf 进程） */
    assert(zvp_is_target_im_exe_path("/usr/bin/im.elf"));
    assert(zvp_is_target_im_exe_path("im.elf"));
    assert(!zvp_is_target_im_exe_path("/bin/sh"));
    assert(!zvp_is_target_im_exe_path("/bin/busybox"));
    assert(!zvp_is_target_im_exe_path("/usr/bin/bootin.elf"));
    assert(!zvp_is_target_im_exe_path("/usr/bin/im.elf.bak"));
    assert(!zvp_is_target_im_exe_path(""));
    assert(!zvp_is_target_im_exe_path(NULL));

    /* 6b. 滚到即预览延迟落盘 (persist_cfg=false -> cfg_dirty=true -> flush) */
    g_mock_lut_cfg_disk_len = 0u;
    assert(zvp_lut_select_slot(&ctx, 4u, false, true) == 0);
    assert(ctx.cfg_dirty);
    assert(g_mock_lut_cfg_disk_len == 0u);
    assert(zvp_lut_flush_pending_cfg(&ctx) == 0);
    assert(!ctx.cfg_dirty);
    assert(g_mock_lut_cfg_disk_len == sizeof(zvp_lut_cfg_disk_t));

    /* 7. 三级独立微调: 改 7 项参数 / 锐度(-5再减回原生) / 取消回滚 / 保存持久化 */
    assert(!zvp_lut_slot_is_modified(&ctx, 4u));
    assert(zvp_lut_begin_fine_tune(&ctx, 4u) == 0);
    assert(ctx.fine_editing && ctx.fine_sel == 4u);
    assert(zvp_lut_adjust_param_step(&ctx, ZVP_LUT_PARAM_CONTRAST, 2) == 0);
    assert(zvp_lut_adjust_param_step(&ctx, ZVP_LUT_PARAM_STRENGTH, -3) == 0);
    assert(zvp_lut_adjust_param_step(&ctx, ZVP_LUT_PARAM_FADE, 4) == 0);
    assert(zvp_lut_adjust_param_step(&ctx, ZVP_LUT_PARAM_SHARPNESS, 1) == 0);
    assert(ctx.sharpness[4] == 1);
    assert(zvp_lut_slot_is_modified(&ctx, 4u));
    ctx.sharpness[4] = ZVP_LUT_SHARPNESS_MIN;
    assert(zvp_lut_adjust_param_step(&ctx, ZVP_LUT_PARAM_SHARPNESS, -1) == 0);
    assert(ctx.sharpness[4] == ZVP_LUT_SHARPNESS_NATIVE);
    assert(zvp_lut_cancel_fine_tune(&ctx) == 0);
    assert(!ctx.fine_editing);
    assert(!zvp_lut_slot_is_modified(&ctx, 4u));

    /* 再次进入并修改对比度 +3 & 阴影 -2 -> 保存并重启验证 */
    assert(zvp_lut_begin_fine_tune(&ctx, 4u) == 0);
    int8_t expect_c = (int8_t)(ctx.default_adjust[4].contrast + 3);
    int8_t expect_sh = (int8_t)(ctx.default_adjust[4].shadows - 2);
    assert(zvp_lut_adjust_param_step(&ctx, ZVP_LUT_PARAM_CONTRAST, 3) == 0);
    assert(zvp_lut_adjust_param_step(&ctx, ZVP_LUT_PARAM_SHADOWS, -2) == 0);
    assert(zvp_lut_adjust_param_step(&ctx, ZVP_LUT_PARAM_SHARPNESS, 2) == 0);
    assert(zvp_lut_commit_fine_tune(&ctx) == 0);
    assert(!ctx.fine_editing && !ctx.cfg_dirty);

    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(ctx.active_sel == 4u);
    assert(ctx.adjust[4].contrast == expect_c);
    assert(ctx.adjust[4].shadows == expect_sh);
    assert(ctx.sharpness[4] == 2);
    assert(zvp_lut_slot_is_modified(&ctx, 4u));

    /* 8. SD 卡 ZPLOOK01 扫盘 + 在线热导入 + 失败拒绝与内置富士12/默认18切换 */
    g_mock_lut_sd_disk_len = build_test_sd_bundle(g_mock_lut_sd_disk);
    zvp_lut_sd_item_t sd_items[ZVP_LUT_SD_MAX_ITEMS];
    uint32_t sd_cnt = 0u;
    assert(zvp_lut_scan_sd_bundles(&ctx, sd_items, ZVP_LUT_SD_MAX_ITEMS, &sd_cnt) == 0);
    assert(sd_cnt == 2u);
    assert(!sd_items[0].is_embedded && sd_items[0].look_count == 3u);
    assert(sd_items[1].is_embedded && sd_items[1].look_count == 56u);

    /* 8a. 损坏的 SD 卡包校验失败时不得破坏现行 SHM 与目录状态 */
    uint32_t old_digest = ctx.bundle_digest;
    uint32_t old_gen = g_mock_color_shm.generation;
    g_mock_lut_sd_disk[ZVP_LUT_BUNDLE_HEADER + 120u] ^= 0x33u;
    assert(zvp_lut_hot_import_item(&ctx, &sd_items[0]) < 0);
    assert(ctx.bundle_digest == old_digest && ctx.num_slots == 57u && ctx.active_sel == 4u);
    assert(g_mock_color_shm.generation == old_gen);

    /* 8b. 恢复有效 SD 包后正常热导入 3 款自定义包 -> 原子切至 Kodak2383 并刷新 SHM */
    g_mock_lut_sd_disk_len = build_test_sd_bundle(g_mock_lut_sd_disk);
    assert(zvp_lut_hot_import_item(&ctx, &sd_items[0]) == 0);
    assert(!ctx.bundle_from_embedded && ctx.num_slots == 4u && ctx.active_sel == 1u);
    assert(strcmp(ctx.look_ids[1], "custom-2383") == 0);
    assert(strcmp(ctx.look_names[1], "Kodak2383") == 0);
    assert(strcmp(ctx.look_short_names[1], "K2383") == 0);
    assert(g_mock_color_shm.mode == ZVP_COLOR_MODE_ACTIVE);
    assert(g_mock_color_shm.generation == old_gen + 1u);
    assert(g_mock_lut_bundle_disk_len == g_mock_lut_sd_disk_len);

    /* 8c. 一键恢复内置默认 56 款 */
    assert(zvp_lut_hot_import_item(&ctx, &sd_items[1]) == 0);
    assert(ctx.bundle_from_embedded && ctx.num_slots == 57u && ctx.active_sel == 1u);
    assert(ctx.active_embed_kind == 1u);

    /* 8d. 启用内置富士12 + 阿莱10 包: 扫描展示三内置包并可热切至富士与阿莱各预设 */
    ops.fuji12_bundle_data = g_zvp_zplook_fuji12_blob;
    ops.fuji12_bundle_len  = G_ZVP_ZPLOOK_FUJI12_BLOB_SIZE;
    ops.arri10_bundle_data = g_zvp_zplook_arri10_blob;
    ops.arri10_bundle_len  = G_ZVP_ZPLOOK_ARRI10_BLOB_SIZE;
    ctx.ops = ops;
    assert(zvp_lut_scan_sd_bundles(&ctx, sd_items, ZVP_LUT_SD_MAX_ITEMS, &sd_cnt) == 0);
    assert(sd_cnt == 4u);
    assert(!sd_items[0].is_embedded && !sd_items[0].is_current);
    assert(sd_items[1].is_embedded && sd_items[1].look_count == 56u && sd_items[1].is_current);
    assert(sd_items[2].is_embedded && sd_items[2].look_count == 12u && !sd_items[2].is_current);
    assert(sd_items[3].is_embedded && sd_items[3].look_count == 10u && !sd_items[3].is_current);

    assert(zvp_lut_hot_import_item(&ctx, &sd_items[2]) == 0);
    assert(ctx.bundle_from_embedded && ctx.active_embed_kind == 2u);
    assert(ctx.num_slots == 13u);
    assert(strcmp(ctx.look_ids[7], "fuji-eterna") == 0);
    assert(strcmp(ctx.look_ids[8], "fuji-reala") == 0);
    assert(strcmp(ctx.look_ids[11], "fuji-ebb") == 0);
    assert(strcmp(ctx.look_ids[12], "zv1m2-st") == 0);

    assert(zvp_lut_hot_import_item(&ctx, &sd_items[3]) == 0);
    assert(ctx.bundle_from_embedded && ctx.active_embed_kind == 3u);
    assert(ctx.num_slots == 11u);
    assert(strcmp(ctx.look_names[1], "Neutral") == 0);
    assert(strcmp(ctx.look_names[2], "Bleach") == 0);
    assert(strcmp(ctx.look_names[3], "Eastman") == 0);
    assert(strcmp(ctx.look_names[5], "Eterna") == 0);
    assert(strcmp(ctx.look_names[10], "VisionTeal") == 0);
    assert(zvp_lut_scan_sd_bundles(&ctx, sd_items, ZVP_LUT_SD_MAX_ITEMS, &sd_cnt) == 0);
    assert(sd_cnt == 4u && !sd_items[1].is_current && !sd_items[2].is_current && sd_items[3].is_current);

    /* 8e. 模拟闪存损坏或非法 Magic 格式包：启动时安全拒绝并自动替换为内置 ZPLOOK01 */
    memcpy(g_mock_lut_bundle_disk, "BADMAGIC", 8u);
    g_mock_lut_bundle_disk_len = G_ZVP_ZPLOOK_DEFAULT_BLOB_SIZE;
    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(ctx.bundle_from_embedded && ctx.active_embed_kind == 1u);
    assert(ctx.num_slots == 57u);
    assert(strcmp(ctx.look_ids[44], "arri-neutral") == 0 && strcmp(ctx.look_names[44], "Neutral") == 0);
    assert(strcmp(ctx.look_ids[53], "arri-visionteal") == 0 && strcmp(ctx.look_names[53], "VisionTeal") == 0);
    assert(strcmp(ctx.look_ids[54], "hasselblad-natural") == 0 && strcmp(ctx.look_short_names[54], "Hassel") == 0);
    assert(strcmp(ctx.look_ids[55], "hasselblad-x2d") == 0 && strcmp(ctx.look_short_names[55], "HNCS+") == 0);
    assert(strcmp(ctx.look_ids[56], "hasselblad-hncsf") == 0 && strcmp(ctx.look_names[56], "HNCS") == 0 && strcmp(ctx.look_short_names[56], "HNCS") == 0);
    assert(memcmp(g_mock_lut_bundle_disk, g_zvp_zplook_default_blob, G_ZVP_ZPLOOK_DEFAULT_BLOB_SIZE) == 0);

    /* 8f. 同 CRC32 碰撞保护: 即使新旧包 digest 碰巧相等，只要字节不同，hot_import 仍须执行物理 SHM 更新 */
    assert(zvp_lut_hot_import_bytes(&ctx, g_mock_lut_sd_disk, g_mock_lut_sd_disk_len, 1, false) == 0);
    uint32_t gen_before = g_mock_color_shm.generation;
    ctx.bundle_digest = zvp_lut_crc32(g_zvp_zplook_default_blob, G_ZVP_ZPLOOK_DEFAULT_BLOB_SIZE - 4u);
    assert(zvp_lut_hot_import_bytes(&ctx, g_zvp_zplook_default_blob, G_ZVP_ZPLOOK_DEFAULT_BLOB_SIZE, 21, true) == 0);
    assert(g_mock_color_shm.generation == gen_before + 1u);
    assert(strcmp(ctx.look_ids[21], "fuji-nc") == 0);
    assert(strcmp(ctx.look_ids[31], "g9m2-classic-neo") == 0);
    assert(strcmp(ctx.look_ids[38], "pentax-bright") == 0);
    assert(strcmp(ctx.look_ids[43], "leica-m8") == 0);

    /* 8g. UI 简写映射: 富士/理光/索尼/松下/宾徕按 ID 与原名双匹配简写，自定义包原样透传 */
    assert(strcmp(zvp_lut_short_display_name("zv1m2-vv", "M2_VV"), "VV") == 0);
    assert(strcmp(zvp_lut_short_display_name("fuji-cc", "ClassicChrome"), "CC") == 0);
    assert(strcmp(zvp_lut_short_display_name("fuji-nc", "ClassicNeg"), "NC") == 0);
    assert(strcmp(zvp_lut_short_display_name("fuji-nn", "NostalgicNeg"), "NN") == 0);
    assert(strcmp(zvp_lut_short_display_name("fuji-pnhi", "ProNegHi"), "PNH") == 0);
    assert(strcmp(zvp_lut_short_display_name("fuji-reala", "RealaAce"), "RA") == 0);
    assert(strcmp(zvp_lut_short_display_name("fuji-ebb", "BleachBypass"), "EBB") == 0);
    assert(strcmp(zvp_lut_short_display_name("ricoh-gr-pos", "GR_Positive"), "GR+") == 0);
    assert(strcmp(zvp_lut_short_display_name("ricoh-gr-neg", "GR_Negative"), "GR-") == 0);
    assert(strcmp(zvp_lut_short_display_name("ricoh-gr-hmono", "GR_HardMono"), "GRMH") == 0);
    assert(strcmp(zvp_lut_short_display_name("g9m2-classic-neo", "G9_ClassicNeo"), "G9N") == 0);
    assert(strcmp(zvp_lut_short_display_name("g9m2-leica-mono", "G9_LeicaMono"), "G9LM") == 0);
    assert(strcmp(zvp_lut_short_display_name("pentax-vibrant", "PX_Vibrant"), "PXV") == 0);
    assert(strcmp(zvp_lut_short_display_name("leica-m8", "Leica_M8"), "M8") == 0);
    assert(strcmp(zvp_lut_short_display_name("custom-new-id", "ClassicChrome"), "CC") == 0);
    assert(strcmp(zvp_lut_short_display_name("custom-2383", "Kodak2383"), "Kodak2383") == 0);

    /* 8h. 息屏/休眠唤醒与半复位自愈检测 (VTable/Code/SHM 清零 + 残留 EC_Dir + YAP 颗粒重刷 + 外部冲突拦截) */
    ctx.grain[21] = 2u;
    assert(zvp_lut_force_refresh(&ctx) == 0);
    assert(g_mock_lut_yap_grain == 2u);
    bool intact = false;
    assert(zvp_lut_probe_kernel_intact(&ctx, &intact) == 0 && intact);

    /* 模拟 STR/息屏唤醒导致 RTOS 重加载：VTable、Code、SHM 与 YAP 全部回退 */
    reset_mock_lut_rtos_mem_only();
    assert(g_mock_lut_yap_grain == 0u);
    assert(zvp_lut_probe_kernel_intact(&ctx, &intact) == 0 && !intact);
    assert(!ctx.hook_installed);
    int prev_ref = g_mock_lut_refresh_calls;
    assert(zvp_lut_force_refresh(&ctx) == 0);
    assert(ctx.hook_installed && g_mock_color_shm.magic == ZVP_COLOR_MAGIC);
    assert(g_mock_color_shm.mode == ZVP_COLOR_MODE_ACTIVE && g_mock_color_shm.generation == 1u);
    assert(g_mock_lut_yap_grain == 2u);
    assert(g_mock_lut_refresh_calls == prev_ref + 1);
    assert(zvp_lut_probe_kernel_intact(&ctx, &intact) == 0 && intact);

    /* 模拟半复位 1：VTable 仍在 Hook，但 SHM 被清零 */
    memset(&g_mock_color_shm, 0, sizeof(g_mock_color_shm));
    assert(zvp_lut_probe_kernel_intact(&ctx, &intact) == 0 && !intact);
    assert(zvp_lut_force_refresh(&ctx) == 0);
    assert(zvp_lut_probe_kernel_intact(&ctx, &intact) == 0 && intact);

    /* 模拟半复位 2：VTable 退回原厂，但 EC_Dir 仍残留我方 SHM 重定向指针 */
    reset_mock_lut_rtos_mem_only();
    g_mock_ec_dir[0] = ZVP_COLOR_SHM_VMA + 0x888u;
    assert(zvp_lut_probe_kernel_intact(&ctx, &intact) == 0 && !intact);
    assert(zvp_lut_force_refresh(&ctx) == 0);
    assert(g_mock_ec_dir[0] == g_zvp_stock_ec_dir_orig[0]);
    assert(zvp_lut_probe_kernel_intact(&ctx, &intact) == 0 && intact);

    /* 模拟第三方冲突：VTable B[1] 被未知外部地址占用时应继续安全拒绝 */
    g_mock_live_vt_raw[1] = 0x12345678u;
    assert(zvp_lut_ensure_kernel_ready(&ctx) == -EBUSY);
    reset_mock_lut_rtos_mem_only();
    ctx.grain[21] = 0u;
    assert(zvp_lut_select_slot(&ctx, 0u, true, true) == 0);
}

#include "zvp_menu_touch.h"

static void test_menu_touch_logic(void)
{
    /* 1. Fn 快捷菜单 2x6 网格命中与退出区校验 */
    assert(zvp_menu_touch_fn_tile_index(320, 120) == -1); /* 上方退出区域 */
    assert(zvp_menu_touch_fn_tile_index(0, 260) == 0);
    assert(zvp_menu_touch_fn_tile_index(109, 369) == 0);
    assert(zvp_menu_touch_fn_tile_index(110, 300) == 1);
    assert(zvp_menu_touch_fn_tile_index(530, 300) == 5);
    assert(zvp_menu_touch_fn_tile_index(639, 479) == 11);
    assert(zvp_menu_touch_fn_tile_index(250, 370) == 8);

    /* 2. 主菜单左右滑翻页 vs 点击容差判定 */
    assert(zvp_menu_touch_classify_main_swipe(-60, 10, true) == ZVP_MTF_GESTURE_SWIPE_LEFT);
    assert(zvp_menu_touch_classify_main_swipe(55, -12, true) == ZVP_MTF_GESTURE_SWIPE_RIGHT);
    assert(zvp_menu_touch_classify_main_swipe(-47, 0, true) == ZVP_MTF_GESTURE_TAP);
    assert(zvp_menu_touch_classify_main_swipe(-60, 35, true) == ZVP_MTF_GESTURE_TAP);
    assert(zvp_menu_touch_classify_main_swipe(-80, 0, false) == ZVP_MTF_GESTURE_TAP);

    /* 3. 二级弹窗上下滑滚动 vs 点击判定 */
    assert(zvp_menu_touch_classify_popup_swipe(5, -40, true) == ZVP_MTF_GESTURE_SWIPE_UP);
    assert(zvp_menu_touch_classify_popup_swipe(10, 42, true) == ZVP_MTF_GESTURE_SWIPE_DOWN);
    assert(zvp_menu_touch_classify_popup_swipe(20, 20, true) == ZVP_MTF_GESTURE_TAP);

    /* 4. Fn 12 格环形最短路径方向与步数 */
    int dir = -1;
    assert(zvp_menu_touch_fn_ring_steps(0u, 2u, &dir) == 2 && dir == 1);
    assert(zvp_menu_touch_fn_ring_steps(0u, 11u, &dir) == 1 && dir == 0);
    assert(zvp_menu_touch_fn_ring_steps(10u, 1u, &dir) == 3 && dir == 1);
    assert(zvp_menu_touch_fn_ring_steps(1u, 10u, &dir) == 3 && dir == 0);

    /* 5. 开关策略状态 */
    assert(zvp_menu_touch_is_enabled());
    zvp_menu_touch_set_enabled(false);
    assert(!zvp_menu_touch_is_enabled());
    zvp_menu_touch_set_enabled(true);
    assert(zvp_menu_touch_is_enabled());

    /* 6. 回放单图左右滑切图手势判定 */
    assert(zvp_menu_touch_classify_pb_swipe(-60, 10, 60, true) == ZVP_MTF_GESTURE_SWIPE_LEFT);
    assert(zvp_menu_touch_classify_pb_swipe(55, -12, 55, true) == ZVP_MTF_GESTURE_SWIPE_RIGHT);
    assert(zvp_menu_touch_classify_pb_swipe(-47, 0, 47, true) == ZVP_MTF_GESTURE_TAP);
    assert(zvp_menu_touch_classify_pb_swipe(-60, 35, 60, true) == ZVP_MTF_GESTURE_TAP);
    assert(zvp_menu_touch_classify_pb_swipe(-80, 0, 80, false) == ZVP_MTF_GESTURE_TAP);

    /* 7. 回放双击进入/退出放大手势判定 */
    assert(zvp_menu_touch_is_double_tap(200u, 320, 240, 315, 245, true, 5));
    assert(zvp_menu_touch_is_double_tap(380u, 360, 200, 320, 240, true, 20));
    assert(!zvp_menu_touch_is_double_tap(0u, 320, 240, 320, 240, true, 0));
    assert(!zvp_menu_touch_is_double_tap(381u, 320, 240, 320, 240, true, 0));
    assert(!zvp_menu_touch_is_double_tap(180u, 320, 240, 320, 240, false, 0));
    assert(!zvp_menu_touch_is_double_tap(180u, 320, 240, 320, 240, true, 21));
    assert(!zvp_menu_touch_is_double_tap(180u, 361, 240, 320, 240, true, 0));
    assert(!zvp_menu_touch_is_double_tap(180u, 320, 281, 320, 240, true, 0));

    /* 8. 放大回放触摸拖动平移量化器 */
    int adx = 35, ady = 10;
    assert(zvp_menu_touch_zoom_pan_step(&adx, &ady, 28) == 2 && adx == 7 && ady == 10);
    adx = -30; ady = -10;
    assert(zvp_menu_touch_zoom_pan_step(&adx, &ady, 28) == 3 && adx == -2 && ady == -10);
    adx = 5; ady = 32;
    assert(zvp_menu_touch_zoom_pan_step(&adx, &ady, 28) == 0 && adx == 5 && ady == 4);
    adx = -5; ady = -29;
    assert(zvp_menu_touch_zoom_pan_step(&adx, &ady, 28) == 1 && adx == -5 && ady == -1);
    adx = 27; ady = -27;
    assert(zvp_menu_touch_zoom_pan_step(&adx, &ady, 28) == -1 && adx == 27 && ady == -27);
    assert(zvp_menu_touch_zoom_pan_step(NULL, &ady, 28) == -1);
    assert(zvp_menu_touch_zoom_pan_step(&adx, &ady, 0) == -1);

    /* 9. 菜单页可见行钳制（兼容拍照第 4 页 rows=7） */
    assert(zvp_menu_touch_visible_rows(0) == 0);
    assert(zvp_menu_touch_visible_rows(6) == 6);
    assert(zvp_menu_touch_visible_rows(7) == 6);
    assert(zvp_menu_touch_visible_rows(16) == 6);
    assert(zvp_menu_touch_visible_rows(-1) == -1);
    assert(zvp_menu_touch_visible_rows(17) == -1);

    /* 10. 单图回放滑动手势对应的 ViewSinglePb::slot73 action 映射 */
    assert(zvp_menu_touch_pb_swipe_action(ZVP_MTF_GESTURE_SWIPE_LEFT) == 14);
    assert(zvp_menu_touch_pb_swipe_action(ZVP_MTF_GESTURE_SWIPE_RIGHT) == 12);
    assert(zvp_menu_touch_pb_swipe_action(ZVP_MTF_GESTURE_TAP) == -1);
    assert(zvp_menu_touch_pb_swipe_action(ZVP_MTF_GESTURE_SWIPE_UP) == -1);

    /* 11. Fn 2x6 瓷砖主菜单状态判定（仅 state == 1 允许格间切换/确认，2/3 为二级子界面） */
    assert(zvp_menu_touch_is_fn_grid_state(1u));
    assert(!zvp_menu_touch_is_fn_grid_state(0u));
    assert(!zvp_menu_touch_is_fn_grid_state(2u));
    assert(!zvp_menu_touch_is_fn_grid_state(3u));
}

#include "zvp_color_cal.h"

static uint8_t g_mock_vph_ram[0x1000];
static uint8_t g_mock_cal_slot0_lut[ZVP_CAL_LUT_BUF_BYTES];
static uint8_t g_mock_cal_slot0_mtxa[ZVP_CAL_MTXA_BYTES];
static uint8_t g_mock_cal_dirty_flag = 0u;
static uint32_t g_mock_cal_dirty_slot = 99u;
static uint8_t g_mock_cal_cfg_file[256];
static size_t  g_mock_cal_cfg_len = 0u;
static bool    g_mock_cal_cfg_exists = false;

static int mock_cal_phys_read(uint32_t pa, void *out_buf, size_t len)
{
    (void)g_mock_vph_ram;
    if (pa >= ZVP_CAL_VPH_PA_SLOT0_LUT &&
        pa + len <= ZVP_CAL_VPH_PA_SLOT0_LUT + sizeof(g_mock_cal_slot0_lut)) {
        memcpy(out_buf, g_mock_cal_slot0_lut + (pa - ZVP_CAL_VPH_PA_SLOT0_LUT), len);
        return 0;
    }
    if (pa >= ZVP_CAL_VPH_PA_SLOT0_MTXA &&
        pa + len <= ZVP_CAL_VPH_PA_SLOT0_MTXA + sizeof(g_mock_cal_slot0_mtxa)) {
        memcpy(out_buf, g_mock_cal_slot0_mtxa + (pa - ZVP_CAL_VPH_PA_SLOT0_MTXA), len);
        return 0;
    }
    if (pa == ZVP_CAL_VPH_PA_DIRTY_FLAG && len == 1u) {
        *(uint8_t *)out_buf = g_mock_cal_dirty_flag;
        return 0;
    }
    if (pa == ZVP_CAL_VPH_PA_DIRTY_SLOT && len == 4u) {
        *(uint32_t *)out_buf = g_mock_cal_dirty_slot;
        return 0;
    }
    if (pa == ZVP_CAL_VPH_PA_ACTIVE_SLOT && len == 4u) {
        *(uint32_t *)out_buf = 0u;
        return 0;
    }
    return -1;
}

static int mock_cal_phys_write(uint32_t pa, const void *buf, size_t len)
{
    if (pa >= ZVP_CAL_VPH_PA_SLOT0_LUT &&
        pa + len <= ZVP_CAL_VPH_PA_SLOT0_LUT + sizeof(g_mock_cal_slot0_lut)) {
        memcpy(g_mock_cal_slot0_lut + (pa - ZVP_CAL_VPH_PA_SLOT0_LUT), buf, len);
        return 0;
    }
    if (pa >= ZVP_CAL_VPH_PA_SLOT0_MTXA &&
        pa + len <= ZVP_CAL_VPH_PA_SLOT0_MTXA + sizeof(g_mock_cal_slot0_mtxa)) {
        memcpy(g_mock_cal_slot0_mtxa + (pa - ZVP_CAL_VPH_PA_SLOT0_MTXA), buf, len);
        return 0;
    }
    if (pa == ZVP_CAL_VPH_PA_DIRTY_FLAG && len == 1u) {
        g_mock_cal_dirty_flag = *(const uint8_t *)buf;
        return 0;
    }
    if (pa == ZVP_CAL_VPH_PA_DIRTY_SLOT && len == 4u) {
        g_mock_cal_dirty_slot = *(const uint32_t *)buf;
        return 0;
    }
    return -1;
}

static int mock_cal_read_file(const char *path, void *buf, size_t cap, size_t *out_len)
{
    if (!path || strcmp(path, ZVP_CAL_CFG_PATH) != 0 || !g_mock_cal_cfg_exists) {
        return -2;
    }
    if (g_mock_cal_cfg_len > cap) return -7;
    memcpy(buf, g_mock_cal_cfg_file, g_mock_cal_cfg_len);
    if (out_len) *out_len = g_mock_cal_cfg_len;
    return 0;
}

static int mock_cal_write_file(const char *dir, const char *path, const void *buf, size_t len)
{
    (void)dir;
    if (!path || strcmp(path, ZVP_CAL_CFG_PATH) != 0 || len > sizeof(g_mock_cal_cfg_file)) {
        return -5;
    }
    memcpy(g_mock_cal_cfg_file, buf, len);
    g_mock_cal_cfg_len = len;
    g_mock_cal_cfg_exists = true;
    return 0;
}

static int mock_cal_remove_file(const char *path)
{
    if (path && strcmp(path, ZVP_CAL_CFG_PATH) == 0) {
        g_mock_cal_cfg_exists = false;
        g_mock_cal_cfg_len = 0u;
        return 0;
    }
    return -2;
}

static void init_mock_factory_slot0(void)
{
    memset(g_mock_cal_slot0_lut, 0xAA, sizeof(g_mock_cal_slot0_lut));
    uint16_t id_mtx[9] = { 512, 0, 0, 0, 512, 0, 0, 0, 512 };
    memcpy(g_mock_cal_slot0_mtxa, id_mtx, sizeof(id_mtx));

    for (uint32_t ch = 0u; ch < 3u; ch++) {
        uint16_t pts[ZVP_CAL_LUT_POINTS];
        for (uint32_t i = 0u; i < ZVP_CAL_LUT_POINTS; i++) {
            pts[i] = (uint16_t)((i == ZVP_CAL_LUT_POINTS - 1u) ? 2047u : (i * 64u));
        }
        pts[1] = (uint16_t)(80u + ch * 10u);
        memcpy(g_mock_cal_slot0_lut + ch * ZVP_CAL_LUT_CH_STRIDE, pts, ZVP_CAL_LUT_CH_BYTES);
    }
    g_mock_cal_dirty_flag = 0u;
    g_mock_cal_dirty_slot = 99u;
}

static int16_t s11(uint16_t v)
{
    return (v & 0x400u) ? (int16_t)((int32_t)(v & 0x7ffu) - 2048) : (int16_t)(v & 0x7ffu);
}

static void test_color_cal_logic(void)
{
    init_mock_factory_slot0();
    g_mock_cal_cfg_exists = false;
    g_mock_cal_cfg_len = 0u;

    zvp_color_cal_platform_ops_t ops = {
        .phys_read         = mock_cal_phys_read,
        .phys_write        = mock_cal_phys_write,
        .read_file         = mock_cal_read_file,
        .atomic_write_file = mock_cal_write_file,
        .remove_file       = mock_cal_remove_file,
    };

    zvp_color_cal_ctx_t ctx;
    zvp_color_cal_init(&ctx, &ops);
    assert(zvp_color_cal_boot_activate(&ctx) == 0);
    assert(ctx.factory_captured && !ctx.enabled);

    zvp_cal_hw_payload_t pay;
    zvp_cal_build_payload(&ctx.factory_slot0, &ctx.params, &pay);
    assert(memcmp(&pay, &ctx.factory_slot0, sizeof(pay)) == 0);

    assert(zvp_color_cal_step_param(&ctx, ZVP_CAL_PARAM_TEMP, 10, 1000u) == 0);
    assert(ctx.enabled && !ctx.compare_original && ctx.preset_idx == ZVP_CAL_PRESET_CUSTOM);
    assert(g_mock_cal_dirty_flag == 1u && g_mock_cal_dirty_slot == 0u);
    assert(g_mock_cal_slot0_lut[0x44] == 0xAA && g_mock_cal_slot0_lut[0x96] == 0xAA);

    uint16_t cur_mtx[9];
    memcpy(cur_mtx, g_mock_cal_slot0_mtxa, sizeof(cur_mtx));
    assert(s11(cur_mtx[ZVP_CAL_HW_CH_R * 3u + ZVP_CAL_HW_CH_R]) > 512);
    assert(s11(cur_mtx[ZVP_CAL_HW_CH_B * 3u + ZVP_CAL_HW_CH_B]) < 512);

    assert(zvp_color_cal_step_param(&ctx, ZVP_CAL_PARAM_GAMMA, 10, 1100u) == 0);
    uint16_t ch0_pts[ZVP_CAL_LUT_POINTS];
    memcpy(ch0_pts, g_mock_cal_slot0_lut, sizeof(ch0_pts));
    assert(ch0_pts[16] > ctx.factory_slot0.lut_ch[0][16]);
    assert(ch0_pts[0] == 0u && ch0_pts[32] == 2047u);

    assert(zvp_color_cal_step_param(&ctx, ZVP_CAL_PARAM_SAT, -20, 1200u) == 0);
    memcpy(cur_mtx, g_mock_cal_slot0_mtxa, sizeof(cur_mtx));
    assert(s11(cur_mtx[ZVP_CAL_HW_CH_G * 3u + ZVP_CAL_HW_CH_R]) > 0);
    int32_t white_out_g = s11(cur_mtx[ZVP_CAL_HW_CH_R * 3u + ZVP_CAL_HW_CH_G]) +
                          s11(cur_mtx[ZVP_CAL_HW_CH_G * 3u + ZVP_CAL_HW_CH_G]) +
                          s11(cur_mtx[ZVP_CAL_HW_CH_B * 3u + ZVP_CAL_HW_CH_G]);
    assert(white_out_g >= 500 && white_out_g <= 525);

    assert(zvp_color_cal_toggle_compare(&ctx, 1300u) == 0);
    assert(ctx.compare_original);
    memcpy(cur_mtx, g_mock_cal_slot0_mtxa, sizeof(cur_mtx));
    assert(cur_mtx[0] == 512 && cur_mtx[4] == 512 && cur_mtx[8] == 512);
    assert(zvp_color_cal_toggle_compare(&ctx, 1400u) == 0);
    assert(!ctx.compare_original);
    memcpy(cur_mtx, g_mock_cal_slot0_mtxa, sizeof(cur_mtx));
    int32_t out_sum_r = s11(cur_mtx[ZVP_CAL_HW_CH_R * 3u + ZVP_CAL_HW_CH_R]) +
                        s11(cur_mtx[ZVP_CAL_HW_CH_G * 3u + ZVP_CAL_HW_CH_R]) +
                        s11(cur_mtx[ZVP_CAL_HW_CH_B * 3u + ZVP_CAL_HW_CH_R]);
    int32_t out_sum_b = s11(cur_mtx[ZVP_CAL_HW_CH_R * 3u + ZVP_CAL_HW_CH_B]) +
                        s11(cur_mtx[ZVP_CAL_HW_CH_G * 3u + ZVP_CAL_HW_CH_B]) +
                        s11(cur_mtx[ZVP_CAL_HW_CH_B * 3u + ZVP_CAL_HW_CH_B]);
    assert(out_sum_r > 512 && out_sum_b < 512);

    zvp_color_cal_tick(&ctx, 1400u + 700u);
    assert(!ctx.cfg_dirty && g_mock_cal_cfg_exists);

    /* 默认正常运行期 tick 不再周期性读取/重刷 Slot0 (0 后台耗电) */
    init_mock_factory_slot0();
    zvp_color_cal_tick(&ctx, 3000u);
    assert(ctx.reapply_count == 0u);
    assert(!zvp_color_cal_needs_fast_tick(&ctx));

    /* 仅当电源唤醒等显式触发 verify_once 时按需检查并重注 */
    assert(zvp_color_cal_verify_once(&ctx) == 1);
    assert(ctx.reapply_count == 1u);
    assert(g_mock_cal_dirty_flag == 1u);
    memcpy(cur_mtx, g_mock_cal_slot0_mtxa, sizeof(cur_mtx));
    assert(s11(cur_mtx[ZVP_CAL_HW_CH_G * 3u + ZVP_CAL_HW_CH_R]) > 0);
    assert(zvp_color_cal_verify_once(&ctx) == 0);
    assert(ctx.reapply_count == 1u);

    init_mock_factory_slot0();
    zvp_color_cal_ctx_t ctx2;
    zvp_color_cal_init(&ctx2, &ops);
    assert(zvp_color_cal_boot_activate(&ctx2) == 0);
    assert(ctx2.enabled && ctx2.params.vals[ZVP_CAL_PARAM_TEMP] == 10);
    assert(ctx2.params.vals[ZVP_CAL_PARAM_GAMMA] == 10);
    assert(ctx2.params.vals[ZVP_CAL_PARAM_SAT] == -20);

    g_mock_cal_cfg_file[sizeof(zvp_cal_cfg_disk_t) - 1u] ^= 0xFFu;
    zvp_color_cal_ctx_t ctx_bad;
    zvp_color_cal_init(&ctx_bad, &ops);
    assert(zvp_color_cal_boot_activate(&ctx_bad) != 0);
    assert(!ctx_bad.enabled);

    assert(zvp_color_cal_shutdown_reset(&ctx2, true) == 0);
    assert(!g_mock_cal_cfg_exists && !ctx2.enabled);
    assert(ctx2.reapply_count == 0u && ctx2.last_retry_ms == 0u);
    memcpy(cur_mtx, g_mock_cal_slot0_mtxa, sizeof(cur_mtx));
    assert(cur_mtx[0] == 512 && cur_mtx[4] == 512 && cur_mtx[8] == 512);

    assert(ctx.reapply_count == 1u);
    assert(zvp_color_cal_shutdown_reset(&ctx, true) == 0);
    assert(ctx.reapply_count == 0u && ctx.last_retry_ms == 0u);
}

#define MOCK_VPH_SRC_BASE_PA  0x044B93C0u
#define MOCK_VPH_SRC_SPAN     0x00008000u
static uint8_t g_mock_src_dram[MOCK_VPH_SRC_SPAN];
static uint8_t g_mock_src_dirty_flag = 0u;
static uint32_t g_mock_src_dirty_slot = 0u;
static uint32_t g_mock_src_read_calls = 0u;

static const struct {
    uint32_t mtx_pa;
    uint32_t lut_pa;
} k_test_src_pairs[ZVP_CAL_VPH_SRC_COUNT] = {
    { 0x044BC9F4u, 0x044B93C0u }, { 0x044BCA64u, 0x044BFE4Au },
    { 0x044BCAD4u, 0x044BFF4Au }, { 0x044BCB44u, 0x044C004Au },
    { 0x044BF364u, 0x044B94C2u }, { 0x044BF3D4u, 0x044C014Au },
    { 0x044BFCFAu, 0x044C024Au }, { 0x044BFD6Au, 0x044C034Au },
    { 0x044BFDDAu, 0x044C044Au }, { 0x044C054Au, 0x044C07EAu },
    { 0x044C05BAu, 0x044B9726u }, { 0x044BDE9Cu, 0x044C08EAu },
    { 0x044C062Au, 0x044C09EAu }, { 0x044C069Au, 0x044C0AEAu },
    { 0x044C070Au, 0x044C0BEAu }, { 0x044C077Au, 0x044C0CEAu },
};

static int mock_src_phys_read(uint32_t pa, void *out_buf, size_t len)
{
    g_mock_src_read_calls++;
    if (pa >= MOCK_VPH_SRC_BASE_PA &&
        pa + len <= MOCK_VPH_SRC_BASE_PA + MOCK_VPH_SRC_SPAN) {
        memcpy(out_buf, g_mock_src_dram + (pa - MOCK_VPH_SRC_BASE_PA), len);
        return 0;
    }
    if (pa == ZVP_CAL_VPH_PA_DIRTY_FLAG && len == 1u) {
        *(uint8_t *)out_buf = g_mock_src_dirty_flag;
        return 0;
    }
    if (pa == ZVP_CAL_VPH_PA_DIRTY_SLOT && len == 4u) {
        *(uint32_t *)out_buf = g_mock_src_dirty_slot;
        return 0;
    }
    if (pa == ZVP_CAL_VPH_PA_ACTIVE_SLOT && len == 4u) {
        *(uint32_t *)out_buf = 0u;
        return 0;
    }
    return -1;
}

static int mock_src_phys_write(uint32_t pa, const void *buf, size_t len)
{
    if (pa >= MOCK_VPH_SRC_BASE_PA &&
        pa + len <= MOCK_VPH_SRC_BASE_PA + MOCK_VPH_SRC_SPAN) {
        memcpy(g_mock_src_dram + (pa - MOCK_VPH_SRC_BASE_PA), buf, len);
        return 0;
    }
    if (pa == ZVP_CAL_VPH_PA_DIRTY_FLAG && len == 1u) {
        g_mock_src_dirty_flag = *(const uint8_t *)buf;
        return 0;
    }
    if (pa == ZVP_CAL_VPH_PA_DIRTY_SLOT && len == 4u) {
        g_mock_src_dirty_slot = *(const uint32_t *)buf;
        return 0;
    }
    return -1;
}

static void init_mock_src_slot(uint32_t mtx_pa, uint32_t lut_pa, uint16_t diag_q9, uint16_t pt1_base)
{
    uint16_t mtx[9] = { diag_q9, 0, 0, 0, diag_q9, 0, 0, 0, diag_q9 };
    memcpy(g_mock_src_dram + (mtx_pa + 0x2au - MOCK_VPH_SRC_BASE_PA), mtx, sizeof(mtx));
    for (uint32_t ch = 0u; ch < 3u; ch++) {
        uint16_t pts[ZVP_CAL_LUT_POINTS];
        for (uint32_t i = 0u; i < ZVP_CAL_LUT_POINTS; i++) {
            pts[i] = (uint16_t)((i == ZVP_CAL_LUT_POINTS - 1u) ? 2047u : (i * 64u));
        }
        pts[1] = (uint16_t)(pt1_base + ch * 10u);
        memcpy(g_mock_src_dram + (lut_pa - MOCK_VPH_SRC_BASE_PA) + ch * ZVP_CAL_LUT_CH_STRIDE,
               pts, ZVP_CAL_LUT_CH_BYTES);
    }
}

static void test_color_cal_source_templates(void)
{
    memset(g_mock_src_dram, 0xAA, sizeof(g_mock_src_dram));
    g_mock_cal_cfg_exists = false;
    g_mock_cal_cfg_len = 0u;
    g_mock_src_dirty_flag = 0u;
    g_mock_src_dirty_slot = 99u;

    init_mock_src_slot(ZVP_CAL_VPH_PA_SLOT0_MTX, ZVP_CAL_VPH_PA_SLOT0_LUT, 512u, 80u);
    for (uint32_t i = 0u; i < ZVP_CAL_VPH_SRC_COUNT; i++) {
        uint16_t pt1 = (i >= 9u) ? 77u : 80u;
        uint16_t diag = (i == 15u) ? 400u : 512u; /* #15 模拟非单位矩阵指纹不匹配 */
        init_mock_src_slot(k_test_src_pairs[i].mtx_pa, k_test_src_pairs[i].lut_pa, diag, pt1);
    }

    zvp_color_cal_platform_ops_t ops = {
        .phys_read         = mock_src_phys_read,
        .phys_write        = mock_src_phys_write,
        .read_file         = mock_cal_read_file,
        .atomic_write_file = mock_cal_write_file,
        .remove_file       = mock_cal_remove_file,
    };

    zvp_color_cal_ctx_t ctx;
    zvp_color_cal_init(&ctx, &ops);
    assert(zvp_color_cal_boot_activate(&ctx) == 0);
    assert(ctx.factory_captured && ctx.src_probed);
    assert(ctx.src_active_count == 15u);
    assert(ctx.src_active[15] == 0u);

    /* 开启校色并调伽马+色温：所有 15 对合格源模板被同步更新 */
    assert(zvp_color_cal_step_param(&ctx, ZVP_CAL_PARAM_TEMP, 12, 1000u) == 0);
    assert(zvp_color_cal_step_param(&ctx, ZVP_CAL_PARAM_GAMMA, 8, 1050u) == 0);
    assert(ctx.src_patched);
    assert(zvp_color_cal_flush_cfg(&ctx) == 0);
    assert(!zvp_color_cal_needs_fast_tick(&ctx));
    assert(g_mock_src_dram[k_test_src_pairs[0].lut_pa - MOCK_VPH_SRC_BASE_PA + 0x44u] == 0xAAu);

    /* 连续多次运行周期 tick，验证 0 次 /dev/mem 读取 (彻底零后台巡检耗电) */
    uint32_t reads_before = g_mock_src_read_calls;
    for (uint32_t i = 0u; i < 50u; i++) {
        zvp_color_cal_tick(&ctx, 1100u + i * 100u);
    }
    assert(g_mock_src_read_calls == reads_before);

    /* 读取 #09 原厂未污染前的 #15 仍应保持未被改动 */
    uint16_t mtx15[9];
    memcpy(mtx15, g_mock_src_dram + (k_test_src_pairs[15].mtx_pa + 0x2au - MOCK_VPH_SRC_BASE_PA), sizeof(mtx15));
    assert(mtx15[0] == 400u);

    /* 模拟固件切相册/半按快门：依次将 #00 和 #09 拷贝到 Slot0，verify_once 同样零重刷 */
    memcpy(g_mock_src_dram + (ZVP_CAL_VPH_PA_SLOT0_MTX - MOCK_VPH_SRC_BASE_PA),
           g_mock_src_dram + (k_test_src_pairs[0].mtx_pa - MOCK_VPH_SRC_BASE_PA), 112u);
    memcpy(g_mock_src_dram + (ZVP_CAL_VPH_PA_SLOT0_LUT - MOCK_VPH_SRC_BASE_PA),
           g_mock_src_dram + (k_test_src_pairs[0].lut_pa - MOCK_VPH_SRC_BASE_PA), 256u);
    assert(zvp_color_cal_verify_once(&ctx) == 0);
    assert(ctx.reapply_count == 0u);

    memcpy(g_mock_src_dram + (ZVP_CAL_VPH_PA_SLOT0_MTX - MOCK_VPH_SRC_BASE_PA),
           g_mock_src_dram + (k_test_src_pairs[9].mtx_pa - MOCK_VPH_SRC_BASE_PA), 112u);
    memcpy(g_mock_src_dram + (ZVP_CAL_VPH_PA_SLOT0_LUT - MOCK_VPH_SRC_BASE_PA),
           g_mock_src_dram + (k_test_src_pairs[9].lut_pa - MOCK_VPH_SRC_BASE_PA), 256u);
    assert(zvp_color_cal_verify_once(&ctx) == 0);
    assert(ctx.reapply_count == 0u);

    /* 切到对比原色与恢复关闭时：所有活跃源模板完整还原为各自出厂原貌 */
    assert(zvp_color_cal_toggle_compare(&ctx, 1600u) == 0);
    assert(!ctx.src_patched);
    uint16_t src9_ch0[ZVP_CAL_LUT_POINTS], src0_mtx[9];
    memcpy(src9_ch0, g_mock_src_dram + (k_test_src_pairs[9].lut_pa - MOCK_VPH_SRC_BASE_PA), sizeof(src9_ch0));
    memcpy(src0_mtx, g_mock_src_dram + (k_test_src_pairs[0].mtx_pa + 0x2au - MOCK_VPH_SRC_BASE_PA), sizeof(src0_mtx));
    assert(src9_ch0[1] == 77u);
    assert(src0_mtx[0] == 512u && src0_mtx[4] == 512u && src0_mtx[8] == 512u);

    assert(zvp_color_cal_shutdown_reset(&ctx, true) == 0);
    assert(!ctx.src_patched && !ctx.enabled);
}

static uint8_t  g_mock_hw_bright = ZVP_CAL_BRIGHT_0;
static uint32_t g_mock_hw_bright_set_calls = 0u;
static uint32_t g_mock_src_sel_idx = 6u;

static int mock_src_phys_read_with_sel(uint32_t pa, void *out_buf, size_t len)
{
    if (pa == ZVP_CAL_VPH_PA_SRC_SEL && len == 4u) {
        *(uint32_t *)out_buf = g_mock_src_sel_idx;
        return 0;
    }
    return mock_src_phys_read(pa, out_buf, len);
}

static int mock_get_bright_level(uint8_t *out_level)
{
    if (!out_level) return -1;
    *out_level = g_mock_hw_bright;
    return 0;
}

static int mock_set_bright_level(uint8_t level)
{
    if (level >= ZVP_CAL_BRIGHT_COUNT) return -1;
    g_mock_hw_bright = level;
    g_mock_hw_bright_set_calls++;
    /* 模拟晴朗天气切换到源模板 #09 (lut[1]=77)，手动档使用 #06 (lut[1]=96) */
    g_mock_src_sel_idx = (level == ZVP_CAL_BRIGHT_SUNNY) ? 9u : 6u;
    return 0;
}

static void test_color_cal_multi_brightness(void)
{
    memset(g_mock_src_dram, 0xAA, sizeof(g_mock_src_dram));
    g_mock_cal_cfg_exists = false;
    g_mock_cal_cfg_len = 0u;
    g_mock_hw_bright = ZVP_CAL_BRIGHT_0;
    g_mock_hw_bright_set_calls = 0u;
    g_mock_src_sel_idx = 6u;

    init_mock_src_slot(ZVP_CAL_VPH_PA_SLOT0_MTX, ZVP_CAL_VPH_PA_SLOT0_LUT, 512u, 96u);
    for (uint32_t i = 0u; i < ZVP_CAL_VPH_SRC_COUNT; i++) {
        uint16_t pt1 = (i >= 9u) ? 77u : 96u;
        init_mock_src_slot(k_test_src_pairs[i].mtx_pa, k_test_src_pairs[i].lut_pa, 512u, pt1);
    }

    /* 1. 验证旧版 v1 cal.cfg 自动迁移到 v2 */
    zvp_cal_cfg_disk_v1_t v1;
    memset(&v1, 0, sizeof(v1));
    v1.magic = ZVP_CAL_CFG_MAGIC;
    v1.version = ZVP_CAL_CFG_VERSION_V1;
    v1.enabled = 1u;
    v1.preset_idx = ZVP_CAL_PRESET_CUSTOM;
    v1.params.vals[ZVP_CAL_PARAM_TEMP] = 9;
    v1.crc32 = zvp_cal_crc32(&v1, offsetof(zvp_cal_cfg_disk_v1_t, crc32));
    memcpy(g_mock_cal_cfg_file, &v1, sizeof(v1));
    g_mock_cal_cfg_len = sizeof(v1);
    g_mock_cal_cfg_exists = true;

    zvp_color_cal_platform_ops_t ops = {
        .phys_read         = mock_src_phys_read_with_sel,
        .phys_write        = mock_src_phys_write,
        .read_file         = mock_cal_read_file,
        .atomic_write_file = mock_cal_write_file,
        .remove_file       = mock_cal_remove_file,
        .get_bright_level  = mock_get_bright_level,
        .set_bright_level  = mock_set_bright_level,
    };

    zvp_color_cal_ctx_t ctx;
    zvp_color_cal_init(&ctx, &ops);
    assert(zvp_color_cal_boot_activate(&ctx) == 0);
    assert(ctx.enabled && ctx.has_hw_bright && ctx.active_bright == ZVP_CAL_BRIGHT_0);
    assert(ctx.params.vals[ZVP_CAL_PARAM_TEMP] == 9);
    assert(ctx.cfg_dirty);
    zvp_color_cal_tick(&ctx, 1000u);
    assert(!ctx.cfg_dirty && g_mock_cal_cfg_len == sizeof(zvp_cal_cfg_disk_t));

    /* 2. 在 6 个亮度档位设置各自独立校色参数与预设 */
    assert(zvp_color_cal_select_bright(&ctx, ZVP_CAL_BRIGHT_M2, true, true, 1100u) == 0);
    assert(g_mock_hw_bright == ZVP_CAL_BRIGHT_M2 && g_mock_hw_bright_set_calls == 1u);
    assert(zvp_color_cal_step_param(&ctx, ZVP_CAL_PARAM_TEMP, -15, 1120u) == 0); /* 9 - 15 = -6 */
    assert(ctx.params.vals[ZVP_CAL_PARAM_TEMP] == -6);

    assert(zvp_color_cal_select_bright(&ctx, ZVP_CAL_BRIGHT_SUNNY, true, true, 1200u) == 0);
    assert(g_mock_hw_bright == ZVP_CAL_BRIGHT_SUNNY && g_mock_src_sel_idx == 9u);
    assert(zvp_color_cal_select_preset(&ctx, ZVP_CAL_PRESET_HIGH_CONTRAST, true, 1220u) == 0);
    assert(ctx.preset_idx == ZVP_CAL_PRESET_HIGH_CONTRAST);
    assert(ctx.params.vals[ZVP_CAL_PARAM_CONTRAST] == 12);

    /* 3. 验证晴朗天气基于 src#09 (pt1=77) 叠加高对比度 */
    assert(zvp_color_cal_toggle_compare(&ctx, 1300u) == 0); /* 对比原色：应还原到 77 */
    uint16_t slot0_lut[ZVP_CAL_LUT_POINTS];
    memcpy(slot0_lut, g_mock_src_dram + (ZVP_CAL_VPH_PA_SLOT0_LUT - MOCK_VPH_SRC_BASE_PA), sizeof(slot0_lut));
    assert(slot0_lut[1] == 77u);
    assert(zvp_color_cal_toggle_compare(&ctx, 1320u) == 0);

    /* 4. 切回 标准 0：依然保持 v1 迁移的 TEMP=9，与 -2 / 晴天 完全隔离 */
    assert(zvp_color_cal_select_bright(&ctx, ZVP_CAL_BRIGHT_0, true, true, 1400u) == 0);
    assert(ctx.params.vals[ZVP_CAL_PARAM_TEMP] == 9);
    assert(ctx.preset_idx == ZVP_CAL_PRESET_CUSTOM);
    assert(zvp_color_cal_toggle_compare(&ctx, 1420u) == 0);
    memcpy(slot0_lut, g_mock_src_dram + (ZVP_CAL_VPH_PA_SLOT0_LUT - MOCK_VPH_SRC_BASE_PA), sizeof(slot0_lut));
    assert(slot0_lut[1] == 96u);
    assert(zvp_color_cal_toggle_compare(&ctx, 1440u) == 0);

    /* 5. 模拟在原厂菜单把亮度改为 晴朗天气 后，外部同步立即切到高对比预设 */
    g_mock_hw_bright = ZVP_CAL_BRIGHT_SUNNY;
    g_mock_src_sel_idx = 9u;
    assert(zvp_color_cal_sync_external_bright(&ctx, 1500u));
    assert(ctx.active_bright == ZVP_CAL_BRIGHT_SUNNY);
    assert(ctx.preset_idx == ZVP_CAL_PRESET_HIGH_CONTRAST);
    assert(ctx.params.vals[ZVP_CAL_PARAM_CONTRAST] == 12);

    /* 5.5 模拟 VPH 主循环并发清零吞掉单次 toggle_compare/step_param 脏位：80ms 后 tick 应自动补触发并重归 0 轮询 */
    g_mock_src_dirty_flag = 0u;
    zvp_color_cal_tick(&ctx, 1520u); /* 未到 +80ms（1500+80=1580），不提前补刷 */
    assert(g_mock_src_dirty_flag == 0u);
    zvp_color_cal_tick(&ctx, 1590u); /* 到期触发一次有界补刷，重新置位 dirty_flag=1 */
    assert(g_mock_src_dirty_flag == 1u);
    g_mock_src_dirty_flag = 0u;
    zvp_color_cal_tick(&ctx, 1700u); /* 补刷完成后已回归零轮询，不再重复置位 */
    assert(g_mock_src_dirty_flag == 0u);

    /* 6. 持久化落盘 + 新实例开机按原厂当时亮度 (-2) 自动加载 -2 专属参数 */
    assert(zvp_color_cal_flush_cfg(&ctx) == 0);
    g_mock_hw_bright = ZVP_CAL_BRIGHT_M2;
    g_mock_src_sel_idx = 6u;
    zvp_color_cal_ctx_t ctx_re;
    zvp_color_cal_init(&ctx_re, &ops);
    assert(zvp_color_cal_boot_activate(&ctx_re) == 0);
    assert(ctx_re.active_bright == ZVP_CAL_BRIGHT_M2);
    assert(ctx_re.params.vals[ZVP_CAL_PARAM_TEMP] == -6);
    assert(ctx_re.profiles[ZVP_CAL_BRIGHT_SUNNY].preset_idx == ZVP_CAL_PRESET_HIGH_CONTRAST);
    assert(ctx_re.profiles[ZVP_CAL_BRIGHT_0].params.vals[ZVP_CAL_PARAM_TEMP] == 9);

    assert(zvp_color_cal_shutdown_reset(&ctx_re, true) == 0);
    assert(!g_mock_cal_cfg_exists);
}

static void put_u16_le_test(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_u32_le_test(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void test_shutter_burst_exposure_logic(void)
{
    uint8_t pkt[28];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 4u;
    put_u16_le_test(pkt + 2u, ZVP_OSAL_NOTIFY_EXPOSURE);
    put_u32_le_test(pkt + 4u, 1001u);
    put_u32_le_test(pkt + 8u, ZVP_OSAL_NOTIFY_FLAG_EXPOSURE);
    put_u32_le_test(pkt + 12u, 1u);
    put_u32_le_test(pkt + 16u, 0u);

    zvp_shutter_exp_pkt_t exp_pkt;
    assert(zvp_shutter_parse_osal_exposure_pkt(pkt, sizeof(pkt), &exp_pkt));
    assert(exp_pkt.cmd == ZVP_OSAL_NOTIFY_EXPOSURE);
    assert(exp_pkt.seq == 1001u && exp_pkt.member == 1u && exp_pkt.ordinal == 0u);

    /* 非法包长度/类型/标志位过滤 */
    assert(!zvp_shutter_parse_osal_exposure_pkt(pkt, 27u, &exp_pkt));
    pkt[0] = 6u;
    assert(!zvp_shutter_parse_osal_exposure_pkt(pkt, sizeof(pkt), &exp_pkt));
    pkt[0] = 4u;
    put_u32_le_test(pkt + 8u, 0xF001u);
    assert(!zvp_shutter_parse_osal_exposure_pkt(pkt, sizeof(pkt), &exp_pkt));
    put_u32_le_test(pkt + 8u, ZVP_OSAL_NOTIFY_FLAG_EXPOSURE);
    put_u16_le_test(pkt + 2u, ZVP_OSAL_NOTIFY_CAPTURE_START);
    assert(zvp_shutter_parse_osal_exposure_pkt(pkt, sizeof(pkt), &exp_pkt));

    zvp_shutter_burst_tracker_t tr;
    zvp_shutter_burst_init(&tr);

    /* 1. 非 0x1001 指令 (如 0x1000) 不直接触发播音 */
    assert(!zvp_shutter_should_play_on_exposure(&tr, &exp_pkt, 1000u));

    /* 2. 单拍：t=1000 按下 S2 发声，t=1030 首张 0x1001 确认包不重响 */
    put_u16_le_test(pkt + 2u, ZVP_OSAL_NOTIFY_EXPOSURE);
    assert(zvp_shutter_parse_osal_exposure_pkt(pkt, sizeof(pkt), &exp_pkt));
    assert(zvp_shutter_should_play_on_key(&tr, 1000u));
    assert(!zvp_shutter_should_play_on_exposure(&tr, &exp_pkt, 1030u));

    /* 同一序号重传也不重复发声 */
    assert(!zvp_shutter_should_play_on_exposure(&tr, &exp_pkt, 1200u));

    /* 3. 长按 Hi+ (11fps ≈ 91ms) 连拍第 2/3/4 张 0x1001 逐帧发声 */
    put_u32_le_test(pkt + 4u, 1002u);
    put_u32_le_test(pkt + 16u, 1u);
    assert(zvp_shutter_parse_osal_exposure_pkt(pkt, sizeof(pkt), &exp_pkt));
    assert(zvp_shutter_should_play_on_exposure(&tr, &exp_pkt, 1121u));

    /* 节流保护：小于 45ms 的抖动包屏蔽 */
    put_u32_le_test(pkt + 4u, 1003u);
    assert(zvp_shutter_parse_osal_exposure_pkt(pkt, sizeof(pkt), &exp_pkt));
    assert(!zvp_shutter_should_play_on_exposure(&tr, &exp_pkt, 1150u));

    /* 正常下一帧 @ 1212ms (+91ms) 响起，第 4 帧 @ 1303ms 响起 */
    put_u32_le_test(pkt + 4u, 1004u);
    put_u32_le_test(pkt + 16u, 2u);
    assert(zvp_shutter_parse_osal_exposure_pkt(pkt, sizeof(pkt), &exp_pkt));
    assert(zvp_shutter_should_play_on_exposure(&tr, &exp_pkt, 1212u));

    put_u32_le_test(pkt + 4u, 1005u);
    put_u32_le_test(pkt + 16u, 3u);
    assert(zvp_shutter_parse_osal_exposure_pkt(pkt, sizeof(pkt), &exp_pkt));
    assert(zvp_shutter_should_play_on_exposure(&tr, &exp_pkt, 1303u));

    assert(tr.key_trig_count == 1u);
    assert(tr.exp_trig_count == 3u);
    assert(tr.exp_dup_count == 3u);
}

static void test_palette_and_multi_float_touch(void)
{
    /* 1. 调色盘状态、双模式独立坐标、钳位、节流及单模重置 */
    zvp_palette_ctx_t pal;
    zvp_palette_init(&pal);
    assert(!pal.enabled);
    assert(pal.mode == ZVP_PALETTE_MODE_STYLE);
    assert(zvp_palette_is_neutral(&pal));

    zvp_palette_set_active_coords(&pal, 120, -150);
    assert(pal.style_x10 == 90);
    assert(pal.style_y10 == -90);
    assert(!zvp_palette_is_neutral(&pal));
    assert(zvp_palette_should_apply_now(&pal, 100u, false));
    zvp_palette_mark_applied(&pal, 100u);

    zvp_palette_toggle_mode(&pal);
    assert(pal.mode == ZVP_PALETTE_MODE_WB);
    assert(zvp_palette_active_is_neutral(&pal));
    zvp_palette_set_active_coords(&pal, -45, 35);
    assert(pal.wb_x10 == -45 && pal.wb_y10 == 35);
    assert(pal.style_x10 == 90 && pal.style_y10 == -90); /* 另一模式独立保留 */

    /* 100ms 节流保护 + force=true 绕过节流 */
    assert(!zvp_palette_should_apply_now(&pal, 150u, false));
    assert(zvp_palette_should_apply_now(&pal, 150u, true));
    assert(zvp_palette_should_apply_now(&pal, 200u, false));

    /* 重置仅归零当前激活模式(WB)，保留 STYLE */
    zvp_palette_reset_active(&pal);
    assert(pal.wb_x10 == 0 && pal.wb_y10 == 0);
    assert(pal.style_x10 == 90 && pal.style_y10 == -90);
    assert(!zvp_palette_is_neutral(&pal));

    /* 2. 合成矩阵与 16-bit EC_Gamma96 硬件边界及严格单调性校验 */
    static const int16_t k_expect_stock_coef[8] = { -30, -45, -107, 11, 95, 90, 141, 89 };
    zvp_lut_slot_packet_t stock_pkt, only_style_pkt, both_pkt;
    zvp_palette_set_coords(&pal, ZVP_PALETTE_MODE_STYLE, 0, 0);
    zvp_palette_set_coords(&pal, ZVP_PALETTE_MODE_WB, 0, 0);
    zvp_palette_compose_packet(&pal, NULL, &stock_pkt);
    assert(stock_pkt.photo_matrix[0] == 1024 && stock_pkt.photo_matrix[4] == 1024 && stock_pkt.photo_matrix[8] == 1024);
    assert(stock_pkt.live_matrix[0] == 1024 && stock_pkt.live_matrix[4] == 1024 && stock_pkt.live_matrix[8] == 1024);
    assert(stock_pkt.photo_matrix[1] == 0 && stock_pkt.photo_matrix[2] == 0);
    for (int i = 0; i < 8; i++) {
        assert(stock_pkt.photo_coef[i] == k_expect_stock_coef[i]);
        assert(stock_pkt.live_coef[i] == k_expect_stock_coef[i]);
    }
    assert(stock_pkt.ec_sub1_y96[0] == 933u && stock_pkt.ec_sub1_y96[79] == 65500u);

    zvp_palette_set_coords(&pal, ZVP_PALETTE_MODE_STYLE, 55, -60);
    zvp_palette_compose_packet(&pal, NULL, &only_style_pkt);
    zvp_palette_set_coords(&pal, ZVP_PALETTE_MODE_WB, 60, -40);
    zvp_palette_compose_packet(&pal, NULL, &both_pkt);
    assert(both_pkt.photo_matrix[0] > only_style_pkt.photo_matrix[0]); /* WB 琥珀+洋红确实额外叠加强度 */
    assert(both_pkt.live_matrix[0] > only_style_pkt.live_matrix[0]);
    for (int i = 0; i < 9; i++) {
        assert(both_pkt.photo_matrix[i] >= -4096 && both_pkt.photo_matrix[i] <= 4096);
        assert(both_pkt.live_matrix[i] >= -4096 && both_pkt.live_matrix[i] <= 4096);
    }
    for (int i = 0; i < 96; i++) {
        assert(both_pkt.ec_sub0_y96[i] <= 65500u && both_pkt.ec_sub1_y96[i] <= 65500u);
        if (i > 0) {
            assert(both_pkt.ec_sub0_y96[i] >= both_pkt.ec_sub0_y96[i - 1]);
            assert(both_pkt.ec_sub1_y96[i] >= both_pkt.ec_sub1_y96[i - 1]);
        }
    }

    /* 3. LUT 单槽热覆盖 Ping-Pong SHM 演进与还原闭环 */
    reset_mock_lut_hw_and_disk();

    zvp_lut_platform_ops_t ops;
    init_default_lut_ops(&ops);

    zvp_lut_ctx_t lut;
    zvp_lut_init(&lut, &ops);
    assert(zvp_lut_boot_activate(&lut) == 0);
    assert(lut.num_slots > 2u);

    /* 在 sel==0 (原厂基底) 上下发单槽调色盘热覆盖 */
    assert(zvp_lut_select_slot(&lut, 0u, false, false) == 0);
    assert(!zvp_lut_get_base_slot_packet(&lut, 0u, &both_pkt));
    zvp_palette_compose_packet(&pal, NULL, &both_pkt);
    assert(zvp_lut_apply_palette_override(&lut, &both_pkt, true) == 0);
    assert(lut.pal_override_active);
    assert(lut.hook_installed);
    assert(g_mock_color_shm.mode == ZVP_COLOR_MODE_ACTIVE);
    assert(g_mock_color_shm.active_bank == 1u && g_mock_color_shm.generation == 1u);
    assert(lut.active_sel == 0u);            /* 对外仍保持用户选中的 0 号原厂基底 */

    /* 连续第 2 次拖动下发：Ping-Pong 翻转至 bank=0, gen=2 */
    zvp_palette_set_coords(&pal, ZVP_PALETTE_MODE_WB, -70, 50);
    zvp_palette_compose_packet(&pal, NULL, &both_pkt);
    assert(zvp_lut_apply_palette_override(&lut, &both_pkt, false) == 0);
    assert(g_mock_color_shm.active_bank == 0u && g_mock_color_shm.generation == 2u);

    /* 在覆盖态直接切槽到 sel=2，应恢复完整包状态并激活 2 号槽 */
    assert(zvp_lut_select_slot(&lut, 2u, false, true) == 0);
    assert(!lut.pal_override_active);
    assert(lut.kernel_catalog_digest == lut.bundle_digest);
    assert(g_mock_color_shm.active_bank == 1u && g_mock_color_shm.generation == 3u);

    /* 基于 sel=2 滤镜再叠加一次调色盘，然后归零还原 */
    zvp_lut_slot_packet_t base_lut2;
    assert(zvp_lut_get_base_slot_packet(&lut, 2u, &base_lut2));
    zvp_palette_compose_packet(&pal, &base_lut2, &both_pkt);
    assert(zvp_lut_apply_palette_override(&lut, &both_pkt, true) == 0);
    assert(lut.pal_override_active);
    assert(g_mock_color_shm.active_bank == 0u && g_mock_color_shm.generation == 4u);
    assert(zvp_lut_apply_palette_override(&lut, NULL, true) == 0);
    assert(!lut.pal_override_active);
    assert(g_mock_color_shm.active_bank == 1u && g_mock_color_shm.generation == 5u);
    assert(lut.kernel_catalog_digest == lut.bundle_digest);

    /* 4. 多悬浮热区触控隔离：主菜单关闭时，调色盘 + 弹出滤镜窗拦截，空白区透传 */
    zvp_input_state_t in;
    zvp_input_init(&in, ZVP_KEY_C1_DEFAULT);
    in.menu_visible = false;
    zvp_input_set_extra_float(&in, 0u, true, 8, 162, 216, 258);
    zvp_input_set_extra_float(&in, 1u, true, 230, 162, 112, 258);
    assert(zvp_input_has_active_overlay(&in));

    /* 点中取景中心 (450, 200) -> 透传对焦 */
    assert(zvp_input_process_touch(&in, 450, 200, true) == ZVP_ACT_NONE);
    assert(zvp_input_process_touch(&in, 450, 200, false) == ZVP_ACT_NONE);

    /* 点中调色盘方格内部 (100, 320) -> 拦截消费；手指滑出方格边界到 (260, 460) -> 继续跟随拦截直至松手 */
    assert((zvp_input_process_touch(&in, 100, 320, true) & ZVP_ACT_CONSUME_SYS) != 0u);
    assert((zvp_input_process_touch(&in, 260, 460, true) & ZVP_ACT_CONSUME_SYS) != 0u);
    assert((zvp_input_process_touch(&in, 260, 460, false) & ZVP_ACT_CONSUME_SYS) != 0u);

    /* 点中快捷滤镜窗 (280, 250) -> 拦截消费 */
    assert((zvp_input_process_touch(&in, 280, 250, true) & ZVP_ACT_CONSUME_SYS) != 0u);
    assert((zvp_input_process_touch(&in, 280, 250, false) & ZVP_ACT_CONSUME_SYS) != 0u);
}

static void test_fn_long_press_palette_and_short_replay(void)
{
    zvp_input_state_t in;
    zvp_input_init(&in, ZVP_KEY_C1_DEFAULT);
    assert(!in.menu_visible);

    /* 1. 短按 FN (<500ms)：按下暂扣 + 消费，未满阈值 tick 无动作，松手触发 REPLAY_FN 回放原厂 */
    uint32_t act = zvp_input_process_key(&in, ZVP_KEY_FN, true, 1000u);
    assert(act == (ZVP_ACT_DEFER_FN | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_tick(&in, 1300u) == ZVP_ACT_NONE);
    act = zvp_input_process_key(&in, ZVP_KEY_FN, false, 1320u);
    assert(act == ZVP_ACT_REPLAY_FN);
    assert((act & ZVP_ACT_CONSUME_SYS) == 0u);
    assert((act & ZVP_ACT_TOGGLE_PALETTE) == 0u);

    /* 2. 长按 FN (>=500ms)：tick 立即触发 TOGGLE_PALETTE 并吞掉后续松手 */
    act = zvp_input_process_key(&in, ZVP_KEY_FN, true, 2000u);
    assert(act == (ZVP_ACT_DEFER_FN | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_tick(&in, 2499u) == ZVP_ACT_NONE);
    act = zvp_input_tick(&in, 2500u);
    assert(act == (ZVP_ACT_TOGGLE_PALETTE | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_tick(&in, 2600u) == ZVP_ACT_NONE); /* 不重复触发 */
    act = zvp_input_process_key(&in, ZVP_KEY_FN, false, 2700u);
    assert(act == ZVP_ACT_CONSUME_SYS);

    /* 3. 无 tick 情况下直接长按松手 (>=500ms) 也能可靠触发 */
    assert(zvp_input_process_key(&in, ZVP_KEY_FN, true, 3000u) == (ZVP_ACT_DEFER_FN | ZVP_ACT_CONSUME_SYS));
    assert(zvp_input_process_key(&in, ZVP_KEY_FN, false, 3550u) == (ZVP_ACT_TOGGLE_PALETTE | ZVP_ACT_CONSUME_SYS));
    assert(!in.fn_is_down);
}

static void test_full_reset_completeness(void)
{
    /* 1. 未曾抓取过原厂 Wi-Fi 备份时，zvp_recovery_restore_backup_vals 不得盲写覆盖未知地区 NVRAM */
    reset_mocks();
    zvp_wifi5g_platform_ops_t pops = {
        mock_find_base, mock_read_mem, mock_write_mem, mock_backup_read, mock_backup_write
    };
    g_mock_bk_nvram_go = 0x12u;
    g_mock_bk_nvram_sta = 0x34u;
    g_mock_bk_band_menu = 0x01u;
    g_mock_bk_ap_pair[0] = ZVP_WIFI_BAND_24G;
    g_mock_bk_ap_pair[1] = 11u;
    uint8_t dummy_pair[2] = { ZVP_WIFI_BAND_24G, 6u };
    assert(zvp_recovery_restore_backup_vals(&pops, false, 0x09u, 0x09u, 0x00u, dummy_pair) == 0);
    assert(g_mock_bk_nvram_go == 0x12u && g_mock_bk_nvram_sta == 0x34u);
    assert(g_mock_bk_band_menu == 0x01u && g_mock_bk_ap_pair[1] == 11u);

    /* 1b. zvp_recovery_restore_zoom_backup_vals 还原 AEL/C4 槽位并在写失败时明确报错 */
    const uint8_t orig_zoom[4] = { 0x1Bu, 0x19u, 0x22u, 0xFFu };
    g_mock_bk_zoom_vals[0] = 0x55u;
    g_mock_bk_zoom_vals[1] = 0x66u;
    g_mock_bk_zoom_vals[2] = 0x77u;
    g_mock_bk_zoom_vals[3] = 0x88u;
    assert(zvp_recovery_restore_zoom_backup_vals(&pops, false, orig_zoom) == 0);
    assert(g_mock_bk_zoom_vals[0] == 0x55u); /* 未捕获时不得盲写 */
    assert(zvp_recovery_restore_zoom_backup_vals(&pops, true, orig_zoom) == 0);
    assert(memcmp(g_mock_bk_zoom_vals, orig_zoom, 4) == 0);
    g_mock_bk_fail_id = ZVP_BKID_KEY_C4_STILL;
    assert(zvp_recovery_restore_zoom_backup_vals(&pops, true, orig_zoom) < 0);
    g_mock_bk_fail_id = 0u;

    /* 2. zvp_lut_full_reset 彻底回退微调、pal_override、LIRO Hook/VTable/EC_Dir、SD导入包与闪存配置/包 */
    reset_mock_lut_hw_and_disk();
    g_mock_lut_sd_disk_len = build_test_sd_bundle(g_mock_lut_sd_disk);

    zvp_lut_platform_ops_t ops;
    init_default_lut_ops(&ops);

    zvp_lut_ctx_t ctx;
    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(zvp_lut_select_slot(&ctx, 5u, true, true) == 0);
    assert(zvp_lut_hot_import_bytes(&ctx, g_mock_lut_sd_disk, g_mock_lut_sd_disk_len, 1, false) == 0);
    assert(!ctx.bundle_from_embedded && ctx.num_slots == 4u);
    assert(zvp_lut_begin_fine_tune(&ctx, 1u) == 0);
    assert(zvp_lut_adjust_param_step(&ctx, ZVP_LUT_PARAM_CONTRAST, 4) == 0);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_GRAIN, 4) == 0);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_SOFT, 2) == 0);
    assert(g_mock_lut_yap_grain == 4u && g_mock_lut_dcv_mode == 2u);
    assert(zvp_lut_commit_fine_tune(&ctx) == 0);

    zvp_palette_ctx_t pal;
    zvp_palette_init(&pal);
    zvp_palette_set_coords(&pal, ZVP_PALETTE_MODE_STYLE, 50, -30);
    zvp_lut_slot_packet_t bpkt, cpkt;
    assert(zvp_lut_get_base_slot_packet(&ctx, 1u, &bpkt));
    zvp_palette_compose_packet(&pal, &bpkt, &cpkt);
    assert(zvp_lut_apply_palette_override(&ctx, &cpkt, false) == 0);
    assert(ctx.pal_override_active);
    assert(g_mock_lut_cfg_disk_len > 0u && g_mock_lut_bundle_disk_len > 0u);

    assert(zvp_lut_full_reset(&ctx) == 0);
    assert(ctx.active_sel == 0u);
    assert(!ctx.hook_installed);
    assert(!ctx.pal_override_active);
    assert(ctx.bundle_from_embedded && ctx.active_embed_kind == 1u);
    assert(ctx.num_slots == 57u);
    assert(g_mock_color_shm.magic == 0u);
    for (uint32_t i = 0u; i < ZVP_COLOR_CAP_ACTIVE_SLOTS; i++) {
        uint32_t off_idx = (g_zvp_stock_cap_slot_vas[i] - ZVP_COLOR_VTABLE_A_VA) / 4u;
        assert(g_mock_cap_vt_raw[off_idx] == g_zvp_stock_cap_orig_fn[i]);
    }
    for (uint32_t i = 0u; i < ZVP_COLOR_LIVE_ACTIVE_SLOTS; i++) {
        uint32_t off_idx = (g_zvp_stock_live_slot_vas[i] - ZVP_COLOR_VTABLE_B_VA) / 4u;
        assert(g_mock_live_vt_raw[off_idx] == g_zvp_stock_live_slot_orig_fn[i]);
    }
    assert(memcmp(g_mock_ec_dir, g_zvp_stock_ec_dir_orig, sizeof(g_mock_ec_dir)) == 0);
    assert(g_mock_lut_cfg_disk_len == 0u);
    assert(g_mock_lut_bundle_disk_len == 0u);
    assert(ctx.adjust[1].contrast == ctx.default_adjust[1].contrast);
    assert(ctx.sharpness[1] == ZVP_LUT_SHARPNESS_NATIVE);
    assert(ctx.grain[1] == 0u && ctx.soft[1] == 0u);
    assert(g_mock_lut_yap_grain == 0u && g_mock_lut_dcv_mode == 0u);
}

static void test_lut_param_bounds_and_set_value(void)
{
    reset_mock_lut_hw_and_disk();

    zvp_lut_platform_ops_t ops;
    init_default_lut_ops(&ops);

    zvp_lut_ctx_t ctx;
    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(zvp_lut_select_slot(&ctx, 1u, true, false) == 0);

    int cur = 0, lo = 0, hi = 0, zero = 0;
    bool bipolar = false;

    /* 1. 强度为单向 1..20 (10%..200%, 默认 10=100%) */
    assert(zvp_lut_get_param_bounds(&ctx, ZVP_LUT_PARAM_STRENGTH, &cur, &lo, &hi, &zero, &bipolar) == 0);
    assert(lo == 1 && hi == 20 && zero == 1 && !bipolar);
    assert(cur == 10);
    int writes_before = g_mock_lut_phys_writes;
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_STRENGTH, cur) == 0);
    assert(g_mock_lut_phys_writes == writes_before); /* 同值幂等不重复刷核 */
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_STRENGTH, 0) == 0);
    assert(ctx.adjust[1].strength10 == 1u);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_STRENGTH, 20) == 0);
    assert(ctx.adjust[1].strength10 == 20u);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_STRENGTH, 99) == 0);
    assert(ctx.adjust[1].strength10 == 20u);

    /* 验证 strength10=20 (200%) 的位打包往返与硬件外推无溢出 */
    {
        zvp_lut_adjust_t a20 = { 0, 0, 0, 0, 0, 20u };
        assert(zvp_lut_adjust_valid(a20));
        zvp_lut_adjust_t rt_a = zvp_lut_unpack_adjust(zvp_lut_pack_adjust(a20));
        assert(rt_a.strength10 == 20u);

        zvp_lut_slot_packet_t base_pkt, ext_pkt;
        zvp_lut_fill_stock_packet(&base_pkt);
        base_pkt.photo_matrix[0] = 1224; /* 相对于单位矩阵 1024 偏移 +200 */
        base_pkt.live_matrix[0]  = 1124; /* +100 */
        base_pkt.photo_coef[4]   = 150;  /* 相对于 6500K 基准偏移 */
        base_pkt.grid1620[0]     = (((uint32_t)10 & 0x7Fu) << 16) | (((uint32_t)20 & 0x7Fu) << 8) | 50u;
        base_pkt.ec_sub0_y96[48] = g_zvp_stock_ec_gamma_sub0[48] + 1000u;
        zvp_lut_apply_adjust_to_packet(&base_pkt, a20, &ext_pkt);
        assert(ext_pkt.photo_matrix[0] == 1424); /* 1024 + 200*2 */
        assert(ext_pkt.live_matrix[0]  == 1224); /* 1024 + 100*2 */
        assert((int8_t)((ext_pkt.grid1620[0] >> 16) & 0x7Fu) == 20);
        assert((int8_t)((ext_pkt.grid1620[0] >> 8)  & 0x7Fu) == 40);
        assert((int8_t)(ext_pkt.grid1620[0] & 0x7Fu) == 63); /* 50*2=100 钳位至 +63 防溢出 */
    }

    /* 2. 对比/饱和度等为双向 -9..+9 (zero=0) */
    assert(zvp_lut_get_param_bounds(&ctx, ZVP_LUT_PARAM_CONTRAST, &cur, &lo, &hi, &zero, &bipolar) == 0);
    assert(lo == -9 && hi == 9 && zero == 0 && bipolar);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_CONTRAST, -12) == 0);
    assert(ctx.adjust[1].contrast == -9);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_SATURATION, 7) == 0);
    assert(ctx.adjust[1].saturation == 7);

    /* 3. 褪色为单向 0..9 */
    assert(zvp_lut_get_param_bounds(&ctx, ZVP_LUT_PARAM_FADE, &cur, &lo, &hi, &zero, &bipolar) == 0);
    assert(lo == 0 && hi == 9 && zero == 0 && !bipolar);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_FADE, 5) == 0);
    assert(ctx.adjust[1].fade == 5u);

    /* 4. 锐度最底档 (-6) 映射为原生，-5..+5 正常映射 */
    assert(zvp_lut_get_param_bounds(&ctx, ZVP_LUT_PARAM_SHARPNESS, &cur, &lo, &hi, &zero, &bipolar) == 0);
    assert(lo == (ZVP_LUT_SHARPNESS_MIN - 1) && hi == ZVP_LUT_SHARPNESS_MAX && zero == 0 && bipolar);
    assert(cur == lo);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_SHARPNESS, 3) == 0);
    assert(ctx.sharpness[1] == 3);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_SHARPNESS, -99) == 0);
    assert(ctx.sharpness[1] == ZVP_LUT_SHARPNESS_NATIVE);

    /* 5. 颗粒 0..5 与 黑柔 0..2 */
    assert(zvp_lut_get_param_bounds(&ctx, ZVP_LUT_PARAM_GRAIN, &cur, &lo, &hi, &zero, &bipolar) == 0);
    assert(cur == 0 && lo == 0 && hi == 5 && zero == 0 && !bipolar);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_GRAIN, 9) == 0);
    assert(ctx.grain[1] == 5u && g_mock_lut_yap_grain == 5u);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_GRAIN, -3) == 0);
    assert(ctx.grain[1] == 0u && g_mock_lut_yap_grain == 0u);

    assert(zvp_lut_get_param_bounds(&ctx, ZVP_LUT_PARAM_SOFT, &cur, &lo, &hi, &zero, &bipolar) == 0);
    assert(cur == 0 && lo == 0 && hi == 2 && zero == 0 && !bipolar);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_SOFT, 5) == 0);
    assert(ctx.soft[1] == 2u && g_mock_lut_dcv_mode == 2u);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_SOFT, 1) == 0);
    assert(ctx.soft[1] == 1u && g_mock_lut_dcv_mode == 1u);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_SOFT, 0) == 0);
    assert(ctx.soft[1] == 0u && g_mock_lut_dcv_mode == 0u);
}

static void test_lut_grain_soft_and_v2_migration(void)
{
    /* A. v2 磁盘配置无缝迁移至 v3 */
    reset_mock_lut_hw_and_disk();
    zvp_lut_platform_ops_t ops;
    init_default_lut_ops(&ops);

    zvp_lut_ctx_t ctx;
    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);

    zvp_lut_cfg_disk_v2_t v2;
    memset(&v2, 0, sizeof(v2));
    v2.magic = ZVP_LUT_CFG_MAGIC;
    v2.version = 2u;
    memcpy(v2.selected_id, ctx.look_ids[21], ZVP_LUT_ID_BYTES);
    memcpy(v2.looks[0].id, ctx.look_ids[21], ZVP_LUT_ID_BYTES);
    v2.looks[0].adjust = ctx.default_adjust[21];
    v2.looks[0].adjust.contrast = 3;
    v2.sharpness[0] = -2;
    v2.crc32 = zvp_lut_crc32(&v2, sizeof(v2) - sizeof(v2.crc32));
    memcpy(g_mock_lut_cfg_disk, &v2, sizeof(v2));
    g_mock_lut_cfg_disk_len = sizeof(v2);

    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(ctx.active_sel == 21u);
    assert(ctx.adjust[21].contrast == 3);
    assert(ctx.sharpness[21] == -2);
    assert(ctx.grain[21] == 0u && ctx.soft[21] == 0u);

    /* B. 修改 颗粒/黑柔 -> 持久化 v3 -> 切到 sel=0 应强制恢复硬件 -> 切回恢复 */
    assert(zvp_lut_begin_fine_tune(&ctx, 21u) == 0);
    assert(zvp_lut_adjust_param_step(&ctx, ZVP_LUT_PARAM_GRAIN, 4) == 0);
    assert(zvp_lut_adjust_param_step(&ctx, ZVP_LUT_PARAM_SOFT, 2) == 0);
    assert(g_mock_lut_yap_grain == 4u && g_mock_lut_dcv_mode == 2u);
    assert(zvp_lut_slot_is_modified(&ctx, 21u));
    assert(zvp_lut_commit_fine_tune(&ctx) == 0);
    assert(g_mock_lut_cfg_disk_len == sizeof(zvp_lut_cfg_disk_t));

    assert(zvp_lut_select_slot(&ctx, 0u, false, false) == 0);
    assert(g_mock_lut_yap_grain == 0u && g_mock_lut_dcv_mode == 0u);
    assert(zvp_lut_select_slot(&ctx, 21u, false, false) == 0);
    assert(g_mock_lut_yap_grain == 4u && g_mock_lut_dcv_mode == 2u);

    /* C. 微调取消应精确回滚颗粒与黑柔及底层硬件状态 */
    assert(zvp_lut_begin_fine_tune(&ctx, 21u) == 0);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_GRAIN, 1) == 0);
    assert(zvp_lut_set_param_value(&ctx, ZVP_LUT_PARAM_SOFT, 0) == 0);
    assert(g_mock_lut_yap_grain == 1u && g_mock_lut_dcv_mode == 0u);
    assert(zvp_lut_cancel_fine_tune(&ctx) == 0);
    assert(ctx.grain[21] == 4u && ctx.soft[21] == 2u);
    assert(g_mock_lut_yap_grain == 4u && g_mock_lut_dcv_mode == 2u);

    /* D. 重置开关与停机复位同样清 0 */
    assert(zvp_lut_shutdown_reset(&ctx) == 0);
    assert(g_mock_lut_yap_grain == 0u && g_mock_lut_dcv_mode == 0u);
}

static void test_lut_dyn_chroma_compensation(void)
{
    assert(sizeof(zvp_color_bank_t) == 2640u);
    assert(sizeof(zvp_color_shm_t) <= ZVP_COLOR_SHM_SIZE);

    /* 1. 原厂 ST 6500K 标定零漂移验证 */
    zvp_lut_slot_packet_t stock_pkt;
    zvp_lut_fill_stock_packet(&stock_pkt);
    assert((stock_pkt.flags & ZVP_COLOR_FLAG_DYN_CHROMA) != 0u);

    const int16_t corr_6500k[8] = { -32, -32, -32, -32, 128, 128, 128, 128 };
    const uint16_t w_6500k[5] = { 337u, 0u, 0u, 256u, 0u };
    int16_t out_coef[8] = { 0 };
    assert(zvp_lut_eval_dyn_coef8(&stock_pkt, true, corr_6500k, w_6500k, out_coef) == 1u);
    for (uint32_t i = 0u; i < 8u; i++) {
        assert(out_coef[i] == stock_pkt.photo_coef[i]);
    }

    /* 2. 非零 blend 线性插值公式精度验证（与 av-cam 0x63B0083D ASR#8 对齐） */
    const int16_t corr_shift[8] = { -10, -20, -30, -40, 110, 120, 130, 140 };
    const uint16_t w_blend[5] = { 200u, 0u, 100u, 156u, 128u };
    assert(zvp_lut_eval_dyn_coef8(&stock_pkt, false, corr_shift, w_blend, out_coef) == 1u);
    assert(out_coef[0] == -2);
    assert(out_coef[4] == 80);

    /* 3. 权重越界安全回退 + 输出上下限钳位 */
    const uint16_t bad_r1[5] = { 1025u, 0u, 0u, 256u, 0u };
    const uint16_t bad_blend[5] = { 200u, 0u, 0u, 256u, 257u };
    const uint16_t bad_wsum[5] = { 200u, 0u, 128u, 129u, 0u };
    assert(zvp_lut_eval_dyn_coef8(&stock_pkt, true, corr_shift, bad_r1, out_coef) == 0u);
    assert(memcmp(out_coef, stock_pkt.photo_coef, sizeof(out_coef)) == 0);
    assert(zvp_lut_eval_dyn_coef8(&stock_pkt, true, corr_shift, bad_blend, out_coef) == 0u);
    assert(zvp_lut_eval_dyn_coef8(&stock_pkt, true, corr_shift, bad_wsum, out_coef) == 0u);

    zvp_lut_slot_packet_t clamp_pkt = stock_pkt;
    memset(clamp_pkt.dyn_d1, 0, sizeof(clamp_pkt.dyn_d1));
    memset(clamp_pkt.dyn_d2, 0, sizeof(clamp_pkt.dyn_d2));
    memset(clamp_pkt.dyn_ref_offset, 0, sizeof(clamp_pkt.dyn_ref_offset));
    clamp_pkt.photo_coef[0] = 250;
    clamp_pkt.photo_coef[3] = -250;
    clamp_pkt.photo_coef[4] = 250;
    clamp_pkt.photo_coef[5] = 10;
    const int16_t corr_clamp[8] = { 50, 0, 0, -50, 50, -50, 0, 0 };
    const uint16_t w_zero[5] = { 0u, 0u, 0u, 0u, 0u };
    assert(zvp_lut_eval_dyn_coef8(&clamp_pkt, true, corr_clamp, w_zero, out_coef) == 1u);
    assert(out_coef[0] == 255);
    assert(out_coef[3] == -256);
    assert(out_coef[4] == 255);
    assert(out_coef[5] == 0);

    /* 4. 黑白/单色门控验证（ID + 灰阶矩阵）与真实 SHM 槽位写入验证 */
    static const int16_t gray_mat[9] = { 306, 601, 117, 306, 601, 117, 306, 601, 117 };
    static const int16_t color_mat[9] = { 1024, 0, 0, 0, 1024, 0, 0, 0, 1024 };
    assert(zvp_lut_look_is_monochrome("zv1m2-bw", color_mat));
    assert(zvp_lut_look_is_monochrome("ricoh-gr-mono", color_mat));
    assert(zvp_lut_look_is_monochrome("ricoh-gr-se", color_mat));
    assert(zvp_lut_look_is_monochrome("unknown-look", gray_mat));
    assert(!zvp_lut_look_is_monochrome("fuji-preset-nn", color_mat));
    assert(!zvp_lut_look_is_monochrome("sony-base-look", color_mat));

    reset_mock_lut_hw_and_disk();
    zvp_lut_platform_ops_t ops;
    init_default_lut_ops(&ops);
    zvp_lut_ctx_t ctx;
    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);

    uint32_t color_sel = 0u;
    uint32_t mono_sel = 0u;
    for (uint32_t s = 1u; s < ctx.num_slots; s++) {
        zvp_lut_slot_packet_t pkt;
        assert(zvp_lut_get_base_slot_packet(&ctx, s, &pkt));
        if (zvp_lut_look_is_monochrome(ctx.look_ids[s], pkt.photo_matrix)) {
            assert((pkt.flags & ZVP_COLOR_FLAG_DYN_CHROMA) == 0u);
            if (mono_sel == 0u) mono_sel = s;
        } else {
            assert((pkt.flags & ZVP_COLOR_FLAG_DYN_CHROMA) != 0u);
            if (color_sel == 0u) color_sel = s;
        }
    }
    assert(color_sel != 0u && mono_sel != 0u);

    zvp_color_shm_t shm;
    assert(zvp_lut_select_slot(&ctx, color_sel, false, false) == 0);
    assert(ops.phys_read(ZVP_COLOR_SHM_PA, &shm, sizeof(shm)) == 0);
    const zvp_color_bank_t *bank = &shm.banks[shm.active_bank & 1u];
    assert((bank->flags & ZVP_COLOR_FLAG_DYN_CHROMA) != 0u);
    assert(bank->dyn_sat_mul_q10 == 1024u);
    assert(bank->dyn_d1[0] == -20 && bank->dyn_d2[0] == -34 && bank->dyn_ref_offset[0] == -59);

    assert(zvp_lut_select_slot(&ctx, mono_sel, false, false) == 0);
    assert(ops.phys_read(ZVP_COLOR_SHM_PA, &shm, sizeof(shm)) == 0);
    bank = &shm.banks[shm.active_bank & 1u];
    assert((bank->flags & ZVP_COLOR_FLAG_DYN_CHROMA) == 0u);
}

static void test_zoom_lever_remap(void)
{
    zvp_input_state_t st;
    zvp_input_init(&st, 0u);
    assert(st.zoom_w_func == ZVP_ZOOM_FUNC_STOCK);
    assert(st.zoom_t_func == ZVP_ZOOM_FUNC_STOCK);
    assert(zvp_input_is_zoom_keycode(ZVP_KEY_ZOOM_W));
    assert(zvp_input_is_zoom_keycode(ZVP_KEY_ZOOM_W_AUX));
    assert(zvp_input_is_zoom_keycode(ZVP_KEY_ZOOM_T));
    assert(zvp_input_is_zoom_keycode(ZVP_KEY_ZOOM_T_AUX));
    assert(!zvp_input_is_zoom_keycode(ZVP_KEY_ISO));

    /* 验证全部 11 个配置项的标签与目标键码表有效性 */
    assert(ZVP_ZOOM_FUNC_COUNT == 11);
    for (uint32_t f = 0u; f < ZVP_ZOOM_FUNC_COUNT; f++) {
        const char *zh = zvp_zoom_func_label((zvp_zoom_func_t)f, ZVP_LABEL_ZH);
        const char *en = zvp_zoom_func_label((zvp_zoom_func_t)f, ZVP_LABEL_EN);
        assert(zh && zh[0] != '\0');
        assert(en && en[0] != '\0');
        zvp_input_set_zoom_map(&st, (zvp_zoom_func_t)f, ZVP_ZOOM_FUNC_STOCK);
        uint32_t kc = zvp_zoom_func_target_keycode(&st, true);
        if (f == ZVP_ZOOM_FUNC_STOCK || f == ZVP_ZOOM_FUNC_DISABLE) {
            assert(kc == 0u);
        } else {
            assert((kc & 0xFFFF0000u) == 0x15010000u);
        }
    }

    /* 验证虚拟槽冲突消解：EXP_MODE 必占 AEL(0x15010120)，另一端自动分配 C4(0x150103A0) */
    zvp_zoom_slot_plan_t plan;
    zvp_zoom_build_slot_plan(ZVP_ZOOM_FUNC_ZEBRA, ZVP_ZOOM_FUNC_EXP_MODE, &plan);
    assert(plan.use_ael_slot && plan.ael_still_fid == ZVP_CUST_FID_SHOOT_MODE && plan.ael_movie_fid == ZVP_CUST_FID_SHOOT_MODE);
    assert(plan.use_c4_slot && plan.c4_still_fid == ZVP_CUST_FID_ZEBRA_S && plan.c4_movie_fid == ZVP_CUST_FID_ZEBRA_M);
    assert(plan.w_keycode == ZVP_KEY_CUSTOM4 && plan.t_keycode == ZVP_KEY_AEL);

    /* 验证 EXP_FOCUS + PEAKING 并存：EXP_FOCUS 优先 AEL (0x2E/0x2C)，PEAKING 走 C4 (0x69/0x67) */
    zvp_zoom_build_slot_plan(ZVP_ZOOM_FUNC_EXP_FOCUS, ZVP_ZOOM_FUNC_PEAKING, &plan);
    assert(plan.use_ael_slot && plan.ael_still_fid == ZVP_CUST_FID_FOCUS_MAG_S && plan.ael_movie_fid == ZVP_CUST_FID_FOCUS_MAG_M);
    assert(plan.use_c4_slot && plan.c4_still_fid == ZVP_CUST_FID_PEAKING_S && plan.c4_movie_fid == ZVP_CUST_FID_PEAKING_M);
    assert(plan.w_keycode == ZVP_KEY_AEL && plan.t_keycode == ZVP_KEY_CUSTOM4);

    /* 验证两端相同时共享单槽、以及 V5 枚举迁移 */
    zvp_zoom_build_slot_plan(ZVP_ZOOM_FUNC_WB, ZVP_ZOOM_FUNC_WB, &plan);
    assert(!plan.use_ael_slot && plan.use_c4_slot && plan.w_keycode == ZVP_KEY_CUSTOM4 && plan.t_keycode == ZVP_KEY_CUSTOM4);
    assert(zvp_zoom_migrate_v5_func(2u) == ZVP_ZOOM_FUNC_STOCK);   /* 原 V5 ISO 已删除 */
    assert(zvp_zoom_migrate_v5_func(6u) == ZVP_ZOOM_FUNC_STOCK);   /* 原 V5 EXP_COMP 已删除 */
    assert(zvp_zoom_migrate_v5_func(7u) == ZVP_ZOOM_FUNC_STOCK);   /* 原 V5 DRIVE 已删除 */
    assert(zvp_zoom_migrate_v5_func(10u) == ZVP_ZOOM_FUNC_STOCK);  /* 原 V5 DISP 已删除 */
    assert(zvp_zoom_migrate_v5_func(11u) == ZVP_ZOOM_FUNC_EXP_MODE);

    /* 1. 原厂默认：主包和 +4 辅包全部透传 */
    zvp_input_set_zoom_map(&st, ZVP_ZOOM_FUNC_STOCK, ZVP_ZOOM_FUNC_STOCK);
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_W, true, 100u) == ZVP_ACT_NONE);
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_W_AUX, true, 102u) == ZVP_ACT_NONE);
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_T, false, 150u) == ZVP_ACT_NONE);

    /* 2. 配置 W=WB，T=DISABLE */
    zvp_input_set_zoom_map(&st, ZVP_ZOOM_FUNC_WB, ZVP_ZOOM_FUNC_DISABLE);
    assert(zvp_zoom_func_target_keycode(&st, true) == ZVP_KEY_CUSTOM4);
    assert(zvp_zoom_func_target_keycode(&st, false) == 0u);

    /* W 首次按下 -> 转发 REMAP 并拦截原厂变焦 */
    uint32_t act = zvp_input_process_key(&st, ZVP_KEY_ZOOM_W, true, 200u);
    assert(act == (ZVP_ACT_ZOOM_W_REMAP | ZVP_ACT_CONSUME_SYS));
    /* W 伴生辅包 -> 纯吞掉，防止双触 */
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_W_AUX, true, 202u) == ZVP_ACT_CONSUME_SYS);
    /* W 按住不放产生的连发 -> 去重吞掉 */
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_W, true, 350u) == ZVP_ACT_CONSUME_SYS);
    /* W 松手 -> 转发释放边沿 */
    act = zvp_input_process_key(&st, ZVP_KEY_ZOOM_W, false, 400u);
    assert(act == (ZVP_ACT_ZOOM_W_REMAP | ZVP_ACT_CONSUME_SYS));
    /* W 释放辅包及多余释放 -> 吞掉 */
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_W_AUX, false, 402u) == ZVP_ACT_CONSUME_SYS);
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_W, false, 410u) == ZVP_ACT_CONSUME_SYS);

    /* T 禁用：始终拦截 */
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_T, true, 500u) == ZVP_ACT_CONSUME_SYS);
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_T_AUX, false, 510u) == ZVP_ACT_CONSUME_SYS);

    /* 3. 回放模式：重映射端透传原厂缩放，禁用端保持禁用 */
    st.playback_active = true;
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_W, true, 600u) == ZVP_ACT_NONE);
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_T, true, 610u) == ZVP_ACT_CONSUME_SYS);
    st.playback_active = false;

    /* 4. 菜单开启状态：W/T 全吞掉以免透传 */
    st.menu_visible = true;
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_W, true, 700u) == ZVP_ACT_CONSUME_SYS);
    assert(zvp_input_process_key(&st, ZVP_KEY_ZOOM_T, false, 710u) == ZVP_ACT_CONSUME_SYS);
}

typedef struct mock_hires_mem {
    uint8_t oril_hdr[0xC0];
    uint8_t site_buf[ZVP_HIRES_SITE_COUNT][ZVP_HIRES_MAX_SITE_BYTES];
    uint32_t write_calls;
    int32_t fail_write_site;
    bool    corrupt_verify_once;
} mock_hires_mem_t;

static mock_hires_mem_t g_mock_hires;

static void mock_hires_wr32(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void mock_hires_reset(void)
{
    memset(&g_mock_hires, 0, sizeof(g_mock_hires));
    mock_hires_wr32(g_mock_hires.oril_hdr + 0x00u, ZVP_HIRES_ORIL_MAGIC_0);
    mock_hires_wr32(g_mock_hires.oril_hdr + 0x04u, ZVP_HIRES_ORIL_MAGIC_1);
    mock_hires_wr32(g_mock_hires.oril_hdr + 0x08u, ZVP_HIRES_ORIL_VERSION);
    mock_hires_wr32(g_mock_hires.oril_hdr + 0xB8u, ZVP_HIRES_ORIL_DATA_VA);
    mock_hires_wr32(g_mock_hires.oril_hdr + 0xBCu, ZVP_HIRES_ORIL_DATA_SZ);
    g_mock_hires.fail_write_site = -1;

    uint32_t cnt = 0u;
    const zvp_hires_site_t *sites = zvp_hires_get_sites(&cnt);
    assert(cnt == ZVP_HIRES_SITE_COUNT);
    for (uint32_t i = 0u; i < cnt; i++) {
        memcpy(g_mock_hires.site_buf[i], sites[i].stock, sites[i].len);
    }
}

static int mock_hires_phys_read(uint32_t pa, void *out_buf, size_t len)
{
    if (!out_buf) return -1;
    if (pa == ZVP_HIRES_AVCAM_PA_BASE && len <= sizeof(g_mock_hires.oril_hdr)) {
        memcpy(out_buf, g_mock_hires.oril_hdr, len);
        return 0;
    }
    uint32_t cnt = 0u;
    const zvp_hires_site_t *sites = zvp_hires_get_sites(&cnt);
    for (uint32_t i = 0u; i < cnt; i++) {
        if (pa == sites[i].pa && len == sites[i].len) {
            memcpy(out_buf, g_mock_hires.site_buf[i], len);
            if (g_mock_hires.corrupt_verify_once && i == 4u) {
                ((uint8_t *)out_buf)[0] ^= 0xFFu;
                g_mock_hires.corrupt_verify_once = false;
            }
            return 0;
        }
    }
    return -1;
}

static int mock_hires_phys_write(uint32_t pa, const void *in_buf, size_t len)
{
    if (!in_buf) return -1;
    g_mock_hires.write_calls++;
    uint32_t cnt = 0u;
    const zvp_hires_site_t *sites = zvp_hires_get_sites(&cnt);
    for (uint32_t i = 0u; i < cnt; i++) {
        if (pa == sites[i].pa && len == sites[i].len) {
            if (g_mock_hires.fail_write_site == (int32_t)i) {
                return -1;
            }
            memcpy(g_mock_hires.site_buf[i], in_buf, len);
            return 0;
        }
    }
    return -1;
}

static void test_hires_49k_oversample_and_guards(void)
{
    /* 1. 静态位点表与单页边界验证 */
    uint32_t cnt = 0u;
    const zvp_hires_site_t *sites = zvp_hires_get_sites(&cnt);
    assert(sites != NULL);
    assert(cnt == ZVP_HIRES_SITE_COUNT);
    assert(cnt == 32u);
    for (uint32_t i = 0u; i < cnt; i++) {
        assert(sites[i].len > 0u && sites[i].len <= ZVP_HIRES_MAX_SITE_BYTES);
        assert(((sites[i].pa & 0xFFFu) + sites[i].len) <= 0x1000u);
        assert(memcmp(sites[i].stock, sites[i].patched, sites[i].len) != 0);
    }

    zvp_hires_platform_ops_t ops = {
        mock_hires_phys_read,
        mock_hires_phys_write
    };
    zvp_hires_ctx_t ctx;

    /* 2. ORIL 指纹异常：零写入即中止 */
    mock_hires_reset();
    mock_hires_wr32(g_mock_hires.oril_hdr + 0xB8u, 0x64000000u);
    zvp_hires_init(&ctx, &ops);
    assert(!zvp_hires_is_enabled(&ctx));
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_100M) < 0);
    assert(ctx.last_err == ZVP_HIRES_ERR_ORIL_HDR);
    assert(g_mock_hires.write_calls == 0u);
    assert(!zvp_hires_is_enabled(&ctx));

    /* 3. 位点预检字节异常（非 stock 也非 patched）：零写入即中止并定位到出错位点 */
    mock_hires_reset();
    g_mock_hires.site_buf[6][0] = 0xAAu;
    zvp_hires_init(&ctx, &ops);
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_150M) < 0);
    assert(ctx.last_err == ZVP_HIRES_ERR_PREFLIGHT);
    assert(ctx.last_err_site == 6);
    assert(g_mock_hires.write_calls == 0u);

    /* 4. 正常热切换 100M (写入 8/11 位点) -> 150M (补写 3 位点) -> 回切 100M (码率位点 7/8/9 退回 stock) -> 关闭全还原 */
    mock_hires_reset();
    zvp_hires_init(&ctx, &ops);
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_100M) == 0);
    assert(zvp_hires_is_enabled(&ctx));
    assert(ctx.mode == ZVP_HIRES_MODE_49K_100M);
    assert(ctx.last_err == ZVP_HIRES_ERR_NONE);
    assert(ctx.last_written == 8u);
    for (uint32_t i = 0u; i < cnt; i++) {
        const uint8_t *exp = (i < ZVP_HIRES_CORE_SITE_COUNT && i != 7u && i != 8u && i != 9u)
            ? sites[i].patched : sites[i].stock;
        assert(memcmp(g_mock_hires.site_buf[i], exp, sites[i].len) == 0);
    }

    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_150M) == 0);
    assert(ctx.mode == ZVP_HIRES_MODE_49K_150M);
    assert(ctx.last_written == 3u);
    for (uint32_t i = 0u; i < cnt; i++) {
        const uint8_t *exp = (i < ZVP_HIRES_CORE_SITE_COUNT) ? sites[i].patched : sites[i].stock;
        assert(memcmp(g_mock_hires.site_buf[i], exp, sites[i].len) == 0);
    }

    uint32_t prev_writes = g_mock_hires.write_calls;
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_150M) == 0);
    assert(ctx.last_written == 0u);
    assert(g_mock_hires.write_calls == prev_writes);

    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_100M) == 0);
    assert(ctx.mode == ZVP_HIRES_MODE_49K_100M);
    assert(ctx.last_written == 3u);
    for (uint32_t i = 0u; i < cnt; i++) {
        const uint8_t *exp = (i < ZVP_HIRES_CORE_SITE_COUNT && i != 7u && i != 8u && i != 9u)
            ? sites[i].patched : sites[i].stock;
        assert(memcmp(g_mock_hires.site_buf[i], exp, sites[i].len) == 0);
    }

    /* 4.5 切到 4.9K 超采 4K 8-bit 150M：8 个 1080p 4:2:2 位点回退原厂，仅 3 个码率位点激活 */
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_4K_150M) == 0);
    assert(zvp_hires_is_enabled(&ctx));
    assert(ctx.mode == ZVP_HIRES_MODE_49K_4K_150M);
    assert(ctx.last_written == 11u);
    for (uint32_t i = 0u; i < cnt; i++) {
        const uint8_t *exp = (i == 7u || i == 8u || i == 9u) ? sites[i].patched : sites[i].stock;
        assert(memcmp(g_mock_hires.site_buf[i], exp, sites[i].len) == 0);
    }

    /* 4.6 切到 4.9K 超采 1080p 10-bit 200M，验证 preflight 与切换回 150M / OFF */
    static const uint8_t r200_7[4] = { 0x11u, 0x41u, 0x2Eu, 0x00u };
    static const uint8_t r200_8[4] = { 0x5Du, 0x5Fu, 0x00u, 0x00u };
    static const uint8_t r200_9[4] = { 0xE9u, 0x32u, 0x06u, 0x00u };
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_200M) == 0);
    assert(zvp_hires_is_enabled(&ctx));
    assert(ctx.mode == ZVP_HIRES_MODE_49K_200M);
    assert(ctx.last_written == 11u);
    assert(memcmp(g_mock_hires.site_buf[7], r200_7, 4u) == 0);
    assert(memcmp(g_mock_hires.site_buf[8], r200_8, 4u) == 0);
    assert(memcmp(g_mock_hires.site_buf[9], r200_9, 4u) == 0);

    /* 从 200M 切回 150M 必须通过 preflight 并改写位点 7/8/9 */
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_150M) == 0);
    assert(ctx.last_written == 3u);
    assert(memcmp(g_mock_hires.site_buf[7], sites[7].patched, 4u) == 0);

    /* 4.7 切到 4.9K 超采 1080p 8-bit 4:2:2 三档码率 (100M/150M/200M)，并验证与 10-bit 4:2:2 互切 */
    static const uint8_t b8_site6[6]  = { 0x7Au, 0x33u, 0x02u, 0x00u, 0x05u, 0x07u };
    static const uint8_t b8_site10[6] = { 0x00u, 0x02u, 0x01u, 0x03u, 0x05u, 0x07u };
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_8B_150M) == 0);
    assert(zvp_hires_is_enabled(&ctx));
    assert(ctx.mode == ZVP_HIRES_MODE_49K_8B_150M);
    assert(ctx.last_written == 2u); /* 仅位点 6 与 10 从 10-bit 4:2:2 切为 8-bit 4:2:2 */
    assert(memcmp(g_mock_hires.site_buf[6], b8_site6, 6u) == 0);
    assert(memcmp(g_mock_hires.site_buf[10], b8_site10, 6u) == 0);
    assert(memcmp(g_mock_hires.site_buf[7], sites[7].patched, 4u) == 0);

    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_8B_100M) == 0);
    assert(ctx.mode == ZVP_HIRES_MODE_49K_8B_100M);
    assert(ctx.last_written == 3u);
    assert(memcmp(g_mock_hires.site_buf[6], b8_site6, 6u) == 0);
    assert(memcmp(g_mock_hires.site_buf[7], sites[7].stock, 4u) == 0);
    assert(memcmp(g_mock_hires.site_buf[8], sites[8].stock, 4u) == 0);
    assert(memcmp(g_mock_hires.site_buf[9], sites[9].stock, 4u) == 0);
    assert(memcmp(g_mock_hires.site_buf[10], b8_site10, 6u) == 0);

    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_8B_200M) == 0);
    assert(ctx.mode == ZVP_HIRES_MODE_49K_8B_200M);
    assert(ctx.last_written == 3u);
    assert(memcmp(g_mock_hires.site_buf[6], b8_site6, 6u) == 0);
    assert(memcmp(g_mock_hires.site_buf[7], r200_7, 4u) == 0);
    assert(memcmp(g_mock_hires.site_buf[8], r200_8, 4u) == 0);
    assert(memcmp(g_mock_hires.site_buf[9], r200_9, 4u) == 0);
    assert(memcmp(g_mock_hires.site_buf[10], b8_site10, 6u) == 0);

    /* 8-bit 4:2:2 200M 直接切回 10-bit 4:2:2 100M (位点 6/7/8/9/10 共 5 处)，从 100M shutdown 应还原 8 处 */
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_100M) == 0);
    assert(ctx.last_written == 5u);

    assert(zvp_hires_shutdown(&ctx) == 0);
    assert(!zvp_hires_is_enabled(&ctx));
    assert(ctx.last_err == ZVP_HIRES_ERR_NONE);
    assert(ctx.last_written == 8u);
    for (uint32_t i = 0u; i < cnt; i++) {
        assert(memcmp(g_mock_hires.site_buf[i], sites[i].stock, sites[i].len) == 0);
    }

    /* 再验证从 8-bit 4:2:2 200M shutdown 应全量还原 11 处 */
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_8B_200M) == 0);
    assert(ctx.last_written == 11u);
    assert(zvp_hires_shutdown(&ctx) == 0);
    assert(ctx.last_written == 11u);
    for (uint32_t i = 0u; i < cnt; i++) {
        assert(memcmp(g_mock_hires.site_buf[i], sites[i].stock, sites[i].len) == 0);
    }

    /* 4.8 全幅合并采样 HD 8-bit 4:2:0 提码率 (100M/150M/200M)：仅改 HD rows 12/13/14 (6 处)，不碰 4K/SSYC/IMOLA */
    static const uint8_t hd_l51_420[6] = { 0x64u, 0x33u, 0x01u, 0x00u, 0x05u, 0x07u };
    static const uint8_t hd_w150[20] = {
        0x9Cu, 0xB0u, 0x22u, 0x00u, 0x07u, 0x00u, 0x00u, 0x00u, 0x85u, 0x47u, 0x00u, 0x00u,
        0x05u, 0x00u, 0x00u, 0x00u, 0x2Eu, 0xA6u, 0x04u, 0x00u
    };
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_HD_8B_420_150M) == 0);
    assert(zvp_hires_is_hd_mode(ctx.mode));
    assert(ctx.last_written == 6u);
    for (uint32_t i = 0u; i < 17u; i++) {
        assert(memcmp(g_mock_hires.site_buf[i], sites[i].stock, sites[i].len) == 0);
    }
    assert(memcmp(g_mock_hires.site_buf[17], hd_l51_420, 6u) == 0);
    assert(memcmp(g_mock_hires.site_buf[18], hd_w150, 20u) == 0);
    assert(memcmp(g_mock_hires.site_buf[19], sites[19].stock, 6u) == 0);

    /* 4.9 切到 HD 10-bit 4:2:2 50M (全 32 位点全数切换：SSYC HD + VFX/APL0/IMOLA + HD W50 + 4K W100 联动) */
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_HD_10B_422_50M) == 0);
    assert(ctx.mode == ZVP_HIRES_MODE_HD_10B_422_50M);
    assert(memcmp(g_mock_hires.site_buf[11], sites[11].patched, 4u) == 0); /* 0x295 -> 0x2d9 */
    assert(memcmp(g_mock_hires.site_buf[12], sites[12].patched, 1u) == 0); /* comp 1 -> 0 */
    assert(memcmp(g_mock_hires.site_buf[18], sites[18].stock, 20u) == 0);  /* HD 保持 50M */
    assert(memcmp(g_mock_hires.site_buf[26], sites[26].patched, 6u) == 0); /* 4K row 1 同步 10b422 */

    /* 4.10 切到 HD 8-bit 4:2:2 200M 再直接切回 4.9K 10-bit 150M，校验 HD 与 SSYC .bss 还原 */
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_HD_8B_422_200M) == 0);
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_150M) == 0);
    assert(zvp_hires_is_49k_mode(ctx.mode));
    for (uint32_t i = 11u; i < cnt; i++) {
        assert(memcmp(g_mock_hires.site_buf[i], sites[i].stock, sites[i].len) == 0);
    }
    assert(zvp_hires_shutdown(&ctx) == 0);
    for (uint32_t i = 0u; i < cnt; i++) {
        assert(memcmp(g_mock_hires.site_buf[i], sites[i].stock, sites[i].len) == 0);
    }

    /* 5. 中途写入失败（第 5 号位点写失败）：自动全量回滚已改写的 0..4 位点至原厂字节 */
    mock_hires_reset();
    g_mock_hires.fail_write_site = 5;
    zvp_hires_init(&ctx, &ops);
    assert(zvp_hires_set_mode(&ctx, ZVP_HIRES_MODE_49K_150M) < 0);
    assert(!zvp_hires_is_enabled(&ctx));
    assert(ctx.last_err == ZVP_HIRES_ERR_WRITE_ROLLED);
    assert(ctx.last_err_site == 5);
    for (uint32_t i = 0u; i < cnt; i++) {
        assert(memcmp(g_mock_hires.site_buf[i], sites[i].stock, sites[i].len) == 0);
    }

    /* 6. 索尼原生录制规格自动联动推导 */
    assert(zvp_hires_required_movie_spec(ZVP_HIRES_MODE_OFF, ZVP_OPENGATE_MODE_OFF) == ZVP_MOVIE_SPEC_STOCK);
    assert(zvp_hires_required_movie_spec(ZVP_HIRES_MODE_49K_150M, ZVP_OPENGATE_MODE_OFF) == ZVP_MOVIE_SPEC_4K_30P);
    assert(zvp_hires_required_movie_spec(ZVP_HIRES_MODE_49K_4K_150M, ZVP_OPENGATE_MODE_OFF) == ZVP_MOVIE_SPEC_4K_30P);
    assert(zvp_hires_required_movie_spec(ZVP_HIRES_MODE_HD_10B_422_150M, ZVP_OPENGATE_MODE_BINNING_24P) == ZVP_MOVIE_SPEC_HD_24P);
    assert(zvp_hires_required_movie_spec(ZVP_HIRES_MODE_HD_8B_420_100M, ZVP_OPENGATE_MODE_BINNING_30P) == ZVP_MOVIE_SPEC_HD_30P);
    assert(zvp_hires_required_movie_spec(ZVP_HIRES_MODE_OFF, ZVP_OPENGATE_MODE_BINNING_24P) == ZVP_MOVIE_SPEC_HD_24P);
    assert(zvp_hires_required_movie_spec(ZVP_HIRES_MODE_OFF, ZVP_OPENGATE_MODE_2K_FULL_24P) == ZVP_MOVIE_SPEC_HD_24P);
    assert(zvp_hires_required_movie_spec(ZVP_HIRES_MODE_OFF, ZVP_OPENGATE_MODE_2K_FULL_30P) == ZVP_MOVIE_SPEC_HD_30P);
    assert(zvp_hires_required_movie_spec(ZVP_HIRES_MODE_OFF, ZVP_OPENGATE_MODE_51K_32) == ZVP_MOVIE_SPEC_4K_30P);
    assert(zvp_hires_required_movie_spec(ZVP_HIRES_MODE_HD_8B_422_50M, ZVP_OPENGATE_MODE_OFF) == ZVP_MOVIE_SPEC_HD_30P);
}

typedef struct mock_og_mem {
    uint8_t oril_hdr[0xC0];
    uint8_t site_buf[ZVP_OPENGATE_SITE_COUNT][ZVP_OPENGATE_MAX_SITE_BYTES];
    uint32_t write_calls;
    int32_t fail_write_site;
} mock_og_mem_t;

static mock_og_mem_t g_mock_og;

static void mock_og_wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void mock_og_reset(void)
{
    memset(&g_mock_og, 0, sizeof(g_mock_og));
    mock_og_wr32(g_mock_og.oril_hdr + 0x00u, ZVP_OPENGATE_ORIL_MAGIC_0);
    mock_og_wr32(g_mock_og.oril_hdr + 0x04u, ZVP_OPENGATE_ORIL_MAGIC_1);
    mock_og_wr32(g_mock_og.oril_hdr + 0x08u, ZVP_OPENGATE_ORIL_VERSION);
    mock_og_wr32(g_mock_og.oril_hdr + 0xB8u, ZVP_OPENGATE_ORIL_DATA_VA);
    mock_og_wr32(g_mock_og.oril_hdr + 0xBCu, ZVP_OPENGATE_ORIL_DATA_SZ);
    g_mock_og.fail_write_site = -1;

    uint32_t cnt = 0u;
    const zvp_opengate_site_t *sites = zvp_opengate_get_sites(&cnt);
    assert(cnt == ZVP_OPENGATE_SITE_COUNT);
    for (uint32_t i = 0u; i < cnt; i++) {
        memcpy(g_mock_og.site_buf[i], sites[i].stock, sites[i].len);
    }
}

static int mock_og_phys_read(uint32_t pa, void *out_buf, size_t len)
{
    if (!out_buf) return -1;
    if (pa == ZVP_OPENGATE_AVCAM_PA_BASE && len <= sizeof(g_mock_og.oril_hdr)) {
        memcpy(out_buf, g_mock_og.oril_hdr, len);
        return 0;
    }
    uint32_t cnt = 0u;
    const zvp_opengate_site_t *sites = zvp_opengate_get_sites(&cnt);
    for (uint32_t i = 0u; i < cnt; i++) {
        if (pa == sites[i].pa && len == sites[i].len) {
            memcpy(out_buf, g_mock_og.site_buf[i], len);
            return 0;
        }
    }
    return -1;
}

static int mock_og_phys_write(uint32_t pa, const void *in_buf, size_t len)
{
    if (!in_buf) return -1;
    g_mock_og.write_calls++;
    uint32_t cnt = 0u;
    const zvp_opengate_site_t *sites = zvp_opengate_get_sites(&cnt);
    for (uint32_t i = 0u; i < cnt; i++) {
        if (pa == sites[i].pa && len == sites[i].len) {
            if (g_mock_og.fail_write_site == (int32_t)i) {
                return -1;
            }
            memcpy(g_mock_og.site_buf[i], in_buf, len);
            return 0;
        }
    }
    return -1;
}

static void test_opengate_32_modes_and_guards(void)
{
    uint32_t cnt = 0u;
    const zvp_opengate_site_t *sites = zvp_opengate_get_sites(&cnt);
    assert(sites != NULL && cnt == ZVP_OPENGATE_SITE_COUNT);
    for (uint32_t i = 0u; i < cnt; i++) {
        assert(sites[i].pa >= ZVP_OPENGATE_AVCAM_PA_BASE);
        assert(sites[i].len == 2u || sites[i].len == 4u);
        assert((sites[i].pa & (sites[i].len - 1u)) == 0u);
        assert((sites[i].pa >> 12) == ((sites[i].pa + sites[i].len - 1u) >> 12));
        assert(memcmp(sites[i].stock, sites[i].patched, sites[i].len) != 0);
    }

    mock_og_reset();
    zvp_opengate_platform_ops_t ops = {
        .phys_read = mock_og_phys_read,
        .phys_write = mock_og_phys_write
    };
    zvp_opengate_ctx_t ctx;
    zvp_opengate_init(&ctx, &ops);
    assert(!zvp_opengate_is_enabled(&ctx));

    /* 1. ORIL 头不匹配必须拒绝任何写入 */
    g_mock_og.oril_hdr[0xB8] ^= 0x11u;
    assert(zvp_opengate_set_mode(&ctx, ZVP_OPENGATE_MODE_51K_32) < 0);
    assert(ctx.last_err == ZVP_OPENGATE_ERR_ORIL_HDR);
    assert(g_mock_og.write_calls == 0u);
    mock_og_reset();

    /* 2. preflight 发现异常字节时必须零写入拒绝 */
    g_mock_og.site_buf[6][0] = 0xAAu;
    assert(zvp_opengate_set_mode(&ctx, ZVP_OPENGATE_MODE_2K_FULL_24P) < 0);
    assert(ctx.last_err == ZVP_OPENGATE_ERR_PREFLIGHT);
    assert(ctx.last_err_site == 6);
    assert(g_mock_og.write_calls == 0u);

    /* 3. 5.1K/4.1K 仅改 Group A (ExlHelper 4 位点) */
    mock_og_reset();
    assert(zvp_opengate_set_mode(&ctx, ZVP_OPENGATE_MODE_51K_32) == 0);
    assert(zvp_opengate_is_enabled(&ctx));
    assert(ctx.last_written == 4u);
    for (uint32_t i = 0u; i < cnt; i++) {
        const uint8_t *exp = (sites[i].group == ZVP_OPENGATE_GRP_EXL) ? sites[i].patched : sites[i].stock;
        assert(memcmp(g_mock_og.site_buf[i], exp, sites[i].len) == 0);
    }

    /* 4. 切换到全幅 2K 24p：追加写入 Mode 10 (13) + Timing (4) + Uncrop (20) + M10 Aspect (1) = 38 处变化 */
    assert(zvp_opengate_set_mode(&ctx, ZVP_OPENGATE_MODE_2K_FULL_24P) == 0);
    assert(ctx.mode == ZVP_OPENGATE_MODE_2K_FULL_24P);
    assert(ctx.last_written == 38u);
    for (uint32_t i = 0u; i < cnt; i++) {
        assert(memcmp(g_mock_og.site_buf[i], sites[i].patched, sites[i].len) == 0);
    }

    /* 5. 从 2K 24p 切至 2K 25/30p：仅恢复 Group C (4 处 Timing)，保持 Exl+Mode10+Uncrop+M10 Aspect */
    assert(zvp_opengate_set_mode(&ctx, ZVP_OPENGATE_MODE_2K_FULL_30P) == 0);
    assert(ctx.mode == ZVP_OPENGATE_MODE_2K_FULL_30P);
    assert(ctx.last_written == 4u);
    for (uint32_t i = 0u; i < cnt; i++) {
        const uint8_t *exp = (sites[i].group == ZVP_OPENGATE_GRP_TIMING24P) ? sites[i].stock : sites[i].patched;
        assert(memcmp(g_mock_og.site_buf[i], exp, sites[i].len) == 0);
    }

    /* 6. 从 2K 30p 切至 合并采样 24p：恢复 Exl(4) + M10 Aspect(1) 回 16:9，并开启 Timing24p(4) = 9 处 */
    assert(zvp_opengate_set_mode(&ctx, ZVP_OPENGATE_MODE_BINNING_24P) == 0);
    assert(ctx.mode == ZVP_OPENGATE_MODE_BINNING_24P);
    assert(ctx.last_written == 9u);
    for (uint32_t i = 0u; i < cnt; i++) {
        bool active = (sites[i].group == ZVP_OPENGATE_GRP_MODE10 ||
                       sites[i].group == ZVP_OPENGATE_GRP_TIMING24P ||
                       sites[i].group == ZVP_OPENGATE_GRP_UNCROP);
        const uint8_t *exp = active ? sites[i].patched : sites[i].stock;
        assert(memcmp(g_mock_og.site_buf[i], exp, sites[i].len) == 0);
    }

    /* 7. 从 合并采样 24p 切至 合并采样 25/30p：仅恢复 Timing24p(4)，其余保持 */
    assert(zvp_opengate_set_mode(&ctx, ZVP_OPENGATE_MODE_BINNING_30P) == 0);
    assert(ctx.mode == ZVP_OPENGATE_MODE_BINNING_30P);
    assert(ctx.last_written == 4u);
    for (uint32_t i = 0u; i < cnt; i++) {
        bool active = (sites[i].group == ZVP_OPENGATE_GRP_MODE10 ||
                       sites[i].group == ZVP_OPENGATE_GRP_UNCROP);
        const uint8_t *exp = active ? sites[i].patched : sites[i].stock;
        assert(memcmp(g_mock_og.site_buf[i], exp, sites[i].len) == 0);
    }

    /* 8. 从 OFF 直接开启 合并采样 24p (13+4+20 = 37 处)，并验证写失败精确回滚至前一个有效状态 (2K 30p) */
    assert(zvp_opengate_set_mode(&ctx, ZVP_OPENGATE_MODE_2K_FULL_30P) == 0);
    g_mock_og.fail_write_site = 18;
    assert(zvp_opengate_set_mode(&ctx, ZVP_OPENGATE_MODE_2K_FULL_24P) < 0);
    assert(ctx.last_err == ZVP_OPENGATE_ERR_WRITE_ROLLED);
    assert(ctx.last_err_site == 18);
    assert(ctx.mode == ZVP_OPENGATE_MODE_2K_FULL_30P);
    for (uint32_t i = 0u; i < cnt; i++) {
        const uint8_t *exp = (sites[i].group == ZVP_OPENGATE_GRP_TIMING24P) ? sites[i].stock : sites[i].patched;
        assert(memcmp(g_mock_og.site_buf[i], exp, sites[i].len) == 0);
    }

    /* 9. shutdown 完整还原所有 42 个位点回原厂 16:9，且写失败时返回负值 */
    g_mock_og.fail_write_site = -1;
    assert(zvp_opengate_shutdown(&ctx) == 0);
    assert(!zvp_opengate_is_enabled(&ctx));
    assert(ctx.last_err == ZVP_OPENGATE_ERR_NONE);
    assert(ctx.last_written == 38u);
    for (uint32_t i = 0u; i < cnt; i++) {
        assert(memcmp(g_mock_og.site_buf[i], sites[i].stock, sites[i].len) == 0);
    }

    assert(zvp_opengate_set_mode(&ctx, ZVP_OPENGATE_MODE_BINNING_24P) == 0);
    assert(ctx.last_written == 37u);
    assert(zvp_opengate_shutdown(&ctx) == 0);
    assert(ctx.last_written == 37u);

    assert(zvp_opengate_set_mode(&ctx, ZVP_OPENGATE_MODE_51K_32) == 0);
    g_mock_og.fail_write_site = 1;
    assert(zvp_opengate_shutdown(&ctx) < 0);
    assert(ctx.last_err == ZVP_OPENGATE_ERR_WRITE_ROLLED);
    g_mock_og.fail_write_site = -1;
    assert(zvp_opengate_shutdown(&ctx) == 0);
}

static void test_lut_favorites_and_v3_migration(void)
{
    reset_mock_lut_hw_and_disk();
    zvp_lut_platform_ops_t ops;
    init_default_lut_ops(&ops);

    zvp_lut_ctx_t ctx;
    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(ctx.num_slots > 12u);
    assert(zvp_lut_favorite_count(&ctx) == 0u);
    assert(!zvp_lut_is_favorite(&ctx, 0u));
    assert(!zvp_lut_is_favorite(&ctx, ctx.num_slots));

    bool fav_out = false;
    assert(zvp_lut_toggle_favorite(&ctx, 0u, &fav_out) == -EINVAL);
    assert(zvp_lut_toggle_favorite(&ctx, ctx.num_slots, &fav_out) == -EINVAL);

    /* 1. 收藏两款滤镜并落盘 v4 配置 */
    assert(zvp_lut_toggle_favorite(&ctx, 3u, &fav_out) == 0 && fav_out);
    assert(zvp_lut_toggle_favorite(&ctx, 10u, &fav_out) == 0 && fav_out);
    assert(zvp_lut_is_favorite(&ctx, 3u) && zvp_lut_is_favorite(&ctx, 10u));
    assert(!zvp_lut_is_favorite(&ctx, 4u));
    assert(zvp_lut_favorite_count(&ctx) == 2u);
    assert(g_mock_lut_cfg_disk_len == sizeof(zvp_lut_cfg_disk_t));

    /* 2. 重载后收藏状态精准恢复 */
    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(zvp_lut_favorite_count(&ctx) == 2u);
    assert(zvp_lut_is_favorite(&ctx, 3u) && zvp_lut_is_favorite(&ctx, 10u));

    /* 3. 取消收藏并再次验证持久化 */
    assert(zvp_lut_toggle_favorite(&ctx, 3u, &fav_out) == 0 && !fav_out);
    assert(zvp_lut_favorite_count(&ctx) == 1u);
    assert(!zvp_lut_is_favorite(&ctx, 3u) && zvp_lut_is_favorite(&ctx, 10u));

    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(zvp_lut_favorite_count(&ctx) == 1u);
    assert(zvp_lut_is_favorite(&ctx, 10u));

    /* 4. 兼容读取旧版 v3 配置文件并无缝迁移到 v4 */
    zvp_lut_cfg_disk_v3_t v3;
    memset(&v3, 0, sizeof(v3));
    v3.magic = ZVP_LUT_CFG_MAGIC;
    v3.version = ZVP_LUT_CFG_VERSION_V3;
    memcpy(v3.selected_id, ctx.look_ids[5], ZVP_LUT_ID_BYTES);
    memcpy(v3.looks[0].id, ctx.look_ids[5], ZVP_LUT_ID_BYTES);
    v3.looks[0].adjust = ctx.default_adjust[5];
    v3.sharpness[0] = 2;
    v3.grain[0] = 3u;
    v3.soft[0] = 1u;
    v3.crc32 = zvp_lut_crc32(&v3, sizeof(v3) - sizeof(v3.crc32));
    memcpy(g_mock_lut_cfg_disk, &v3, sizeof(v3));
    g_mock_lut_cfg_disk_len = sizeof(v3);

    zvp_lut_init(&ctx, &ops);
    assert(zvp_lut_boot_activate(&ctx) == 0);
    assert(ctx.active_sel == 5u);
    assert(ctx.sharpness[5] == 2 && ctx.grain[5] == 3u && ctx.soft[5] == 1u);
    assert(zvp_lut_favorite_count(&ctx) == 0u);

    /* 5. 安全复位应彻底清空收藏 */
    assert(zvp_lut_toggle_favorite(&ctx, 5u, &fav_out) == 0 && fav_out);
    assert(zvp_lut_favorite_count(&ctx) == 1u);
    assert(zvp_lut_full_reset(&ctx) == 0);
    assert(zvp_lut_favorite_count(&ctx) == 0u);
    assert(!zvp_lut_is_favorite(&ctx, 5u));
}

int main(void)
{
    test_gate_logic();
    test_wifi5g_cn_lazy_patch_and_recovery();
    test_wifi5g_byte_mismatch_guard();
    test_wifi5g_dirty_backup_self_heal();
    test_input_c1_and_flip();
    test_mini_widget_touch_isolation();
    test_sound_wav_and_f0_conversion();
    test_full_recovery_callback();
    test_boot_guard_and_backup_rollback();
    test_aspect_ratio_layout_and_state();
    test_craw_logic();
    test_craw_drainer_and_audio_ring();
    test_lut_core_and_bundle();
    test_lut_param_bounds_and_set_value();
    test_lut_grain_soft_and_v2_migration();
    test_lut_favorites_and_v3_migration();
    test_lut_dyn_chroma_compensation();
    test_menu_touch_logic();
    test_color_cal_logic();
    test_color_cal_source_templates();
    test_color_cal_multi_brightness();
    test_shutter_burst_exposure_logic();
    test_palette_and_multi_float_touch();
    test_fn_long_press_palette_and_short_replay();
    test_full_reset_completeness();
    test_zoom_lever_remap();
    test_hires_49k_oversample_and_guards();
    test_opengate_32_modes_and_guards();
    printf("[通过] zvp 全部核心逻辑单元测试通过！\n");
    return 0;
}
