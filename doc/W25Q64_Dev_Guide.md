# W25Q64 掉电时间存储开发指南

> 适用工程：`SmartWatch_HAL`（STM32 HAL + FreeRTOS）
> MCU：STM32F103C8T6
> 存储芯片：W25Q64（8MB SPI NOR Flash）
> 版本：v1.0（2026-11-28）
> 说明：本文只描述 `SmartWatch_HAL`；`STD/` 标准库工程未改动。

---

## 1. 背景与目标

电子手表没有 VBAT 纽扣电池，主电源断开后 RTC 备份域（RTC 计数器 + BKP 寄存器）会一起复位：

- RTC 的 32 位秒计数器停止；
- HAL 放在 RAM 里的 `hrtc.DateToUpdate` 丢失；
- 上电后 `HAL_RTC_Init()` 会把日期重置为 `2000-01-01`。

本项目增加 W25Q64 外挂 Flash，用于保存“最后一次时间快照”，满足以下约定：

| 目标 | 实现 |
|---|---|
| 掉电后不回到默认 2025-09-10 | 上电从 TimeStore 恢复最后一条记录 |
| 长按关机后恢复到关机时刻 | `POWER_Shutdown()` 前同步保存 |
| 拔电池/电量耗尽误差 ≤1 分钟 | 每分钟保存一次 |
| 复位/死机后时间不丢、日期正确 | RTC CNT 继续走 + Flash 日期锚点 |
| 掉电期间时间继续走 | **不实现**：掉电期间时间冻结，恢复的是最后保存时刻 |
| 不改 STD 工程 | 只修改 `SmartWatch_HAL/` |

> 关键语义：W25Q64 是“时间快照”，不是“走时器件”。
> 掉电期间时间不会前进，恢复的是最后保存的时刻；这是本项目已确认并接受的约定。

---

## 2. 硬件设计

### 2.1 W25Q64 关键参数

| 参数 | 值 |
|---|---|
| 容量 | 64Mbit = 8MB |
| 扇区 | 4KB × 2048 |
| 页 | 256B × 32768 |
| 电压 | 2.7–3.6V（本板 3.3V） |
| 擦写寿命 | 100,000 次/扇区（典型下限） |
| 数据保持 | 20 年 @85℃（室温更长） |
| 接口 | SPI，模式 0/3，最高 104MHz |

### 2.2 接线

| W25Q64 引脚 | 连接到 | 说明 |
|---|---|---|
| 1 /CS | **PB14** | 10k 上拉到 3.3V |
| 2 DO (MISO) | **PB4** | SPI1_MISO（重映射） |
| 3 /WP | 3.3V | 10k 上拉，不能悬空 |
| 4 GND | GND | 共地 |
| 5 DI (MOSI) | **PB5** | SPI1_MOSI（重映射） |
| 6 CLK | **PB3** | SPI1_SCK（重映射） |
| 7 /HOLD | 3.3V | 10k 上拉，不能悬空 |
| 8 VCC | 3.3V | 100nF + 1µF，靠近芯片 |

### 2.3 SPI 配置

| 项目 | 值 |
|---|---|
| 外设 | SPI1 重映射 |
| 引脚 | PB3=SCK，PB4=MISO，PB5=MOSI |
| CS | PB14，GPIO 推挽输出，初始高 |
| 模式 | Master、8-bit、MSB First、Mode 0 |
| NSS | 软件 NSS（`SPI_NSS_SOFT`） |
| 时钟 | 9MHz（72MHz/8）；面包板不稳定时改 4.5MHz（/16） |
| 时钟极性/相位 | CPOL=Low，CPHA=1Edge |

注意：

- PB3/PB4 是 JTAG 引脚；工程已调用 `__HAL_AFIO_REMAP_SWJ_NOJTAG()`，SWD（PA13/PA14）仍然可用。
- SPI1 重映射由 `HAL_SPI_MspInit()` 里的 `__HAL_AFIO_REMAP_SPI1_ENABLE()` 完成。
- 面包板上 SCK/MOSI 尽量短，串 22–33Ω；VCC 加 100nF + 1µF。
- Flash 如果接常电，关机前可发 `0xB9` 深掉电；本板与 MCU 同轨，直接断电。

---

## 3. 软件架构

```
应用层
  MyRTC.c         RTC 恢复/设置/快照，日期锚点
  freertos.c      Task_UI 分钟保存、Task_Input 关机保存
  SetTime.c       校时后立即保存
        │
        ▼
存储层
  TimeStore.c     8 扇区环形记录、CRC、扫描、备用扇区
        │
        ▼
驱动层
  W25Q64.c        JEDEC ID、读、页编程、扇区擦除、BUSY
        │
        ▼
BSP
  SPI1 + PB14 CS  CubeMX/HAL 初始化
```

### 3.1 文件清单

| 文件 | 作用 |
|---|---|
| `Core/Inc/Hardware/W25Q64.h` | W25Q64 驱动接口、CS 宏、容量常量 |
| `Core/Src/Hardware/W25Q64.c` | SPI 读写、ID、页编程、扇区擦除、忙等待 |
| `Core/Inc/TimeStore.h` | 时间记录类型、TimeStore API |
| `Core/Src/TimeStore.c` | 记录编码/CRC、8 扇区环形、扫描、后台擦除 |
| `Core/Src/MyRTC.c` | RTC 初始化恢复、`MyRTC_Snapshot()`、日期强制写回 |
| `Core/Src/main.c` | Flash/TimeStore 初始化、启动顺序 |
| `Core/Src/freertos.c` | 1Hz 分钟保存、关机保存、POWER 状态保护 |
| `Core/Src/Hardware/SetTime.c` | 校时保存 |
| `MDK-ARM/HAL.uvprojx` | 加入 SPI/W25Q64/TimeStore 源文件 |

---

## 4. 存储设计

### 4.1 空间布局

| 项目 | 值 |
|---|---|
| TimeStore 起始地址 | `0x000000` |
| 扇区数 | 8 |
| 扇区大小 | 4KB |
| 总空间 | 32KB（0x000000–0x007FFF） |
| 每扇区记录数 | 256 |
| 总记录数 | 2048 |
| 记录大小 | 16B |

8MB 中只使用前 32KB，剩余空间预留给日志/设置。

### 4.2 记录格式（16B）

| 偏移 | 字段 | 长度 | 说明 |
|---|---|---|---|
| 0 | magic | 2 | `0x5A5A` |
| 2 | seq | 4 | 递增序号，最大者为最新 |
| 6 | year | 2 | 2000 + 年 |
| 8 | month | 1 | 1–12 |
| 9 | day | 1 | 1–31 |
| 10 | hour | 1 | 0–23 |
| 11 | minute | 1 | 0–59 |
| 12 | second | 1 | 0–59 |
| 13 | flags | 1 | `0x01` 表示有效 |
| 14 | crc16 | 2 | CRC-16/CCITT，覆盖 0–13 |

CRC 参数：poly=`0x1021`，init=`0xFFFF`，不反射。

### 4.3 环形追加

- 只追加，**不原地重写**；NOR 只能 1→0，写坏的槽直接跳过。
- 每个扇区写满 256 条后，切换到**已擦除的备用扇区**。
- 旧扇区在 `TimeStore_Background()` 里后台擦除，成为新的备用扇区。
- 上电扫描全部 8 个扇区，找 `seq` 最大且 CRC 正确的记录，重建写指针。
- **关机路径不擦除**，只做一次页编程（≤3ms），保证 PB13 拉低前写完。

### 4.4 掉电原子性

| 掉电时机 | 结果 |
|---|---|
| 页编程中 | 该条 CRC 失败，扫描跳过，保留上一条有效记录 |
| 擦除中 | 只损坏旧扇区，最新记录在另一个扇区 |
| 扇区切换中 | 备用扇区已提前擦好；旧扇区仍保留旧记录 |
| 关机保存 | 先页编程 + 回读，再拉低 PB13 |

写记录后立即回读 16B 比较；不一致则跳过该槽，不覆盖。

### 4.5 磨损预算

- 8 扇区 × 256 条 = 2048 条/轮；
- 1 条/分钟时，一轮约 34 小时；
- 每个扇区一轮擦 1 次，100,000 次 ≈ **390 年**；
- 实际瓶颈是 20 年数据保持力，不是擦写次数。
- 不建议 1 秒/条；如果未来需要，扩为 16–64 扇区。

---

## 5. RTC 日期锚点

### 5.1 F1 的日期在哪里

STM32F1 的 RTC 硬件只有 32 位秒计数器（CNTH/CNTL），没有日期寄存器。HAL 把日期放在：

```c
hrtc.DateToUpdate
```

这是 RAM，复位/掉电都会丢；`HAL_RTC_Init()` 每次启动都会把它重置为 `2000-01-01`。因此只加 VBAT 也不够，日期必须额外存到 BKP 或 Flash。

### 5.2 两种启动路径

| 场景 | 判据 | 恢复方式 |
|---|---|---|
| 复位/死机（VDD 未断） | `BKP_DR1 == 0xA5A5` | RTC CNT 取“时分秒”；Flash 记录只作“日期锚点” |
| 掉电/拔电池（VDD 断开） | `BKP_DR1 != 0xA5A5` | CNT 已复位，用 Flash 记录恢复完整日期时间 |

### 5.3 复位路径的日期计算

```c
cnt  = RTC->CNTH << 16 | RTC->CNTL;
days = cnt / 86400;
tod  = cnt % 86400;

date = rec.date + days;
if (days == 0 && tod < rec_tod)
    date += 1;   /* 记录是 23:59，复位发生在 00:00 之后 */
```

- `days` 处理“复位前已经跨了几天”；
- `tod < rec_tod` 处理跨零点；
- 日期加法由 `MyRTC_AddDays()` 完成，带闰年/月份天数；
- 超过 2099 年时钳位到 `2099-12-31`。

### 5.4 必须强制写回 `DateToUpdate`

`HAL_RTC_SetDate()` 可能在锁/状态异常时没有真正更新 `hrtc.DateToUpdate`，导致保存的记录变成 `2000-01-01`。`MyRTC_SetDateTime()` 在调用 HAL 后，额外执行：

```c
hrtc.DateToUpdate.Year  = year - 2000;
hrtc.DateToUpdate.Month = month;
hrtc.DateToUpdate.Date  = day;
hrtc.DateToUpdate.WeekDay = 1;
```

这样无论 HAL 的 SetDate 是否成功，RAM 里的日期都是正确的。

### 5.5 SetDate 的天数陷阱

`HAL_RTC_SetDate()` 读到 CNT 超过 24 小时时，会把天数从 CNT 里减掉，但**不会加到 `DateToUpdate`**。因此顺序必须是：

1. `HAL_RTC_SetTime()` 先把 CNT 归一化到 `tod`（<24h）；
2. 再 `HAL_RTC_SetDate()`。

### 5.6 拒绝 2000 年坏记录

如果 TimeStore 最新记录是 `2000-01-01`（HAL 默认日期），说明之前有一条“日期没写进去”的坏记录。`MyRTC_Init()` 直接拒绝它，用默认时间或用户新设置的时间覆盖，避免它一直是 `seq` 最大的记录。

### 5.7 一致的 RTC 快照

`MyRTC_ReadTime()` 已改为：

```c
RTC_TimeTypeDef sTime = {0};
RTC_DateTypeDef sDate;

HAL_RTC_GetTime(&hrtc, &sTime, RTC_FORMAT_BIN);  /* 只读一次 CNT */
sDate = hrtc.DateToUpdate;                       /* 不再调用 GetDate 二次读 CNT */
```

避免 `GetTime()` + `GetDate()` 两次读 CNT 在跨零点时得到“旧日期 + 新时间”。

---

## 6. 保存策略与任务集成

| 时机 | 位置 | 说明 |
|---|---|---|
| 上电基线 | `MyRTC_Init()` | 恢复后写一条基线记录 |
| 每分钟 | `Task_UI` 1Hz | 分钟变化时保存，误差 ≤60 秒 |
| 长按关机 | `Task_Input` | `POWER_Shutdown()` 前同步保存 |
| 校时 | `SetTime.c` | 每次修改后保存 |
| 低电（可选） | 未实现 | 1 分钟保存已覆盖 ≤60 秒要求 |

### 6.1 任务并发

- `TimeStore` 内部有 FreeRTOS 互斥锁（`xSemaphoreCreateMutex`），保护 Task_UI 与 Task_Input 的并发访问；
- 保存超时 `100ms`；后台擦除一次最多约 400ms，关机时最多等一次保存；
- 调度器启动前（`MyRTC_Init` 基线保存）不取锁，避免在调度器未运行时阻塞。

### 6.2 面包板 POWER 保护

面包板上 PB13 只是 LED，长按关机不会真正断电。`Task_UI` 在 1Hz 保存前判断：

```c
if (POWER_IsRunning()) {
    TimeStore_Background();
    /* 分钟保存 */
}
```

关机后 MCU 仍在跑，但不再写，避免覆盖刚保存的关机记录。真实手表板上 PB13 控制 PMOS，会直接切电。

---

## 7. 函数接口

### 7.1 W25Q64 驱动

| 函数 | 参数 | 返回值 | 说明 |
|---|---|---|---|
| `uint8_t W25Q64_Init(void)` | 无 | 0=成功，非0=失败 | CS 高、延时 20ms、读 JEDEC ID |
| `uint8_t W25Q64_ReadID(uint8_t id[3])` | id 输出 | 0=ID 匹配 | 接受 Winbond `EF 40 17` / GD `C8 40 17` |
| `int8_t W25Q64_Read(uint32_t addr, uint8_t *buf, uint32_t len)` | 地址/缓冲区/长度 | 0=成功，-1=失败 | 标准读命令 `0x03` |
| `int8_t W25Q64_PageProgram(uint32_t addr, const uint8_t *buf, uint16_t len)` | 地址/数据/长度 | 0=成功，-1=失败 | `0x02`，长度 ≤256，不允许跨页 |
| `int8_t W25Q64_SectorErase(uint32_t addr)` | 4KB 对齐地址 | 0=成功，-1=失败 | `0x20`，擦除 4KB |
| `int8_t W25Q64_WaitBusy(uint32_t timeout_ms)` | 超时 ms | 0=空闲，-1=超时 | 轮询 SR1 BUSY |

CS 宏：

```c
W25Q64_CS_LOW();
W25Q64_CS_HIGH();
```

### 7.2 TimeStore

```c
typedef struct
{
    uint16_t year;
    uint8_t  month;
    uint8_t  day;
    uint8_t  hour;
    uint8_t  minute;
    uint8_t  second;
} TimeStore_DateTime;

uint8_t TimeStore_Init(void);
uint8_t TimeStore_LoadLatest(TimeStore_DateTime *dt);
uint8_t TimeStore_Save(const TimeStore_DateTime *dt);
void    TimeStore_Background(void);
```

| 函数 | 说明 |
|---|---|
| `TimeStore_Init()` | 扫描 8 个扇区，找最新有效记录，准备备用扇区；0=成功 |
| `TimeStore_LoadLatest()` | 取最新记录；0=找到，1=没有/未初始化 |
| `TimeStore_Save()` | 追加一条记录，必要时切换到备用扇区；0=成功 |
| `TimeStore_Background()` | 1Hz 调用，擦除垃圾扇区，恢复备用扇区 |

### 7.3 MyRTC

| 函数 | 说明 |
|---|---|
| `void MyRTC_Init(void)` | BKP/TimeStore 恢复，写基线记录 |
| `void MyRTC_SetTime(void)` | 把 `MyRTC_Time[]` 写入 RTC |
| `void MyRTC_ReadTime(void)` | 读 RTC 到 `MyRTC_Time[]`（单次 CNT 读） |
| `uint8_t MyRTC_Snapshot(TimeStore_DateTime *dt)` | 取一次一致的日期时间快照；0=成功 |

### 7.4 初始化示例

```c
MX_GPIO_Init();
MX_ADC1_Init();
MX_TIM2_Init();
MX_RTC_Init();
MX_SPI1_Init();

uint8_t flash_ok = W25Q64_Init();
if (flash_ok != 0U) {
    HAL_Delay(20);
    flash_ok = W25Q64_Init();
}
if (flash_ok == 0U) {
    (void)TimeStore_Init();
}

MyRTC_Init();   /* 恢复时间 + 写基线 */
```

> 实际代码里用局部变量保存重试结果，避免重复读 ID；见 `main.c`。

### 7.5 保存示例

```c
TimeStore_DateTime dt;

if (MyRTC_Snapshot(&dt) == 0U) {
    (void)TimeStore_Save(&dt);
}
```

---

## 8. 测试方法与结果

### 8.1 M1：W25Q64 硬件连通性

| 项目 | 结果 |
|---|---|
| JEDEC ID | `EF 40 17`（Winbond W25Q64）✅ |
| 扇区擦除 | ✅ |
| 页编程 16B/256B | ✅ |
| 回读比较 | ✅ |
| 测试显示 | `W25Q64: EF4017`、`Test: 0` |

### 8.2 M2：TimeStore 环形存储

| 项目 | 结果 |
|---|---|
| 连续写入 3000 条（超过 2048 条，环形回绕） | ✅ |
| 重新扫描取最新记录 | ✅ |
| 最新记录校验 `2026-12-31 23:59:59` | ✅ |
| 自检结果 | `TimeStore:0` |

> M2 自检代码已在最终版本移除，避免每次启动 4 秒自检；测试通过后只保留正式存储层。

### 8.3 M3：掉电恢复与日期

| 测试 | 结果 |
|---|---|
| 上电进入时钟页 | ✅ |
| 设置时间 → 拔 USB → 上电 | ✅ 时间保持 |
| 复位 NRST | ✅ 时间继续，日期为用户设置日期，不是 2000 |

### 8.4 M4：系统级测试

| 测试 | 结果 |
|---|---|
| 长按关机 → 拔 USB → 上电 | ✅ 恢复关机时刻 |
| 正常走 1 分钟 → 拔 USB → 上电 | ✅ 误差 ≤60 秒 |
| 断开 W25Q64 VCC → 上电 | ✅ 默认时间，不卡死 |
| 跨零点（23:59 → 00:00）后复位 | ✅ 日期进入下一天 |
| 随机掉电（写入/擦除过程中） | ✅ 恢复最新/上一条有效记录，无非法日期 |
| 菜单/校时/游戏/MPU6050/ADC 回归 | ✅ 通过 |
| 几十次上下电 | ✅ 未回到 2025/2000 |
| 100 次上下电耐久性 | ⏳ 尚未完整执行；已用几十次循环验证 |

测试环境：面包板 + STM32F103C8T6 + W25Q64 + ST-Link，3.3V 供电，Keil MDK 5.43.1。

---

## 9. 注意事项与已知限制

1. **掉电期间时间冻结**：恢复的是最后一条记录，不是真实当前时间；这是项目约定。
2. **误差 ≤60 秒**：依赖每分钟保存；长按关机保存为 0 秒。
3. **没有 VBAT**：RTC 备份域不能持续走时；W25Q64 只保存快照和日期锚点。
4. **没有 PVD/低电保存**：突然掉电最多丢最后 1 分钟；1 分钟策略已满足要求。
5. **日期 2000 兼容**：如果 TimeStore 最新记录是 2000 年，会被当成坏记录拒绝；正常 2025+ 日期不受影响。
6. **`.ioc` 不要直接重新生成**：工程里仍有 CubeMX 的 `defaultTask` 和 1.8.7 包；重新 Generate 可能带回旧的默认任务/升级 HAL，破坏 M3 修复。需要改外设时，建议用临时工程生成后只移植 SPI 部分。
7. **Flash 余量**：W25Q64 驱动 + TimeStore + M3 逻辑约增加 2–3KB；以 Keil `Program Size` 为准，建议保留 ≥2KB。
8. **100 次循环**：发布前建议补做完整 100 次上下电测试，确认无偶发复位/记录损坏。

---

## 10. 后续可扩展方向

- 增加 VBAT 纽扣电池/超级电容，让 RTC 真正持续走时；
- 增加 PVD 掉电检测 + 储能电容，在拔电池瞬间保存；
- 低电检测保存（ADC 低于阈值时写一条）；
- 把 TimeStore 扩展为设置/闹钟/日志存储；
- 增加双备份记录头，进一步提升擦除中途掉电的鲁棒性；
- 把 9MHz SPI 在最终 PCB 上验证后固定。

---

## 11. 相关文件

新增：

- `SmartWatch_HAL/HAL/Core/Inc/Hardware/W25Q64.h`
- `SmartWatch_HAL/HAL/Core/Src/Hardware/W25Q64.c`
- `SmartWatch_HAL/HAL/Core/Inc/TimeStore.h`
- `SmartWatch_HAL/HAL/Core/Src/TimeStore.c`
- `doc/W25Q64_Dev_Guide.md`

修改：

- `SmartWatch_HAL/HAL/Core/Src/MyRTC.c`
- `SmartWatch_HAL/HAL/Core/Inc/MyRTC.h`
- `SmartWatch_HAL/HAL/Core/Src/main.c`
- `SmartWatch_HAL/HAL/Core/Src/freertos.c`
- `SmartWatch_HAL/HAL/Core/Src/Hardware/SetTime.c`
- `SmartWatch_HAL/HAL/Core/Inc/main.h`
- `SmartWatch_HAL/HAL/Core/Inc/stm32f1xx_hal_conf.h`
- `SmartWatch_HAL/HAL/Core/Src/stm32f1xx_hal_msp.c`
- `SmartWatch_HAL/HAL/MDK-ARM/HAL.uvprojx`
- `SmartWatch_HAL/HAL/HAL.ioc`
- `SmartWatch_HAL/HAL/.mxproject`

---

## 12. 结论

W25Q64 掉电时间存储功能已完成并通过功能测试：

- W25Q64 读写/擦除/ID 正常；
- TimeStore 8 扇区环形 + CRC + 掉电原子性可用；
- 冷启动恢复、复位日期、校时保存、长按关机、1 分钟保存、无 Flash 降级、跨零点均通过；
- 几十次上下电未回到 2025/2000；
- 唯一未完整执行的是 **100 次上下电耐久性测试**，建议发布前补测。

整体方案满足“掉电后恢复到关机时刻、误差 ≤1 分钟、复位日期正确”的既定需求。
