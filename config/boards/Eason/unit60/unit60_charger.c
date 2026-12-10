/*
 * Copyright (c) 2025 Eason
 *
 * SPDX-License-Identifier: MIT
 *
 * unit60 电源/充电指示（WS2812 单灯，与 zmk-rgbled-widget 共享）
 *
 * 指示逻辑（2026-12-10 版）:
 *
 *   1. 插 USB（充电 或 纯有线模式）:
 *        红灯 1Hz 闪 5 次（亮500ms/灭500ms，共 5 秒）→ 熄灭
 *   2. 插着 USB 且电量 >= 95%:
 *        绿灯常亮（表示已充满）
 *   3. 拔 USB:
 *        立即熄灭
 *   4. 电池供电:
 *        charger 不写灯。低电量（<=20%）红灯常亮由 rgbled_widget 负责。
 *
 * 说明:
 *   - "充满"判定改为软件电量 95%，不再依赖 BQ24075 的 CHG 引脚。
 *     原因：CHG 拉高只能说明充到 4.2V 终止点，和 UI 上"95%"不一致，
 *     且 BQ24075 在涓流/再充阶段 CHG 会反复抖动。
 *   - CHG 引脚（P1.13）仍保留硬件定义，但不再参与判定。
 *
 * 轮询周期 100ms（1 tick = 100ms）
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/drivers/led_strip.h>
#include <zephyr/logging/log.h>
#include <zmk/usb.h>
#include <zmk/battery.h>

LOG_MODULE_REGISTER(unit60_charger, LOG_LEVEL_INF);

/* ---- WS2812 LED strip (alias status-ws2812 in overlay) ---- */
#define LED_STRIP_NODE DT_ALIAS(status_ws2812)
static const struct device *led_strip;

/* ---- 状态机 ---- */
enum charger_state {
	STATE_IDLE,          /* 不写灯，widget 控制 */
	STATE_PLUGIN_BLINK,  /* 插线提示：红灯 1Hz x 5 次 */
	STATE_FULL_GREEN,    /* 已充满：绿灯常亮 */
};

static enum charger_state current_state = STATE_IDLE;
static int state_ticks = 0;
static bool prev_usb_powered = false;
static bool initialized = false;

/* 时间常数（单位 100ms） */
#define DURATION_PLUGIN_TICKS  50   /* 5.0s = 1Hz x 5 次 */
#define BLINK_HALF_TICKS       5    /* 500ms 亮 / 500ms 灭 */
#define FULL_THRESHOLD         95   /* 电量 >= 95% 视为充满 */

static void set_led_color(uint8_t r, uint8_t g, uint8_t b)
{
	if (!device_is_ready(led_strip)) {
		return;
	}
	struct led_rgb pixel = { .r = r, .g = g, .b = b };

	led_strip_update_rgb(led_strip, &pixel, 1);
}

static void led_off(void)
{
	set_led_color(0, 0, 0);
}

static void go_idle(void)
{
	current_state = STATE_IDLE;
	state_ticks = 0;
}

static void charger_work_handler(struct k_work *work)
{
	if (!initialized) {
		return;
	}

	bool usb_powered = zmk_usb_is_powered();
	uint8_t soc = zmk_battery_state_of_charge();

	/* ---- 插线事件：红灯 1Hz 闪 5 次 ---- */
	if (usb_powered && !prev_usb_powered) {
		LOG_INF("USB plugged in (soc=%d%%), red blink 1Hz x5", soc);
		current_state = STATE_PLUGIN_BLINK;
		state_ticks = 0;
	}

	/* ---- 拔线事件：立即灭 ---- */
	if (!usb_powered && prev_usb_powered) {
		LOG_INF("USB unplugged, LED off");
		led_off();
		go_idle();
	}

	prev_usb_powered = usb_powered;

	switch (current_state) {
	case STATE_PLUGIN_BLINK:
		if ((state_ticks % (BLINK_HALF_TICKS * 2)) < BLINK_HALF_TICKS) {
			set_led_color(255, 0, 0); /* 红 */
		} else {
			led_off();
		}
		state_ticks++;
		if (state_ticks >= DURATION_PLUGIN_TICKS) {
			/* 5 次闪完：充满则转绿灯常亮，否则熄灭 */
			if (usb_powered && soc >= FULL_THRESHOLD) {
				LOG_INF("Plug-in done, soc %d%% >= %d%%, green solid",
					soc, FULL_THRESHOLD);
				current_state = STATE_FULL_GREEN;
				state_ticks = 0;
				set_led_color(0, 200, 0);
			} else {
				LOG_INF("Plug-in done, LED off (soc=%d%%)", soc);
				led_off();
				go_idle();
			}
		}
		break;

	case STATE_FULL_GREEN:
		/* 充电期间电量跌破 95%（或拔线）→ 熄灯 */
		if (!usb_powered || soc < FULL_THRESHOLD) {
			LOG_INF("Not full anymore (usb=%d, soc=%d%%), LED off", usb_powered, soc);
			led_off();
			go_idle();
		}
		break;

	case STATE_IDLE:
	default:
		/* 插着线且电量到达 95% → 绿灯常亮（可能在充电过程中才涨到 95%） */
		if (usb_powered && soc >= FULL_THRESHOLD) {
			LOG_INF("soc %d%% >= %d%%, green solid", soc, FULL_THRESHOLD);
			current_state = STATE_FULL_GREEN;
			state_ticks = 0;
			set_led_color(0, 200, 0);
		}
		break;
	}
}

K_WORK_DEFINE(charger_work, charger_work_handler);

static void charger_timer_handler(struct k_timer *timer)
{
	k_work_submit(&charger_work);
}

K_TIMER_DEFINE(charger_timer, charger_timer_handler, NULL);

static int unit60_charger_init(void)
{
	led_strip = DEVICE_DT_GET(LED_STRIP_NODE);
	if (!device_is_ready(led_strip)) {
		LOG_ERR("LED strip (status-ws2812) not ready");
		return -ENODEV;
	}

	initialized = true;

	/* 首次 500ms 后开始，之后每 100ms 一次 */
	k_timer_start(&charger_timer, K_MSEC(500), K_MSEC(100));

	LOG_INF("unit60 power indicator initialized (plug-in red 1Hz x5, full >=%d%% green solid)",
		FULL_THRESHOLD);
	return 0;
}

SYS_INIT(unit60_charger_init, APPLICATION, 90);