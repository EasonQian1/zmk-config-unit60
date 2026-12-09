# unit60 ZMK Firmware

基于 [zmkfirmware/zmk](https://github.com/zmkfirmware/zmk) 官方 main 分支的 unit60 键盘固件配置。

## 硬件规格

| 项目 | 规格 |
|------|------|
| MCU | nRF52840 (E73-2G4M08S1C 模块) |
| 布局 | 65% 62 键 |
| 无线 | 蓝牙 5.0 BLE |
| 有线 | USB-C |
| 电池管理 | BQ24075 充电芯片 |
| 电量计 | MAX17048 (I2C) |
| 晶振 | 外部 32.768KHz |
| RGB | WS2812 单颗 (经 SN74LV1T125 缓冲, P0.20) |
| 系统空闲 | 60 秒无操作后指示灯熄灭（深度睡眠已关闭，Windows 回连兼容） |

## 功能特性

### 已启用
- ✅ 62 键 65% 布局（含独立方向键区）
- ✅ 蓝牙双模（USB + BLE，5 通道切换）
- ✅ ZMK Studio 支持（运行时键位编辑）
- ✅ WS2812 单颗全状态指示（charger 插线提示 + widget 自动状态）
- ✅ BQ24075 充电状态检测（充电中/充满/放电三态）
- ✅ MAX17048 电量监测（硬件算法自动校准，无需手动配置映射）
- ✅ DC/DC 功耗优化（REG0 高压 + REG1 内核）
- ✅ 外部 32.768KHz 晶振
- ✅ 组合键（Combos，需在 keymap 中手动定义后编译）

### 已禁用
- ❌ EC11 编码器
- ❌ 蜂鸣器
- ❌ 三色 LED（已合并到 WS2812 单颗）
- ❌ widget USB 连接提示（由 charger 插线提示替代）
- ❌ 高/中电量背景颜色（仅低电量红色显示）

## 键位说明

### 基础层（Base）

| 行 | 键位（从左到右） |
|----|-----------------|
| 第1行（15键） | `Esc` `1` `2` `3` `4` `5` `6` `7` `8` `9` `0` `-` `=` `⌫ Backspace` `⌦ Delete` |
| 第2行（14键） | `Tab` `Q` `W` `E` `R` `T` `Y` `U` `I` `O` `P` `\` `[` `]` |
| 第3行（13键） | `Caps Lock` `A` `S` `D` `F` `G` `H` `J` `K` `L` `Enter` `;` `'` |
| 第4行（13键） | `LShift` `Z` `X` `C` `V` `B` `N` `M` `/` `RShift` `,` `.` `↑` |
| 第5行（7键） | `LCtrl` `LAlt` `Space` `FN` `←` `↓` `→` |

### F1 层（Function 1，按住 FN 触发）

| 行 | 键位（从左到右） |
|----|-----------------|
| 第1行（15键） | `-` `F1` `F2` `F3` `F4` `F5` `F6` `F7` `F8` `F9` `F10` `F11` `F12` `-` `Delete` |
| 第2行（14键） | `BT_CLR` `BT0` `BT1` `BT2` `BT3` `BT4` `-` `-` `-` `-` `-` `-` `-` `-` |
| 第3行（13键） | `bootloader` `-` `-` `-` `-` `-` `-` `-` `-` `-` `-` `-` `-` |
| 第4行（13键） | `studio_unlock` `-` `-` `-` `-` `-` `-` `-` `-` `-` `-` `-` `-` |
| 第5行（7键） | `-` `-` `-` `-` `-` `-` `-` |

**F1 层特殊键说明：**
- `BT_CLR`（Tab 位）：清除所有蓝牙绑定
- `BT0`~`BT4`（Q/W/E/R/T 位）：切换蓝牙配置文件 0-4
- `bootloader`（Caps 位）：进入 UF2 刷机模式
- `studio_unlock`（LShift 位）：解锁 ZMK Studio 配置权限
- ESC 位为 `&trans`，按住 FN 时仍输出基础层 ESC
- 软复位 `sys_reset` 已移除（PCB 有电池开关，断电即冷启动）；方向键已从本层移除，基础层右下角另有 ← ↓ → 与独立 ↑

> F2、F3 层目前为全透明（`&trans`），预留未使用。

## 灯光指示

> 单颗 WS2812（索引 0），所有状态共享。由 **unit60_charger.c**（插线提示）与 **rgbled_widget**（自动状态）分时控制，二者不会同时写 LED。

### 一、控制权划分

| 阶段 | 控制者 | 范围 |
|------|--------|------|
| 插线提示 | unit60_charger.c | 插线后前 3 秒 |
| 自动状态 | rgbled_widget | 3 秒后 / 未插线时 |

---

### 二、插线提示（charger，仅前 3 秒）

- **触发**：`zmk_usb_is_powered()` 检测到 USB 供电（插线沿，每 100ms 轮询）
- **充电判断**：依据 BQ24075 **CHG 引脚**（P1.13，开漏低有效）——低=正在充电，高=充满/只插线

| 插线时状态 | CHG 引脚 | 灯光 | RGB | 频率 | 持续 |
|-----------|---------|------|-----|------|------|
| 充电中 | 低（有效） | 🔴 红色慢闪 | (255,0,0) | 1Hz（500ms亮/500ms灭） | 3 秒（闪 3 下） |
| 已充满 / 只插线 | 高（无效） | 🟢 绿色常亮 | (0,200,0) | - | 3 秒 |

- 3 秒后或拔线 → `go_idle()` 停写，LED 交给 widget

---

### 三、Widget 自动状态（3 秒后 / 未插线时）

按代码 `widget.c` 的完整逻辑：

**1. 上电启动**（`led_init_thread`，启动延迟 200ms）
```
初始化 WS2812 → 电池指示 → 等待(BATTERY_BLINK_MS+INTERVAL_MS=2500ms) → 连接指示 → 层颜色
```

**2. 蓝牙（5 通道统一蓝色，1Hz = 亮 500ms / 灭 500ms）**
| 状态 | 灯光 | 动画 | 周期 | 时长 |
|------|------|------|------|------|
| 已连接 | 🔵 蓝色常亮 | STATIC | - | 5 秒 |
| 搜索/配对中 | 🔵 蓝色闪烁 | BLINK | 1000ms | 20 秒（闪 20 次） |
| 断开/等待回连 | 🔵 蓝色闪烁 | BLINK | 1000ms | 20 秒（闪 20 次） |

**3. 层状态**：Base 层 ⚫ 熄灭；FN1/FN2/FN3 层 ⚪ 白色常亮

**4. 电量**：>20% ⚫ 不显示；<20% 🔴 红色快闪（400ms）；<5% 临界同红色快闪；充电期间（USB 供电）widget 不写电量

**5. Caps Lock**：开启 🟡 黄色常亮，关闭 ⚫ 熄灭

**6. 系统空闲**：60 秒无操作后 ⚫ 熄灭（`IDLE_TIMEOUT=60000`，深度睡眠已关）

---

### 四、优先级

charger 插线前 3 秒直接覆盖一切；widget 内部按代码 `PRIORITY_*`：

| 优先级 | 状态 |
|--------|------|
| 0（最高） | 临界电量（<5%） |
| 1 | Caps Lock |
| 2 | 蓝牙变化 / 低电量（<20%） |
| 3 | 层变化 |
| 4 | 手动触发 |
| 5 | 环境 / 背景 |

---

### 五、颜色总览

| 颜色 | RGB / 索引 | 含义 | 控制者 |
|------|-----------|------|--------|
| 🔴 红 | (255,0,0) | 充电中（前 3 秒） | charger |
| 🟢 绿 | (0,200,0) | 充满 / 只插线（前 3 秒） | charger |
| 🔴 红 | 索引 1 | 低电量 / 临界（快闪） | widget |
| 🟡 黄 | 索引 3 | Caps Lock | widget |
| 🔵 蓝 | 索引 4 | 蓝牙 | widget |
| ⚪ 白 | 索引 7 | FN 层 | widget |
| ⚫ 熄灭 | 索引 0 | 空闲 / 正常电量 | - |

---

### 六、关键规则

1. **charger 仅插线后前 3 秒写 LED**，之后完全停写
2. **charger 与 widget 永不同时写 LED**（避免冲突闪烁）
3. **所有状态共享单颗 LED**（BATTERY/CONN/CAPSLOCK/LAYER_INDEX=0）
4. **电量 ≥20% 不显示颜色**；低电量 <20% 红色快闪、临界 <5% 最高优先
5. **蓝牙全通道统一蓝色**；USB 连接提示已禁用（charger 替代）
6. **充电期间（USB 供电）widget 不写电量**，由插线提示覆盖

---

### 七、典型场景

- **正常使用**：上电电池指示（正常不亮）→ 蓝牙已连接蓝常亮 5 秒 → 熄灭；FN 白、Caps 黄、60 秒空闲熄灭
- **配对/重连**：进入配对或未连接等待 → 蓝色 1Hz 闪烁 20 次（20 秒）→ 熄灭
- **插线充电**：插线（未充满）→ 红色慢闪 3 下 → 熄灭 → widget 接管；充满 → 绿色常亮 3 秒
- **低电量**：<20% → 红色快闪；插线充电 → 红色慢闪覆盖；拔线 → 恢复快闪
- **不接电池只插 USB**：检测到 USB + CHG=高 → 绿色常亮 3 秒 → 熄灭（验证插线检测）

---
## 文件结构

```
zmk-eason60-rev_e/
├── .github/workflows/build.yml    # GitHub Actions 构建配置
├── .gitignore
├── build.yaml                      # 构建矩阵（unit60@rev_e）
├── README.md                       # 本文件
└── config/
    ├── west.yml                    # ZMK 源码引用（zmkfirmware/zmk main，widget 已本地化）
    └── boards/Eason/unit60/
        ├── board.cmake
        ├── board.yml
        ├── CMakeLists.txt          # 编译配置（含本地 widget）
        ├── Kconfig.defconfig
        ├── Kconfig.unit60          # 板卡配置（含合并的 widget Kconfig）
        ├── pre_dt_board.cmake
        ├── revision.cmake
        ├── unit60.dts              # 板卡设备树（DC/DC 配置）
        ├── unit60.zmk.yml          # 板卡元数据
        ├── unit60_charger.c        # BQ24075 充电检测（自定义模块）
        ├── unit60_rev_e.overlay    # rev_e 覆盖（矩阵/引脚/外设）
        ├── unit60_rev_e.keymap     # 键位映射（62 键）
        ├── unit60_rev_e-layouts.dtsi  # 物理布局坐标
        ├── unit60_rev_e-transforms.dtsi # 矩阵映射
        ├── unit60_rev_e-pinctrl.dtsi   # 引脚控制
        ├── unit60_rev_e_defconfig      # Kconfig 配置（含 widget 全部配置）
        └── rgbled_widget/           # 本地 widget 源码（已修复 ZMK main API 兼容）
            ├── include/zmk_rgbled_widget/widget.h
            └── src/widget.c
```

## 自定义模块说明

### 1. unit60_charger.c（BQ24075 充电检测）

- 读取 P1.13（BQ24075 CHG，开漏低有效，内部上拉）
- VBUS 检测使用 ZMK 官方 API `zmk_usb_is_powered()`（与 widget 同一套通道；此前硬件寄存器方案读不到 VBUS 导致插线提示不亮）
- 插线后 3 秒内写 LED（充电中红色慢闪 / 充满绿色常亮），之后完全停写归还 widget
- 拔线立即停写

### 2. rgbled_widget（本地源码，已修复 ZMK main API 兼容）

基于 [hitsmaxft/zmk-rgbled-widget](https://github.com/hitsmaxft/zmk-rgbled-widget) fork（支持 WS2812），已本地化到 `config/boards/Eason/unit60/rgbled_widget/`：

**修复内容：**
- `zmk_endpoint_get_selected()` → `zmk_endpoints_selected()`（2 处，ZMK main 已改名，新 API 返回指针）
- 移除 west.yml 外部模块引用，改为本地编译，避免 API 不兼容导致蓝牙指示失效

**功能：**
- 支持 WS2812 SPI 驱动（单颗 LED，所有状态共享索引 0）
- 支持动画（闪烁/脉冲/常亮）
- 蓝牙 5 通道统一蓝色：已连接常亮 5 秒，配对/未连接 1Hz 闪烁 20 次（20 秒）
- FN 层白色常亮，Caps Lock 黄色常亮
- 低电量红色，高/中电量背景颜色已禁用

## 编译和刷入

### GitHub Actions 编译

1. 将本目录推送到 GitHub 仓库
2. Actions 自动触发构建
3. 构建完成后下载 artifact（zip）
4. 解压得到 `unit60_rev_e-zmk.uf2`

### 刷入固件

1. 键盘进入 bootloader 模式（连按两下 reset，或 FN+bootloader 键）
2. 电脑出现 U 盘
3. 将 UF2 文件拖入 U 盘
4. 自动重启完成刷入

### ZMK Studio 连接

1. 用 USB 线连接键盘
2. 打开 [ZMK Studio](https://zmk.studio/) 网页端或桌面端
3. 选择串口连接
4. 输入解锁码（默认无锁，直接连接）

> 注意：官方 ZMK Studio 不支持运行时创建宏/组合键，需在 keymap 文件中手动定义后编译烧录。

## 引脚分配

### 矩阵（7 列 × 10 行，col2row）

| 列 | 引脚 | 行 | 引脚 |
|----|------|----|------|
| COL0 | P1.10 | ROW0 | P0.02 |
| COL1 | P0.03 | ROW1 | P0.29 |
| COL2 | P0.04 | ROW2 | P0.31 |
| COL3 | P0.28 | ROW3 | P1.00 |
| COL4 | P1.06 | ROW4 | P0.26 |
| COL5 | P0.10 | ROW5 | P0.22 |
| COL6 | P1.02 | ROW6 | P0.08 |
|      |      | ROW7 | P0.09 |
|      |      | ROW8 | P1.04 |
|      |      | ROW9 | P1.11 |

### 其他引脚

| 功能 | 引脚 | 说明 |
|------|------|------|
| WS2812 | P0.20 | SPI3 MOSI，经 SN74LV1T125 缓冲 |
| MAX17048 SDA | P0.05 | I2C0 |
| MAX17048 SCL | P1.09 | I2C0 |
| BQ24075 CHG | P1.13 | 充电状态，开漏低有效 |
| BQ24075 PGOOD | P0.06 | 电源好，预留未用 |
| EXT_POWER | P0.30 | WS2812 电源控制 |

## 更新日志

> 按时间倒序排列，最新修改在最上方。

### 2026-12-09 灯光颜色调整（Caps 黄 / FN 白）+ 蓝牙指示节奏重定 + F1 层键位重构
- **颜色对调**：Caps Lock 由青色改为**黄色**（索引 3，新增 `CONFIG_RGBLED_WIDGET_CAPSLOCK_COLOR` 配置项，此前该颜色写死在 `widget.c` 的 `#define` 里）；FN 层（层 1/2/3）由黄色改为**白色**（索引 7）
- **蓝牙连接成功**：蓝色常亮由 3 秒延长为 **5 秒**
- **配对/广播中**：由蓝色呼吸脉冲（PULSE 500ms，30 秒）改为**蓝色 1Hz 闪烁 × 20 次**（BLINK 1000ms，20 秒）
- **断开/等待回连**：由 500ms 闪烁 3 秒改为**蓝色 1Hz 闪烁 × 20 次**（1000ms，20 秒）
- **F1 层键位**：Q/W/E/R/T 改为 Bluetooth 0-4（原 BT 键位于 E/R/T/Y/U，位置错位）；WASD 位的 ↑←↓→ 移除（基础层已有方向键）；`bootloader` 统一移至 Caps 位；`sys_reset` 全部删除
- **矩阵修正**：`, . ↑` 三键存在 3 循环错位（按 ↑ 出 `,`、按 `,` 出 `.`、按 `.` 出 ↑），修正 `unit60_rev_e-transforms.dtsi` 中 `RC(7,5)`/`RC(8,6)`/`RC(6,6)` 的对应关系，keymap 与键位图未改动
- **测试验证**：GitHub Actions 编译通过，Matrix 修正与键位改动待烧录实测

### 2026-09-29 充电指示灯红色慢闪3下 + 缺电红色快闪；README 灯光章节重构
- **充电指示灯**：插线充电中提示由橙色改为**红色慢闪 3 下**（`(255,140,0)`→`(255,0,0)`，1Hz，3 秒后熄灭交 widget）
- **缺电指示**：低电量 <20% 与临界 <5% 由常亮/脉冲改为**红色快闪**（ANIM_BLINK 400ms）
- **README 场景5**：新增"不接电池只插 USB"表现（检测到 USB + CHG=高 → 绿色常亮 3 秒，验证插线检测）
- **README 灯光章节重构**：标题改为"灯光指示"，完全按代码精简重写，修正优先级（临界电量最高）

### 2026-09-25 修复插线充电指示灯不亮（charger USB 检测改用 ZMK API）
- **问题现象**：插上充电线后充电指示灯不亮，但 3 秒后的其他指示（蓝牙/层/Caps 等）正常
- **根因分析**：`unit60_charger.c` 判断"USB 是否插入"用的是裸读 nRF52840 寄存器 `USBREGSTATUS` bit0(VBUSDETECT)，该寄存器依赖 USB 外设电源域激活，在充电供电场景下读不到 VBUS，导致"插线事件"永不触发、充电橙色/绿色提示不亮；而 widget 用 ZMK 官方 `zmk_usb_is_powered()` 能正确识别充电，所以后续指示正常
- **固件修复**：`unit60_charger.c` 的 `usb_vbus_present()` 从裸寄存器方案改为 ZMK 官方 API `zmk_usb_is_powered()`，与 rgbled_widget 使用同一套可靠检测
- **README 同步**：更正充电检测相关描述；蓝牙连接/断开提示时长确认保持 3000ms（3秒）
- **测试验证**：编译通过，待烧录实测插线充电橙色/绿色提示是否点亮

### 2026-09-10 修复断电后蓝牙profile不保存需手动切换的问题
- **问题现象**：在某蓝牙通道断电后，再次上电不会自动在该通道回连，需要手动切换一下通道才能连接上（手机平板也存在此问题，确认为固件问题）
- **根因分析**：ZMK 的 settings 保存防抖 `CONFIG_ZMK_SETTINGS_SAVE_DEBOUNCE` 默认 60000ms（60秒），切换蓝牙profile后需要等待60秒才会写入flash；通过电源开关断电通常在60秒内，导致profile选择未保存，上电后恢复到上次保存的旧profile
- **固件修复**：将 `CONFIG_ZMK_SETTINGS_SAVE_DEBOUNCE` 从默认 60000ms（60秒）减小到 5000ms（5秒），切换profile后5秒即写入flash，断电后也能恢复到正确的profile并自动回连
- **注意事项**：减小防抖值会略微增加flash写入频率，但对于蓝牙profile切换这种低频操作影响可忽略
- **测试验证**：编译通过，待烧录实测断电后profile恢复和自动回连

### 2026-09-10 优化断电开关后Windows蓝牙回连稳定性
- **问题现象**：使用键盘电源开关断电再上电后，键盘闪灯显示未连接，Windows显示已配对但实际无法回连
- **根因分析**：键盘上电后主动回连Windows，但Windows蓝牙适配器没有在超时窗口内响应，导致回连失败，键盘进入广播模式；Windows端因显示"已配对"不会主动重新连接
- **固件优化**：
  - `CONFIG_BT_PERIPHERAL_PREF_TIMEOUT` 从 400（4秒）增加到 800（8秒），给Windows更多响应时间
  - `CONFIG_BT_PERIPHERAL_PREF_LATENCY` 从 2 增加到 4，降低连接维护频率，减少丢包
- **Windows端操作建议**：删除设备重新配对、确保"自动连接"开启、重启Bluetooth Support Service
- **测试验证**：编译通过，待烧录实测断电开关后回连稳定性

### 2026-09-10 彻底修复蓝牙连接提示超时后继续亮的问题
- **问题现象**：蓝牙连接成功后蓝灯常亮配置为3秒，但实际显示超过3秒，超时后不熄灭
- **根因分析**：`set_led_with_sharing()` 在设置LED时会把当前颜色保存为 `base_color`，3秒后 `STATUS_CONNECTIVITY` 超时，LED恢复到 `base_color`；如果此时层状态LED是黄色（FN黄灯bug），`base_color` 被保存为黄色，3秒后恢复黄色继续亮，导致实际显示时间超过配置值
- **修复方案**：
  - 在 `indicate_connectivity_ws2812()` 函数**开头**先调用 `ws2812_clear_status_led(STATUS_LAYER)` 清除层状态LED，确保 `base_color` 是黑色（0=灭）
  - 函数结尾再清除层状态LED并调用 `update_layer_color()` 重新检测当前层并刷新颜色
  - `update_layer_color()` 去掉条件判断，每次强制刷新，避免颜色残留
- **配置确认**：蓝牙连接成功常亮 3000ms（3秒），断开慢闪 3000ms（3秒），配对呼吸 30000ms（30秒）
- **测试验证**：编译通过，待烧录实测

### 2026-09-10 彻底修复FN黄灯常亮+缩短蓝牙连接提示时间
- **问题1**：蓝牙连接成功或切换设备后，FN层黄色依旧偶发常亮，之前的修复不彻底
- **问题1根因**：`update_layer_color()` 函数内有条件判断 `if (led_layer_color != layer_color_idx[index])`，当层颜色残留时不触发更新；且层状态LED（`STATUS_LAYER`）可能残留之前的黄色未被清除
- **问题1修复**：
  - 去掉 `update_layer_color()` 内的条件判断，每次都强制调用 `set_status_led(STATUS_LAYER, ...)` 刷新
  - 蓝牙连接指示完成后，先调用 `ws2812_clear_status_led(STATUS_LAYER)` 清除层状态LED，再调用 `update_layer_color()` 重新检测并刷新
- **问题2**：蓝牙连接成功后蓝灯常亮时间过长（3秒）
- **问题2修复**：`CONFIG_RGBLED_WIDGET_CONN_CONNECTED_DURATION_MS` 从 3000ms 缩短为 1500ms；断开提示也同步缩短为 1500ms
- **测试验证**：编译通过，待烧录实测

### 2026-09-10 修复FN层黄灯偶发常亮bug
- **问题现象**：蓝牙连接成功或切换设备（FN+E/R/T/Y/U）后，偶发出现FN层黄色常亮，需要按下FN再松开才会熄灭
- **根因分析**：蓝牙连接事件触发Activity状态恢复（IDLE→ACTIVE）时，调用 `update_layer_color()` 刷新层颜色，此时 `zmk_keymap_highest_layer_active()` 可能瞬间返回错误值（FN层），导致 `led_layer_color` 被错误设置为FN层黄色并持续显示（`duration=0, persistent=true`）；之后无层状态变化事件触发重新更新，LED一直黄色
- **修复方案**：在 `indicate_connectivity_ws2812()` 函数结尾主动调用 `update_layer_color()`，蓝牙连接指示完成后强制刷新层颜色，确保不依赖层状态变化事件
- **代码修改**：
  - 前向声明：添加 `void update_layer_color(void)`（`#if SHOW_LAYER_COLORS` 包裹）
  - 连接指示函数结尾：添加 `update_layer_color()` 调用（`#if SHOW_LAYER_COLORS` 包裹）
- **测试验证**：编译通过，待烧录实测蓝牙连接/切换设备后是否还会偶发黄灯常亮

### 2026-09-10 实验性WS2812重新定义（单灯逻辑重构）
- **核心修复**：解决充电时 charger.c 与 widget.c 同时写 LED 导致的冲突闪烁问题
- **按场景划分**：插线充电时 charger.c 完全控制（前3秒提示），widget.c 充电时不写电池状态；电池供电时 widget.c 完全控制
- **插线充电逻辑**：充电中🔴红色慢闪1Hz 3秒→熄灭；充满🟢绿色常亮 3秒→熄灭；3秒后 charger 停写，LED 保持熄灭
- **电池供电逻辑**：上电电池状态闪烁2秒（仅低电量可见）→蓝牙配对🔵呼吸30秒→已连接🔵常亮3秒→断开🔵慢闪3秒→FN层🟡常亮→Caps⚪常亮→低电量<20%🔴红色
- **widget.c 修改**：`indicate_battery_enhanced()` 函数开头添加充电检测，USB 供电时直接返回不写 LED，删除原充电中持续呼吸逻辑
- **FN黄灯偶发常亮bug修复**：`indicate_connectivity_ws2812()` 函数结尾添加 `update_layer_color()` 调用，蓝牙连接/切换设备后强制刷新层颜色；根因是连接事件触发Activity恢复时 `zmk_keymap_highest_layer_active()` 可能瞬间返回错误值，导致 `led_layer_color` 被错误设置为FN层黄色
- **优先级规则**：FN层/Caps（持续显示）> 蓝牙配对/连接/断开（临时3秒）> 低电量警告（间歇）> 上电电池状态（2秒）
- 注意：实验性重构，需实际测试验证各状态是否正常显示

### 2026-09-10 蓝牙与电源优化（Windows 兼容性优先）
- **实验连接优化**：启用 `CONFIG_ZMK_BLE_EXPERIMENTAL_CONN=y`，自动禁用 2M PHY，修复 Windows Realtek/Intel 握手 bug
- **关闭深度睡眠**：`CONFIG_ZMK_SLEEP=n`，`CONFIG_ZMK_IDLE_TIMEOUT=60000`，持续广播，解决 30 分钟休眠后 Windows 无法回连问题（核心修复）
- **BLE 基础参数**：兼容性优先，`MIN_INT=12`, `MAX_INT=24`, `LATENCY=2`, `TIMEOUT=400`, `TX_PWR_PLUS_8=y`（回退低延迟参数，Windows 稳定回连）
- **修复 Windows 电池通知 GATT 报错**：`CONFIG_BT_GATT_ENFORCE_SUBSCRIPTION=n`
- **kscan 轮询**：`CONFIG_ZMK_KSCAN_MATRIX_POLLING=y`，降低矩阵扫描噪声
- **移除**：2M PHY、数据长度更新、低延迟连接参数（7.5-15ms）、30 分钟深度休眠
- 注意：关闭深度睡眠会增加功耗，缩短电池续航，但换取 Windows 稳定回连

### 2026-09-09 本地化 rgbled_widget + API 修复 + Kconfig 合并
- 将 hitsmaxft/zmk-rgbled-widget 源码本地化到 `config/boards/Eason/unit60/rgbled_widget/`
- 修复 ZMK main API 兼容：确认正确函数为 `zmk_endpoint_get_selected()`（返回结构体，用 `.` 访问）
- 修复板卡级编译 include 路径：添加 `${CMAKE_SOURCE_DIR}/include`（ZMK app include 目录）
- 将 widget Kconfig 完整内容合并到 `Kconfig.unit60`（解决外部模块本地化后 Kconfig 不加载问题）
- 修复 `SPATIAL_MAPPING` 问题：改为 `y`，让 `*_LED_INDEX` 配置可见，全部设为 0（单颗 LED 共享）
- 移除 west.yml 外部模块引用，改为本地编译

### 2026-09-09 WS2812 灯光指示逻辑定稿
- 控制权划分：charger 插线后前 3 秒写 LED，之后完全停写，widget 接管其余所有状态
- 插线充电：🔴 红色慢闪 (255,0,0) 1Hz 3 秒 → 熄灭
- 插线充满：🟢 绿色常亮 (0,200,0) 3 秒 → 熄灭
- 蓝牙：全部通道统一 🔵 蓝色，广告/配对呼吸 30 秒，已连接常亮 3 秒，断开闪烁 3 秒
- FN 层：🟡 黄色常亮
- Caps Lock：⚪ 白色常亮
- 低电量 <20%：🔴 红色，高/中电量背景颜色已禁用（不显示）
- 禁用 widget USB 连接提示（由 charger 插线提示替代）
- 完整指示灯逻辑写入 README（8 个章节）

### 2026-09-09 62 键新布局 + 矩阵重新映射
- 删除编码器多余键（C_PP），从 63 键改为 62 键
- 用户提供 62 键 VIA JSON 布局，转换为 ZMK layouts.dtsi
- 用户逐行提供 7 列 × 10 行矩阵引脚（col2row），写入 transforms.dtsi
- 键值调整：第二行末尾 \ [ ]，第三行末尾 Enter ; '，第四行末尾 / RShift , . ↑
- ZMK Studio 布局显示调试（行间距、坐标修正）
- 键值错位问题最终确认为 ZMK Studio 缓存（恢复出厂设置解决）

### 2026-09-08 BQ24075 充电检测实现
- 新建 `unit60_charger.c`，读 P1.13（CHG 开漏低有效）+ nRF52840 硬件寄存器 USBREGSTATUS 读 VBUS
- 三次 API 迭代：`zmk_usb_is_powered()` 失败 → `usb_get_status()` 失败（Zephyr 4.1 已移除）→ 硬件寄存器方案成功
- charger 只在插线后 3 秒内写 LED，之后完全停写归还 widget，避免两者同时写 LED 冲突闪烁

## 版权与许可

### 版权声明

Copyright (c) 2025 Eason. All rights reserved.

### 许可证

本项目自定义代码（包括但不限于 `unit60_charger.c`、板卡配置文件、键位映射、物理布局等）采用 **MIT License** 开源协议。

```
MIT License

Copyright (c) 2025 Eason

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### 第三方组件归属

本项目基于或引用以下开源项目，各自保留其原始版权与许可：

| 组件 | 原始作者 / 来源 | 许可证 | 用途 |
|------|----------------|--------|------|
| **ZMK Firmware** | [zmkfirmware/zmk](https://github.com/zmkfirmware/zmk) | MIT | 键盘固件主体 |
| **Zephyr RTOS** | [zephyrproject-rtos/zephyr](https://github.com/zephyrproject-rtos/zephyr) | Apache-2.0 | 底层实时操作系统 |
| **zmk-rgbled-widget** | [hitsmaxft/zmk-rgbled-widget](https://github.com/hitsmaxft/zmk-rgbled-widget)（fork 自 caksoylar） | MIT | WS2812 单颗 LED 状态指示（已本地化并修复 API 兼容） |
| **Nordic nRF52840 HAL** | Nordic Semiconductor | BSD-3-Clause | 芯片硬件抽象层 |
| **MAX17048 驱动** | ZMK Contributors | MIT | 电池电量计驱动 |

### 免责声明

1. 本项目按"原样"提供，不提供任何明示或暗示的担保，包括但不限于对适销性、特定用途适用性和非侵权性的担保。
2. 使用本固件所造成的任何直接或间接损失（包括但不限于设备损坏、数据丢失、人身伤害等），作者不承担任何责任。
3. 自行修改、编译、刷入固件的风险由使用者自行承担。
4. 本项目中涉及的第三方商标、品牌名称（如 Nordic、nRF52840、WS2812、BQ24075、MAX17048 等）归各自所有者所有，仅用于技术描述，不构成任何背书。

### 贡献

欢迎提交 Issue 和 Pull Request。提交代码即表示您同意您的贡献按 MIT License 授权。
