# SHT30 温湿度计 App 设计方案

| 项目 | 内容 |
|------|------|
| 分支 | `feature/SHT30`（基于 `FreeRTOS_Version`，基点 cd22512） |
| 目标硬件 | STM32F103C8Tx + SSD1306 OLED(128x64) + SHT30 |
| 传感器型号 | **SHT30**（7位地址 0x44，ADDR 引脚接 GND）— 已确认 |
| 传感器接线 | **PA8=SCL / PA9=SDA**，独立软件 I2C 总线 — 已确认 |
| 数据校验 | **启用 CRC-8 校验**（多项式 0x31，初值 0xFF）— 已确认 |
| 文档状态 | 已评审定稿，随实施进度更新 |

---

## 1. 需求描述

1. 手表新增"温湿度计"App，菜单图标风格与切换逻辑仿照现有 7 个菜单项
2. 界面左上角显示返回图标（GoBack 16x16）
3. 屏幕中间两行大字：第一行 `Temp:`，第二行 `Humi:`，显示尺寸在屏幕范围内尽量大
4. 每间隔 2 秒获取一次 SHT30 数据并刷新到 OLED

## 2. 需求拆解

### 2.1 功能需求

| 编号 | 需求 | 实现依据（源码位置） |
|------|------|---------------------|
| FR1 | 基于 FreeRTOS_Version 创建 feature/SHT30 分支 | 已完成 |
| FR2 | 菜单第 8 项：32x32 图标 + 44x44 选择框 + 滑动/进场动画，回绕逻辑生效 | menu.c:731-787（UI_ProcessKey PAGE_MENU 分支）、menu.c:134-206（Menu_Animation/Set_Selection） |
| FR3 | 温湿度页左上角 GoBack 图标，Key3 选中反显 | menu.c:322-328（Show_MPU6050_UI 同款布局）、menu.c:504-508（Render_MPU6050 同款反显） |
| FR4 | 两行 12x24 大字（项目最大字体 OLED_12X24），水平居中 | OLED.h:13、menu.c:105（时钟页使用同字体） |
| FR5 | 2 秒周期采集 SHT30 并刷新 | Task_Sensor 新增 SHT30 分支（freertos.c:257-300 现有结构扩展） |

### 2.2 边界条件

| 编号 | 边界情况 | 处理方案 |
|------|----------|----------|
| BC1 | 菜单回绕：第 1 项(返回)按 Key1 循环到第 8 项 | `MENU_CURSOR_MAX` 7→8 后，menu.c:736 与 742 的回绕逻辑自动适配，无需额外代码 |
| BC2 | 图标数组越界：Menu_Animation 访问 `Menu_Graph[Pre_item+2]`，第 8 项选中回绕时最大访问下标 10；现数组仅 8 项（下标 0~6 实体图标 + 7 空白），现状存在下标 [8][9] 越界读（靠屏幕裁剪掩盖不可见） | 数组扩至 11 项：`[7]`=温湿度计图标，`[8][9][10]`=空白，顺带修复既有隐患 |
| BC3 | 首次进入页面：SHT30 单次测量需约 15ms | 进入页面后 Task_Sensor 立即首采；数据有效前 UI 显示占位 `--.-`（`g_SHT30DataValid` 标志控制） |
| BC4 | 负温度：`Temp:-10.5C` 共 11 字符×12px=132px 超出 128px 宽 | 检测到负值时省略单位字符显示 `Temp:-10.5`（10 字符=120px 完整显示）；OLED_ShowImage 内部有边界保护，越界像素不写入 |
| BC5 | 湿度 100% 满量程：`Humi:100.0%` 11 字符超宽 | 满量程时显示整数 `Humi:100%`（9 字符），保持单行不越界 |
| BC6 | 退出页面：Task_Sensor 的 vTaskDelay(2s) 期间不检查标志，采样循环最迟 2s 后退出 | 与 MPU6050 现状同模式（5ms 粒度 vs 2s 粒度），仅后台滞后、UI 无影响，不额外处理 |
| BC7 | 传感器未接线 / 总线异常 / CRC 失败 | CRC 校验失败丢弃本次数据并置 `g_SHT30DataValid=0`，UI 显示 `--.-`；恢复后自动回到正常数值 |

### 2.3 验收标准

1. 菜单页出现第 8 个图标，Key1/Key2 切换滑动动画正常，回绕（1↔8）正常
2. 第 8 项按 Key3：进场动画后进入温湿度页，GoBack 左上角反显，两行 12x24 大字居中
3. 温湿度值每 2 秒刷新一次
4. 温湿度页按 Key3 返回菜单且光标停在第 8 项；MPU6050/水平仪页面回归无影响
5. 时钟/秒表/手电筒/游戏/表情/设置/Debug 等其他页面全部回归正常
6. Keil MDK 编译 0 Error；Debug 页面栈水位（Sen 项）无异常下降

---

## 3. 架构设计

### 3.1 总体思路

完全复用项目现有三层模式，**不新建 FreeRTOS 任务**（零堆开销，堆仅 10240B）：

```
Task_UI (优先级2, 栈320字, 渲染)      Task_Sensor (优先级1, 栈128字, 采样)
   │  进入页面: g_SHT30Active=1          │
   ├─ xTaskNotify(START_SHT30) ───────→ 收到命令 → SHT30_Init + 首采
   │                                     │
   │  每33ms渲染, 读全局变量 ←──────────── ├─ while(g_SHT30Active):
   │  (volatile float, CM3原子读写)      │    触发测量→delay 20ms→读取+CRC
   │                                     │    →换算写全局→delay 1980ms
   │  退出页面: g_SHT30Active=0           │    (总周期2s)
   └─────────────────────────────────────┘
```

三条软件 I2C 总线物理隔离，无并发访问冲突：

| 总线 | 引脚 | 使用者 | 访问任务 |
|------|------|--------|----------|
| OLED | PB8/PB9 | SSD1306 | Task_UI（独占） |
| MPU | PB10/PB11 | MPU6050 | Task_Sensor（独占） |
| SHT | PA8/PA9 | SHT30 | Task_Sensor（独占） |

### 3.2 模块划分与接口

#### ① SHT30 驱动层（新增 `Core/Inc/Hardware/SHT30.h` + `Core/Src/Hardware/SHT30.c`，仿 MPU6050.c 结构）

```c
/* SHT30.h */
#define SHT30_ADDRESS        0x44    /* 7位地址，ADDR引脚接GND（接VDD为0x45）*/

/* 引脚调用宏：包装 MyI2C 参数化接口（仿 MPU6050.c 的 MPU_I2C_xxx 宏） */
#define SHT_I2C_Start()         MyI2C_Start(SHT30_SCL_GPIO_Port, SHT30_SCL_Pin, \
                                            SHT30_SDA_GPIO_Port, SHT30_SDA_Pin)
/* ... Stop/SendByte/ReceiveByte/SendAck/ReceiveAck 同理 ... */

void     SHT30_Init(void);                   /* 软复位 0x30A2 + 等待1ms */
void     SHT30_TriggerMeasurement(void);      /* 单次命令 0x24 0x00：高精度、无时钟拉伸 */
uint8_t  SHT30_ReadRaw(uint16_t *rawT, uint16_t *rawH);  /* 读6字节+2×CRC，0=OK 1=失败 */
uint8_t  SHT30_Read(float *temperature, float *humidity); /* ReadRaw+换算，0=OK 1=失败 */

/* CRC-8：多项式0x31(x8+x5+x4+1)，初值0xFF，无最终异或（Sensirion规范）
   SHT30_CheckCRC(data, 2, crc_value) → 0=匹配 */
```

#### ② 任务层（扩展 freertos.c 的 Task_Sensor）

- `menu.h` 新增通知命令：`SENSOR_CMD_SHT30_START (3)`、`SENSOR_CMD_SHT30_STOP (4)`
- `menu.c` 新增全局（menu.h 中 extern）：

```c
volatile uint8_t g_SHT30Active;      /* 采样活跃标志，UI写/Sensor读 */
volatile uint8_t g_SHT30DataValid;   /* 数据有效标志，Sensor写/UI读 */
volatile float   g_Temperature;      /* 摄氏度，Sensor写/UI读 */
volatile float   g_Humidity;         /* %RH，Sensor写/UI读 */
```

- Task_Sensor 新增分支（与现有 SENSOR_CMD_START 分支并列）：

```c
if (cmd == SENSOR_CMD_SHT30_START) {
    SHT30_Init();
    do {
        SHT30_TriggerMeasurement();
        vTaskDelay(pdMS_TO_TICKS(20));                 /* 等待测量完成 */
        if (SHT30_Read(&g_Temperature, &g_Humidity) == 0)
            g_SHT30DataValid = 1;
        else
            g_SHT30DataValid = 0;
        vTaskDelay(pdMS_TO_TICKS(1980));               /* 采样总周期 = 2s */
    } while (g_SHT30Active);
}
```

#### ③ UI 层（修改 menu.h / menu.c）

- `PageID_t` 新增 `PAGE_SHT30`（PAGE_COUNT 之前）
- `MENU_CURSOR_MAX` 7 → 8
- 布局宏（沿用现有命名风格）：

```c
#define SHT30_LINE1_X   4    /* "Temp:26.5C" 10字符×12px=120px，(128-120)/2=4 居中 */
#define SHT30_LINE1_Y   16   /* GoBack占y0~15，两行12x24从y16起恰好填满64px */
#define SHT30_LINE2_X   4
#define SHT30_LINE2_Y   40
```

- `Show_SHT30_UI()` + `Render_SHT30()`（仿 Render_MPU6050：绘制 + `OLED_ReverseArea(0,0,16,16)` 反显 GoBack）
- `UI_ProcessKey` 两处：
  - `PAGE_MENU` case 8 进入：`g_CurrentPage=PAGE_SHT30; g_SHT30Active=1; g_SHT30DataValid=0; xTaskNotify(Task_Sensor_Handle, SENSOR_CMD_SHT30_START, eSetValueWithOverwrite)`
  - `PAGE_SHT30` Key3 退出：`g_SHT30Active=0` + notify STOP + `g_CurrentPage=PAGE_MENU; MenuFlag=8; move_stateFlag=1; Direct_Flag=2; Pre_item=7; Pre_x=MENU_ICON_BASE_X`（仿 menu.c:845-858 PAGE_MPU6050 分支）

#### ④ 图标数据（修改 OLED_Data.c）

- `Menu_Graph` 现 8 项（[0]=返回 [1]=秒表 [2]=手电筒 [3]=MPU6050 [4]=游戏 [5]=小电视 [6]=水平仪 [7]=空白）扩展为 11 项：
  - `Menu_Graph[7]` = 温湿度计 32x32 图标（128 字节/项，温度计+水滴造型，OLED_ShowImage 页格式，脚本生成字模）
  - `Menu_Graph[8][9][10]` = 空白（防越界，见 BC2）
- OLED_Data.h 无需改动（Menu_Graph 已声明）

#### ⑤ 工程文件（HAL.uvprojx）

SHT30.c 加入 Keil 工程 Hardware 源文件组（XML 编辑，格式与 MPU6050.c 条目一致）。

### 3.3 页面布局（128x64）

```
┌────────────────────────────────┐ y=0
│ [◄GoBack]                      │ 16px 图标行（选中时反显）
│  Temp:26.5C                    │ y=16, 12x24字体, X=4 居中
│  Humi:45.2%                    │ y=40, 12x24字体, X=4 居中
└────────────────────────────────┘ y=63
```

> 12x24 是项目内最大字体。返回图标占用顶部 16px 后，剩余 48px 恰好容纳两行 24px 大字，无更优布局。

### 3.4 涉及文件清单

| 文件 | 改动 |
|------|------|
| `Core/Inc/Hardware/SHT30.h` | **新增** 驱动接口 |
| `Core/Src/Hardware/SHT30.c` | **新增** 驱动实现 |
| `Core/Inc/Hardware/menu.h` | 修改：PAGE_SHT30、MENU_CURSOR_MAX=8、命令宏、布局宏、extern |
| `Core/Src/Hardware/menu.c` | 修改：Render_SHT30、UI_ProcessKey 两处分支、全局变量 |
| `Core/Src/freertos.c` | 修改：Task_Sensor SHT30 分支、include |
| `Core/Src/Hardware/OLED_Data.c` | 修改：Menu_Graph 新图标+扩容空白 |
| `MDK-ARM/HAL.uvprojx` | 修改：添加 SHT30.c |
| `HAL.ioc` / `main.h` / `main.c` | **已完成**（CubeMX PA8/PA9 配置，见第4节） |

---

## 4. CubeMX 外设配置（已完成并验证）

### 4.1 PA8/PA9 GPIO 配置（用户已在 CubeMX 中完成，生成结果已核验正确）

| 配置项 | PA8 (SHT30_SCL) | PA9 (SHT30_SDA) | 核验结果 |
|--------|-----------------|------------------|----------|
| 引脚宏 | SHT30_SCL_Pin = GPIO_PIN_8, GPIOA | SHT30_SDA_Pin = GPIO_PIN_9, GPIOA | main.h +4 行，正确 |
| 初始电平 | GPIO_PIN_SET（高） | GPIO_PIN_SET（高） | main.c MX_GPIO_Init，正确 |
| 模式 | GPIO_MODE_OUTPUT_OD（开漏） | 同左 | 正确，与 OLED/MPU 总线一致 |
| 上下拉 | GPIO_NOPULL | GPIO_NOPULL | 正确（依赖外部上拉） |
| 速度 | GPIO_SPEED_FREQ_HIGH | 同左 | 正确 |

### 4.2 重新生成代码的副作用评估（重点）

CubeMX 使用本机新版固件包整体刷新了 HAL 库与 FreeRTOS 中间件，同时覆盖了部分手调代码：

| 项目 | 变化 | 影响 | 结论 |
|------|------|------|------|
| FreeRTOS 内核 | **V10.0.1 → V10.3.1**（tasks.c/queue.c 等整体替换，新增 atomic.h 等文件） | 本项目用到的 API（xTaskCreate/xTaskNotify/xTaskNotifyWait/vTaskDelay/静态分配钩子）在 V10.3.1 全部兼容；RVDS/ARM_CM3 端口支持 AC5 编译 | 可接受，需上板回归验证 |
| HAL 库 | **V1.1.4 → V1.1.10** | hal_conf.h/msp/it 等用户配置文件未被改动，包内自洽 | 可接受，需编译验证 |
| **FreeRTOSConfig.h** | **手调的 3 行被删除**：`INCLUDE_uxTaskGetStackHighWaterMark`、`INCLUDE_xTaskGetIdleTaskHandle`、`INCLUDE_xTimerGetTimerDaemonTaskHandle` | menu.c Debug 页（Show_Debug_UI）调用这 3 个 API → **编译/链接失败** | **必须修复**：3 行恢复到 `/* USER CODE BEGIN 1 */` 保护段，以后 CubeMX 重新生成不再丢失 |
| **main.c defaultTask** | CubeMX 模板重新启用了 Phase 2 已禁用的 CMSIS-RTOS defaultTask（4 处代码取消注释） | 启动时多创建一个空任务（浪费堆约 600B），偏离项目"自定义任务替代 defaultTask"的设计 | **必须修复**：4 处重新注释 + 删除 HAL.ioc 中 `FREERTOS.Tasks01` 条目，根治后续重新生成问题 |
| HAL.uvprojx | 55288→50410 字节 | 仅清理空标签（`<Define></Define>` 等），源文件清单/编译选项/Optim/uC99/Device/AC5 全部一致 | 无损失 |
| stm32f1xx_it.c / hal_msp.c / hal_conf.h / freertos.c | 未改动 | USER CODE 区保护有效 | 无影响 |
| Drivers/Middlewares 全库 | LF→CRLF 行尾差异 | 无实质内容变化 | 无影响 |

### 4.3 硬件接线

- SHT30：VCC→3.3V，GND→GND，SCL→PA8，SDA→PA9，**ADDR→GND**（地址 0x44）
- GY-SHT30 模块板载上拉；裸芯片需外接 4.7k~10k 上拉到 3.3V

---

## 5. SHT30 协议要点（编码依据）

| 项目 | 值 |
|------|-----|
| I2C 地址 | 0x44（ADDR=GND）/ 0x45（ADDR=VDD） |
| 单次测量命令 | `0x24 0x00`（高重复性、无时钟拉伸，测量 typ 12.5ms / max ~20ms） |
| 软复位命令 | `0x30 0xA2`（复位需 ~1.5ms） |
| 读取格式 | 6 字节：T_msb, T_lsb, T_crc, H_msb, H_lsb, H_crc（主机读，末字节 NACK） |
| CRC-8 | 多项式 0x31（x⁸+x⁵+x⁴+1），初值 0xFF，无最终异或，仅校验前 2 字节 |
| 温度换算 | T[°C] = -45 + 175 × S_T / 65535 |
| 湿度换算 | RH[%] = 100 × S_RH / 65535（SHT3x 官方公式，分母 2¹⁶-1） |
| 功耗 | 单次模式测量完成自动回低功耗（~0.6µA），2s 周期 + 页面退出即停 |

## 6. 方案自检记录（已逐条对照源码核验）

1. ✅ 分支基点 = FreeRTOS_Version HEAD（cd22512）
2. ✅ MENU_CURSOR_MAX 改 8 后，UI_ProcessKey PAGE_MENU 分支回绕路径全部引用该宏，自动适配
3. ✅ Menu_Animation/MenuToFunction_Animation 全部 5 处 `Menu_Graph[Pre_item±n]` 访问点下标推演：最大访问下标 10，数组扩至 11 项后全部安全
4. ✅ PageID_t 无数组按枚举索引（仅 switch 分发），插入新值无副作用
5. ✅ OLED_F12x24 字体存在（OLED_Data.h 已声明，时钟页在用）；OLED_Printf 浮点格式化与 MPU 页 %.2f 同机制可行
6. ✅ Task_Sensor(优先级1) 独占 MPU/SHT 两条总线，Task_UI(优先级2) 独占 OLED 总线，无并发访问
7. ✅ 不新建任务，零堆开销；Task_Sensor 栈 128 words 现有 atan2/sqrtf 调用路径更重，新增 float 换算不会溢出（Debug 页可实测）
8. ✅ MyI2C 时序 delay_us（DWT 实现）约 250kHz，SHT30 支持最高 1MHz，兼容
9. ✅ PA8/PA9 在 .ioc 原有 26 个已配置引脚中无占用冲突（无 USART）
10. ✅ 12x24 之下无更大字体；两行布局 Y=16/40 为满足"返回图标+两行大字"的唯一无重叠布局
