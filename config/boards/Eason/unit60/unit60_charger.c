/*
 * Copyright (c) 2025 Eason
 *
 * SPDX-License-Identifier: MIT
 *
 * unit60 电源/充电指示（WS2812 单灯，与 zmk-rgbled-widget 共享）
 *
 * 指示逻辑（2026-12-11 版）:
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
 * 与 widget 的仲裁:
 *   unit60_charger_led_owned() 返回 true 时（红闪窗口 / 绿灯常亮），
 *   widget 的 set_status_led() 直接返回 -EBUSY 不抢灯，
 *   同时 widget 不会关断 WS2812 外部电源。
 *
 * WS2812 供电由 ext-power（P0.30）控制，widget 在空闲/黑屏 15s 后会关断。
 * 所以每次点亮前都要确保 ext_power 打开；掉电重上电后灯带数据已丢，
 * 必须重发一帧颜色，否则会黑着。
 *
 * 写 SPI 与 widget 共用 ws2812_mutex；写完还要让 widget 的帧缓存失效，
 * 否则 widget 会误判"灯已经是目标色"而跳过刷新，灯就卡在错的颜色上。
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
#include <drivers/ext_power.h>

LOG_MODULE_REGISTER(unit60_charger, LOG_LEVEL_INF);

/* ---- WS2812 LED strip (alias status-ws2812 in overlay) ---- */
#define LED_STRIP_NODE DT_ALIAS(status_ws2812)
static const struct device *led_strip;

/* ---- WS2812 供电开关（overlay 的 ext-power 节点，P0.30） ---- */
static const struct device *ext_power_dev;

/* 与 rgbled_widget 共享的互斥锁与帧缓存失效接口 */
extern struct k_mutex ws2812_mutex;
extern void ws2812_invalidate_strip_cache(void);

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

/* 上一帧写出的颜色，用于去重（避免每 100ms 重复发 SPI） */
static bool last_valid;
static uint8_t last_r, last_g, last_b;

/* 时间常数（单位 100ms） */
#define DURATION_PLUGIN_TICKS  50   /* 5.0s = 1Hz x 5 次 */
#define BLINK_HALF_TICKS       5    /* 500ms 亮 / 500ms 灭 */
#define FULL_THRESHOLD         95   /* 电量 >= 95% 视为充满 */
#define EXT_POWER_SETTLE_MS    10   /* 上电后等待 WS2812 稳定 */

/**
 * 确保 WS2812 供电打开。
 *
 * @return true 表示刚刚从上电状态恢复，调用方必须重发一帧颜色
 */
static bool ensure_ext_power(void)
{
	if (!ext_power_dev || !device_is_ready(ext_power_dev)) {
		return false;
	}

	int state = ext_power_get(ext_power_dev);
	if (state > 0) {
		return false;
	}

	int ret = ext_power_enable(ext_power_dev);
	if (ret < 0) {
		LOG_ERR("ext_power enable failed (%d)", ret);
		return false;
	}

	k_msleep(EXT_POWER_SETTLE_MS);
	LOG_INF("ext_power ON (charger)");
	return true;
}

static void write_led(uint8_t r, uint8_t g, uint8_t b)
{
	if (!device_is_ready(led_strip)) {
		return;
	}

	struct led_rgb pixel = { .r = r, .g = g, .b = b };

	k_mutex_lock(&ws2812_mutex, K_FOREVER);
	led_strip_update_rgb(led_strip, &pixel, 1);
	k_mutex_unlock(&ws2812_mutex);

	/* widget 用 transmitted_colors 判重，直写后必须让它失效 */
	ws2812_invalidate_strip_cache();
}

static void apply_color(uint8_t r, uint8_t g, uint8_t b)
{
	last_r = r;
	last_g = g;
	last_b = b;
	last_valid = true;
	write_led(r, g, b);
}

static void go_idle(void)
{
	current_state = STATE_IDLE;
	state_ticks = 0;
	apply_color(0, 0, 0);
}

/**
 * charger 是否正在独占 LED。
 * widget 在 true 期间不写灯，也不关断 WS2812 供电。
 */
bool unit60_charger_led_owned(void)
{
	return prev_usb_powered && current_state != STATE_IDLE;
}

static void charger_work_handler(struct k_work *work)
{
	if (!initialized) {
		return;
	}

	bool usb_powered = zmk_usb_is_powered();
	uint8_t soc = zmk_battery_state_of_charge();
	uint8_t r = 0, g = 0, b = 0;

	/* ---- 插线事件：红灯 1Hz 闪 5 次 ---- */
	if (usb_powered && !prev_usb_powered) {
		LOG_INF("USB plugged in (soc=%d%%), red blink 1Hz x5", soc);
		current_state = STATE_PLUGIN_BLINK;
		state_ticks = 0;
	}

	/* ---- 拔线事件：立即灭 ---- */
	if (!usb_powered && prev_usb_powered) {
		LOG_INF("USB unplugged, LED off");
		go_idle();
	}

	prev_usb_powered = usb_powered;

	switch (current_state) {
	case STATE_PLUGIN_BLINK:
		if ((state_ticks % (BLINK_HALF_TICKS * 2)) < BLINK_HALF_TICKS) {
			r = 255; /* 红 */
		}
		state_ticks++;
		if (state_ticks >= DURATION_PLUGIN_TICKS) {
			/* 5 次闪完：充满则转绿灯常亮，否则熄灭 */
			if (usb_powered && soc >= FULL_THRESHOLD) {
				LOG_INF("Plug-in done, soc %d%% >= %d%%, green solid",
					soc, FULL_THRESHOLD);
				current_state = STATE_FULL_GREEN;
				state_ticks = 0;
				g = 200;
			} else {
				LOG_INF("Plug-in done, LED off (soc=%d%%)", soc);
				go_idle();
			}
		}
		break;

	case STATE_FULL_GREEN:
		/* 拔线或电量跌破 95% → 熄灯交还 widget */
		if (!usb_powered || soc < FULL_THRESHOLD) {
			LOG_INF("Not full anymore (usb=%d, soc=%d%%), LED off",
				usb_powered, soc);
			go_idle();
		} else {
			g = 200;
		}
		break;

	case STATE_IDLE:
	default:
		/* 插着线且电量涨到 95% → 绿灯常亮 */
		if (usb_powered && soc >= FULL_THRESHOLD) {
			LOG_INF("soc %d%% >= %d%%, green solid", soc, FULL_THRESHOLD);
			current_state = STATE_FULL_GREEN;
			state_ticks = 0;
			g = 200;
		}
		break;
	}

	if (current_state == STATE_IDLE) {
		return; /* 灯归 widget */
	}

	/* 需要点亮时确保供电；刚恢复供电则强制重发颜色 */
	if ((r | g | b) != 0 && ensure_ext_power()) {
		last_valid = false;
	}

	if (!last_valid || r != last_r || g != last_g || b != last_b) {
		apply_color(r, g, b);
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

	ext_power_dev = DEVICE_DT_GET_OR_NULL(
		DT_COMPAT_GET_ANY_STATUS_OKAY(zmk_ext_power_generic));
	if (!ext_power_dev || !device_is_ready(ext_power_dev)) {
		LOG_WRN("ext_power unavailable, LED may stay dark after idle power-off");
		ext_power_dev = NULL;
	}

	initialized = true;

	/* 首次 500ms 后开始，之后每 100ms 一次 */
	k_timer_start(&charger_timer, K_MSEC(500), K_MSEC(100));

	LOG_INF("unit60 power indicator initialized (plug-in red 1Hz x5, full >=%d%% green solid)",
		FULL_THRESHOLD);
	return 0;
}

SYS_INIT(unit60_charger_init, APPLICATION, 90);