/*
 * unit60 蓝牙开机校正
 *
 * 1) 广播名
 *    开了 CONFIG_BT_SETTINGS 之后，Zephyr 会把 bt_set_name() 的结果写进 NVS（键名 bt/name），
 *    下次开机会先读这个旧值、盖掉编译期的 CONFIG_BT_DEVICE_NAME。板子不需要运行时改名，
 *    所以这里开机对一次：名字跟编译期不一致就改回来，顺手重启一次广播，让 AD 里带新名字。
 *
 * 2) 活动通道
 *    ZMK 从 settings 读 active_profile 是不校验范围的。以前烧过 profile 数更多的固件、
 *    或者 NVS 里留了脏值，开机后 active_profile 会落在 0..2 之外，
 *    is_open()/is_connected() 全部走 "index 越界" 的 false 分支，按 Fn+Q/W/E 看着就像没反应。
 *    这里开机夹回通道 1。
 */

#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/logging/log.h>
#include <string.h>

#include <zmk/ble.h>

LOG_MODULE_REGISTER(unit60_bt, CONFIG_ZMK_LOG_LEVEL);

static int unit60_bt_startup_fixup(void) {
#if IS_ENABLED(CONFIG_ZMK_BLE)
    const char *want = CONFIG_ZMK_KEYBOARD_NAME;
    const char *cur = bt_get_name();

    if (!cur || strcmp(cur, want) != 0) {
        char buf[CONFIG_BT_DEVICE_NAME_MAX + 1];
        strncpy(buf, want, sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';
        int err = zmk_ble_set_device_name(buf);
        LOG_INF("bt name -> %s (err %d)", buf, err);
    }

    int idx = zmk_ble_active_profile_index();
    if (idx < 0 || idx >= ZMK_BLE_PROFILE_COUNT) {
        LOG_WRN("active profile %d out of range (count %d), reset to 0", idx,
                ZMK_BLE_PROFILE_COUNT);
        zmk_ble_prof_select(0);
    }
#endif
    return 0;
}

/* APPLICATION 层里排在 zmk_main(90) 之后：那时 settings_load() 和广播都已经跑完了 */
SYS_INIT(unit60_bt_startup_fixup, APPLICATION, 99);
