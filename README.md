# STM32 Watch — 基于 FreeRTOS 的实时嵌入式智能手表

**在 20KB SRAM 的 ARM Cortex-M3 上运行 FreeRTOS 多任务系统，集 OLED 图形界面、6 轴传感器融合、体感游戏、智能电源管理和 W25Q64 掉电时间存储于一体的全栈嵌入式项目。**

---

## 技术指标

| 指标 | 值 | 指标 | 值 |
|------|-----|------|-----|
| MCU | STM32F103C8T6 (Cortex-M3) | RTOS | FreeRTOS V10.3.1 |
| 主频 | 72MHz (HSE 8MHz × PLL9) | 用户任务 | 3 个 (Input / UI / Sensor) |
| Flash | 64KB | 堆配置 | 10KB (heap_4) |
| SRAM | 20KB | 帧率 | 30FPS (OLED) |
| 编译器 | ARMCC V5.06 | 传感器 | MPU6050 六轴 IMU + SHT30 温湿度 |
| IDE | Keil MDK V5 + STM32CubeMX | 显示 | SSD1306 OLED 128×64 |
| 存储 | W25Q64 8MB SPI NOR | 掉电时间保持 | Flash 快照（无 VBAT，误差 ≤1min） |

---

## 代码规模

| 层次 | 模块 | 代码量 |
|------|------|--------|
| **应用入口** | main.c / freertos.c / stm32f1xx_it.c | ~1,094 行 |
| **硬件驱动** | OLED (1510) / OLED_Data (1085) / menu (1146) / dino (305) / Key (232) / MPU6050 (153) / SHT30 (183) / LED (105) / SetTime (75) / AD (25) / W25Q64 (258) | ~5,077 行 |
| **系统层** | TimeStore (421) / MyRTC (282) / MyI2C (177) / delay (52) / power (40) | ~972 行 |
| **头文件** | 所有模块 .h 文件 | ~1,614 行 |
| **用户代码总计** | 19 个 .c + 21 个 .h | **~8,757 行** |

> 完整工程（含 HAL 库 + FreeRTOS 内核源码）约 60 万行，其中自主编写的应用层代码约 8,757 行，体现了在成熟生态基础上进行高效应用开发的能力。

---

## 项目演进路径

本项目经历了完整的嵌入式软件演进路径：

```
Standard Peripheral Library (裸机)          HAL 库迁移              FreeRTOS 集成
        STD/                            SmartWatch_HAL/          SmartWatch_HAL/
   ┌─────────────┐                  ┌─────────────────┐      ┌─────────────────┐
   │ superloop   │  ────迁移────▶   │ CubeMX HAL 框架 │ ───▶ │ FreeRTOS V10.3.1│
   │ 单线程轮询  │                  │ STM32F1xx HAL   │      │ 3 任务抢占式调度 │
   │ 标准外设库  │                  │ 15 文件全量移植  │      │ 任务通知 + 互斥  │
   └─────────────┘                  └─────────────────┘      └─────────────────┘
```

整个迁移过程采用分阶段实施策略（5 个 Phase），系统化地解决了 **11 个移植与并发问题**，形成了一套在资源极度受限硬件（20KB SRAM）上运行 RTOS 的完整方法论。详细的移植记录和问题追踪见 [doc/](doc/) 目录。

> 当前活跃分支 `FreeRTOS_Version` 包含两个工程目录：`STD/`（标准外设库裸机版，保留作为基线参考）和 `SmartWatch_HAL/`（HAL + FreeRTOS 版本，当前主力开发）。

---

## 系统架构

```
┌─────────────────────────────────────────────────────────────────┐
│                      应用层 (Application)                        │
│  ┌──────────┐  ┌──────────┐  ┌──────────┐  ┌─────────────────┐ │
│  │ 时钟首页 │  │ 菜单系统 │  │ 恐龙游戏 │  │ 秒表/水平仪/... │ │
│  │        13 个功能页面统一由 Task_UI 状态机调度                 │ │
│  └──────────┘  └──────────┘  └──────────┘  └─────────────────┘ │
├─────────────────────────────────────────────────────────────────┤
│                    FreeRTOS 内核 (V10.3.1)                       │
│  ┌─────────────┐  ┌─────────────┐  ┌─────────────────────────┐ │
│  │  Task_Input  │  │   Task_UI   │  │      Task_Sensor        │ │
│  │  优先级: 3   │  │  优先级: 2  │  │      优先级: 1          │ │
│  │  栈: 384B    │──│  栈: 1280B  │  │      栈: 512B           │ │
│  │  按键处理    │  │  UI 渲染    │  │  MPU6050/SHT30 采样    │ │
│  │              │  │  独占OLED   │  │  独占MPU/SHT I2C       │ │
│  └──┬───────────┘  └──┬──────────┘  └────────┬────────────────┘ │
│     │Task Notify      │Task Notify            │Task Notify       │
│     │(按键值)         │(传感器启停)           │                  │
│     │                 │ 帧率: 30FPS          │ 周期: 5ms / 2s   │
│     │      Idle Hook: __WFI() 统一低功耗入口                    │
├─────────────────────────────────────────────────────────────────┤
│                    HAL 硬件抽象层                                │
│ ┌──────┐ ┌──────┐ ┌──────┐ ┌──────┐ ┌──────┐ ┌──────┐ ┌──────┐│
│ │ GPIO │ │ TIM2 │ │ ADC1 │ │ RTC  │ │ I2C  │ │ SPI1 │ │ NVIC ││
│ │按键LED│ │1msTick│ │电池 │ │时钟 │ │软件模拟│ │Flash │ │PRIO4 ││
│ └──────┘ └──┬───┘ └──────┘ └──────┘ └──────┘ └──────┘ └──────┘│
│             │ 中断 → Task_Input 通知                            │
├─────────────────────────────────────────────────────────────────┤
│                    硬件层 (Hardware)                             │
│  STM32F103C8T6 | SSD1306 OLED | MPU6050 | SHT30 | W25Q64 | 3×Button     │
└─────────────────────────────────────────────────────────────────┘
```

### 数据流与通信机制

| 通信路径 | 机制 | 说明 |
|----------|------|------|
| TIM2 ISR → Task_Input | `vTaskNotifyGiveFromISR()` | 零拷贝唤醒，按键事件通知 |
| Task_Input → Task_UI | `xTaskNotify()` | 按键值转发（覆盖写语义） |
| Task_UI → Task_Sensor | `xTaskNotify()` | 传感器启停命令（MPU6050 5ms / SHT30 2s 采样，进入/离开对应页面） |
| OLED I2C 互斥 | `vTaskSuspendAll()` | 整帧 I2C 传输期间禁止抢占，防止帧时间抖动 |
| TimeStore 并发保护 | FreeRTOS 互斥锁 | Task_UI（分钟保存/后台擦除）与 Task_Input（关机保存）互斥访问 W25Q64，100ms 超时 |
| 帧率控制 | `xTaskNotifyWait(33ms)` | 事件驱动唤醒 + 30FPS 超时驱动 |

---

## FreeRTOS 任务设计

### 任务划分策略

面对从裸机超级循环向 RTOS 迁移的核心问题：**如何将一个单线程事件循环拆分为多个协作任务？**

**划分原则：**

1. **时序独立性**：按键扫描（事件驱动）≠ UI 渲染（帧驱动）≠ 传感器采样（周期驱动）→ 天然 3 任务
2. **资源独占性**：OLED（PB8/PB9）和 MPU6050（PB10/PB11）各有一条独立软件 I2C 总线，任务独占各自总线 → 无需互斥锁
3. **SRAM 约束**：20KB SRAM 下每个任务栈必须精确计算 → 通过 `uxTaskGetStackHighWaterMark()` 实测优化

### 任务规格

| 任务 | 优先级 | 栈大小 | 周期/触发 | 通信方式 | 职责 |
|------|--------|--------|-----------|----------|------|
| **Task_Input** | 3 (最高) | 384B | 事件驱动 | TIM2 ISR → Task Notify | 按键消抖、长按关机、按键转发 |
| **Task_UI** | 2 | 1280B | 30FPS (33ms) | Task Notify + 超时 | 13 页面状态机、OLED 独占渲染 |
| **Task_Sensor** | 1 (最低) | 512B | 5ms / 2s 周期 | Task_UI 通知启停 | MPU6050 互补滤波、欧拉角计算；SHT30 温湿度采集（CRC-8 校验） |
| Idle | 0 | 512B | — | 静态分配 | `__WFI()` 统一低功耗入口 |
| Timer | 2 | 1024B | — | 静态分配 | FreeRTOS 软件定时器服务 |

### 优先级分析

```
优先级 3 (Task_Input) : 按键响应零延迟，长按关机在任何页面立即生效
优先级 2 (Task_UI)    : 30FPS 满足 OLED 视觉需求，可被按键抢占，不会饿死
优先级 1 (Task_Sensor) : 传感器数据仅在使用者查看时才有意义，后台填充全局变量
优先级 0 (Idle)       : 所有任务阻塞时自动进入 WFI 休眠
```

### 为什么用 Task Notification 而非队列？

| 维度 | Task Notification | Queue |
|------|-------------------|-------|
| 语义匹配 | ✅ 单值覆盖（新按键覆盖旧按键） | ❌ FIFO 缓冲（积压过期按键） |
| 速度 | ✅ 比队列快 ~50% | — |
| RAM 开销 | ✅ 0 额外字节（嵌入 TCB） | ❌ 每个队列 ≥ 76 字节 |
| 适用场景 | 单消费者、单值覆盖 | 多消费者、需要缓冲 |

> 在 20KB SRAM 约束下，3 个队列 ≈ 228 字节开销不可忽视。Task Notification 将通信结构体嵌入任务 TCB，零额外 RAM。

---

## 功能模块总览

| 页面 | 功能 | 技术要点 |
|------|------|----------|
| 🕐 **时钟首页** | 实时时间 + 日期 + 电池 | HAL_RTC 日历、ADC 过采样（16 次均值）、电池百分比映射、W25Q64 掉电时间恢复 |
| 📋 **主菜单** | 8 项图标式菜单 + 滑动动画 | 帧动画（8px/帧滑入）、光标反显、图标索引 |
| ⚙️ **设置** | 系统设置入口 | 预留扩展接口 |
| ⏱️ **秒表** | 启/停/清零计时器 | TIM2 1ms tick 驱动、按钮反显选中态、居中布局 |
| 🔦 **手电筒** | LED 全亮照明 | GPIO 推挽输出 |
| 📊 **传感器数据** | 加速度 + 陀螺仪 + 欧拉角 | 互补滤波（α=0.9）、5ms 采样、100ms 快速收敛期 |
| 🌡️ **温湿度计** | SHT30 温度 + 湿度大字显示 | 第三条独立软件 I2C 总线（PA8/PA9）、单次测量命令 + CRC-8 校验、2s 周期刷新、12x24 大字自适应边界（负温度省略单位/湿度满量程取整） |
| 🫧 **水平仪** | 气泡尺姿态显示 | 欧拉角 → 圆心偏移映射、圆形边界约束 |
| 🎮 **游戏选择** | 游戏入口二级菜单 | 二级菜单状态机（返回 / 进入恐龙游戏） |
| 🦖 **恐龙游戏** | 跑酷跳跃游戏 | 正弦函数跳跃曲线、障碍物随机生成、碰撞检测、分数累加 |
| 😊 **表情动画** | 眨眼表情循环 | 椭圆绘制（Bresenham 算法）、帧动画状态机 |
| 🕑 **时间设置** | RTC 日历设置 | 子状态机（年/月/日/时/分/秒）、BCD 格式转换 |
| 🔍 **Debug 页面** | 任务栈水位监控 | `uxTaskGetStackHighWaterMark()` 5 任务栈实时读取 |

---

## 关键技术决策

### 1. 编译器选型：ARMCC V5 vs ARMCLANG V6

| 维度 | ARMCC V5 (✅ 选用) | ARMCLANG V6 (暂缓) |
|------|-------------------|---------------------|
| 中文编码 | GB2312 不变，零改动 | 全量转 UTF-8，风险高 |
| 移植工期 | 2-3 天 | 5-7 天 |
| 编译结果 | 0 Error, 0 Warning | 待验证 |
| 技术债务 | 编译器已停止维护 | 未来迁移方向 |

**决策**：先用 ARMCC V5 + 原生 FreeRTOS API 把系统跑起来，编码迁移留待后续统一处理（仅启动调度器使用了 CMSIS-RTOS v1 封装层 `osKernelStart()`）。完整分析见 [FreeRTOS_Compiler_Migration_Analysis.md](doc/FreeRTOS_Compiler_Migration_Analysis.md)。

### 2. 静态内存分配：应对 20KB SRAM 极限

Idle Task 和 Timer Task 使用静态分配（`StaticTask_t` + `StackType_t` 数组），用户任务使用 heap_4 动态分配。通过 Debug 页面持续监控栈水位，确保所有任务栈余量 > 30%。

### 3. OLED I2C 时序保护

软件 I2C（bit-banging）对时序极度敏感。高优先级任务抢占会导致 SCL 脉冲被拉长，从设备误判为 STOP 条件。**方案**：在 `Task_UI_RenderFrame()` 调用 `OLED_Update()` 之前使用 `vTaskSuspendAll()` 挂起调度器，整帧 I2C 传输完成后 `xTaskResumeAll()` 恢复。彻底消除 I2C 花屏和帧时间抖动。

### 4. DWT 微秒延时：与 FreeRTOS SysTick 解耦

裸机版使用 SysTick 做延时，FreeRTOS 需要 SysTick 作为系统 tick 源。**方案**：迁移到 DWT CYCCNT（Cortex-M3 调试单元周期计数器），硬件级精确延时，不占用 SysTick，可在 ISR 中调用，用完即关零额外功耗。

### 5. 分阶段移植策略

| Phase | 内容 | 成果 |
|-------|------|------|
| Phase 1 | CubeMX 生成 FreeRTOS 骨架 | 编译通过，调度器正常启动 |
| Phase 2 | 创建 Task_Input | ISR → Task 通知通信验证 |
| Phase 3 | 9 页面重构为 Task_UI 状态机 | 统一渲染架构，消除独占 while(1) |
| Phase 4 | 创建 Task_Sensor | MPU6050 后台采样 + Sleep/Wake 功耗管理 |
| Phase 5 | Debug 页面 + 栈监控 | 5 任务栈水位可视化，系统稳定性验证 |

每个阶段独立可测试，11 个移植问题逐一记录和修复，形成可复用的方法论文档。

### 6. W25Q64 掉电时间存储：无 VBAT 下的时间保持

手表没有 VBAT 纽扣电池，主电源断开后 RTC 备份域（计数器 + BKP）一起复位，`HAL_RTC_Init()` 会把日期重置为 2000-01-01。**方案**：外挂 W25Q64 SPI NOR Flash 保存"最后一次时间快照"——

- **驱动层** `W25Q64.c`：SPI1 重映射（PB3/PB4/PB5，CS=PB14），JEDEC ID 校验、页编程、扇区擦除、BUSY 轮询；
- **存储层** `TimeStore.c`：16B 记录（CRC-16/CCITT 校验）在 8 个 4KB 扇区间**环形追加**——只追加不原地重写，写坏的槽直接跳过，旧扇区在 1Hz 后台任务中擦除成为新备用扇区；
- **保存策略**：上电基线 + 每分钟保存 + 长按关机前同步保存 + 校时即保存，掉电恢复误差 ≤1 分钟；
- **掉电原子性**：写入后立即回读校验；页编程中掉电只损坏当前记录（CRC 失败被扫描跳过），上一条有效记录仍在另一扇区；
- **磨损均衡**：8 扇区 × 256 条/轮换，1 条/分钟下每扇区擦写周期约 390 年，瓶颈是 20 年数据保持力而非擦写寿命；
- **并发保护**：FreeRTOS 互斥锁保护 Task_UI 与 Task_Input 的并发访问，调度器启动前不取锁。

> 关键语义：W25Q64 是"时间快照"而非"走时器件"——掉电期间时间冻结，恢复的是最后保存时刻。完整设计见 [W25Q64_Dev_Guide.md](doc/W25Q64_Dev_Guide.md)。

### 7. SHT30 温湿度计：三总线隔离 + 复用任务零开销扩展

新增温湿度功能遵循项目既有架构模式，**不新建 FreeRTOS 任务**（零堆开销）：

- **总线隔离**：SHT30 使用第三条独立软件 I2C 总线（PA8/PA9 开漏），与 OLED（PB8/PB9，Task_UI 独占）、MPU6050（PB10/PB11，Task_Sensor 独占）物理隔离，无并发访问冲突；
- **复用任务**：`MyI2C` 参数化驱动封装出 SHT30 专用宏，Task_Sensor 通过 `xTaskNotify` 命令值区分 MPU6050（5ms 周期）与 SHT30（2s 周期）两种采样模式；
- **数据可靠性**：单次高重复性测量命令（0x2400，max 15ms）+ 双 CRC-8 校验（多项式 0x31/初值 0xFF），校验失败丢弃数据并显示占位 `--.-`，自恢复无需干预；
- **按需采样**：进入温湿度页启动、离开即停止（后台最迟 2s 退出），测量完成自动回低功耗（~0.6µA）；
- **显示边界**：12x24 最大字体两行布局，负温度省略单位字符、湿度满量程取整，保证 128px 屏宽不越界。

> 完整设计/实施/测试记录见 [SHT30_Design.md](doc/SHT30_Design.md) / [SHT30_Plan.md](doc/SHT30_Plan.md) / [SHT30_Test.md](doc/SHT30_Test.md)。

---

## 功耗管理

在电池供电的可穿戴场景下，功耗是关键指标。本项目采用多层功耗优化：

| 层级 | 策略 | 实现 |
|------|------|------|
| **系统级** | Idle Hook 统一休眠 | `vApplicationIdleHook()` 中调用 `__WFI()`，所有任务阻塞时 MCU 进入睡眠 |
| **外设级** | 传感器按需启停 | 进入传感器页 → `MPU6050_Wake()`，离开 → `MPU6050_Sleep()`；SHT30 单次测量模式，离开页面即停止采样 |
| **刷新率** | 30FPS 帧率限制 | Task_UI 33ms 超时唤醒，比无限制刷新降低约 3 倍 OLED 刷新功耗 |
| **ADC 采样** | 间歇采样 | 电池 ADC 每 50 帧（~1.65s）采样一次，其余帧使用缓存值 |
| **硬件关机** | PMOS 电源控制 | 长按 Key3 → `POWER_Shutdown()` 通过 PB13 关闭 MCU 电源 PMOS |

> 对比裸机版：原 9 个页面各自调用 `__WFI()`，FreeRTOS 版统一在 Idle Hook 中处理，代码更简洁且休眠覆盖更完整。

---

## 硬件配置与引脚分配

| 外设 | 引脚 | 说明 |
|------|------|------|
| OLED SCL | PB8 | 软件 I2C 时钟线（开漏输出） |
| OLED SDA | PB9 | 软件 I2C 数据线（开漏输出） |
| MPU6050 SCL | PB10 | 独立软件 I2C 时钟线 |
| MPU6050 SDA | PB11 | 独立软件 I2C 数据线 |
| SHT30 SCL | PA8 | 独立软件 I2C 时钟线（开漏输出） |
| SHT30 SDA | PA9 | 独立软件 I2C 数据线（开漏输出，ADDR=GND → 地址 0x44） |
| W25Q64 SCK | PB3 | SPI1_SCK 重映射（禁 JTAG 保 SWD），Mode 0，9MHz |
| W25Q64 MISO | PB4 | SPI1_MISO 重映射 |
| W25Q64 MOSI | PB5 | SPI1_MOSI 重映射 |
| W25Q64 CS | PB14 | 软件片选（SPI_NSS_SOFT），10k 上拉 |
| Key1 (上) | PB1 | 上拉输入，20ms 消抖 |
| Key2 (下) | PA6 | 上拉输入，20ms 消抖 |
| Key3 (确认) | PA4 | 上拉输入，长按 ≥1s = 关机 |
| LED1 | PA0 | 推挽输出，手电筒 |
| LED2 | PB12 | 推挽输出，ADC 控制 PMOS |
| LED3 | PB13 | 推挽输出，MCU 电源 PMOS 控制 |
| ADC 电池 | PA2 | ADC1 CH2，12-bit 采样 |
| POWER_CTRL | PB13 | MCU 电源 PMOS 控制 |
| ADC_CTRL | PB12 | ADC/高压 PMOS 控制 |

---

## 编译与调试

### 开发环境

| 工具 | 版本/说明 |
|------|----------|
| IDE | Keil MDK V5 (uVision) |
| 编译器 | ARMCC V5.06 build 528 |
| 代码生成 | STM32CubeMX 6.x |
| 调试器 | ST-Link V2 (SWD) |
| 版本控制 | Git (`FreeRTOS_Version` 分支) |

### 编译步骤

```bash
1. STM32CubeMX 打开 SmartWatch_HAL/HAL/HAL.ioc → Generate Code
2. Keil MDK 打开 SmartWatch_HAL/HAL/MDK-ARM/HAL.uvprojx
3. 确认 Target: STM32F103C8, Compiler: ARMCC V5
4. F7 编译 → 0 Error, 0 Warning
5. F8 下载 → ST-Link 烧录
```

### 运行时调试

- **Debug 页面**：实时显示 Task_Input / Task_UI / Task_Sensor / Idle / Timer 五个任务的栈剩余水位（word 为单位）
- **栈溢出检测**：`configCHECK_FOR_STACK_OVERFLOW = 2`，溢出时触发 `vApplicationStackOverflowHook()`
- **断言保护**：`configASSERT()` 在参数非法时关中断死循环，方便 JTAG 定位

---

## 项目目录结构

```
SmartWatch_HAL/HAL/
├── Core/
│   ├── Inc/                            # 头文件
│   │   ├── main.h                      # HAL 外设句柄声明
│   │   ├── FreeRTOSConfig.h            # 内核配置（优先级/堆/钩子/静态分配）
│   │   ├── stm32f1xx_hal_conf.h        # HAL 模块裁剪
│   │   ├── stm32f1xx_it.h              # 中断服务函数声明
│   │   ├── delay.h / MyRTC.h / MyI2C.h / power.h
│   │   ├── TimeStore.h                 # W25Q64 时间存储层接口
│   │   └── Hardware/                   # 硬件驱动头文件
│   │       ├── OLED.h / OLED_Data.h    # OLED 驱动 + GB2312 字库
│   │       ├── MPU6050.h / MPU6050_Reg.h  # 6 轴传感器 + 寄存器定义
│   │       ├── SHT30.h                  # 温湿度传感器驱动接口（CRC-8 校验）
│   │       ├── menu.h                  # 页面枚举 + 全局接口声明
│   │       ├── dino.h / Key.h / LED.h / AD.h / SetTime.h
│   │       └── W25Q64.h                # W25Q64 SPI Flash 驱动接口
│   └── Src/                            # 源文件
│       ├── main.c                      # HAL 初始化 + 任务创建 + 启动调度器
│       ├── freertos.c                  # 3 个任务实现 + Idle/Timer Hook
│       ├── stm32f1xx_it.c              # TIM2 ISR（按键通知 + 游戏 tick）
│       ├── stm32f1xx_hal_msp.c         # HAL 外设 MSP 初始化
│       ├── system_stm32f1xx.c          # 系统时钟配置
│       ├── delay.c / MyRTC.c / MyI2C.c / power.c
│       ├── TimeStore.c                 # 8 扇区环形时间存储 + CRC16 (421 行)
│       └── Hardware/                   # 硬件驱动源文件
│           ├── OLED.c / OLED_Data.c    # 显示驱动 (1510 + 1055 行)
│           ├── menu.c                  # 13 页面状态机 + UI 渲染 (1146 行)
│           ├── dino.c                  # 恐龙游戏物理引擎 (305 行)
│           ├── Key.c                   # 按键消抖 + 长按检测 (232 行)
│           ├── MPU6050.c               # 传感器初始化 + 欧拉角 (153 行)
│           ├── SHT30.c                 # 温湿度传感器驱动 + CRC-8 (183 行)
│           ├── W25Q64.c                # W25Q64 SPI Flash 驱动 (258 行)
│           └── LED.c / AD.c / SetTime.c
├── Drivers/                            # STM32 HAL 库 + CMSIS
├── Middlewares/Third_Party/FreeRTOS/    # FreeRTOS V10.3.1 内核源码
├── HAL.ioc                             # CubeMX 工程文件
└── MDK-ARM/HAL.uvprojx                 # Keil 工程文件

STD/                                    # 基线参考：标准外设库裸机版
├── Hardware/                           # 硬件驱动（OLED/Key/MPU6050/...）
├── System/                             # 系统模块（Timer/RTC/Delay）
├── Library/                            # STM32 标准外设库
├── Start/                              # 启动文件
├── User/                               # 用户入口（main.c）
└── Project.uvprojx                     # Keil 工程文件
```

---

## 面试能力举证

本项目展示了以下嵌入式软件工程师核心能力：

| 能力维度 | 项目体现 |
|----------|----------|
| **RTOS 系统设计** | 从裸机 superloop 到 FreeRTOS 3 任务架构的完整迁移，包含任务划分、优先级分析、栈大小计算、IPC 选型 |
| **硬件驱动开发** | 软件 I2C（bit-banging，参数化三总线）、SSD1306 OLED 驱动、MPU6050 六轴传感器驱动、SHT30 温湿度传感器驱动（CRC-8 校验）、W25Q64 SPI NOR 驱动、ADC 电池监测 |
| **传感器算法** | 互补滤波（加速度 + 陀螺仪融合）、欧拉角姿态解算、物理碰撞检测、SHT30 原始采样值换算与数据有效性校验 |
| **资源约束优化** | 20KB SRAM 下的静态/动态分配权衡、栈水位监控、Task Notification 替代队列节省 RAM |
| **并发与同步** | 临界区保护、vTaskSuspendAll 保护 I2C 时序、ISR → Task 通知机制、竞态条件修复 |
| **功耗管理** | 多层级低功耗策略（WFI 休眠、MPU6050 Sleep/Wake、30FPS 帧率控制、间歇 ADC 采样、PMOS 硬件关机） |
| **存储与掉电保护** | W25Q64 SPI NOR 驱动、8 扇区环形追加 + CRC16 校验的掉电原子性设计、磨损均衡、FreeRTOS 互斥锁并发保护 |
| **工程规范** | CubeMX 代码生成、分阶段移植、11 个问题的系统化追踪与修复、5 篇方法论文档 |
| **编译器与工具链** | ARMCC V5 vs ARMCLANG V6 选型分析、NVIC 优先级分组、DWT 与 SysTick 解耦 |

---

## 参考文档

| 文档 | 内容 |
|------|------|
| [FreeRTOS_Transplant.md](doc/FreeRTOS_Transplant.md) | FreeRTOS 移植全记录（5 Phase + 11 问题修复 + 技能总结） |
| [FreeRTOS_Compiler_Migration_Analysis.md](doc/FreeRTOS_Compiler_Migration_Analysis.md) | 编译器选型分析（ARMCC V5 vs ARMCLANG V6 + NVIC 冲突） |
| [MIGRATION_REPORT.md](doc/MIGRATION_REPORT.md) | STD → HAL 迁移详细报告 |
| [HAL_Porting_Issues.md](doc/HAL_Porting_Issues.md) | HAL 移植问题追踪 |
| [I2C.md](doc/I2C.md) | 软件 I2C 设计与实现说明 |
| [W25Q64_Dev_Guide.md](doc/W25Q64_Dev_Guide.md) | W25Q64 掉电时间存储开发指南（硬件设计/存储布局/RTC 日期锚点/保存策略/测试结果） |
| [SHT30_Design.md](doc/SHT30_Design.md) | 温湿度计 App 设计方案（需求拆解/三层架构/边界条件/协议要点/自检记录） |
| [SHT30_Plan.md](doc/SHT30_Plan.md) | 温湿度计分模块实施计划与进度（M0~M6 全程记录） |
| [SHT30_Test.md](doc/SHT30_Test.md) | 温湿度计测试报告（6 项验收标准 + 栈水位分析） |

---

## 许可证

MIT License
