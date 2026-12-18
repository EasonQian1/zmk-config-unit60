/*
 * unit60 蓝牙开机校正
 *
 * 1) 广播名
 *    开了 CONFIG_BT_SETTINGS 之后，bt_set_name() 的结果会落进 NVS 的 bt/name。
 *    Zephyr 只在 bt_dev.name 为空时才拿 CONFIG_BT_DEVICE_NAME 兜底
 *    （settings.c commit_settings: if (bt_dev.name[0] == '\0')），所以首版固件写进去的名字
 *    会被一直钉住，之后改 CONFIG_ZMK_KEYBOARD_NAME 重新编译也不会生效。
 *    这里在 settings_load() 之前把 NVS 里那一条改写成编译期的名字，main() 再读就是新值。
 *
 * 2) 越界的旧 profile 键
 *    settings_nvs 的加载循环是 `if (ret) break;`：任何一个 handler 返回非 0，
 *    后面所有键都不再加载。ZMK 的 ble handler 见到 index >= ZMK_BLE_PROFILE_COUNT 的
 *    ble/profiles/N 会返回 -EINVAL，于是同一次开机里 active_profile、profiles/0..2、
 *    甚至 bt/name 都可能被跳过。这里在加载前把 3..7 号残留键删掉。
 *
 * 3) 活动通道
 *    ZMK 读 ble/active_profile 只校验长度、不校验范围。落在 0..2 之外时
 *    is_open()/is_connected() 全走越界分支返回 false，raise_profile_changed_event()
 *    还会拿 &profiles[idx] 越界读。这一项必须等 settings_load() 之后才能判断，
 *    所以放到延迟 500ms 的 work 里跑。
 */

#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/logging/log.h>
#include <stdio.h>
#include <string.h>

#include <zmk/ble.h>

LOG_MODULE_REGISTER(unit60_bt, CONFIG_ZMK_LOG_LEVEL);

#define STALE_PROFILE_KEY_MAX 8

static void drop_stale_profile_keys(void) {
    for (int i = ZMK_BLE_PROFILE_COUNT; i < STALE_PROFILE_KEY_MAX; i++) {
        char key[24];
        snprintf(key, sizeof(key), "ble/profiles/%d", i);
        int err = settings_delete(key);
        if (err == 0) {
            LOG_WRN("dropped stale setting %s", key);
        }
    }
}

static int sync_device_name(void) {
    const char *want = CONFIG_ZMK_KEYBOARD_NAME;
    const char *cur = bt_get_name();

    if (cur && strcmp(cur, want) == 0) {
        return 0;
    }

    char buf[CONFIG_BT_DEVICE_NAME_MAX + 1];
    strncpy(buf, want, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    int err = zmk_ble_set_device_name(buf);
    LOG_INF("bt name \"%s\" -> \"%s\" (err %d)", cur ? cur : "", buf, err);
    return err;
}

static void fixup_after_load(struct k_work *work) {
    int idx = zmk_ble_active_profile_index();
    if (idx < 0 || idx >= ZMK_BLE_PROFILE_COUNT) {
        LOG_WRN("active profile %d out of range (count %d), reset to 0", idx,
                ZMK_BLE_PROFILE_COUNT);
        zmk_ble_prof_select(0);
    }

    /* settings_load() 有可能把旧名字又读回来，这里再对一次并重启广播 */
    sync_device_name();
}

static K_WORK_DELAYABLE_DEFINE(fixup_after_load_work, fixup_after_load);

static int unit60_bt_startup_fixup(void) {
#if IS_ENABLED(CONFIG_ZMK_BLE)
    /* 此时 bt_enable() 已经在 ZMK_BLE_INIT_PRIORITY=50 跑过，settings 后端可用 */
    drop_stale_profile_keys();
    sync_device_name();
    /* main() 里的 settings_load() 在 main 线程、所有 SYS_INIT 之后才跑 */
    k_work_schedule(&fixup_after_load_work, K_MSEC(500));
#endif
    return 0;
}

SYS_INIT(unit60_bt_startup_fixup, APPLICATION, 99);
