# STM32-ModbusLab（V1.0 封版）

面向工业现场的 **Modbus RTU / RS485 从站与主站实验平台**：在 STM32F103C8T6 裸机 LL 工程上，用一份 MCU 无关的纯 C 协议核，完成从站协议栈、非阻塞主站、4 逻辑从站抗雪崩调度、FC08 诊断、32 位原子快照、四字节序、安全改参与 IWDG 自救，并在双板真实 RS485 总线上逐项实测归档。

> **状态：V1.0 正式封盘（2026-12-13）。** Host / Build / 双板总线全部通过；所有数字来自 `docs/hw_verify/` 已归档的 CSV、SWD 日志与 README，详见 [实验总台账](docs/Modbus_Experiment_Summary.md)。

## 硬件基线

| 项目 | 配置 |
|---|---|
| MCU / 时钟 | STM32F103C8T6，HSE 8 MHz × PLL9 = 72 MHz |
| 软件 | 裸机 + STM32 LL（寄存器级外设配置） |
| 构建 | CMake + Ninja + ARM GCC |
| 通信口 | **USART2**，`PA2=TX` / `PA3=RX`，`PA3` 内部上拉 |
| 收发器 | 宽压**自动流向** TTL↔RS485 模块，MCU 不驱动 DE//RE；`A+`↔`A+`、`B-`↔`B-`、共地 |
| 帧格式 | 115200 8E1（默认），CRC-16/MODBUS 低字节先发，ADU 4..256 B，站号 1 |
| 帧边界 | TIM3 1 MHz 时基，115200 下 `BRR=0x139`、`ARR=0x735`（t3.5 = 1846 µs） |
| 既有外设 | SSD1306 OLED、AT24xx EEPROM、MultiButton、LED（I2C2 PB10/PB11，KEY1 PB12，KEY2 PB14，LED PC13） |

已退役：USART1 `PA9/PA10` 与手动方向脚 `PA8` 不属于 Modbus 通路。

## V1.0 完成概览

| 阶段 | 内容 | 关键结果 | 证据 |
|---|---|---|---|
| 底座 / 通道对齐 | USART1 + 手动 DE → USART2 PA2/PA3 + 自动流向模块 | 端口层签名收敛、统计尾部追加纪律 | [Stage 3](docs/hw_verify/stage3/README.md) |
| Stage 3 | 纯 C RTU 协议核、8 核心功能码、异常 01–04、广播零回复、非阻塞主站 | 双板 21 步 20 通过 / 0 失败 / 1 跳过（异常 04） | [Stage 3](docs/hw_verify/stage3/README.md) |
| Stage 4 | 16 寄存器分区、写前校验、TIM4 50 kHz + `PRIMASK` 原子快照、4 字节序、`MbPort_FlushRx()` | 115200 压测 10,000 次 / 9600 压测 2,000 次，`torn=0`；字节序 12/12；21/21 | [Stage 4](docs/hw_verify/stage4/README.md) |
| Stage 5 | 4 逻辑从站路由器 + 非阻塞调度器（写插队 / 指数退避） | 0x01 吞吐 40.5% → 98.0%（终版 99.0%）；写插队 20/20；广播 4 节点 | [Stage 5](docs/hw_verify/stage5/README.md) |
| Stage 6 | FC08 诊断、80 桶 RTT 直方图、安全改参、Flash 持久化、IWDG 自救 | 回滚 7146 ms；自救 1994 ms；180 s 25,715 帧零错 | [Stage 6](docs/hw_verify/stage6/README.md) |
| V1.0-RC | 0x06 忙拦截、站号改参、19200 分界、Stage 5 终版回归、点表单一数据源 | 19200 T1.5=860 / T3.5=2006 µs、1200 帧零错；Stage 5 保持率 99.0% | [V1.0-RC](docs/hw_verify/v1_0_rc/README.md) |

## 构建与验证命令

```bash
# 1) 点表一致性门禁（JSON ↔ modbus.h ↔ 生成头/文档）
python3 tools/regmap_gen.py --check

# 2) Host 单测：与固件共用同一份协议核，ASan/UBSan 全开
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -I BSP/Inc \
  BSP/Src/modbus.c BSP/Src/modbus_master.c BSP/Src/modbus_codec.c \
  BSP/Src/modbus_sched.c BSP/Src/modbus_router.c BSP/Src/modbus_rtt.c \
  BSP/Src/modbus_param.c tests/host/test_modbus.c -o build/v10_host/test_modbus
./build/v10_host/test_modbus

# 3) 固件增量构建
cmake --preset Debug   && cmake --build --preset Debug
cmake --preset Release && cmake --build --preset Release
```

点表生成（修改 `tools/regmap.json` 后）：

```bash
python3 tools/regmap_gen.py    # 重新生成 BSP/Inc/modbus_regmap_gen.h 与 docs/protocol_regmap.md
```

## V1.0 资源表

| 构建 | Flash | RAM | `g_mb_stats` |
|---|---:|---:|---|
| Debug 默认从站（UI 开、IWDG 开） | 34,860 B / 64 KiB = **53.19%** | 5,544 B / 20 KiB = **27.07%** | `0x20000728`，264 B |
| Release 默认从站（UI 开、IWDG 开） | 20,460 B / 64 KiB = **31.22%** | 5,536 B / 20 KiB = **27.03%** | `0x20000720`，264 B |
| Debug Stage 6 从站（UI 关） | 30,580 B = 46.66% | 5,128 B = 25.04% | `0x2000058C`，264 B |
| Debug Stage 6 主站 | 34,128 B = 52.08% | 5,776 B = 28.20% | `0x2000058C`，264 B |
| Stage 5 4 节点从站 | 30,160 B = 46.02% | 5,808 B = 28.36% | `0x2000058C`，264 B |
| Stage 5 调度主站 | 29,992 B = 45.76% | 5,728 B = 27.97% | `0x2000058C`，264 B |

全部构建 Flash ≤ 80%、RAM ≤ 80%；自有代码 0 warning。完整表见 [v1_0_rc/resources.csv](docs/hw_verify/v1_0_rc/resources.csv)。

## 功能码与寄存器

- 功能码：FC01/02/03/04/05/06/08/0F/10；异常码 01–04 实测、05 预留（Acknowledge）、06 忙拦截；广播 `0x00` 写严格零回复。
- 保持寄存器 `0x0000–0x001F`：参数区、32 位计数器、空洞、状态区、命令区、安全改参区。完整点表见 [protocol_regmap.md](docs/protocol_regmap.md)（由 `tools/regmap.json` 生成，勿手改）。
- 波特率：运行期白名单 1200..115200；已实测 9600 / 19200 / 115200 三档 8E1。

## 目录结构

```text
BSP/                   板级驱动 + Modbus 协议栈/主站/调度/路由/改参/看门狗/RTT
Core/                  STM32 启动、GPIO、中断及主程序
Drivers/               CMSIS、STM32F1 LL 及原厂许可
cmake/                 工具链及 CubeMX 构建配置
docs/                  实验总台账、协议点表、接线说明、分阶段原始证据
tests/host/            Host 单测（与固件共用协议核）
tools/                 regmap.json + regmap_gen.py + 硬件采样脚本
CMakeLists.txt / CMakePresets.json
STM32-ModbusLab.ioc    CubeMX 配置（仅 GPIO 声明；USART2/TIM3/TIM4 由 BSP 手配）
TEST_REPORT.md         原工程历史测试记录（不代表 Modbus profile）
```

## 文档导航

| 文档 | 用途 |
|---|---|
| [docs/Modbus_Experiment_Summary.md](docs/Modbus_Experiment_Summary.md) | **总台账**：逐阶段任务明细、量化指标汇总、排坑清单、证据索引 |
| [docs/hw_verify/v1_0_rc/README.md](docs/hw_verify/v1_0_rc/README.md) | V1.0-RC 封版验证记录（最终数据口径） |
| [docs/protocol_regmap.md](docs/protocol_regmap.md) | 从站协议点表（生成物，面向客户/上位机） |
| [docs/modbus_rtu.md](docs/modbus_rtu.md) | 接线、寄存器与测试说明 |
| [docs/hw_verify/stage3](docs/hw_verify/stage3/README.md) ~ [stage6](docs/hw_verify/stage6/README.md) | 各阶段原始证据与结论 |
| [tests/host/README.md](tests/host/README.md) | Host 单测构建与覆盖范围 |

## 基线与限制

基线来源：[stm32f103-at24xx-i2c-bus](https://github.com/Crazypsy92/stm32f103-at24xx-i2c-bus/tree/8000521f62abc04d72417cac80e53ad82bf7c4bb)。原工程的驱动、外设配置和应用逻辑保持不变；本仓库已统一 CMake 工程名、构建目标与 CubeMX 工程文件名，原仓库不作修改。

本机无 Git 仓库，所有变更仅留本地，未做任何远端推送。原 [TEST_REPORT.md](TEST_REPORT.md) 仅作导入基线的历史记录，其中 `at24xx` 工程名与旧产物路径保留原样，不代表本项目已通过 Modbus 验收。
