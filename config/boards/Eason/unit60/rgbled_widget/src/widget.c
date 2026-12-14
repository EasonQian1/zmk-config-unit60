#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <errno.h>
#include <limits.h>
#include <string.h>

#include <zmk/battery.h>
#include <zmk/ble.h>
#include <zmk/endpoints.h>
#include <zmk/usb.h>
#include <zmk/hid_indicators.h>
#include <zmk/events/battery_state_changed.h>
#include <zmk/events/ble_active_profile_changed.h>
#include <zmk/events/usb_conn_state_changed.h>
#include <zmk/events/endpoint_changed.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/events/split_peripheral_status_changed.h>
#include <zmk/events/activity_state_changed.h>
#include <zmk/events/hid_indicators_changed.h>
#include <zmk/keymap.h>
#include <zmk/split/bluetooth/peripheral.h>

#if __has_include(<zmk/split/central.h>)
#include <zmk/split/central.h>
#else
#include <zmk/split/bluetooth/central.h>
#endif

#include <zephyr/logging/log.h>

#include <zmk_rgbled_widget/widget.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

// External power control for WS2812 strip (optional, depending on hardware setup)
#include <drivers/ext_power.h>

#ifndef CONFIG_RGBLED_WIDGET_EXT_POWER_TIMEOUT_MS
#define CONFIG_RGBLED_WIDGET_EXT_POWER_TIMEOUT_MS 15000 
#endif
#ifndef CONFIG_RGBLED_WIDGET_EXT_POWER_SETTLE_MS
#define CONFIG_RGBLED_WIDGET_EXT_POWER_SETTLE_MS 10
#endif
#ifndef CONFIG_RGBLED_WIDGET_ANIMATION_TICK_MS
#define CONFIG_RGBLED_WIDGET_ANIMATION_TICK_MS 125
#endif

// Access CAPSLOCK status
#ifndef ZMK_LED_CAPSLOCK_BIT
#define ZMK_LED_CAPSLOCK_BIT BIT(1)
#endif

// unit60_charger.c：插线提示 / 充满绿灯期间独占 LED，widget 让路
extern bool unit60_charger_led_owned(void);

// Forward declarations for WS2812 functions
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_WS2812)
#include <zephyr/drivers/led_strip.h>

static void color_index_to_rgb(uint8_t color_idx, struct led_rgb *rgb);
static int ws2812_set_led(uint8_t led_index, uint8_t color_idx);
static int ws2812_update_strip_locked(void);
static void ws2812_clear_strip(void);
static int set_led_with_sharing(uint8_t led_index, uint8_t color_idx, uint8_t priority, 
                               bool persistent, uint32_t share_timeout_ms);
static void return_shared_led(uint8_t led_index);
static int set_led_pattern(uint8_t led_index, struct animation_state *pattern);
static void rgb_interpolate(struct led_rgb *start, struct led_rgb *end,
                            uint8_t factor, struct led_rgb *result);
static void update_led_animation(uint8_t led_index);
static void check_shared_led_timeouts(void);
static void schedule_led_update(void);

#if SHOW_LAYER_COLORS
// 前向声明：层颜色刷新函数，用于蓝牙连接/切换设备后强制刷新层状态，修复偶发FN黄灯常亮bug
void update_layer_color(void);
#endif

// Enhanced priority system
enum status_priority {
    PRIORITY_CRITICAL_BATTERY = 0,  // Highest - never shareable
    PRIORITY_CONNECTION_CHANGE = 1, // 蓝牙必须在 Caps 之上：没连上主机时 Caps 状态本身就是过期的
    PRIORITY_CAPSLOCK = 2,          // High - Caps 依赖主机 HID 上报，只能压在层色之上
    PRIORITY_LAYER_CHANGE = 3,      // Medium - can use shared LEDs
    PRIORITY_MANUAL_TRIGGER = 4,    // Normal
    PRIORITY_AMBIENT = 5            // Lowest - always shareable
};

enum led_sharing_mode {
    SHARE_NONE,           // Dedicated LED only
    SHARE_OVERFLOW,       // Use shared LED when primary unavailable  
    SHARE_ALWAYS,         // Always use shared LED
    SHARE_TEMPORARY       // Temporarily borrow shared LED
};

// LED status mapping structure
struct led_status_mapping {
    uint8_t led_index;
    uint8_t status_type;
    uint8_t priority;
    bool persistent;
    bool shareable;
    uint32_t share_timeout_ms;
    uint8_t fallback_led;
};

// LED state tracking
struct led_state {
    uint8_t current_color;
    uint8_t base_color;           // Original color before sharing
    uint8_t status_type;          // Current status type assigned
    uint8_t priority;             // Current priority level
    bool is_shared;               // Whether LED is currently shared
    bool is_persistent;           // Whether status should persist
    uint32_t share_end_time;      // When to return to base status
    uint32_t share_timeout_ms;    // Duration to use when activity renews a shared status
    uint32_t animation_start_time; // Uptime when the current animation was triggered
    struct animation_state anim;  // Current animation state
};
#endif



BUILD_ASSERT(!(SHOW_LAYER_CHANGE && SHOW_LAYER_COLORS),
             "CONFIG_RGBLED_WIDGET_SHOW_LAYER_CHANGE and CONFIG_RGBLED_WIDGET_SHOW_LAYER_COLORS "
             "are mutually exclusive");



// map from color values to names, for logging
static const char *color_names[] = {"black", "red",     "green", "yellow",
                                    "blue",  "magenta", "cyan",  "white"};

#if SHOW_LAYER_COLORS
static const uint8_t layer_color_idx[] = {
    CONFIG_RGBLED_WIDGET_LAYER_0_COLOR,  CONFIG_RGBLED_WIDGET_LAYER_1_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_2_COLOR,  CONFIG_RGBLED_WIDGET_LAYER_3_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_4_COLOR,  CONFIG_RGBLED_WIDGET_LAYER_5_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_6_COLOR,  CONFIG_RGBLED_WIDGET_LAYER_7_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_8_COLOR,  CONFIG_RGBLED_WIDGET_LAYER_9_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_10_COLOR, CONFIG_RGBLED_WIDGET_LAYER_11_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_12_COLOR, CONFIG_RGBLED_WIDGET_LAYER_13_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_14_COLOR, CONFIG_RGBLED_WIDGET_LAYER_15_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_16_COLOR, CONFIG_RGBLED_WIDGET_LAYER_17_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_18_COLOR, CONFIG_RGBLED_WIDGET_LAYER_19_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_20_COLOR, CONFIG_RGBLED_WIDGET_LAYER_21_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_22_COLOR, CONFIG_RGBLED_WIDGET_LAYER_23_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_24_COLOR, CONFIG_RGBLED_WIDGET_LAYER_25_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_26_COLOR, CONFIG_RGBLED_WIDGET_LAYER_27_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_28_COLOR, CONFIG_RGBLED_WIDGET_LAYER_29_COLOR,
    CONFIG_RGBLED_WIDGET_LAYER_30_COLOR, CONFIG_RGBLED_WIDGET_LAYER_31_COLOR,
};
#endif

// log shorthands
#define LOG_CONN_CENTRAL(index, status, color_label)                                               \
    LOG_INF("Profile %d %s, blinking %s", index, status,                                           \
            color_names[CONFIG_RGBLED_WIDGET_CONN_COLOR_##color_label])
#define LOG_CONN_PERIPHERAL(status, color_label)                                                   \
    LOG_INF("Peripheral %s, blinking %s", status,                                                  \
            color_names[CONFIG_RGBLED_WIDGET_CONN_COLOR_##color_label])
#define LOG_BATTERY(battery_level, color_label)                                                    \
    LOG_INF("Battery level %d, blinking %s", battery_level,                                        \
            color_names[CONFIG_RGBLED_WIDGET_BATTERY_COLOR_##color_label])

// flag to indicate whether the initial boot up sequence is complete
static bool initialized = false;

// 记住 Caps 的真实状态：charger 交还灯权后要靠它把黄灯重新铺回去
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_SHOW_CAPSLOCK)
static bool caps_lock_on = false;
#endif

// Track current activity state to suppress LED updates during idle/sleep
static enum zmk_activity_state current_activity_state = ZMK_ACTIVITY_ACTIVE;

#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING) && IS_ENABLED(CONFIG_RGBLED_WIDGET_WS2812)
// A zero reading means "not available" in the widget protocol. Preserve the last
// valid local sample so an early/stale reading does not masquerade as a missing battery.
static uint8_t last_valid_battery_level;

static uint8_t get_local_battery_level(void) {
    uint8_t battery_level = zmk_battery_state_of_charge();

    if (battery_level > 0) {
        last_valid_battery_level = battery_level;
    } else if (last_valid_battery_level > 0) {
        LOG_DBG("Using cached battery level %d%% for transient 0%% reading",
                last_valid_battery_level);
        battery_level = last_valid_battery_level;
    }

    return battery_level;
}
#endif

// 当前层色（持久指示用）
uint8_t led_layer_color = 0;

// low-level method to control the LED

#   define WS2812_NODE DT_ALIAS(status_ws2812)
#   define RGB_NODE_ID DT_COMPAT_GET_ANY_STATUS_OKAY(worldsemi_ws2812_spi)
/*
Example Device Tree overlay for WS2812 LED strip:

//show use led strip

Replace <YOUR_GPIO_PIN> with the actual GPIO pin number connected to the WS2812 data line.
*/
BUILD_ASSERT(DT_NODE_EXISTS(WS2812_NODE),
             "An alias status-ws2812 for a ws2812 node is not found for RGBLED_WIDGET");

BUILD_ASSERT(DT_NODE_HAS_STATUS(WS2812_NODE, okay),
             "An alias status-ws2812 for a ws2812 node is not found for RGBLED_WIDGET");

static const struct device *ws2812_dev = DEVICE_DT_GET(WS2812_NODE);

// LED count configuration
#ifndef CONFIG_RGBLED_WIDGET_LED_COUNT
#define CONFIG_RGBLED_WIDGET_LED_COUNT 2
#endif

// LED mapping indices
#ifndef CONFIG_RGBLED_WIDGET_BATTERY_LED_INDEX
#define CONFIG_RGBLED_WIDGET_BATTERY_LED_INDEX 0
#endif
#ifndef CONFIG_RGBLED_WIDGET_CONN_LED_INDEX
#define CONFIG_RGBLED_WIDGET_CONN_LED_INDEX 1
#endif
#ifndef CONFIG_RGBLED_WIDGET_LAYER_LED_INDEX
#define CONFIG_RGBLED_WIDGET_LAYER_LED_INDEX 1
#endif

// LED sharing configuration
#ifndef CONFIG_RGBLED_WIDGET_SHARE_TIMEOUT_MS
#define CONFIG_RGBLED_WIDGET_SHARE_TIMEOUT_MS 500
#endif
#ifndef CONFIG_RGBLED_WIDGET_BRIGHTNESS
#define CONFIG_RGBLED_WIDGET_BRIGHTNESS 64
#endif

// ==================== BT channel color ====================
// 颜色索引参考：0=灭, 1=红, 2=绿, 3=黄, 4=蓝, 5=品红, 6=青, 7=白
#ifndef CONFIG_RGBLED_WIDGET_CONN_COLOR_BT0
#define CONFIG_RGBLED_WIDGET_CONN_COLOR_BT0 2 // 默认绿色
#endif

#ifndef CONFIG_RGBLED_WIDGET_CONN_COLOR_BT1
#define CONFIG_RGBLED_WIDGET_CONN_COLOR_BT1 1 // 默认红色
#endif

#ifndef CONFIG_RGBLED_WIDGET_CONN_COLOR_BT2
#define CONFIG_RGBLED_WIDGET_CONN_COLOR_BT2 4 // 默认蓝色
#endif

#ifndef CONFIG_RGBLED_WIDGET_CONN_COLOR_BT3
#define CONFIG_RGBLED_WIDGET_CONN_COLOR_BT3 3 // 默认黄色
#endif

#ifndef CONFIG_RGBLED_WIDGET_CONN_COLOR_BT4
#define CONFIG_RGBLED_WIDGET_CONN_COLOR_BT4 5 // 默认品红
#endif

#ifndef CONFIG_RGBLED_WIDGET_CONN_COLOR_BT_FALLBACK
#define CONFIG_RGBLED_WIDGET_CONN_COLOR_BT_FALLBACK 7 // 默认品红
#endif


// ==================== BT channel duration ====================
#ifndef CONFIG_RGBLED_WIDGET_CONN_ADV_DURATION_MS
#define CONFIG_RGBLED_WIDGET_CONN_ADV_DURATION_MS 5000
#endif

#ifndef CONFIG_RGBLED_WIDGET_CONN_CONNECTED_DURATION_MS
#define CONFIG_RGBLED_WIDGET_CONN_CONNECTED_DURATION_MS 1500
#endif

#ifndef CONFIG_RGBLED_WIDGET_CONN_DISCONNECTED_DURATION_MS
#define CONFIG_RGBLED_WIDGET_CONN_DISCONNECTED_DURATION_MS 1500
#endif

// ==================== Caps Lock indicator ====================
#ifndef CONFIG_RGBLED_WIDGET_CAPSLOCK_COLOR
#define CONFIG_RGBLED_WIDGET_CAPSLOCK_COLOR 6 // 默认青色
#endif

#ifndef CONFIG_RGBLED_WIDGET_CAPSLOCK_LED_INDEX
#define CONFIG_RGBLED_WIDGET_CAPSLOCK_LED_INDEX 0 
#endif

// Global LED state array
static struct led_state led_states[CONFIG_RGBLED_WIDGET_LED_COUNT] = {0};
static struct led_rgb led_colors[CONFIG_RGBLED_WIDGET_LED_COUNT] = {0};
static struct led_rgb transmitted_colors[CONFIG_RGBLED_WIDGET_LED_COUNT] = {0};
static bool strip_cache_valid;
K_MUTEX_DEFINE(ws2812_mutex);

// Status Mapper Functions
static uint8_t get_primary_led_for_status(enum status_type status_type) {
    switch (status_type) {
    case STATUS_BATTERY:
        return CONFIG_RGBLED_WIDGET_BATTERY_LED_INDEX;
    case STATUS_CONNECTIVITY:
        return CONFIG_RGBLED_WIDGET_CONN_LED_INDEX;
    case STATUS_CAPSLOCK:
        return CONFIG_RGBLED_WIDGET_CAPSLOCK_LED_INDEX;
    case STATUS_LAYER:
        return CONFIG_RGBLED_WIDGET_LAYER_LED_INDEX;
    case STATUS_CUSTOM:
    default:
        return CONFIG_RGBLED_WIDGET_LED_COUNT; // Invalid index to trigger sharing
    }
}

static uint8_t get_fallback_led_for_status(enum status_type status_type) {
    switch (status_type) {
    case STATUS_LAYER:
        // Layer can fallback to battery or connectivity LEDs
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_LAYER_SHARE_BATTERY)
        if (CONFIG_RGBLED_WIDGET_BATTERY_LED_INDEX < CONFIG_RGBLED_WIDGET_LED_COUNT) {
            return CONFIG_RGBLED_WIDGET_BATTERY_LED_INDEX;
        }
#endif
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_LAYER_SHARE_CONN)
        if (CONFIG_RGBLED_WIDGET_CONN_LED_INDEX < CONFIG_RGBLED_WIDGET_LED_COUNT) {
            return CONFIG_RGBLED_WIDGET_CONN_LED_INDEX;
        }
#endif
        break;
    default:
        break;
    }
    return CONFIG_RGBLED_WIDGET_LED_COUNT; // No fallback available
}

static enum status_priority get_priority_for_status(enum status_type status_type, uint8_t color_idx) {
    switch (status_type) {
    case STATUS_BATTERY:
        // Critical battery gets highest priority
        if (color_idx == CONFIG_RGBLED_WIDGET_BATTERY_COLOR_CRITICAL) {
            return PRIORITY_CRITICAL_BATTERY;
        }
        return PRIORITY_CONNECTION_CHANGE;
    case STATUS_CONNECTIVITY:
        return PRIORITY_CONNECTION_CHANGE;
    case STATUS_CAPSLOCK:  
        return PRIORITY_CAPSLOCK; 
    case STATUS_LAYER:
        return PRIORITY_LAYER_CHANGE;
    case STATUS_CUSTOM:
    default:
        return PRIORITY_MANUAL_TRIGGER;
    }
}

static int set_status_led(enum status_type status_type, uint8_t color_idx, 
                         uint16_t duration_ms, bool persistent) {
    /* charger 正在插线提示/显示充满绿灯时，widget 不抢这颗灯 */
    if (unit60_charger_led_owned()) {
        LOG_DBG("Charger owns LED, skip status %d", status_type);
        return -EBUSY;
    }
    LOG_DBG("Set status=%d, color=%d, timeout=%d, persistent=%d", status_type, color_idx,
            duration_ms, persistent);
    uint8_t primary_led = get_primary_led_for_status(status_type);
    uint8_t priority = get_priority_for_status(status_type, color_idx);
    
    // Try primary LED first
    if (primary_led < CONFIG_RGBLED_WIDGET_LED_COUNT) {
        int ret = set_led_with_sharing(primary_led, color_idx, priority, 
                                      persistent, duration_ms);
        if (ret == 0) {
            led_states[primary_led].status_type = status_type;
            LOG_DBG("Set status %d on primary LED %d", status_type, primary_led);
            return 0;
        }
    }
    
    // Try fallback LED if primary failed
    uint8_t fallback_led = get_fallback_led_for_status(status_type);
    if (fallback_led < CONFIG_RGBLED_WIDGET_LED_COUNT) {
        int ret = set_led_with_sharing(fallback_led, color_idx, priority, 
                                      false, CONFIG_RGBLED_WIDGET_SHARE_TIMEOUT_MS);
        if (ret == 0) {
            led_states[fallback_led].status_type = status_type;
            LOG_DBG("Set status %d on fallback LED %d (shared)", status_type, fallback_led);
            return 0;
        }
    }
    
    LOG_WRN("Failed to assign LED for status type %d", status_type);
    return -EBUSY;
}

/*
 * 链路断开/广播中时主机不在，Caps 状态已经失效，但黄灯可能还留在灯上
 * （优先级不低，会把蓝牙重连指示挡在后面）。这里主动丢掉这份过期状态。
 */
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_SHOW_CAPSLOCK)
static void drop_stale_caps_state(void) {
    caps_lock_on = false;
    ws2812_clear_status_led(STATUS_CAPSLOCK);
}
#else
#define drop_stale_caps_state() ((void)0)
#endif

/*
 * 电池状态让出灯位后，把本该显示的层色 / Caps 黄补回来。
 * 低电红是优先级 0，压着期间层色和 Caps 都进不来；红一灭如果不补，
 * 灯会一直黑到下次按 Caps 或切层为止。
 */
static void restore_local_status(void) {
    /* 60 秒空闲期间别补灯，否则电池周期上报会把这颗灯重新点亮且没人再关 */
    if (current_activity_state != ZMK_ACTIVITY_ACTIVE) {
        return;
    }
#if SHOW_LAYER_COLORS
    update_layer_color();
#endif
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_SHOW_CAPSLOCK)
    if (caps_lock_on) {
        set_status_led(STATUS_CAPSLOCK, CONFIG_RGBLED_WIDGET_CAPSLOCK_COLOR, 0, true);
    }
#endif
}

int ws2812_clear_status_led(enum status_type status_type) {
    /* charger 正在闪插线提示时别插一脚写黑，否则红灯会被打出一个黑帧。
     * 窗口结束后 charger 会调用 ws2812_resync_after_charger() 重铺状态。 */
    if (unit60_charger_led_owned()) {
        return 0;
    }
    // Find LEDs with this status type and clear them
    for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
        if (led_states[i].status_type == status_type) {
            if (led_states[i].is_shared) {
                return_shared_led(i);
            } else {
                ws2812_set_led(i, 0); // Turn off
                led_states[i].status_type = STATUS_CUSTOM;
                led_states[i].priority = PRIORITY_AMBIENT;
                led_states[i].is_persistent = false;
                led_states[i].share_end_time = 0;
                led_states[i].share_timeout_ms = 0;
                led_states[i].anim.type = ANIM_STATIC;
            }
        }
    }
    schedule_led_update();
    return 0;
}

// Pattern Engine Functions
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_ANIMATIONS)

static void rgb_interpolate(struct led_rgb *start, struct led_rgb *end,
                            uint8_t factor, struct led_rgb *result) {
    result->r = start->r + (((int16_t)end->r - start->r) * factor) / 255;
    result->g = start->g + (((int16_t)end->g - start->g) * factor) / 255;
    result->b = start->b + (((int16_t)end->b - start->b) * factor) / 255;
}

static int set_led_pattern(uint8_t led_index, struct animation_state *pattern) {
    if (led_index >= CONFIG_RGBLED_WIDGET_LED_COUNT || !pattern) {
        return -EINVAL;
    }

    k_mutex_lock(&ws2812_mutex, K_FOREVER);
    led_states[led_index].anim = *pattern;
    led_states[led_index].animation_start_time = k_uptime_get_32();

    // Apply initial state based on pattern type
    switch (pattern->type) {
    case ANIM_STATIC:
    case ANIM_BLINK:
        color_index_to_rgb(pattern->start_color, &led_colors[led_index]);
        led_states[led_index].current_color = pattern->start_color;
        break;

    case ANIM_PULSE:
    case ANIM_FADE:
        color_index_to_rgb(pattern->start_color, &led_colors[led_index]);
        led_states[led_index].current_color = pattern->start_color;
        break;

    case ANIM_WAVE:
    case ANIM_RAINBOW:
        // Unsupported patterns must not leave the animation loop active forever.
        led_states[led_index].anim.type = ANIM_STATIC;
        color_index_to_rgb(pattern->start_color, &led_colors[led_index]);
        led_states[led_index].current_color = pattern->start_color;
        break;
    }

    int ret = ws2812_update_strip_locked();
    k_mutex_unlock(&ws2812_mutex);
    schedule_led_update();
    return ret;
}

static void update_led_animation(uint8_t led_index) {
    if (led_index >= CONFIG_RGBLED_WIDGET_LED_COUNT) {
        return;
    }
    
    struct led_state *state = &led_states[led_index];
    struct animation_state *anim = &state->anim;
    
    if (anim->type == ANIM_STATIC) {
        return; // Nothing to animate
    }
    
    uint32_t elapsed = k_uptime_get_32() - state->animation_start_time;

    if (anim->period_ms == 0) {
        anim->type = ANIM_STATIC;
        return;
    }
    
    switch (anim->type) {
    case ANIM_BLINK:
        {
            uint32_t cycle_time = elapsed % anim->period_ms;
            uint8_t color = (cycle_time < anim->period_ms / 2) ? 
                           anim->start_color : anim->end_color;
            color_index_to_rgb(color, &led_colors[led_index]);
            state->current_color = color;
        }
        break;
        
    case ANIM_PULSE:
        {
            uint32_t cycle_time = elapsed % anim->period_ms;
            uint32_t triangle = ((uint64_t)cycle_time * 510U) / anim->period_ms;
            uint8_t intensity = triangle <= 255U ? 255U - triangle : triangle - 255U;
            
            struct led_rgb start_rgb;
            struct led_rgb result_rgb = {0};
            color_index_to_rgb(anim->start_color, &start_rgb);
            
            result_rgb.r = ((uint16_t)start_rgb.r * intensity) / 255;
            result_rgb.g = ((uint16_t)start_rgb.g * intensity) / 255;
            result_rgb.b = ((uint16_t)start_rgb.b * intensity) / 255;
            
            led_colors[led_index] = result_rgb;
        }
        break;
        
    case ANIM_FADE:
        {
            uint32_t cycle_time = elapsed % anim->period_ms;
            uint8_t factor = ((uint64_t)cycle_time * 255U) / anim->period_ms;
            
            struct led_rgb start_rgb, end_rgb;
            struct led_rgb result_rgb = {0};
            color_index_to_rgb(anim->start_color, &start_rgb);
            color_index_to_rgb(anim->end_color, &end_rgb);
            
            rgb_interpolate(&start_rgb, &end_rgb, factor, &result_rgb);
            led_colors[led_index] = result_rgb;
        }
        break;
        
    default:
        // Unsupported animation types
        break;
    }
    
}

static void update_all_animations(void) {
    bool has_animation = false;

    k_mutex_lock(&ws2812_mutex, K_FOREVER);
    for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
        has_animation |= led_states[i].anim.type != ANIM_STATIC;
        update_led_animation(i);
    }
    if (has_animation) {
        ws2812_update_strip_locked();
    }
    k_mutex_unlock(&ws2812_mutex);
}

// Enhanced status indication with patterns
static int indicate_battery_enhanced(void) {
    if (unit60_charger_led_owned()) {
        return 0;
    }
    // USB 供电时：
    //   - 插线红灯 1Hz x5 由 unit60_charger.c 负责
    //   - 充满之后没有任何提示，这里只清掉自己占的电池状态，把灯让出去
    if (zmk_usb_is_powered()) {
        ws2812_clear_status_led(STATUS_BATTERY);
        restore_local_status();
        return 0;
    }

    uint8_t battery_level = get_local_battery_level();
    uint8_t color_idx = 0;
    struct animation_state pattern = {0};
    int ret = 0;

    // 电池供电时：显示电量状态（高/中电量颜色设为0=黑色不显示，仅低电量<20%显示红色）
    // battery_level == 0（电量计没数据）不点灯，直接让出灯位，不做任何提示
    if (battery_level == 0) {
        ws2812_clear_status_led(STATUS_BATTERY);
        restore_local_status();
        return 0;
    }

    if (battery_level <= CONFIG_RGBLED_WIDGET_BATTERY_LEVEL_CRITICAL) {
        color_idx = CONFIG_RGBLED_WIDGET_BATTERY_COLOR_CRITICAL;
        pattern.type = ANIM_STATIC; /* 缺电临界：红灯常亮不灭 */
        pattern.start_color = color_idx;
    } else if (battery_level >= CONFIG_RGBLED_WIDGET_BATTERY_LEVEL_HIGH) {
        color_idx = CONFIG_RGBLED_WIDGET_BATTERY_COLOR_HIGH;
        pattern.type = ANIM_STATIC;
        pattern.start_color = color_idx;
    } else if (battery_level > CONFIG_RGBLED_WIDGET_BATTERY_LEVEL_LOW) {
        color_idx = CONFIG_RGBLED_WIDGET_BATTERY_COLOR_MEDIUM;
        pattern.type = ANIM_STATIC;
        pattern.start_color = color_idx;
    } else {
        color_idx = CONFIG_RGBLED_WIDGET_BATTERY_COLOR_LOW;
        pattern.type = ANIM_STATIC; /* 电量 <= 20%：红灯常亮不灭（20% 本身也算低电） */
        pattern.start_color = color_idx;
    }
    LOG_INF("Enhanced battery indication: level %d%%, color %s", battery_level, color_names[color_idx]);

    /* 正常电量（高/中）配置为 0=黑色：不占灯，释放给层/Caps/蓝牙。
     * 之前这里用 BLINK_MS 超时共享，导致低电红灯只亮 2 秒就被释放，
     * 这里改为：黑色直接释放，有颜色则常亮（duration=0 且 persistent）。 */
    if (color_idx == 0) {
        ws2812_clear_status_led(STATUS_BATTERY);
        restore_local_status();
        return 0;
    }

    ret = set_status_led(STATUS_BATTERY, color_idx, 0, true);
    
    // 下发状态到 LED 引擎
    uint8_t battery_led = get_primary_led_for_status(STATUS_BATTERY);
    if (ret == 0 && battery_led < CONFIG_RGBLED_WIDGET_LED_COUNT) {
        set_led_pattern(battery_led, &pattern);
    }
    
    return ret;
}

static int indicate_connectivity_ws2812(void) {
    if (unit60_charger_led_owned()) {
        return 0;
    }
    // 【关键修复】在设置蓝牙连接指示之前，先清除层状态LED
    // 根因：set_led_with_sharing()会把当前颜色保存为base_color，3秒后恢复
    // 如果层状态LED是黄色(FN黄灯bug)，base_color被保存为黄色，3秒后恢复黄色继续亮
    // 修复：先清除层状态LED为黑色，确保base_color是黑色，3秒后LED正确熄灭
#if SHOW_LAYER_COLORS
    ws2812_clear_status_led(STATUS_LAYER);
#endif

    uint8_t color_idx = 0;
    struct animation_state pattern = {0};
    int ret = 0;
    uint32_t duration_ms = 2500; // 默认状态持续时间
    pattern.type = ANIM_STATIC;
    
#if !IS_ENABLED(CONFIG_ZMK_SPLIT) || IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
    switch (zmk_endpoint_get_selected().transport) {
    case ZMK_TRANSPORT_USB:
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_CONN_SHOW_USB)
        color_idx = CONFIG_RGBLED_WIDGET_CONN_COLOR_USB;
        LOG_INF("Enhanced USB connection indication");
#else
        /* 不提示 USB：直接释放灯位并恢复层色。
         * 否则会下发一个黑色 conn 状态、以 PRIORITY_CONNECTION_CHANGE 占用 2.5 秒，
         * 这期间 FN 层（PRIORITY_LAYER_CHANGE）被拒写，白灯出不来。 */
        ws2812_clear_status_led(STATUS_CONNECTIVITY);
#if SHOW_LAYER_COLORS
        update_layer_color();
#endif
        return 0;
#endif
        break;
    default: // ZMK_TRANSPORT_BLE
#if IS_ENABLED(CONFIG_ZMK_BLE)
        // 1. 获取当前的蓝牙通道 (Profile) 索引 (通常是 0 到 4)
        uint8_t profile_index = zmk_ble_active_profile_index();

        // 2. 根据通道分配颜色 (参考内部 lut: 1=红, 2=绿, 3=黄, 4=蓝, 5=品红)
switch (profile_index) {
            case 0: color_idx = CONFIG_RGBLED_WIDGET_CONN_COLOR_BT0; break;
            case 1: color_idx = CONFIG_RGBLED_WIDGET_CONN_COLOR_BT1; break;
            case 2: color_idx = CONFIG_RGBLED_WIDGET_CONN_COLOR_BT2; break;
            case 3: color_idx = CONFIG_RGBLED_WIDGET_CONN_COLOR_BT3; break;
            case 4: color_idx = CONFIG_RGBLED_WIDGET_CONN_COLOR_BT4; break;
            default: color_idx = CONFIG_RGBLED_WIDGET_CONN_COLOR_BT_FALLBACK; break; // 超出预期的通道 fallback 为白色
        }

        // 3. 根据连接状态设置动画类型与超时时间
        if (zmk_ble_active_profile_is_connected()) {
            pattern.type = ANIM_STATIC;
            pattern.start_color = color_idx;
            duration_ms = CONFIG_RGBLED_WIDGET_CONN_CONNECTED_DURATION_MS; 
            LOG_INF("BLE Profile %d connected, color %s", profile_index, color_names[color_idx]);
        } else if (zmk_ble_active_profile_is_open()) {
            // 主机不在，Caps 黄灯是上一段链路的残留，先丢掉再闪广播蓝
            drop_stale_caps_state();
            // 配对/广播中：蓝色 1Hz 闪烁（亮 500ms / 灭 500ms）
            pattern.type = ANIM_BLINK;
            pattern.period_ms = 1000;
            pattern.start_color = color_idx;
            pattern.end_color = 0;
            duration_ms = CONFIG_RGBLED_WIDGET_CONN_ADV_DURATION_MS;
            LOG_INF("BLE Profile %d advertising, blinking 1Hz %s", profile_index, color_names[color_idx]);
        } else {
            // 断开且未广播（未成功连接）：直接熄灭，不再闪灯。
            // 需要重新连接时要再切一次该通道（Fn+Q/W/E）触发重新广播/回连。
            // 注意：这里必须“清除状态”而不是下发一个黑色 status，
            // 否则 priority 会停在 1（蓝牙）且不超时、不归还，
            // 会把 FN 层（priority 3）永久挡在门外，白灯再也出不来。
            LOG_INF("BLE Profile %d disconnected, release LED", profile_index);
            drop_stale_caps_state();
            ws2812_clear_status_led(STATUS_CONNECTIVITY);
#if SHOW_LAYER_COLORS
            update_layer_color();
#endif
            return 0;
        }
#endif
        break;
    }
#elif IS_ENABLED(CONFIG_ZMK_SPLIT_BLE)
    // 分体副键盘的连接状态保持原样，或你可以根据需要修改
    if (zmk_split_bt_peripheral_is_connected()) {
        color_idx = CONFIG_RGBLED_WIDGET_CONN_COLOR_CONNECTED;
        pattern.start_color = color_idx;
        duration_ms = CONFIG_RGBLED_WIDGET_CONN_CONNECTED_DURATION_MS;
        LOG_INF("Enhanced peripheral connected indication");
    } else {
        color_idx = CONFIG_RGBLED_WIDGET_CONN_COLOR_DISCONNECTED;
        pattern.type = ANIM_BLINK;
        pattern.period_ms = 500;
        pattern.start_color = color_idx;
        pattern.end_color = 0;
        duration_ms = CONFIG_RGBLED_WIDGET_CONN_DISCONNECTED_DURATION_MS;
        LOG_INF("Enhanced peripheral disconnected indication");
    }
#endif
    
    // 使用动态的 duration_ms 将状态提交给底层引擎
    ret = set_status_led(STATUS_CONNECTIVITY, color_idx, duration_ms, false);
    
    uint8_t conn_led = get_primary_led_for_status(STATUS_CONNECTIVITY);
    if (ret == 0 && conn_led < CONFIG_RGBLED_WIDGET_LED_COUNT) {
        set_led_pattern(conn_led, &pattern);
    }

    // 【关键修复】蓝牙连接/切换设备后强制刷新层颜色，避免偶发FN层黄灯常亮bug
    // 根因：连接事件触发Activity恢复时，zmk_keymap_highest_layer_active()可能瞬间返回错误值，导致led_layer_color被错误设置为FN层黄色
    // 修复：先清除层状态LED，再主动调用update_layer_color()重新检测当前层并刷新颜色
#if SHOW_LAYER_COLORS
    ws2812_clear_status_led(STATUS_LAYER);
    update_layer_color();
#endif

    return ret;
}

static int indicate_layer_enhanced(bool use_shared) {
    uint8_t layer_index = zmk_keymap_highest_layer_active();
    uint8_t color_idx = 0;
    struct animation_state pattern = {0};
    
#if SHOW_LAYER_COLORS
    color_idx = layer_color_idx[layer_index];
    pattern.type = ANIM_FADE;
    pattern.period_ms = 1000;
    pattern.start_color = 0; // Black
    pattern.end_color = color_idx;
#else
    color_idx = CONFIG_RGBLED_WIDGET_LAYER_COLOR;
    pattern.type = ANIM_BLINK;
    pattern.period_ms = CONFIG_RGBLED_WIDGET_LAYER_BLINK_MS * 2;
    pattern.start_color = color_idx;
    pattern.end_color = 0;
#endif
    
    LOG_INF("Enhanced layer indication: layer %d, color %s, use_shared %s", 
            layer_index, color_names[color_idx], use_shared ? "yes" : "no");
    
    // Use shared timeout for layer indication
    uint32_t timeout_ms = use_shared ? CONFIG_RGBLED_WIDGET_SHARE_TIMEOUT_MS : 0;
    
    int ret = set_status_led(STATUS_LAYER, color_idx, timeout_ms, !use_shared);
    
    // Apply pattern for layer transitions
    if (ret == 0 && pattern.type != ANIM_STATIC) {
        // Find which LED was used for layer indication
        for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
            if (led_states[i].status_type == STATUS_LAYER) {
                set_led_pattern(i, &pattern);
                break;
            }
        }
    }
    
    return ret;
}

#else // !CONFIG_RGBLED_WIDGET_ANIMATIONS

/*
 * 无动画配置下的退化实现：只保留状态仲裁，不做任何闪烁/渐变。
 * 电量逻辑与动画版保持一致（USB 供电让灯、0% 不亮、≤20% 红常亮、其余不占灯）。
 */
static int indicate_battery_enhanced(void) {
    if (unit60_charger_led_owned()) {
        return 0;
    }
    if (zmk_usb_is_powered()) {
        ws2812_clear_status_led(STATUS_BATTERY);
        return 0;
    }

    uint8_t battery_level = get_local_battery_level();
    uint8_t color_idx = 0;

    if (battery_level == 0) {
        ws2812_clear_status_led(STATUS_BATTERY);
        restore_local_status();
        return 0;
    }
    if (battery_level <= CONFIG_RGBLED_WIDGET_BATTERY_LEVEL_CRITICAL) {
        color_idx = CONFIG_RGBLED_WIDGET_BATTERY_COLOR_CRITICAL;
    } else if (battery_level >= CONFIG_RGBLED_WIDGET_BATTERY_LEVEL_HIGH) {
        color_idx = CONFIG_RGBLED_WIDGET_BATTERY_COLOR_HIGH;
    } else if (battery_level > CONFIG_RGBLED_WIDGET_BATTERY_LEVEL_LOW) {
        color_idx = CONFIG_RGBLED_WIDGET_BATTERY_COLOR_MEDIUM;
    } else {
        color_idx = CONFIG_RGBLED_WIDGET_BATTERY_COLOR_LOW;
    }

    if (color_idx == 0) {
        ws2812_clear_status_led(STATUS_BATTERY);
        restore_local_status();
        return 0;
    }

    return set_status_led(STATUS_BATTERY, color_idx, 0, true);
}

static int indicate_layer_enhanced(bool use_shared) {
    uint8_t layer_index = zmk_keymap_highest_layer_active();
    uint8_t color_idx = SHOW_LAYER_COLORS ? layer_color_idx[layer_index]
                                          : CONFIG_RGBLED_WIDGET_LAYER_COLOR;
    uint32_t timeout_ms = use_shared ? CONFIG_RGBLED_WIDGET_SHARE_TIMEOUT_MS : 0;
    return set_status_led(STATUS_LAYER, color_idx, timeout_ms, !use_shared);
}

#endif // CONFIG_RGBLED_WIDGET_ANIMATIONS

static const struct device *ext_power_dev = NULL;
static struct k_work_delayable ext_power_off_work;
static struct k_work_delayable led_timeout_work;
static bool led_timeout_work_ready;
static bool ext_power_is_on = true;

static bool ws2812_strip_is_black_locked(void) {
    for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
        if (led_colors[i].r != 0 || led_colors[i].g != 0 || led_colors[i].b != 0) {
            return false;
        }
    }
    return true;
}

static bool ws2812_strip_can_power_off_locked(void) {
    if (!ws2812_strip_is_black_locked()) {
        return false;
    }

    for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
        if (led_states[i].anim.type != ANIM_STATIC || led_states[i].share_end_time > 0) {
            return false;
        }
    }
    return true;
}

static void ext_power_off_handler(struct k_work *work) {
    ARG_UNUSED(work);

    /* 充电红闪窗口内灯带归 charger：此时 widget 这边的 led_colors 可能是黑的，
     * 照常断电会把正在闪的红灯直接掐掉。推迟到窗口结束再判断。 */
    if (unit60_charger_led_owned()) {
        k_work_reschedule(&ext_power_off_work, K_MSEC(1000));
        return;
    }

    k_mutex_lock(&ws2812_mutex, K_FOREVER);
    if (ext_power_dev && ext_power_is_on && ws2812_strip_can_power_off_locked()) {
        int ret = ext_power_disable(ext_power_dev);
        if (ret == 0) {
            ext_power_is_on = false;
            strip_cache_valid = false;
            LOG_INF("WS2812 idle timeout (%d ms), ext_power OFF",
                    CONFIG_RGBLED_WIDGET_EXT_POWER_TIMEOUT_MS);
        } else {
            LOG_ERR("Failed to disable WS2812 external power (%d)", ret);
        }
    }
    k_mutex_unlock(&ws2812_mutex);
}

static int ensure_ext_power_on_locked(void) {
    if (ext_power_dev) {
        k_work_cancel_delayable(&ext_power_off_work);

        int power_state = ext_power_get(ext_power_dev);
        if (power_state >= 0) {
            ext_power_is_on = power_state != 0;
        }

        if (!ext_power_is_on) {
            int ret = ext_power_enable(ext_power_dev);
            if (ret < 0) {
                LOG_ERR("Failed to enable WS2812 external power (%d)", ret);
                return ret;
            }
            ext_power_is_on = true;
            strip_cache_valid = false;
            k_msleep(CONFIG_RGBLED_WIDGET_EXT_POWER_SETTLE_MS);
            LOG_INF("ext_power ON (waking up)");
        }
    }
    return 0;
}

// LED Strip Manager Functions
static void ws2812_strip_init(void) {
    if (!device_is_ready(ws2812_dev)) {
        LOG_ERR("WS2812 device not ready");
        return;
    }
    
    k_mutex_lock(&ws2812_mutex, K_FOREVER);

    // Initialize all LEDs to off
    for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
        led_colors[i] = (struct led_rgb){0, 0, 0};
        led_states[i].current_color = 0;
        led_states[i].base_color = 0;
        led_states[i].status_type = 0;
        led_states[i].priority = PRIORITY_AMBIENT;
        led_states[i].is_shared = false;
        led_states[i].is_persistent = false;
        led_states[i].share_end_time = 0;
        led_states[i].share_timeout_ms = 0;
    }
    
    int ret = ws2812_update_strip_locked();
    k_mutex_unlock(&ws2812_mutex);

    if (ret < 0) {
        LOG_ERR("Failed to initialize WS2812 strip (%d)", ret);
        return;
    }
    LOG_INF("WS2812 strip initialized with %d LEDs", CONFIG_RGBLED_WIDGET_LED_COUNT);
}


static void color_index_to_rgb(uint8_t color_idx, struct led_rgb *rgb) {
#if IS_ENABLED(CONFIG_LED_STRIP_RGB_SCRATCH)
    static const struct led_rgb lut[] = {
        {0, 0, 0, 0},  // 0: off
        {0, 1, 0, 0},  // 1: red
        {0, 0, 1, 0},  // 2: green
        {0, 1, 1, 0},  // 3: yellow
        {0, 0, 0, 1},  // 4: blue
        {0, 1, 0, 1},  // 5: magenta
        {0, 0, 1, 1},  // 6: cyan
        {0, 1, 1, 1},  // 7: white
    };
#else
    static const struct led_rgb lut[] = {
        {0, 0, 0},  // 0: off
        {1, 0, 0},  // 1: red
        {0, 1, 0},  // 2: green
        {1, 1, 0},  // 3: yellow
        {0, 0, 1},  // 4: blue
        {1, 0, 1},  // 5: magenta
        {0, 1, 1},  // 6: cyan
        {1, 1, 1},  // 7: white
    };
#endif
    uint8_t brightness = CONFIG_RGBLED_WIDGET_BRIGHTNESS;
    struct led_rgb tmp = {0};

    if (color_idx < ARRAY_SIZE(lut)) {
        tmp.r = lut[color_idx].r * brightness;
        tmp.g = lut[color_idx].g * brightness;
        tmp.b = lut[color_idx].b * brightness;
    }
    *rgb = tmp;
}

static int ws2812_set_led(uint8_t led_index, uint8_t color_idx) {
    if (led_index >= CONFIG_RGBLED_WIDGET_LED_COUNT) {
        LOG_ERR("LED index %d out of range (max %d)", led_index, CONFIG_RGBLED_WIDGET_LED_COUNT - 1);
        return -EINVAL;
    }
    
    k_mutex_lock(&ws2812_mutex, K_FOREVER);
    color_index_to_rgb(color_idx, &led_colors[led_index]);
    led_states[led_index].current_color = color_idx;

    int ret = ws2812_update_strip_locked();
    k_mutex_unlock(&ws2812_mutex);
    return ret;
}

int ws2812_clear_led(uint8_t led_index) {
    if (led_index >= CONFIG_RGBLED_WIDGET_LED_COUNT) {
        return -EINVAL;
    }
    
    k_mutex_lock(&ws2812_mutex, K_FOREVER);
    led_colors[led_index] = (struct led_rgb){0, 0, 0};
    led_states[led_index].current_color = 0;
    led_states[led_index].status_type = STATUS_CUSTOM;
    led_states[led_index].priority = PRIORITY_AMBIENT;
    led_states[led_index].is_shared = false;
    led_states[led_index].is_persistent = false;
    led_states[led_index].share_end_time = 0;
    led_states[led_index].share_timeout_ms = 0;
    led_states[led_index].anim.type = ANIM_STATIC;
    int ret = ws2812_update_strip_locked();
    k_mutex_unlock(&ws2812_mutex);
    schedule_led_update();
    return ret;
}

static int ws2812_update_strip_locked(void) {
    /* 充电提示窗口内这条灯带归 charger 直接写，widget 一律不碰，
     * 避免共享状态到期回填时把红灯打成黑帧。窗口结束后 charger 会 resync。 */
    if (unit60_charger_led_owned()) {
        return 0;
    }

    bool power_is_on = true;
    if (ext_power_dev) {
        int power_state = ext_power_get(ext_power_dev);
        if (power_state >= 0) {
            ext_power_is_on = power_state != 0;
        }
        power_is_on = ext_power_is_on;
    }

    if (!power_is_on && ws2812_strip_is_black_locked()) {
        strip_cache_valid = false;
        return 0;
    }

    if (power_is_on && strip_cache_valid &&
        memcmp(transmitted_colors, led_colors, sizeof(led_colors)) == 0) {
        return 0;
    }

    int ret = ensure_ext_power_on_locked();
    if (ret < 0) {
        return ret;
    }

    ret = led_strip_update_rgb(ws2812_dev, led_colors, CONFIG_RGBLED_WIDGET_LED_COUNT);
    if (ret == 0) {
        memcpy(transmitted_colors, led_colors, sizeof(led_colors));
        strip_cache_valid = true;
    } else {
        strip_cache_valid = false;
    }
    return ret;
}

/* unit60_charger.c 直写 SPI 后调用：让帧缓存失效，强制下一次刷新重发 */
void ws2812_invalidate_strip_cache(void) {
    k_mutex_lock(&ws2812_mutex, K_FOREVER);
    strip_cache_valid = false;
    k_mutex_unlock(&ws2812_mutex);
}

static void ws2812_clear_strip(void) {
    k_mutex_lock(&ws2812_mutex, K_FOREVER);
    for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
        led_colors[i] = (struct led_rgb){0, 0, 0};
        led_states[i].current_color = 0;
    }
    ws2812_update_strip_locked();
    k_mutex_unlock(&ws2812_mutex);
}

int ws2812_clear_all(void) {
    ws2812_clear_strip();
    // Reset all LED states
    for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
        led_states[i].status_type = STATUS_CUSTOM;
        led_states[i].priority = PRIORITY_AMBIENT;
        led_states[i].is_shared = false;
        led_states[i].is_persistent = false;
        led_states[i].share_end_time = 0;
        led_states[i].share_timeout_ms = 0;
        led_states[i].anim.type = ANIM_STATIC;
    }
    schedule_led_update();
    return 0;
}

// LED Sharing Management
static bool can_share_led(uint8_t led_index, uint8_t new_priority) {
    if (led_index >= CONFIG_RGBLED_WIDGET_LED_COUNT) {
        return false;
    }
    
    struct led_state *state = &led_states[led_index];
    
    // Critical battery status can never be overridden
    if (state->priority == PRIORITY_CRITICAL_BATTERY) {
        return false;
    }
    

    // Higher priority can override lower priority
    if (new_priority <= state->priority) {
        return true;
    }
    
    // Same priority can share if LED is marked as shareable
    if (new_priority == state->priority && state->is_shared) {
        return true;
    }
    
    return false;
}

static int set_led_with_sharing(uint8_t led_index, uint8_t color_idx, uint8_t priority, 
                               bool persistent, uint32_t share_timeout_ms) {
    if (led_index >= CONFIG_RGBLED_WIDGET_LED_COUNT) {
        return -EINVAL;
    }
    
    struct led_state *state = &led_states[led_index];
    
    // Check if we can use this LED
    if (!can_share_led(led_index, priority)) {
        LOG_DBG("Cannot share LED %d (current priority %d, requested %d)", 
                led_index, state->priority, priority);
        return -EBUSY;
    }
    
    // Save current state if this is the first share
    if (!state->is_shared) {
        state->base_color = state->current_color;
    }
    
    // Update LED state
    state->priority = priority;
    state->is_shared = (share_timeout_ms > 0);
    state->is_persistent = persistent;
    
    if (share_timeout_ms > 0) {
        state->share_end_time = k_uptime_get_32() + share_timeout_ms;
        state->share_timeout_ms = share_timeout_ms;
    } else {
        state->share_end_time = 0;
        state->share_timeout_ms = 0;
    }
    
    // Set the LED color
    ws2812_set_led(led_index, color_idx);
    schedule_led_update();
    
    LOG_DBG("Set LED %d to color %d (priority %d, is_shared %s)", 
            led_index, color_idx, priority, state->is_shared ? "yes" : "no");
    
    return 0;
}

// Return shared LED to base status
static void return_shared_led(uint8_t led_index) {
    if (led_index >= CONFIG_RGBLED_WIDGET_LED_COUNT) {
        return;
    }
    
    struct led_state *state = &led_states[led_index];
    
    if (state->is_shared) {
        ws2812_set_led(led_index, state->base_color);
        state->is_shared = false;
        state->priority = PRIORITY_AMBIENT;
        state->status_type = STATUS_CUSTOM;
        state->share_end_time = 0;
        state->share_timeout_ms = 0;
        
        // 【纯净修复核心 1】：超时归还控制权时，强行终止任何呼吸/闪烁动画，恢复静态底色
        state->anim.type = ANIM_STATIC; 
        
        LOG_DBG("Returned shared LED %d to base color %d", led_index, state->base_color);

        /* 【修复白灯卡死】：base_color 可能是抢灯那一刻的层颜色（例如按住 FN 时
         * 蓝牙事件把底色存成白色）。超时后如果直接恢复 base_color，松开 FN 也
         * 不会熄灭。这里改为按当前实际最高层重新计算一次层颜色。 */
#if SHOW_LAYER_COLORS
        update_layer_color();
#endif
        /* 蓝牙蓝灯到期归还时，如果 Caps 还开着，黄灯要重新压回层色之上
         * （层色优先级 3 低于 Caps 2，必须显式补一次，否则会变成层色/黑）。 */
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_SHOW_CAPSLOCK)
        if (caps_lock_on) {
            set_status_led(STATUS_CAPSLOCK, CONFIG_RGBLED_WIDGET_CAPSLOCK_COLOR, 0, true);
        }
#endif
    }
    schedule_led_update();
}

// Check for expired shared LEDs
static void check_shared_led_timeouts(void) {
    uint32_t current_time = k_uptime_get_32();
    
    for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
        struct led_state *state = &led_states[i];
        
        if (state->is_shared && state->share_end_time > 0 && 
            current_time >= state->share_end_time) {
            LOG_DBG("Shared LED %d timed out; restoring base color", i);
            return_shared_led(i);
        }
    }
}

/* The sole WS2812 scheduler: animation frames and temporary-status expiry. */
static void schedule_led_update(void) {
    if (!led_timeout_work_ready) {
        return;
    }

    uint32_t now = k_uptime_get_32();
    int32_t nearest_delay_ms = INT_MAX;

    for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
        const struct led_state *state = &led_states[i];
        if (state->anim.type != ANIM_STATIC &&
            CONFIG_RGBLED_WIDGET_ANIMATION_TICK_MS < nearest_delay_ms) {
            nearest_delay_ms = CONFIG_RGBLED_WIDGET_ANIMATION_TICK_MS;
        }

        if (state->is_shared && state->share_end_time > 0) {
            int32_t delay_ms = (int32_t)(state->share_end_time - now);
            if (delay_ms < nearest_delay_ms) {
                nearest_delay_ms = delay_ms;
            }
        }
    }

    if (nearest_delay_ms == INT_MAX) {
        k_work_cancel_delayable(&led_timeout_work);
    } else {
        k_work_reschedule(&led_timeout_work,
                          nearest_delay_ms <= 0 ? K_NO_WAIT : K_MSEC(nearest_delay_ms));
        return;
    }

    if (ext_power_dev && CONFIG_RGBLED_WIDGET_EXT_POWER_TIMEOUT_MS > 0) {
        k_mutex_lock(&ws2812_mutex, K_FOREVER);
        bool can_power_off = ext_power_is_on && ws2812_strip_can_power_off_locked();
        k_mutex_unlock(&ws2812_mutex);
        if (can_power_off) {
            k_work_reschedule(&ext_power_off_work,
                              K_MSEC(CONFIG_RGBLED_WIDGET_EXT_POWER_TIMEOUT_MS));
        }
    }
}

static void led_timeout_handler(struct k_work *work) {
    ARG_UNUSED(work);

    check_shared_led_timeouts();
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_ANIMATIONS)
    update_all_animations();
#endif
    schedule_led_update();
}

int ws2812_set_status_led(enum status_type status_type, uint8_t color_idx, 
                         uint16_t duration_ms, bool persistent) {
    return set_status_led(status_type, color_idx, duration_ms, persistent);
}

// Public API wrappers for enhanced indication functions
int ws2812_indicate_battery_enhanced(void) {
    return indicate_battery_enhanced();
}

int ws2812_indicate_connectivity_enhanced(void) {
    return indicate_connectivity_ws2812();
}

int ws2812_indicate_layer_enhanced(bool use_shared) {
    return indicate_layer_enhanced(use_shared);
}

// Public API wrappers for LED sharing functions
int ws2812_return_shared_led(uint8_t led_index) {
    return_shared_led(led_index);
    return 0;
}

bool ws2812_can_share_led(uint8_t led_index, uint8_t priority) {
    return can_share_led(led_index, priority);
}

// Public API wrapper for animation updates
void ws2812_update_animations(void) {
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_ANIMATIONS)
    update_all_animations();
#endif
}

static void indicate_connectivity_internal(void) {
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_WS2812)
    // Use enhanced connectivity indication for WS2812
    indicate_connectivity_ws2812();
    return;
#endif // Enhanced vs original
}

static int led_output_listener_cb(const zmk_event_t *eh) {
    if (initialized && current_activity_state == ZMK_ACTIVITY_ACTIVE) {
        /* 切换通道 = 换了主机，上一台主机的 Caps 状态对这台无效。
         * 不在这里清的话，蓝灯提示结束后会把旧主机的黄灯铺回来，看起来像
         * 新主机的 Caps 开着。清掉后等新主机自己下发 LED 状态再亮。 */
        drop_stale_caps_state();
        indicate_connectivity();
    }
    return 0;
}

// debouncing to ignore all but last connectivity event, to prevent repeat blinks
static struct k_work_delayable indicate_connectivity_work;
static void indicate_connectivity_cb(struct k_work *work) { indicate_connectivity_internal(); }
void indicate_connectivity() { k_work_reschedule(&indicate_connectivity_work, K_MSEC(16)); }

ZMK_LISTENER(led_output_listener, led_output_listener_cb);

#if !IS_ENABLED(CONFIG_ZMK_SPLIT) || IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
// run led_output_listener_cb on endpoint and BLE profile change (on central)
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_CONN_SHOW_USB)
ZMK_SUBSCRIPTION(led_output_listener, zmk_endpoint_changed);
#endif
#if IS_ENABLED(CONFIG_ZMK_BLE)
ZMK_SUBSCRIPTION(led_output_listener, zmk_ble_active_profile_changed);
#endif // IS_ENABLED(CONFIG_ZMK_BLE)
#elif IS_ENABLED(CONFIG_ZMK_SPLIT_BLE)
// run led_output_listener_cb on peripheral status change event
ZMK_SUBSCRIPTION(led_output_listener, zmk_split_peripheral_status_changed);
#endif

#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
void indicate_battery(void) { indicate_battery_enhanced(); }

static int led_battery_listener_cb(const zmk_event_t *eh) {
    if (!initialized) {
        return 0;
    }
    if (current_activity_state != ZMK_ACTIVITY_ACTIVE) {
        return 0;
    }
    bool is_usb_event = (as_zmk_usb_conn_state_changed(eh) != NULL);
    struct zmk_battery_state_changed *bat_ev = as_zmk_battery_state_changed(eh);
    bool is_charging = zmk_usb_is_powered();

#if IS_ENABLED(CONFIG_RGBLED_WIDGET_WS2812)
    if (bat_ev != NULL && bat_ev->state_of_charge > 0) {
        last_valid_battery_level = bat_ev->state_of_charge;
    }
#endif
    // ==================== 新增：EMA 低通滤波平滑监听 ====================
    #if IS_ENABLED(CONFIG_ZMK_SPLIT) && !IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
        static float smoothed_battery = -1.0f;       
        static uint8_t last_notified_level = 0;      
        
        if (bat_ev != NULL) {
            uint8_t current_level = bat_ev->state_of_charge;
            
            if (!is_charging) {
                if (smoothed_battery < 0.0f) {
                    smoothed_battery = (float)current_level;
                    last_notified_level = current_level;
                } else {
                    smoothed_battery = (smoothed_battery * 0.9f) + ((float)current_level * 0.1f);
                }
                
                uint8_t display_level = (uint8_t)(smoothed_battery + 0.5f);
                
                if (display_level == last_notified_level) {
                    return 0; 
                }
                
                last_notified_level = display_level;
                bat_ev->state_of_charge = display_level; 
            } else {
                // 【充电状态】：允许数据随充电上涨，并同步内部 EMA 记忆
                smoothed_battery = (float)current_level;
                last_notified_level = current_level;
            }
        }
    #endif
    // ===================================================================


    /*
     * USB 插拔、充电中、以及电池供电下的电量变化都要重新评估。
     * 之前只在 USB 事件/充电时调用，导致放电过程中跨过 20% 阈值
     * 不会亮红灯，只有开机或空闲唤醒时才补上。
     */
    if (is_usb_event || is_charging || bat_ev != NULL) {
        indicate_battery();
    }

    return 0;
}

// run led_battery_listener_cb on battery state change event
ZMK_LISTENER(led_battery_listener, led_battery_listener_cb);
ZMK_SUBSCRIPTION(led_battery_listener, zmk_battery_state_changed);
ZMK_SUBSCRIPTION(led_battery_listener, zmk_usb_conn_state_changed);
#endif // IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)

#if IS_ENABLED(CONFIG_RGBLED_WIDGET_SHOW_CAPSLOCK)
#if !IS_ENABLED(CONFIG_ZMK_SPLIT) || IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
// ==================== Caps Lock Listener ====================
static int led_capslock_listener_cb(const zmk_event_t *eh) {
    struct zmk_hid_indicators_changed *ev = as_zmk_hid_indicators_changed(eh);
    if (ev == NULL) {
        return 0;
    }

    // 提取大写锁定状态（通过按位与判断 Bit 1 是否为 1）
    bool caps_on = (ev->indicators & ZMK_LED_CAPSLOCK_BIT) != 0;
    /* 先记状态，再决定要不要点灯：空闲期间 Caps 事件（例如用 Caps 唤醒）
     * 必须把状态记下来，否则唤醒时按 caps_lock_on 补黄灯会读到旧值。 */
    caps_lock_on = caps_on;

    if (!initialized || current_activity_state != ZMK_ACTIVITY_ACTIVE) {
        return 0; // 空闲/未初始化：只记录状态，不碰灯
    }

    /* 蓝牙提示（连接 5s 蓝常亮 / 广播 20s 蓝闪）期间按 Caps：灯不动。
     * 这里只更新 caps_lock_on，不去抢灯——蓝灯优先级更高，set_status_led 会被
     * 仲裁拒绝，蓝灯照原节奏走完；提示结束后 return_shared_led() 会按
     * caps_lock_on 把黄灯补回来（Caps 关闭则保持层色/黑）。 */
    
    uint8_t caps_led = CONFIG_RGBLED_WIDGET_CAPSLOCK_LED_INDEX;
    struct animation_state pattern = {0};
    
    if (caps_on) {
        pattern.type = ANIM_STATIC;
        pattern.start_color = CONFIG_RGBLED_WIDGET_CAPSLOCK_COLOR;
        
        // 下发到状态引擎，设为持久状态 (duration = 0, persistent = true)
        int ret = set_status_led(STATUS_CAPSLOCK, CONFIG_RGBLED_WIDGET_CAPSLOCK_COLOR, 0, true);
        
        // 【防穿插保护】：只有在成功接管了 LED（没有被低电量等更高优先级占用）时，才下发底层动画
        if (ret == 0 && caps_led < CONFIG_RGBLED_WIDGET_LED_COUNT) {
            set_led_pattern(caps_led, &pattern);
        }
        LOG_INF("Caps Lock is ON, setting LED %d to color %d", caps_led, CONFIG_RGBLED_WIDGET_CAPSLOCK_COLOR);
    } else {
        // 获取当前是否真的是 CapsLock 在亮着
        bool was_showing_caps = false;
        if (caps_led < CONFIG_RGBLED_WIDGET_LED_COUNT) {
            was_showing_caps = (led_states[caps_led].status_type == STATUS_CAPSLOCK);
        }
        
        // 从状态管理器中清除大写锁定占用
        ws2812_clear_status_led(STATUS_CAPSLOCK);
        
        // 只有当前 LED 真的是由 CapsLock 控制时，才把底面重新铺一遍
        if (was_showing_caps) {
            /* charger 正在红闪时不能直接写 SPI，否则会把红灯打成黄色 */
            if (!unit60_charger_led_owned()) {
                pattern.type = ANIM_STATIC;
                pattern.start_color = led_layer_color;
                set_led_pattern(caps_led, &pattern);
            }

            // 【新增找回逻辑】：大写关闭后，如果依然插着数据线，主动唤醒充电指示灯
  #if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
            if (zmk_usb_is_powered() && zmk_battery_state_of_charge() < 99) {
                indicate_battery(); 
            }
  #endif
        }
        LOG_INF("Caps Lock is OFF, returning LED %d to layer color", caps_led);
    }
    
    return 0;
}

// 注册监听器到 ZMK 事件系统
ZMK_LISTENER(led_capslock_listener, led_capslock_listener_cb);
ZMK_SUBSCRIPTION(led_capslock_listener, zmk_hid_indicators_changed);

#endif // End of Central-only check
#endif // IS_ENABLED(CONFIG_RGBLED_WIDGET_SHOW_CAPSLOCK)


#if SHOW_LAYER_COLORS
void update_layer_color(void) {
    uint8_t index = zmk_keymap_highest_layer_active();

    // 【关键修复】去掉条件判断，每次都强制刷新层颜色，避免偶发FN层黄灯常亮bug
    led_layer_color = layer_color_idx[index];

#if IS_ENABLED(CONFIG_RGBLED_WIDGET_WS2812)
    set_status_led(STATUS_LAYER, led_layer_color, 0, true);
    LOG_INF("Setting enhanced layer color to %s for layer %d", color_names[led_layer_color], index);
#endif
}

static int led_layer_color_listener_cb(const zmk_event_t *eh) {
    if (initialized && current_activity_state == ZMK_ACTIVITY_ACTIVE) {
        update_layer_color();
    }
    return 0;
}

ZMK_LISTENER(led_layer_color_listener, led_layer_color_listener_cb);
ZMK_SUBSCRIPTION(led_layer_color_listener, zmk_layer_state_changed);
#endif // SHOW_LAYER_COLORS

// Activity state listener — always active regardless of SHOW_LAYER_COLORS
static int led_activity_listener_cb(const zmk_event_t *eh) {
    struct zmk_activity_state_changed *ev = as_zmk_activity_state_changed(eh);
    if (ev == NULL) {
        return 0;
    }

    current_activity_state = ev->state;

    switch (ev->state) {
    case ZMK_ACTIVITY_ACTIVE:
        LOG_INF("Activity ACTIVE, restoring LED state");
        /* 唤醒本身不点灯：没有明确指令（Caps / 层 / 低电）时保持熄灭。
         * - 低电红：indicate_battery() 内部自己判断，>20% 或 USB 供电时什么都不画
         * - 层色：只在唤醒这一刻确实有非 Base 层被按住时才铺（例如就是按 FN 唤醒的）；
         *   正常的层切换由 zmk_layer_state_changed 监听器负责，不在这里抢先画
         * - Caps 黄：只在进入空闲前 Caps 本来就是打开态时补回；关着就什么都不做，
         *   保证"没有指令，唤醒不点灯"
         * - 蓝牙蓝：本来就不在唤醒时重放
         */
#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
        indicate_battery();
#endif
#if SHOW_LAYER_COLORS
        if (zmk_keymap_highest_layer_active() > 0) {
            update_layer_color();
        }
#endif
        /* Caps 在进入空闲前是打开态：唤醒后补回黄灯（重启前状态不能丢）。
         * Caps 本来就是关的，这里什么都不做——没有指令不点灯。 */
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_SHOW_CAPSLOCK)
        if (caps_lock_on) {
            set_status_led(STATUS_CAPSLOCK, CONFIG_RGBLED_WIDGET_CAPSLOCK_COLOR, 0, true);
        }
#endif
        break;
    case ZMK_ACTIVITY_IDLE:
    case ZMK_ACTIVITY_SLEEP:
        if (unit60_charger_led_owned()) {
            LOG_INF("Activity IDLE but charger owns LED, keep charging indication");
            break;
        }
        // 60s 无操作统一灭灯：低电红也不例外，避免红灯长期点亮耗电/晃眼。
        // 按任意键恢复活动后，battery listener 会重新把低电红铺回来。
        LOG_INF("Activity %s, turning off LEDs and ext_power",
                ev->state == ZMK_ACTIVITY_IDLE ? "IDLE" : "SLEEP");
        if (led_timeout_work_ready) {
            k_work_cancel_delayable(&led_timeout_work);
        }
        k_mutex_lock(&ws2812_mutex, K_FOREVER);
        for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
            led_colors[i] = (struct led_rgb){0, 0, 0};
            led_states[i].current_color = 0;
            led_states[i].base_color = 0;
            led_states[i].status_type = STATUS_CUSTOM;
            led_states[i].priority = PRIORITY_AMBIENT;
            led_states[i].is_shared = false;
            led_states[i].is_persistent = false;
            led_states[i].share_end_time = 0;
            led_states[i].share_timeout_ms = 0;
            led_states[i].anim.type = ANIM_STATIC;
        }
        ws2812_update_strip_locked();
        if (ext_power_dev && ext_power_is_on) {
            k_work_cancel_delayable(&ext_power_off_work);
            ext_power_disable(ext_power_dev);
            ext_power_is_on = false;
            strip_cache_valid = false;
            LOG_INF("ext_power OFF (activity state change)");
        }
        k_mutex_unlock(&ws2812_mutex);
        break;
    }
    return 0;
}

ZMK_LISTENER(led_activity_listener, led_activity_listener_cb);
ZMK_SUBSCRIPTION(led_activity_listener, zmk_activity_state_changed);

#if !IS_ENABLED(CONFIG_ZMK_SPLIT) || IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)
void indicate_layer(void) {
    // Enhanced layer indication with sharing support
    indicate_layer_enhanced(true); // Enable sharing for backward compatibility
}
#endif // !IS_ENABLED(CONFIG_ZMK_SPLIT) || IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL)

#if SHOW_LAYER_CHANGE
static struct k_work_delayable layer_indicate_work;

static int led_layer_listener_cb(const zmk_event_t *eh) {
    // ignore if not initialized yet, layer off events, or inactive state
    if (initialized && current_activity_state == ZMK_ACTIVITY_ACTIVE &&
        as_zmk_layer_state_changed(eh)->state) {
        k_work_reschedule(&layer_indicate_work, K_MSEC(CONFIG_RGBLED_WIDGET_LAYER_DEBOUNCE_MS));
    }
    return 0;
}

static void indicate_layer_cb(struct k_work *work) { indicate_layer(); }

ZMK_LISTENER(led_layer_listener, led_layer_listener_cb);
ZMK_SUBSCRIPTION(led_layer_listener, zmk_layer_state_changed);
#endif // SHOW_LAYER_CHANGE


/*
 * charger 的红闪窗口结束（或拔线）后由 unit60_charger.c 调用：
 * 把被压制期间应有的状态重新铺一遍。
 * 只重铺“持久态”（低电红 / 层色 / Caps 黄），不重播蓝牙那 5 秒蓝灯，
 * 避免每插一次线就多闪一次蓝。
 */
void ws2812_resync_after_charger(void) {
    if (!initialized) {
        return;
    }

    /* 空闲/休眠中不要重铺：charger 红闪跑完可能正好落在 60s 空闲之后，
     * 这里若无条件重绘，会把刚被清掉的层色/低电红又点亮，且再没有事件来关它。 */
    if (current_activity_state != ZMK_ACTIVITY_ACTIVE) {
        LOG_DBG("Skip resync: activity state %d", current_activity_state);
        return;
    }

#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
    indicate_battery();
#endif

#if SHOW_LAYER_COLORS
    update_layer_color();
#endif

#if IS_ENABLED(CONFIG_RGBLED_WIDGET_SHOW_CAPSLOCK)
    if (caps_lock_on) {
        set_status_led(STATUS_CAPSLOCK, CONFIG_RGBLED_WIDGET_CAPSLOCK_COLOR, 0, true);
    }
#endif
}

extern void led_process_thread(void *d0, void *d1, void *d2) {
    ARG_UNUSED(d0);
    ARG_UNUSED(d1);
    ARG_UNUSED(d2);

    k_work_init_delayable(&indicate_connectivity_work, indicate_connectivity_cb);
#if SHOW_LAYER_CHANGE
    k_work_init_delayable(&layer_indicate_work, indicate_layer_cb);
#endif

    // 初始化硬件电源开关，并确保开机时通电
#if IS_ENABLED(CONFIG_RGBLED_WIDGET_WS2812)
    k_work_init_delayable(&led_timeout_work, led_timeout_handler);
    led_timeout_work_ready = true;
#endif
    ext_power_dev = device_get_binding("EXT_POWER");
    if (ext_power_dev) {
        k_work_init_delayable(&ext_power_off_work, ext_power_off_handler);
        int power_state = ext_power_get(ext_power_dev);
        if (power_state < 0) {
            LOG_ERR("Failed to read WS2812 external power state (%d)", power_state);
            ext_power_is_on = false;
        } else {
            ext_power_is_on = power_state != 0;
        }
    }

    while (true) {
        bool is_active = false;
        bool has_lit_led = false; // 记录是否有灯亮着

        for (int i = 0; i < CONFIG_RGBLED_WIDGET_LED_COUNT; i++) {
            if (led_states[i].anim.type != ANIM_STATIC || led_states[i].share_end_time > 0) {
                is_active = true;
            }
            if (led_states[i].current_color != 0) {
                has_lit_led = true;
            }
        }

        // ===== 看门狗逻辑：无动画且黑屏时，倒数断电 =====
        if (ext_power_dev && CONFIG_RGBLED_WIDGET_EXT_POWER_TIMEOUT_MS > 0) {
            if (unit60_charger_led_owned()) {
                /* charger 正在用灯，别把 WS2812 供电掐掉 */
                k_work_cancel_delayable(&ext_power_off_work);
            } else if (has_lit_led || is_active) {
                k_work_cancel_delayable(&ext_power_off_work);
            } else {
                if (ext_power_is_on && k_work_delayable_remaining_get(&ext_power_off_work) == 0) {
                    k_work_reschedule(&ext_power_off_work,
                                      K_MSEC(CONFIG_RGBLED_WIDGET_EXT_POWER_TIMEOUT_MS));
                }
            }
        }
        // =======================================================

        // 动画与超时全部由 led_timeout_work 调度，这里只做电源看门狗轮询

#if IS_ENABLED(CONFIG_ZMK_BLE) &&                                                            \
    (!IS_ENABLED(CONFIG_ZMK_SPLIT) || IS_ENABLED(CONFIG_ZMK_SPLIT_ROLE_CENTRAL))
        /* ZMK 只在"切换通道"时给事件，链路真正连上/断开没有事件源。
         * 不补这一层的话，在广播闪 20s 期间连上主机，蓝灯会继续闪到 20s 结束；
         * 这里 500ms 轮询链路状态，变化时补一次标准指示（连上=蓝常亮5s，断开=灭）。 */
        {
            static bool ble_link_known = false;
            static bool ble_link_last = false;
            bool ble_link_now =
                (zmk_endpoint_get_selected().transport != ZMK_TRANSPORT_USB) &&
                zmk_ble_active_profile_is_connected();

            if (ble_link_known && initialized &&
                current_activity_state == ZMK_ACTIVITY_ACTIVE && ble_link_now != ble_link_last) {
                indicate_connectivity();
            }
            ble_link_known = true;
            ble_link_last = ble_link_now;
        }
#endif

        k_sleep(K_MSEC(500));
    }
}

// define led_process_thread with stack size 1024, start running it 100 ms after
// boot
K_THREAD_DEFINE(led_process_tid, 1024, led_process_thread, NULL, NULL, NULL,
                K_LOWEST_APPLICATION_THREAD_PRIO, 0, 100);

extern void led_init_thread(void *d0, void *d1, void *d2) {
    ARG_UNUSED(d0);
    ARG_UNUSED(d1);
    ARG_UNUSED(d2);

#if IS_ENABLED(CONFIG_RGBLED_WIDGET_WS2812)
    // Initialize WS2812 strip for enhanced mode
    ws2812_strip_init();
#endif

#if IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)
    // check and indicate battery level on thread start
    LOG_INF("Indicating initial battery status");

    indicate_battery();

    // wait until blink should be displayed for further checks
    k_sleep(K_MSEC(CONFIG_RGBLED_WIDGET_BATTERY_BLINK_MS + CONFIG_RGBLED_WIDGET_INTERVAL_MS));
#endif // IS_ENABLED(CONFIG_ZMK_BATTERY_REPORTING)

    // check and indicate current profile or peripheral connectivity status
    LOG_INF("Indicating initial connectivity status");
    indicate_connectivity();

#if SHOW_LAYER_COLORS
    LOG_INF("Setting initial layer color");
    update_layer_color();
#endif // SHOW_LAYER_COLORS

    initialized = true;
    LOG_INF("Finished initializing LED widget");
}

// run init thread on boot for initial battery+output checks
K_THREAD_DEFINE(led_init_tid, 1024, led_init_thread, NULL, NULL, NULL,
                K_LOWEST_APPLICATION_THREAD_PRIO, 0, 200);
