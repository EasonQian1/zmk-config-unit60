/*
 * Copyright (c) 2025 Eason
 *
 * SPDX-License-Identifier: MIT
 *
 * unit60 充满电提示（WS2812 背景色，可被其它指示覆盖）
 *
 * 需求：
 *   插着 USB 且电量 >= 90%   → 绿灯常亮
 *   Caps / FN / 蓝牙来指示   → 可以盖掉绿灯
 *   它们结束后              → 绿灯自动回来，继续常亮
 *   拔线 / 电量掉到 90% 以下 → 绿灯熄灭
 *
 * 实现方式：
 *   不自己写 SPI，也不抢 LED，只把"绿色"登记成 widget 的背景色
 *   （STATUS_BACKGROUND，优先级 PRIORITY_AMBIENT = 最低）。
 *   覆盖与恢复全部交给 widget 的状态机：
 *     - 覆盖：Caps(1) / 蓝牙(2) / 层(3) 的优先级都高于背景(5)
 *     - 恢复：它们结束时调用 unit60_led_refresh_base()，背景被重新铺回
 *
 * 与 charger 的关系：
 *   插线红闪那 5 秒 charger 独占灯，此时 set_status_led 返回 -EBUSY，
 *   绿灯不显示；红闪结束 charger 调 unit60_led_refresh_base()，
 *   绿灯才铺上去。所以"插线 → 红闪 5 次 → 转绿常亮"是自然衔接的。
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zmk/usb.h>
#include <zmk/battery.h>
#include <zmk/event_manager.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk_rgbled_widget/widget.h>

LOG_MODULE_REGISTER(unit60_full_charge, LOG_LEVEL_INF);

#define CHARGE_GREEN_IDX  CONFIG_RGBLED_WIDGET_BATTERY_COLOR_FULL /* 2 = green */
#define CHARGE_FULL_LEVEL CONFIG_RGBLED_WIDGET_BATTERY_LEVEL_FULL /* 90 */

static bool initialized;
static uint8_t applied_color;

static void charge_green_evaluate(void)
{
	if (!initialized) {
		return;
	}

	bool usb = zmk_usb_is_powered();
	uint8_t soc = zmk_battery_state_of_charge();

	/* 只有"插着线并且真的满了"才亮绿。
	 * soc == 0 表示读不到（纯有线 / 没装电池），不亮绿：
	 * 绿灯的含义是"满电"，不是"在供电"。 */
	bool want_green = usb && soc > 0 && soc >= CHARGE_FULL_LEVEL;
	uint8_t target = want_green ? CHARGE_GREEN_IDX : 0;

	if (target != applied_color) {
		applied_color = target;
		LOG_INF("Full-charge green %s (usb=%d, soc=%d%%)", want_green ? "ON" : "OFF", usb,
			soc);
	}

	/* 即使状态没变也刷一次：可能刚被 Caps / 蓝牙盖住，现在它们结束了 */
	unit60_led_set_background(target);
}

static int full_charge_event_cb(const zmk_event_t *eh)
{
	charge_green_evaluate();
	return 0;
}

ZMK_LISTENER(unit60_full_charge, full_charge_event_cb);
ZMK_SUBSCRIPTION(unit60_full_charge, zmk_battery_state_changed);
ZMK_SUBSCRIPTION(unit60_full_charge, zmk_usb_conn_state_changed);

static void startup_work_cb(struct k_work *work)
{
	charge_green_evaluate();
}

static K_WORK_DELAYABLE_DEFINE(startup_work, startup_work_cb);

static int unit60_full_charge_init(void)
{
	initialized = true;

	/* 上电时可能已经插着线且满电，延迟 1s 等 USB / 电量计就绪后算一次 */
	k_work_schedule(&startup_work, K_SECONDS(1));
	return 0;
}

SYS_INIT(unit60_full_charge_init, APPLICATION, 95);