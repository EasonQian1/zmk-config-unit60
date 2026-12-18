/*
 * unit60 蓝牙开机校正 + 切通道定向广播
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
 *
 * 4) 切通道定向广播（UNIT60_BT_DIRECTED_ADV）
 *    ZMK 原版切通道只发无定向广播，主机来不来连全看它心情。这里在切到“已绑定但没连上”
 *    的通道时，改成对目标地址发定向广播 30 秒：
 *      - 目标地址是可解析随机地址（RPA）时直接跳过，因为配对时记下的地址早就轮换掉了，
 *        点名必然点空；
 *      - 30 秒内没连上就回退成 ZMK 原来的无定向广播，不影响其他设备搜索。
 *    ZMK 的 advertising_status 是 ble.c 里的 static 变量，动不了。这里的做法是借
 *    zmk_ble_set_device_name() 把它的状态刷成 ZMK_ADV_NONE（该函数先置状态再判返回值），
 *    然后自己 bt_le_adv_stop() + 定向广播接管；回退时连调两次 set_device_name，
 *    第一次可能因 -EALREADY 早退但状态已置 NONE，第二次一定走 update_advertising() 重启。
 */

#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/addr.h>
#include <zephyr/logging/log.h>
#include <stdio.h>
#include <string.h>

#include <zmk/ble.h>
#include <zmk/event_manager.h>
#include <zmk/events/ble_active_profile_changed.h>

LOG_MODULE_REGISTER(unit60_bt, CONFIG_ZMK_LOG_LEVEL);

#define STALE_PROFILE_KEY_MAX 8

/* 1 = 切通道对目标发定向广播；0 = 保持 ZMK 原样（只发无定向广播） */
#define UNIT60_BT_DIRECTED_ADV 1
#define UNIT60_BT_DIRECTED_ADV_TIMEOUT_MS 30000

static bool directed_active;
static struct k_work_delayable directed_timeout_work;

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

/* 借 ZMK 自己的入口，把它的 advertising_status 刷成 ZMK_ADV_NONE 并重启无定向广播 */
static void resume_undirected(void) {
    char buf[CONFIG_BT_DEVICE_NAME_MAX + 1];
    const char *want = CONFIG_ZMK_KEYBOARD_NAME;

    directed_active = false;

    /* 先把我们起的定向广播停掉（没在跑也无所谓） */
    bt_le_adv_stop();

    strncpy(buf, want, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    /* 第一次：ZMK 状态多半还停在 ADV_CONN，它内部 bt_le_adv_stop() 会返回 -EALREADY，
     * 但函数已经把状态置成 NONE 了，广播不会重启 */
    zmk_ble_set_device_name(buf);
    /* 第二次：状态是 NONE，这一次会真正走 update_advertising() 重启广播 */
    zmk_ble_set_device_name(buf);
}

static void directed_timeout(struct k_work *work) {
    if (directed_active) {
        LOG_INF("directed adv timeout, back to undirected");
        resume_undirected();
    }
}

static void start_directed(const bt_addr_le_t *peer) {
    char addr_str[BT_ADDR_LE_STR_LEN];
    char buf[CONFIG_BT_DEVICE_NAME_MAX + 1];
    const char *want = CONFIG_ZMK_KEYBOARD_NAME;
    int err;

    bt_addr_le_to_str(peer, addr_str, sizeof(addr_str));

    /* 先让 ZMK 把它那套广播状态走一遍，状态落到 ADV_CONN */
    strncpy(buf, want, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    zmk_ble_set_device_name(buf);

    /* 再真正停掉，改发定向广播（定向广播没有 payload，ad 必须传 NULL） */
    bt_le_adv_stop();
    err = bt_le_adv_start(BT_LE_ADV_CONN_DIR_LOW_DUTY(peer), NULL, 0, NULL, 0);
    if (err) {
        LOG_WRN("directed adv to %s failed (%d), fallback", addr_str, err);
        resume_undirected();
        return;
    }

    directed_active = true;
    k_work_reschedule(&directed_timeout_work, K_MSEC(UNIT60_BT_DIRECTED_ADV_TIMEOUT_MS));
    LOG_INF("directed adv to %s, up to %d ms", addr_str, UNIT60_BT_DIRECTED_ADV_TIMEOUT_MS);
}

static int unit60_profile_changed(const zmk_event_t *eh) {
    const struct zmk_ble_active_profile_changed *ev = as_zmk_ble_active_profile_changed(eh);
    bt_addr_le_t *peer;

    if (!ev) {
        return 0;
    }

    /* 通道空、已连上、或地址是随机地址：都不点名，回到通用广播 */
    peer = zmk_ble_profile_address(ev->index);
    if (ev->index >= ZMK_BLE_PROFILE_COUNT || !peer || zmk_ble_active_profile_is_open() ||
        zmk_ble_profile_is_connected(ev->index) || bt_addr_le_is_rpa(peer)) {
        if (directed_active) {
            resume_undirected();
        }
        return 0;
    }

    start_directed(peer);
    return 0;
}

ZMK_LISTENER(unit60_bt, unit60_profile_changed);
ZMK_SUBSCRIPTION(unit60_bt, zmk_ble_active_profile_changed);

static void unit60_connected(struct bt_conn *conn, uint8_t err) {
    if (!err && directed_active) {
        directed_active = false;
        k_work_cancel_delayable(&directed_timeout_work);
        LOG_INF("connected, directed adv done");
    }
}

static struct bt_conn_cb unit60_conn_cb = {
    .connected = unit60_connected,
};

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

#if UNIT60_BT_DIRECTED_ADV
    k_work_init_delayable(&directed_timeout_work, directed_timeout);
    bt_conn_cb_register(&unit60_conn_cb);
#endif

    /* main() 里的 settings_load() 在 main 线程、所有 SYS_INIT 之后才跑 */
    k_work_schedule(&fixup_after_load_work, K_MSEC(500));
#endif
    return 0;
}

SYS_INIT(unit60_bt_startup_fixup, APPLICATION, 99);
