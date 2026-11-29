# SHT30 功能分模块实施计划与进度

> 本文档跟踪 `feature/SHT30` 分支的模块化开发进度。
> 流程约定：**每个模块编码前先向用户汇报实现思路，确认后再动手**；每完成一个模块同步更新本文档。
> 设计依据：[SHT30_Design.md](./SHT30_Design.md)

## 进度总览

| 模块 | 内容 | 状态 | 完成时间 |
|------|------|------|----------|
| M0 | 修复 CubeMX 重新生成引入的代码回归 | **已完成** | 2026-11-29 |
| M1 | SHT30 驱动层（SHT30.h / SHT30.c） | **已完成** | 2026-11-29 |
| M2 | UI 层（menu.h / menu.c：页面+菜单项+按键） | **编码完成，待编译验证** | 2026-11-29 |
| M3 | 任务层（freertos.c：Task_Sensor SHT30 分支） | **编码完成，待编译验证** | 2026-11-29 |
| M4 | 图标数据（OLED_Data.c：Menu_Graph 扩容+新图标） | **已完成** | 2026-11-29 |
| M5 | Keil 工程文件（HAL.uvprojx 添加 SHT30.c） | **已完成**（M1 阶段合并完成） | 2026-11-29 |
| M6 | 编译验证 + 上板验收 | **已完成（编译 0 Error + 上板 6 项全部通过）** | 2026-11-29 |

---

## M0 修复 CubeMX 重新生成引入的代码回归

**背景**：CubeMX 使用新版固件包（FreeRTOS V10.0.1→V10.3.1，HAL V1.1.4→V1.1.10）重新生成代码时，覆盖了项目两处手调代码（详见 SHT30_Design.md 第 4.2 节）。此模块不修复则**工程无法通过编译**，是所有后续模块的前置条件。

**子任务**：

| 编号 | 改动 | 文件 | 目的 |
|------|------|------|------|
| M0-1 | 在 `/* USER CODE BEGIN 1 */` 保护段内补回 3 行：`INCLUDE_uxTaskGetStackHighWaterMark=1`、`INCLUDE_xTaskGetIdleTaskHandle=1`、`INCLUDE_xTimerGetTimerDaemonTaskHandle=1` | Core/Inc/FreeRTOSConfig.h | 修复 Debug 页编译/链接失败；放入 USER CODE 段后，下次 CubeMX 重新生成不再丢失 |
| M0-2 | 将 defaultTask 相关 4 处代码重新注释：`osThreadId defaultTaskHandle` 声明、`StartDefaultTask` 原型、`osThreadDef/osThreadCreate` 创建调用、`StartDefaultTask` 函数体 | Core/Src/main.c | 恢复 Phase 2 "自定义任务替代 defaultTask" 的设计，避免多创建空任务浪费 ~600B 堆 |
| M0-3 | 删除 `FREERTOS.Tasks01=defaultTask,...` 条目，并同步从 `FREERTOS.IPParameters` 移除 `Tasks01` | HAL.ioc | 根治：以后 CubeMX 重新生成不会再恢复 defaultTask |

**验收点**：`git diff` 仅剩 PA8/PA9 相关改动 + 库版本升级；文档第 4.2 节两处"必须修复"项闭环。

**状态**：已完成（2026-11-29）
- M0-1/M0-2/M0-3 三项修改全部完成
- **Keil 命令行编译验证通过：0 Error, 1 Warning**
- 唯一警告为 power.c(40) 文件末尾缺少换行符 —— 项目原有问题，与本次改动无关
- 程序大小：Code=52278 RO-data=9866 RW-data=336 ZI-data=15560

---

## M1 SHT30 驱动层

**文件**：`Core/Inc/Hardware/SHT30.h`（新增）、`Core/Src/Hardware/SHT30.c`（新增）

**内容**（仿 MPU6050.c 结构）：
- 引脚调用宏（SHT_I2C_xxx，包装 MyI2C 参数化接口，引用 main.h 的 SHT30_SCL/SDA 引脚宏）
- `SHT30_Init()`：软复位 0x30A2 + delay_us 等待
- `SHT30_TriggerMeasurement()`：单次高精度无时钟拉伸命令 0x2400
- `SHT30_ReadRaw()`：读 6 字节 + 2×CRC 校验
- `SHT30_CheckCRC()`：CRC-8（多项式 0x31、初值 0xFF）
- `SHT30_Read()`：组合换算 T=-45+175·S/65535、RH=100·S/65535

**验收点**：单独编译无错误无警告；接口签名与 SHT30_Design.md 3.2 节一致。

**状态**：已完成（2026-11-29）—— 用户 Keil GUI 编译验证通过（0 Error）
- SHT30.h / SHT30.c 已创建（协议参数已对照官方数据手册与官方示例代码逐项核验，见下）
- SHT30.c 已加入 Keil 工程 Hardware 组（uvprojx 已编辑）
- 协议核验记录：地址 0x44 / 命令 0x2400 / 软复位 0x30A2 / 高精度测量 max 15ms / CRC-8（0x31，初值0xFF）/ 官方公式 T=175·S/65535−45、RH=100·S/65535 —— 全部与 Sensirion 官方资料一致
- 编译方式：用户在 Keil GUI 中手动编译（命令行编译与已打开的 IDE 实例冲突）

---

## M2 UI 层

**文件**：`Core/Inc/Hardware/menu.h`、`Core/Src/Hardware/menu.c`

**内容**：
- menu.h：`PAGE_SHT30` 枚举、`MENU_CURSOR_MAX` 7→8、`SENSOR_CMD_SHT30_START/STOP`、SHT30 布局宏、extern 全局变量声明
- menu.c：全局变量定义、`Show_SHT30_UI()`、`Render_SHT30()`、`UI_ProcessKey` 的 PAGE_MENU case 8（进入）与 PAGE_SHT30（退出）分支

**验收点**：编译通过；页面布局与 SHT30_Design.md 3.3 节一致；进入/退出状态转换与 PAGE_MPU6050 分支同模式。

**状态**：编码完成（2026-11-29），待用户 Keil 编译验证
- menu.h：PAGE_SHT30 枚举（PAGE_GRADIENTER 后）、MENU_CURSOR_MAX=8、SENSOR_CMD_SHT30_START(3)/STOP(4)、SHT30 布局宏、4 个 extern 全局变量
- menu.c：全局变量定义、Show_SHT30_UI()（GoBack + 12x24 两行大字 + 负温度/满量程湿度/占位三类边界格式）、Render_SHT30()（+GoBack 反显）、菜单 case 8 进入分支、PAGE_SHT30 Key3 退出分支（MenuFlag=8, Pre_item=7）、渲染分发 case
- 已核验：PAGE_GRADIENTER/PAGE_DEBUG 全部 8 处按页分发点均已排查，PAGE_SHT30 无遗漏；OLED_ShowString/OLED_Printf 签名匹配（OLED.c:625/968）

---

## M3 任务层

**文件**：`Core/Src/freertos.c`

**内容**：Task_Sensor 新增 `SENSOR_CMD_SHT30_START` 分支（SHT30_Init → do-while 循环：触发→20ms→读取→1980ms，总周期 2s），include SHT30.h

**验收点**：编译通过；采样周期 2s；退出响应符合 BC6 约定。

**状态**：编码完成（2026-11-29），待用户 Keil 编译验证
- freertos.c USER CODE Includes 区新增 `#include "Hardware/SHT30.h"`
- Task_Sensor 新增 `SENSOR_CMD_SHT30_START` 分支：SHT30_Init → do-while(g_SHT30Active)：触发→20ms→SHT30_Read（局部变量中转后赋全局，避免 volatile 限定符告警）→1980ms
- 失败（总线异常/CRC 错误）时置 g_SHT30DataValid=0，UI 显示占位 --.-

---

## M4 图标数据

**文件**：`Core/Src/Hardware/OLED_Data.c`

**内容**：`Menu_Graph` 数组 8 项 → 11 项：[7]=温湿度计 32x32 新图标（脚本按 OLED_ShowImage 页格式生成字模），[8][9][10]=空白

**验收点**：图标显示风格与现有一致；Menu_Animation 全路径无数组越界（BC2）。

**状态**：编码完成（2026-11-29），待用户 Keil 编译验证
- 3 个候选方案 ASCII 预览供用户挑选，用户选定候选 A（温度计+水滴轮廓）
- Menu_Graph 扩至 11 项：[7]=温湿度计 32x32 图标（脚本生成字模，OLED_ShowImage 页格式纵向取模低位在上），[8][9][10]=空白
- 核验通过：数组总字节数 1408=11×128；字模反向解码 ASCII 与预览逐像素一致；BC2 越界隐患修复

---

## M5 Keil 工程文件

**文件**：`MDK-ARM/HAL.uvprojx`

**内容**：Hardware 组添加 `SHT30.c` 条目（FilePath=..\Core\Src\Hardware\SHT30.c，格式与 MPU6050.c 一致）

**验收点**：Keil 打开工程可在 Hardware 组看到 SHT30.c。

**状态**：未开始

---

## M6 编译验证与上板验收

**状态**：已完成（2026-11-29）
- Keil 编译验证 **0 Error**
- 上板验收 6 条标准**全部通过**（详见 [SHT30_Test.md](./SHT30_Test.md)）
- Task_Sensor 栈水位 Sen: 70/128w（最小剩余 70 字，占用约 45%，无溢出风险）
- feature/SHT30 分支已提交

---

## 变更日志

| 日期 | 记录 |
|------|------|
| 2026-11-29 | 创建文档；完成需求分析与架构设计（见 SHT30_Design.md）；分支 feature/SHT30 已创建；CubeMX PA8/PA9 配置已由用户完成并核验正确；发现 CubeMX 重新生成引入 2 处回归（FreeRTOSConfig.h 3 行 INCLUDE 丢失、defaultTask 被重新启用），列为 M0 待确认修复 |
| 2026-11-29 | **M0 完成**：FreeRTOSConfig.h 3 行 INCLUDE 恢复至 USER CODE 1 保护段；main.c defaultTask 4 处重新注释；.ioc 删除 Tasks01 条目根治。Keil 编译验证 0 Error / 1 原有警告 |
| 2026-11-29 | **M1 编码完成**：SHT30.h/.c 创建；协议参数对照官方数据手册+官方示例代码逐项核验通过；SHT30.c 已加入 uvprojx。M5（Keil 工程文件）提前合并完成。待用户 GUI 编译验证 |
| 2026-11-29 | **M1 验证通过**：用户 Keil 编译 0 Error。进入 M2 UI 层 |
| 2026-11-29 | **M2 编码完成**：menu.h/menu.c 全部 11 项改动落地（方案经用户确认），分发点核验无遗漏。待用户编译验证后进入 M3 |
| 2026-11-29 | **M2 验证通过 + M3 编码完成**：用户编译 0 Error。Task_Sensor 新增 SHT30 采样分支（2s 周期）。待用户编译验证后进入 M4 |
| 2026-11-29 | **M3 验证通过 + M4 编码完成**：用户编译 0 Error。图标经 3 候选预览由用户定稿（候选 A 水滴轮廓），Menu_Graph 扩至 11 项并核验通过。待用户编译验证后进入 M6 |
| 2026-11-29 | **M4 验证通过，全部编码完成**：用户 Keil 编译 0 Error（M0~M5 全部闭环）。剩余上板验收由用户执行 |
| 2026-11-29 | **M6 上板验收通过，项目闭环**：6 条验收标准全部通过，Sen 栈水位 70/128w。测试详情归档至 SHT30_Test.md，feature/SHT30 分支已提交 |
