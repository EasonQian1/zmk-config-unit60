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
- ✅ 蓝牙双模（USB + BLE，3 通道切换）
- ✅ ZMK Studio 支持（运行时键位编辑）
- ✅ WS2812 单颗全状态指示（charger 插线提示 + widget 自动状态）
- ✅ BQ24075 充电电路（充电指示改由软件电量判定，CHG 引脚不参与）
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
| 第1行（15键） | `Esc` `1` `2` `3` `4` `5` `6` `7` `8` `9` `0` `-` `=` `\|` `~` |
| 第2行（14键） | `Tab` `Q` `W` `E` `R` `T` `Y` `U` `I` `O` `P` `⌫ BkSp` `[` `]` |
| 第3行（13键） | `Caps Lock` `A` `S` `D` `F` `G` `H` `J` `K` `L` `Enter` `;` `'` |
| 第4行（13键） | `LShift` `Z` `X` `C` `V` `B` `N` `M` `/` `RShift` `↑` `,` `.` |
| 第5行（7键） | `LCtrl` `LAlt` `Space` `FN` `←` `↓` `→` |

### F1 层（Function 1，按住 FN 触发）

| 行 | 键位（从左到右） |
|----|-----------------|
| 第1行（15键） | `BOOT` `F1` `F2` `F3` `F4` `F5` `F6` `F7` `F8` `F9` `F10` `F11` `F12` `-` `-` |
| 第2行（14键） | `CLR` `BT1` `BT2` `BT3` `-` `-` `-` `-` `-` `-` `-` `-` `⌦ Del` `Ins` |
| 第3行（13键） | `-` `-` `-` `-` `-` `-` `-` `-` `-` `-` `-` `Home` `End` |
| 第4行（13键） | `-` `-` `-` `-` `-` `-` `-` `-` `-` `-` `PgUp` `PgDn` |
| 第5行（7键） | `-` `-` `-` `-` `-` `-` `-` |

**F1 层特殊键说明：**
- `BOOT`（Esc 位）：`&bootloader`，进入 UF2 刷机模式
- `CLR`（Tab 位）：`&bt BT_CLR_ALL`，三个通道一次全清，清完自动回到通道 1。只留这一个清除键，不再区分"只清当前通道"，避免在 A 通道按、去 B 通道用
- 第1行 `~`、`|` 两键在 F1 层是 `&trans`，按住 FN 回落到基础层
- `BT1`/`BT2`/`BT3`（Q/W/E 位）：`BT_SEL 0/1/2`，切换三个蓝牙通道
- `Del` / `Ins`（`[` `]` 位）：删除 / 插入
- `Home` / `End`（`;` `'` 位）
- `PgUp` / `PgDn`（`,` `.` 位）
- 其余全部 `&trans`（含 ESC 位之外的 F 行右侧两键、↑ 位、底行），按住 FN 时回落到基础层
- `studio_unlock` 已移除：`CONFIG_ZMK_STUDIO_LOCKING=n`，Studio 连接不需要解锁键
- 软复位 `sys_reset` 不提供（PCB 有电池开关，断电即冷启动）

> F2、F3 层目前为全透明（`&trans`），预留未使用。

## 蓝牙通道与配对

三个通道各自记一台设备，规则是 ZMK 原生的，跟键位无关：

- **一个通道只认一台设备**。某个通道绑过设备以后，只有那台设备能连回来；换一台新设备去连，配对请求会被固件直接拒掉（`pairing_allowed_for_current_profile()` 里要求通道处于"空"状态）。看着就是：蓝灯在闪、电脑也搜得到，就是连不上。
- **想换设备，先清绑定**：`CLR`（Tab 位）现在等于 `BT_CLR_ALL`，一次清三个通道，清完停在通道 1。清的时候人在哪个通道都行，不用先切过去
- **清完还要清主机**。键盘这头删的是 LTK 和通道地址，主机那头还记着 "Flow 61" 的旧密钥。只清键盘，主机就会拿旧密钥来加密、被键盘踢掉，现象是"连上两秒掉"或者直接连不上。正确顺序：键盘 `CLR` → 主机删除/忽略该设备 → 键盘断电重开 → 重新配对
- **切到当前已经在的通道是空操作**。ZMK 里 `zmk_ble_prof_select()` 发现 index 没变就直接 return，既不重播广播也不发事件，所以灯不会闪、什么都不会发生。要重新广播，先切到别的通道再切回来。
- **同时只能连一台吗？不是**。`CONFIG_BT_MAX_CONN=3`，三个通道可以同时在连，按键发给当前选中的那个通道。配不上第二台，基本都是上面第一条：目标通道里还躺着旧绑定。
- **切通道会自动点名（定向广播）**。ZMK 原版切通道只发通用广播，目标设备来不来连看主机自己。`unit60_bt.c` 在切到"已绑定但没连上"的通道时，改成对那台设备的地址发定向广播，最多 30 秒；连上或超时就退回通用广播。目标地址是可解析随机地址（RPA）时直接跳过，因为配对时记下的地址早轮换了。代价：这 30 秒里其他设备搜不到键盘。不想要就把 `unit60_bt.c` 顶部 `UNIT60_BT_DIRECTED_ADV` 改成 0。
- **广播名固定 `Flow 61`**。开机时 `unit60_bt.c` 会在 `settings_load()` 之前把 NVS 里的 `bt/name` 改写成编译期的名字（Zephyr 只在名字为空时才用编译期值兜底，不主动改就一直是首版固件那个名字）；主机侧如果缓存了旧名字，得在系统蓝牙设置里删掉设备再重新配。

## 灯光指示

> 单颗 WS2812（索引 0），所有状态共用。**unit60_charger.c** 负责插线提示（只有红灯 5 次），**rgbled_widget** 负责蓝牙、层、Caps Lock、低电量。charger 在插线红闪那 5 秒内**独占**这颗灯，widget 此时不写灯、也不关断 WS2812 供电；窗口一结束立刻交还。

### 一、插线提示（unit60_charger.c）

- 每 100ms 轮询一次（首拍在启动后 500ms），只读 `zmk_usb_is_powered()` 判断插拔沿
- 点亮前先确认 WS2812 外部电源（`ext-power`，P0.30）是开的；被 widget 关过就重新打开并等 10ms 再发颜色，否则灯带没电、数据无效

| 场景 | 灯光 | 持续 |
|------|------|------|
| 插上 USB（不论当前电量、不论是否满电） | 🔴 红 1Hz 闪烁（亮 500ms / 灭 500ms）× 5 次 | 5 秒 |
| 红闪结束（任何电量） | ⚫ 熄灭，交还 widget | - |
| 一直插着线充电 | ⚫ 全程不亮，充满也不亮 | - |
| 拔线 | ⚫ 立即熄灭 | - |

> **没有绿灯，也没有任何"满电"提示。** 充满、满电、纯有线接 USB，这几种情况都只走上面那 5 下红闪，之后全黑。绿灯状态机、`unit60_full_charge.c` 模块以及 widget 里的背景层机制已在 2026-12-13 全部删除。

> 注意 `soc == 0`（纯有线、没装电池）不亮绿：绿灯的含义是"满电"，不是"在供电"。

### 二、Widget 状态（未插线，或 charger 已交还控制权）

**1. 蓝牙：3 个通道，统一蓝色**

| 状态 | 灯光 | 动画 | 持续 |
|------|------|------|------|
| 已连接 | 🔵 蓝色常亮 | STATIC | 5 秒后熄灭，回落到层/Caps 状态 |
| 广播中（配对 / 待连接） | 🔵 蓝色 1Hz 闪烁（周期 1000ms，亮 500 / 灭 500） | BLINK | 20 秒 |
| 已断开且未广播（未成功连接） | ⚫ 不亮 | - | 0 |

- 通道切换：FN + Q / W / E 对应 `BT_SEL 0/1/2`，FN + Tab 为 `BT_CLR`
- 未成功连接后要重连，需要再切一次该通道触发重新广播/回连
- 有线模式（USB 传输）：`CONFIG_RGBLED_WIDGET_CONN_SHOW_USB=n`，蓝牙指示不亮
- 链路状态每 500ms 查一次。ZMK 只在切通道时给事件，连上/断开本身没有事件源，所以这一层自己补：广播闪到一半连上了，会马上改成蓝常亮 5 秒，不会傻闪满 20 秒；连着突然断了，立刻灭

**2. 层**

| 层 | 灯光 | 动画 |
|----|------|------|
| Base（层 0） | ⚫ 熄灭 | - |
| FN1 / FN2 / FN3 | ⚪ 白色常亮 | `ANIM_STATIC` |

> 按下 FN 白色常亮，松开立即熄灭（`update_layer_color()` 在每次层状态变化时写静态色，黑色即熄灭）。`indicate_layer_enhanced()` 里的渐变分支仅在 `CONFIG_RGBLED_WIDGET_SHOW_LAYER_CHANGE=y` 时才会被调用，本配置未启用。

**3. 电量（仅电池供电时；插着 USB 时这一段整段不执行）**

| 电量 | 灯光 |
|------|------|
| 读不到（`get_local_battery_level()` 返回 0） | ⚫ 不亮，不做任何提示 |
| ≤ 20%（含 ≤5% 临界） | 🔴 红色常亮 |
| > 20% | ⚫ 不亮 |

- 阈值：`BATTERY_LEVEL_HIGH=80`、`LOW=20`、`CRITICAL=5`；高/中电量的颜色都被配成 0（黑），所以 20% 以上一律不亮
- 读不到电量时直接 `ws2812_clear_status_led(STATUS_BATTERY)` 让出灯位：既不放洋红闪烁，也不掉进 ≤5% 分支误报红灯。`get_local_battery_level()` 本来就会用 `last_valid_battery_level` 兜住偶发的 0% 读数
- 低电/临界是 **`duration=0` + persistent**，不再走 2 秒共享超时，所以是真的常亮；电量回到 20% 以上时立刻释放
- 低电期间优先级最高（`PRIORITY_CRITICAL_BATTERY`），**Caps / FN / 蓝牙都不会覆盖红灯**
- USB 供电时 widget 完全不显示电池状态（只 `ws2812_clear_status_led(STATUS_BATTERY)` 让路），插线提示全部由 charger 负责

> 关于 `soc == 0` 的两处用法为什么不算冲突：两边按电源状态互斥。插着 USB 时走 charger，`soc == 0` 只能解释成"没有电池在充"（纯有线）；没插 USB 时走 widget，`soc == 0` 只能解释成"电量计没数据"，此时不点灯。

**4. Caps Lock**：开启 🟡 黄色常亮，关闭 ⚫ 熄灭

这一颗灯反映的是**主机告诉我们**的 Caps 状态，键盘自己看不到。具体几条：

- 蓝牙蓝灯在走（连接 5 秒 / 广播 20 秒）的时候按 Caps，灯不动，蓝灯按自己的节奏走完。等它归还灯位时，如果 Caps 是开着的，黄灯再补上来；关着就回层色（Base 层是黑）
- 切通道等于换了主机，旧主机报的 Caps 状态直接作废。蓝灯结束后不会把上一台的黄灯带过来，等新主机自己发状态再亮
- 断开或广播中，主机不在，这份状态同样作废，顺手把残留黄灯清掉，免得挡住重连的蓝灯

**5. 空闲**：60 秒无操作全部熄灭（`CONFIG_ZMK_IDLE_TIMEOUT=60000`，深度睡眠已关闭）；WS2812 外部电源在连续全黑 15 秒后断开省电，有灯效时自动恢复。

唤醒之后灯做不做动作，取决于这次唤醒有没有"由头"：

| 唤醒时的情形 | 灯的反应 |
|---|---|
| 空闲前 Caps 就是开的 | 补回黄灯 |
| 电量 ≤20% 且电池供电 | 红灯常亮 |
| 按的就是 FN（层还按着） | 铺白灯 |
| 只是按了个字母键，Caps 也关着 | 什么都不做，保持灭 |
| 蓝牙 | 不重放蓝灯，这是刻意的 |

空闲时插拔线：红闪那 5 秒照常亮（这是插线本身的提示，不受空闲影响），跑完把灯还回来，只要键盘还在空闲态就不再重铺任何常驻态，不会留下一个没人管的黄灯或红灯。

### 三、优先级

charger 在插线红闪那 5 秒内独占 LED；5 秒后全部交还 widget：

| 优先级 | 状态 |
|--------|------|
| 0（最高） | 电量 ≤20%（低电/临界，红色常亮） |
| 1 | 蓝牙（蓝，5s / 20s） |
| 2 | Caps Lock（黄） |
| 3 | 层（FN 白） |
| 4 | 手动触发 |
| 5（最低） | 环境底色 |

蓝牙排在 Caps 上面是有意的：Caps 状态得有人报，主机不在就没有可信的 Caps；反过来，蓝牙提示挡住 Caps 顶多是 5 秒看不到黄灯，用户按 Caps 也不会打断蓝灯。数字小的能抢数字大的，抢占方到期后会把灯还给当时最高的那个状态，不会卡在别人的颜色上。

### 四、颜色总览

| 颜色 | RGB / 索引 | 含义 | 控制者 |
|------|-----------|------|--------|
| 🔴 红 | (128,0,0) | 插线提示 1Hz × 5 | charger |
| 🔴 红 | 索引 1（同亮度 128） | 低电量 / 临界常亮 | widget |
| 🟡 黄 | 索引 3 | Caps Lock | widget |
| 🔵 蓝 | 索引 4 | 蓝牙（连接/广播） | widget |
| ⚪ 白 | 索引 7 | FN 层 | widget |
| ⚫ 熄灭 | 索引 0 | Base 层 / 正常电量 / 满电 / 断开 | - |

> 绿色索引 2 仍然定义在 LUT 里，但**没有任何逻辑会用到它**。

### 五、关键规则

1. **charger 只有一个独占窗口**：插线红闪 5 秒；结束后熄灭并交还（键盘在空闲态就直接黑着，不再重铺）
2. **没有满电/充满提示**：绿灯、背景层、"充到 90% 亮一下"全部不存在
3. **charger 与 widget 共用 `ws2812_mutex`**；charger 每次直写 SPI 后会让 widget 的帧缓存失效，避免"灯卡在错色"
4. **所有状态共用单颗 LED**（BATTERY / CONN / CAPSLOCK / LAYER 索引均为 0）
5. **电量 >20% 不亮灯**，只有 ≤20% 才红灯常亮；≤5% 优先级最高
6. **蓝牙全通道统一蓝色**；USB 传输提示已关闭，插线提示由 charger 负责
7. **断开未广播直接熄灭**，靠再切通道触发重连
8. **charger 用灯期间 widget 不关 WS2812 外部电源**，否则红闪会被掐断
9. **没指令不点灯**：唤醒、插拔线这些时候，只有低电、Caps 原本开着、按住 FN 这几种情况才亮，其余保持黑
10. **underglow 已关**，这盏灯只归上面两处代码管，键位上没有任何灯效按键

### 六、典型场景

- **正常使用**：上电 → 蓝常亮 5 秒 → 熄灭；按 FN 白灯、Caps 黄灯；60 秒不动全灭，回来按个字母灯不亮
- **配对 / 重连**：切到空通道 → 蓝 1Hz 闪 20 秒，中途连上会立刻转 5 秒常亮；一直连不上就闪过之后熄灭
- **插线（任何电量，含满电、含纯有线）**：红 1Hz 闪 5 下 → 灭；充电全程静默，充满也不亮任何灯
- **低电量（≤20%）**：红灯常亮，插线或回到 20% 以上则解除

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
        ├── unit60_charger.c        # BQ24075 充电检测（自定义模块，只做插线红闪）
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

### 1. unit60_charger.c（插线指示）

- USB 供电检测用 ZMK 官方 API `zmk_usb_is_powered()`（此前直接读硬件寄存器读不到 VBUS，导致插线提示不亮）
- 每 100ms 轮询（首拍 500ms）：插线沿 → 红 1Hz 闪 5 次（5 秒）→ 写入全黑并交还灯权
- **只管红闪**：不做任何电量判定，不读 `zmk_battery_state_of_charge()`，没有任何绿灯
- 写灯前检查并打开 `ext-power`（P0.30，`zmk,ext-power-generic`）；重新上电后强制重发颜色
- 写 SPI 前取 `ws2812_mutex`，写完调用 `ws2812_invalidate_strip_cache()` 让 widget 重发
- 通过 `unit60_charger_led_owned()` 让 widget 在红闪这 5 秒里让路
- 电量 ≤20% 的红色常亮不在这里，由 widget 负责

### 2. rgbled_widget（本地源码，已修复 ZMK main API 兼容）

基于 [hitsmaxft/zmk-rgbled-widget](https://github.com/hitsmaxft/zmk-rgbled-widget) fork（支持 WS2812），已本地化到 `config/boards/Eason/unit60/rgbled_widget/`：

**改动：**
- 端点查询统一用 `zmk_endpoint_get_selected()`（返回结构体），不再依赖外部模块版本的旧写法
- 移除 west.yml 外部模块引用，改为本地编译，避免上游改 API 把蓝牙指示带崩

**功能：**
- 支持 WS2812 SPI 驱动（单颗 LED，所有状态共享索引 0）
- 支持动画（闪烁/脉冲/常亮）
- 蓝牙 3 通道统一蓝色：已连接常亮 5 秒，广播/待连接 1Hz 闪烁 20 秒，断开未广播直接熄灭
- FN 层白色常亮（按住亮、松开灭），Caps Lock 黄色常亮
- 电量 ≤20% 红色常亮，>20% 不显示颜色

**已裁掉的旧后端（2026-12-13）：** 原 fork 里有整套 GPIO 三色灯实现、blink 消息队列（`led_msgq` + `led_process_thread` 消费循环）、一次性闪烁播报路径和对应的 Kconfig 项。本板只有一颗 WS2812，这些分支永远走不到，已全部删除；`led_process_thread` 现在只保留 WS2812 外部电源看门狗（每 500ms 轮询，全黑 15 秒关 `ext-power`）。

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

### 2026-12-18 切通道改定向广播；修 load 顺序两处

- **切通道自动回连**：`zmk_ble_prof_select()` 只重启通用广播，主机来不来连全看它自己，所以切过去常常"没反应"。新增监听 `zmk_ble_active_profile_changed`，切到已绑定但未连接的通道时对目标地址发定向广播（`BT_LE_ADV_CONN_DIR_LOW_DUTY`），30 秒没连上自动回退通用广播。目标地址是 RPA 时跳过，点空无意义
- **广播状态接管**：ZMK 的 `advertising_status` 是 `ble.c` 里的 static，改不了。实现上借 `zmk_ble_set_device_name()`（先置状态再判返回值）把它的状态刷回 `ZMK_ADV_NONE`，再自己 `bt_le_adv_stop()` + 定向广播；回退时连调两次，第一次吃掉 `-EALREADY`，第二次一定重启通用广播
- **修上一版死代码**：`active_profile` 越界修正原来写在 `SYS_INIT(APPLICATION, 99)`，那时 `settings_load()` 还没跑（它在 `main()` 里、所有 SYS_INIT 之后），读到的永远是初值 0。改到延迟 500 ms 的 work 里
- **修名字**：同样因为时序，名字原来在 `SYS_INIT` 阶段比对，`bt_dev.name` 还是空串。现在明确在 load 之前写 NVS `bt/name`，`main()` 读回来的就是新名字
- **补一刀**：settings 加载前删掉 `ble/profiles/3..7` 残留键。`settings_nvs.c` 的加载循环是 `if (ret) break;`，ZMK 的 ble handler 遇到越界 index 会返回 `-EINVAL`，一条脏键就能让后面的 `active_profile`、`profiles/0..2`、`bt/name` 全部不加载

### 2026-12-18 蓝牙通道：清绑定的说法改了，名字和通道号开机校正

- 文档里一直写 `CLR` 是"清除所有蓝牙绑定"，实际 `&bt BT_CLR` 只清当前通道，`BT_CLR_ALL` 才是全清。这条写错直接导致"清过了还是连不上"——清的那个通道和要配的那个不是同一个
- 干脆不留单通道清除：F1 层 Tab 位的 `CLR` 直接改成 `&bt BT_CLR_ALL`，一次清三个通道，清完自动回通道 1。`~` 位不再放清除键，退回 `&trans`
- 新增 `unit60_bt.c`：开机把 `CONFIG_ZMK_KEYBOARD_NAME`（Flow 61）与当前 `bt_get_name()` 比一次，不一致就 `zmk_ble_set_device_name()` 改回来并重启广播。Zephyr 开了 `BT_SETTINGS` 会把 `bt_set_name()` 存进 NVS 的 `bt/name`，下次开机读回来盖掉编译期名字，旧固件留下的名字能一直顶着
- 同一个文件里夹一次 `active_profile`：ZMK 读这个 settings 时不校验范围，越界值会让 `is_open()`/`is_connected()` 全走 false 分支，按键看着没反应。越界就退回通道 1
- `CONFIG_BT_KEYS_OVERWRITE_OLDEST=y`：绑定槽满了按最旧淘汰，避免历史残留把新设备挤在外面
- 通道"有绑定但设备不在"时，固件会广播但拒绝新设备配对，这是 ZMK 的设计，只能靠清绑定解决。README 单开一节写清楚

### 2026-12-15 灯权收尾：共享超时不怕 49 天绕回，清灯不再整段跳过

- 共享超时原来是 `current_time >= share_end_time`，直接比两个 32 位 uptime。`k_uptime_get_32()` 约 49 天绕回一次，绕回前设下的到期时间（接近 0xFFFFFFFF）在绕回后永远比不过，共享状态不归还，灯停在蓝灯不动，Caps 和 FN 全被 priority 1 挡在外面。改用 `(int32_t)(current_time - share_end_time) >= 0`，绕回前后判同一件事
- 顺带把两处拿 `share_end_time > 0` 当"是否挂着共享"的哨兵改成看 `is_shared`。到期时间正好落在 0 的时候，旧写法会误以为没挂共享，可能把还在闪的灯带电源断掉
- 插线红闪那 5 秒里，`ws2812_clear_status_led()` 原来是整段早退，连状态表都不清。这 5 秒里关掉 Caps 或者切通道，`status_type`/`priority` 就留在旧值；红闪结束把灯权还回来时，层色（priority 3）被残留的 Caps（priority 2）挡住，按 FN 出不来白灯，要么一直黄着要么一直黑着，得再切一次 Caps 才解
- 现在清灯只跳过 SPI 写、状态照清。黑帧本来就由 `ws2812_update_strip_locked()` 顶部那道 charger 守卫挡掉了，不需要在入口再退一次
- 仿真补了两个场景：红闪中关 Caps 后按 FN、红闪期间不动 Caps。旧逻辑跑同一时序会停在黄灯，新逻辑正常出白灯、松开熄灭

### 2026-12-14 灯权收尾：蓝牙压在 Caps 之上，切通道清旧状态

- 优先级调成 低电(0) → 蓝牙(1) → Caps(2) → 层(3)。Caps 得靠主机上报，连都没连上时这个状态本身就是过期的，不该把重连提示挡在后面
- 蓝牙蓝灯在走的时候按 Caps，灯不动，蓝灯走完再说。到期归还灯位时如果 Caps 还开着，黄灯补回来
- 切通道等于换了主机，旧主机报的 Caps 直接作废，等新主机自己发；断开和广播中也一并清掉，免得黄灯压着重连的蓝灯
- Caps 事件改成"先记状态、再决定画不画"。原来非 ACTIVE 直接 return，连状态都没记，用 Caps 键唤醒时唤醒逻辑读到旧值，黄灯补不上

### 2026-12-14 唤醒不乱点灯，蓝牙链路自己检测

- 唤醒不再无条件重铺一遍：Caps 关着、按个字母键，灯就保持黑。只有低电、Caps 原本开着、或者按的就是 FN 这几种才亮
- 空闲态里插拔线也不会亮：charger 红闪结束要把灯还回来时先看 activity 状态，空闲就跳过，否则会留下一个没人管的红灯或黄灯
- ZMK 只在切通道时发事件，连上/断开本身没有事件。现在 LED 线程每 500ms 查一次链路，广播闪到一半连上了立刻转 5 秒蓝常亮，连着断了立刻灭
- 顺手修了蓝牙提示期间 Caps 抢先占灯的问题（改成蓝灯优先、到期补黄）

### 2026-12-14 修复关闭 underglow 后的构建失败（LED_STRIP 被连带关闭）

- 失败原因：ZMK 的 `ZMK_RGB_UNDERGLOW` 会 `select LED_STRIP`，把它关成 n 之后 `CONFIG_LED_STRIP` 一起没了，而 widget 里 `led_strip_update_rgb()` / `DEVICE_DT_GET(status_ws2812)` 依赖这个框架，编译链接直接失败
- 处理：defconfig 显式加 `CONFIG_LED_STRIP=y`；WS2812 SPI 驱动本来就由 DT 的 `worldsemi,ws2812-spi` 节点自动选中（`CONFIG_WS2812_STRIP_SPI` 默认 y），无需再写
- 同时删掉 `CONFIG_ZMK_RGB_UNDERGLOW_EXT_POWER` / `ON_START` 两行：它们在 `if ZMK_RGB_UNDERGLOW` 块内，underglow 关闭后已无意义

### 2026-12-14 关闭 underglow：这颗灯只做指示，不开放用户调色

- `CONFIG_ZMK_RGB_UNDERGLOW=n`，overlay 里删掉 `chosen { zmk,underglow = &led_strip; }`
- 移除 `unit60.zmk.yml` 的 `underglow` 特性声明、`Kconfig.defconfig` 里的 underglow 默认值、keymap 的 `<dt-bindings/zmk/rgb.h>`
- 结果：全固件只有 `rgbled_widget` + `unit60_charger` 两处写这颗 WS2812，不存在第二套灯效线程，也没有任何键能改灯效

### 2026-12-14 唤醒不再重放 5 秒蓝灯

- `ZMK_ACTIVITY_ACTIVE` 分支删掉 `indicate_connectivity()`：蓝牙 5s 常亮 / 20s 广播闪只由真实连接状态变化与切换通道触发
- 之前每次停 60 秒后按第一个键都会亮 5 秒蓝灯，按键若是 FN 会被压住看不到白灯
- 唤醒后仍会重铺层色与低电红

### 2026-12-14 对照需求复查：修 3 处边界/抢占问题

- **20% 边界**：原来用 `>= LEVEL_LOW` 判定"中电量不亮"，导致正好 20% 时红灯不亮，和"≤20% 红常亮"差一个点。改为 `> LEVEL_LOW` 才算中电量，20% 归入低电
- **USB 模式下不再占灯 2.5 秒**：`CONN_SHOW_USB=n` 时原来会下发一个黑色 conn 状态、以 priority 2 占用 2.5 秒，期间 FN 白灯被拒写。现在直接释放灯位并恢复层色
- **Caps 关闭不再打断红闪**：Caps 关闭路径里直接写 SPI 铺层色，没做 charger 占用判断，插线红闪那 5 秒里按 Caps 会把红灯打成黄色。已加 `unit60_charger_led_owned()` 判断

### 2026-12-14 键盘名改为 Flow 61

- `ZMK_KEYBOARD_NAME` 由 `"Flow 60%"` 改为 `"Flow 61"`（USB product string / 系统里显示的设备名）
- 蓝牙 DIS 的 `BT_DIS_MODEL_NUMBER_STR` 同步改为 `"Flow 61"`，避免 USB 与蓝牙两处名称不一致
- 制造商 `SMIT6Y WORKS` 不变

### 2026-12-13 静态审查后的 6 处灯效缺陷修复（无实物推演）

- **蓝牙断开分支不再钉死优先级**：原来断开且未广播时下发"黑色状态"（`duration=0`、persistent、priority 2），状态永不超时、永不归还，之后 FN 层（priority 3）永远被 `can_share_led()` 拒写，白灯彻底失效。改为 `ws2812_clear_status_led(STATUS_CONNECTIVITY)` 释放灯位并刷新层色
- **放电过程也会亮低电红**：`led_battery_listener_cb` 原来只在 USB 事件或充电状态下评估电量，电池供电跨过 20% 阈值时不点灯。现在任何 `zmk_battery_state_changed` 都会重算
- **空闲 60 秒一律灭灯**：`ACTIVITY_IDLE` 分支不设例外，低电红也照样清空并 `ext_power_disable()`；唤醒后 `led_battery_listener_cb` 会把低电红重新铺回来
- **5s / 20s 不再被按键续期**：删除 `renew_shared_led_timeouts()` 与 `zmk_position_state_changed` 订阅，蓝牙"连接常亮 5 秒 / 广播闪 20 秒"变成严格时长，打字不会把它们无限延长
- **charger 交还灯权后自动找回 Caps / FN / 低电红**：新增 `ws2812_resync_after_charger()`，charger 的 `go_idle()`（红闪结束或拔线）调用它，按顺序重铺 电量 → 层色 → Caps 黄；同时缓存 `caps_lock_on`，插拔线不会把黄灯状态弄丢
- **charger 窗口内禁止写黑**：`ws2812_clear_status_led()` 在 `unit60_charger_led_owned()` 为真时直接返回，避免红闪被 widget 打出一个黑帧
- **无动画分支重写**：`!ANIMATIONS` 下的 `indicate_battery_enhanced()` 不再引用已删除的 `get_battery_color()`，语义与动画版一致（USB 供电让灯、0% 不亮、≤20% 红常亮）；删掉 `is_full` 等残留变量与 `position_state_changed.h` 头文件

### 2026-12-13 清理无用代码

- **删掉 GPIO 三色灯后端**：`set_rgb_leds()`（GPIO 版）、`LED_GPIO_NODE_ID`、`led_dev`、`rgb_idx`、`led_current_color`、`<zephyr/drivers/led.h>` 全部移除；本板固定 WS2812，`CONFIG_RGBLED_WIDGET_WS2812` 的 `#else` 分支已被清空并整体去壳
- **删掉 blink 消息队列**：`struct blink_item`、`K_MSGQ_DEFINE(led_msgq)`、`led_process_thread` 里的消费循环（原 `k_msgq_get(..., K_FOREVER)` 永远不会被喂数据）、`indicate_connectivity_internal` / `indicate_battery` / `indicate_layer` / `update_layer_color` 里的旧投递路径
- **删掉一次性的临界电量脉冲**：`battery_level <= 5%` 的 msgq 播报是死路径（同一状态已经由持久红灯覆盖），一并移除
- **`led_process_thread` 瘦身为看门狗**：只做 WS2812 外部电源判断，`k_sleep(500ms)` 轮询
- **删掉失效 Kconfig**：`BATTERY_LEVEL_FULL`、`BATTERY_COLOR_FULL`、`BATTERY_COLOR_MISSING`、`BATTERY_COLOR_CHARGING`、`CONN_BLINK_MS`、`OUTPUT_BLINK_MS`（含 defconfig 里对应的赋值），以及未被任何文件引用的 `rgbled_widget/Kconfig` 副本
- 净减 800 余行，Actions 构建通过（run `49062562665`）

### 2026-12-13 删除满电绿灯：只保留插线红闪 5 次

- **删除模块** `unit60_full_charge.c`（背景层方案整体作废），`CMakeLists.txt` 同步移除
- **widget 回滚**：移除 `STATUS_BACKGROUND`、`led_background_color`、`unit60_led_refresh_base()`、`unit60_led_set_background()`、idle 的"背景不熄灯"例外、`update_layer_color()` 的背景分支；Caps 关闭恢复为铺层色
- **charger 只留红闪**：状态机只剩 `IDLE` / `PLUGIN_BLINK`，不再读电量、不再判满，闪完写黑交还
- **结果**：插线（任意电量、含满电、含纯有线）只有红闪 5 下，之后全黑；充电全程与充满后都不亮任何灯
- 绿色索引仍保留在 LUT 中但无人使用；`BATTERY_LEVEL_FULL` / `BATTERY_COLOR_FULL` 已随后续清理删除

### 2026-12-11 充满绿改成"背景色"：常亮但可被 Caps/FN/蓝牙覆盖

- **新增模块** `unit60_full_charge.c`：插着 USB 且电量 ≥90% 时把绿色登记成 `STATUS_BACKGROUND`（优先级 `PRIORITY_AMBIENT` = 最低），常亮
- **可覆盖**：Caps(1) / 蓝牙(2) / 层(3) 的优先级都高于背景(5)，直接 `set_status_led()` 就能顶掉绿灯，绿灯只是被压下去，状态仍在
- **自动恢复**：新增 `unit60_led_refresh_base()`，Caps 关闭、蓝牙超时归还、FN 松开、活动恢复时统一调用它——先清掉层/状态占用的优先级，再按"当前层号 + 有无背景色"重画，所以绿灯会自己回来
- **charger 只留红闪**：删掉 3 秒绿灯状态机，红闪结束和拔线都调 `unit60_led_refresh_base()` 交还灯权
- **层色写入改造**：`update_layer_color()` 在层 0 且存在背景色时不再写黑，改为铺背景（写黑会把绿灯顶掉，且层 3 会挡住背景 5，必须先清层状态）
- **空闲例外**：背景色常驻时 60 秒空闲不熄灯（插着线就该一直提示满电），其余状态照常
- **纯有线不亮绿**：`soc == 0` 表示没电池读数，不算满电，绿灯熄灭

### 2026-12-11 删除电量计读不到时的洋红闪烁

- 电池供电下 `battery_level == 0` 原来走 `BATTERY_COLOR_MISSING`（洋红，1Hz 闪），现在直接 `ws2812_clear_status_led(STATUS_BATTERY)` 释放灯位，**不亮**
- 关键是不能让它掉进 `<= CRITICAL(5%)` 分支：删掉入口判断后 0 会被当成 5% 以下，变成红灯常亮误报低电，所以单独提前 return
- `CONFIG_RGBLED_WIDGET_BATTERY_COLOR_MISSING` 当时还给旧路径留着，2026-12-13 清理时已连同旧路径一起删除

### 2026-12-11 充满改为无提示，插线后按电量给 3 秒绿灯

- **取消绿灯常亮**：原来 ≥95% 就一直绿着，独占期间 Caps / FN / 蓝牙全废。现在绿灯只亮 **3 秒**，到点自动熄灭并把灯还给 widget
- **判定规则**：插线红闪 5 下结束后读一次电量 —— `soc == 0`（检测不到电池 / 纯有线）或 `soc >= 90` 补 3 秒绿灯；`soc < 90`（真在充电）红闪完直接灭，充电全程静默
- **充满不提示**：删掉 widget 里"USB 供电且满电 → 绿常亮"的分支，充到 90% 以上不会发生任何点灯；`indicate_battery_enhanced()` 在 USB 供电时只做 `ws2812_clear_status_led(STATUS_BATTERY)` 让路
- **阈值统一**：`FULL_THRESHOLD` 改为引用 `CONFIG_RGBLED_WIDGET_BATTERY_LEVEL_FULL`（默认从 95 改成 90），charger 与 Kconfig 只有一个真值

### 2026-12-11 低电红灯真正常亮 + 修复 FN 白灯卡死

- **低电常亮**：`indicate_battery_enhanced()` 原来用 `BATTERY_BLINK_MS`（2 秒）作为共享超时，2 秒后 `return_shared_led()` 把红灯还原成底色，表现为"打字时红、停手 2 秒灭"。改为 `duration=0` + persistent，≤20% / ≤5% 真正常亮，电量回升到 20% 以上才释放
- **释放占灯**：高/中电量（颜色配置为 0）不再申请灯位，直接 `ws2812_clear_status_led(STATUS_BATTERY)` 释放，避免黑色状态长期占用优先级 2 把层颜色挡住
- **FN 白灯卡死**：`return_shared_led()` 恢复 `base_color` 时可能恢复成"抢灯那一刻的白色"。改为超时后按当前最高层重新调用 `update_layer_color()`，松开 FN 能正常熄灭
- **文档**：补上无电池时是洋红闪烁（此前误写为黑），说明低电期间 Caps/FN/蓝牙不会覆盖红灯
  （后续已按需求删除洋红检测，见上方最新一条）

#### 当前灯光优先级（按代码 `can_share_led()` 实测）

数字越小越优先，被更高优先级占住时低优先级直接拒写（`-EBUSY`）：

| 顺序 | 占用者 | 类型 | 时长 | 能否被抢 |
|------|--------|------|------|----------|
| 0 | 电量 ≤20%（红常亮） | 静态常亮 | 直到电量 >20% | **不能**，`can_share_led()` 直接拒绝所有新状态 |
| 1 | 蓝牙连接 / 广播（蓝） | 共享，5 秒 / 20 秒 | 到期归还 | 能被 0 抢 |
| 2 | Caps Lock（黄常亮） | 静态常亮 | 直到关闭 Caps | 被 0、1 挡住 |
| 3 | FN 层（白常亮） | 静态常亮 | 按住期间 | 被 0、1、2 挡住 |
| 4 | 手动触发 | - | - | - |
| 5 | 背景 / 归还后的底色 | - | - | - |

charger 不参与这张表，它用 `unit60_charger_led_owned()` 直接让 widget 全程让路，红闪 5 秒结束自动交还。

两条由优先级推导出来的实际表现：

- 低电红灯亮着时，Caps 黄、FN 白、蓝牙蓝**都不会亮**（0 最高，不共享）
- Caps 开着时按 FN 不亮；蓝牙蓝那 5 秒内按 FN 也不亮（层是 3，低于 2）
- 共享状态（蓝牙 5s / 20s）超时归还时会重新按当前层色刷新，不会再把白灯卡住

### 2026-12-11 修复插线/充满指示灯失效（ext_power、独占仲裁、SPI 锁与帧缓存）

- **ext_power**：charger 点亮前先确认并打开 WS2812 外部电源（`ext-power`，P0.30）；此前 widget 在 IDLE 或全黑 15s 后关断该电源，charger 只发 SPI 数据，表现为"静置后插线不亮/绿灯不亮"
- **独占仲裁**：新增 `unit60_charger_led_owned()`，红闪窗口与绿灯常亮期间 widget 的 `set_status_led()` 返回 `-EBUSY` 让路，绿灯不再被 Caps/层/蓝牙事件覆盖而永久丢失
- **视频率**：charger 写 SPI 前取 `ws2812_mutex`，消除两条线程并发写灯带的坏帧
- **帧缓存**：新增 `ws2812_invalidate_strip_cache()`，charger 直写后让 widget 的 `transmitted_colors` 判重失效，修复"灯卡在错色/蓝牙指示丢失"
- **残留状态**：USB 供电且电量 <95% 时，widget 主动释放自己占的电池灯（`ws2812_clear_status_led(STATUS_BATTERY)`），避免充电中因旧状态又亮起低电红灯
- **电源看门狗**：charger 用灯期间 widget 取消 ext_power 关断，避免绿灯/红闪被掐断

### 2026-12-10 键位按实测配列重排（Base + F1 层）

- **Base 层第 1 行右侧**：`Backspace`/`Delete` 改为 `\|` 与 `~`（BkSp 移到第 2 行 1.5U 位）
- **Base 层第 2 行**：`P` 右侧 1.5U 位改为 `⌫ BkSp`，其后为 `[` `]`
- **F1 层整体重排**：`BOOT`（Esc 位）、`F1`~`F12`；`CLR` + `BT1/2/3`（Tab、Q/W/E）；`Del`/`Ins`（`[` `]`）；`Home`/`End`（`;` `'`）；`PgUp`/`PgDn`（`,` `.`）；其余 `&trans`
- **移除** `studio_unlock`（`CONFIG_ZMK_STUDIO_LOCKING=n`，无需解锁键）；`bootloader` 由 Caps 位移到 Esc 位
- **布局文件注释**同步为实际键位（`\|`、`~`、BkSp 1.5U），无功能改动
- 每层绑定数复核均为 62

### 2026-12-10 改名 Flow 60%、蓝牙通道 5→3、插线指示重写、充满判定改软件电量

- **键盘名 / 制造商**：`ZMK_KEYBOARD_NAME="Flow 60%"`、`USB_DEVICE_MANUFACTURER="SMIT6Y WORKS"`；同时修正 DIS 宏符号——原来写的 `BT_DIS_MANUF` / `BT_DIS_MODEL` 不是 ZMK 的 Kconfig 符号，制造商信息此前从未生效，改为 `BT_DIS_MANUF_NAME_STR` / `BT_DIS_MODEL_NUMBER_STR`
- **蓝牙通道**：5 → 3（`BT_MAX_CONN=3`、`BT_MAX_PAIRED=3`），FN+Q/W/E 对应 `BT_SEL 0/1/2`，R/T 位释放为 `&trans`；FN+Tab 仍是 `BT_CLR`
- **插线指示重写**（`unit60_charger.c`）：放弃 BQ24075 CHG 引脚判满（4.2V 终止点与 UI 百分比不一致、涓流阶段抖动），改用 `zmk_battery_state_of_charge()` ≥95% 判满；插线红 1Hz 闪 5 次（5 秒）→ 充满转绿常亮，否则熄灭；拔线立即灭
- **低电量**：≤20% 与 ≤5% 由 400ms 红色快闪改为**红色常亮**（`ANIM_STATIC`）
- **充满绿常亮**：新增 `RGBLED_WIDGET_BATTERY_LEVEL_FULL`（默认 95）与 `RGBLED_WIDGET_BATTERY_COLOR_FULL`（绿），widget 在 USB 供电且 ≥95% 时补写绿灯
- **蓝牙断开**：未成功连接（断开且未广播）改为直接熄灭，`CONN_DISCONNECTED_DURATION_MS=0`；重连需再切一次该通道
- **README**：灯光指示整章按代码重写（插线表、蓝牙表、层颜色、电量阈值、优先级、颜色总览、典型场景）
- **测试验证**：待 GitHub Actions 编译 + 烧录实测

### 2026-12-09 灯光指示：Caps 改黄、FN 改白；蓝牙指示节奏重定（commit `e8bdfca`）
- **Caps Lock 颜色**：由青色改为**黄色**（索引 3）。该颜色原本写死在 `widget.c` 的 `#define` 里，改配置无效，本次在 `Kconfig.unit60` 新增 `RGBLED_WIDGET_CAPSLOCK_COLOR` 配置项，defconfig 设为 3
- **FN 层颜色**：层 1/2/3 由黄色改为**白色**（索引 7）
- **蓝牙连接成功**：蓝色常亮由 3 秒延长为 **5 秒**
- **配对/广播中**：由蓝色呼吸脉冲（`ANIM_PULSE`，500ms 周期，30 秒）改为**蓝色 1Hz 闪烁 × 20 次**（`ANIM_BLINK`，1000ms 周期，20 秒）
- **断开/等待回连**：由 500ms 闪烁 3 秒改为**蓝色 1Hz 闪烁 × 20 次**（1000ms，20 秒）
- **README 同步**：灯光指示全章按代码重写（蓝牙表、层颜色、Caps 颜色、颜色总览、典型场景）
- **测试验证**：GitHub Actions 编译通过，待烧录实测颜色与节奏

### 2026-12-09 F1 层键位重构 + `, . ↑` 三键矩阵错位修正（commit `9604c30`）
- **蓝牙键归位**：Q/W/E/R/T 改为 `BT0`~`BT4`（原 BT 键错位分布在 E/R/T/Y/U 上）
- **方向键移除**：W/A/S/D 上的 `↑ ← ↓ →` 全部删除并改为 `&trans`（基础层右下角已有 ← ↓ → 与独立 ↑）
- **刷机键统一**：`bootloader` 集中到 Caps 位，全层仅一处
- **软复位删除**：`sys_reset` 从 keymap 中全部移除（PCB 有电池开关，断电即冷启动）；ESC 位改为 `&trans`，按住 FN 时回落基础层 ESC
- **矩阵错位修正**：`, . ↑` 三键存在 3 循环错位（按 ↑ 出 `,`、按 `,` 出 `.`、按 `.` 出 ↑），修正 `unit60_rev_e-transforms.dtsi` 中 `RC(7,5)`/`RC(8,6)`/`RC(6,6)` 的对应关系；keymap 与键位图未改动，ZMK Studio 显示不受影响
- **测试验证**：GitHub Actions 编译通过，待烧录实测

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
