# 三色 LED 已移除，原 unit60_led.c（蓝牙 profile 颜色指示）不再编译
# 全部状态指示由 WS2812 单颗承担（本地 rgbled_widget + 自定义充电检测）

# BQ24075 充电状态检测（CHG → P1.13）
zephyr_library_sources(unit60_charger.c)

# 充满电绿常亮（作为最低优先级背景色，Caps/FN/蓝牙可覆盖）
zephyr_library_sources(unit60_full_charge.c)

# 本地 rgbled_widget（基于 hitsmaxft fork，已修复 ZMK main API 兼容）
# 修复内容：zmk_endpoint_get_selected() -> zmk_endpoints_selected()（返回指针）
zephyr_library_sources(rgbled_widget/src/widget.c)
zephyr_library_include_directories(rgbled_widget/include)
# ZMK app include path（板卡级编译需要手动添加，否则找不到 zmk/battery.h 等头文件）
# CMAKE_SOURCE_DIR 在 ZMK 构建里指向 zmk/app
zephyr_library_include_directories(${CMAKE_SOURCE_DIR}/include)
