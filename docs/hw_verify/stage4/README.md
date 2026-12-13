# Stage 4：工业寄存器模型 / 32 位原子快照 / 4 种字节序 / 写前校验与 21/21 补齐

- 记录时间：2026-12-13 13:00–14:05（Asia/Shanghai）
- 工程：`/home/mythepsy92/program/Cube_MX/Cmake/STM32F103C8T6/Agreement/ModbusLab`
- 总线：双板 USART2 `PA2=TX` / `PA3=RX` → 宽压自动流向 TTL↔RS485 模块（无 DE/RE），`1-3.2` 从站、`1-3.3` 主站脚本
- 结论：`HOST PASS` / `BUILD PASS` / `BUS PASS`（115200 与 9600 双档，21/21、`torn_reads=0`、4 种字节序往返 12/12）

---

## 1. 结果分栏

| 项目 | 状态 | 证据 |
|---|---|---|
| Host 单测（GCC `-Werror` + ASan/UBSan，4 字节序 / 写前校验 / 02/03/04 / 快照 / 偏移断言） | **HOST PASS** | `raw/host_build.log`、`raw/host_run.log` |
| Debug 全量构建 | **BUILD PASS**，0 error，自有代码 0 warning | `raw/build_debug.log` |
| Release 全量构建 | **BUILD PASS**，0 error，自有代码 0 warning | `raw/build_release.log` |
| `arm-none-eabi-nm` 复核 `g_mb_stats` | **PASS**，Debug `0x20000728`、Release `0x20000720`，均 `0x70`(112 B) | `raw/symbols_final.txt` |
| 单板回环（21 步 + 字节序，非物理总线） | **TARGET LOOPBACK PASS**：`step=21 pass=21 fail=0 skip=0` | `raw/swd_loopback.log` |
| 双板物理总线 115200 8E1 | **BUS PASS**：21/21，fail=0，skip=0；压测 10,000 次，`torn=0` | `raw/swd_master_115200.log`、`raw/swd_slave_115200.log`、`summary_115200.csv` |
| 双板物理总线 9600 8E1 | **BUS PASS**：21/21，fail=0，skip=0；压测 2,000 次，`torn=0` | `raw/swd_master_9600.log`、`raw/swd_slave_9600.log`、`summary_9600.csv` |
| 异常 04 物理总线注入 | **PASS**：第 21 步通过 `HR15=0x00F4` 置故障、读回 04、`0x0000` 清除后恢复 | 同上，`fail_mask=0` |
| 19200/38400/57600 等其它波特率 | **NOT TESTED** | 见 §9 |

---

## 2. 核心代码变更与接口

| 文件 | 变更 |
|---|---|
| `BSP/Inc/modbus.h` | 16 个保持寄存器工业分区常量 `MB_HR_*`；`MbStats` 尾部追加 6 个 Stage 4 字段；`MbDevice` 追加 32 位 `counter` 与 `counter_read` 快照钩子；新增 `Mb_SetCounter()` / `Mb_SetCounterHook()` |
| `BSP/Src/modbus.c` | 分区读写校验：只读区/空洞/跨区写 → `02`；超范围值 → `03` 且不落盘；FC10 全量预校验后提交；`HR6/HR7` 每请求只取一次 32 位快照；`HR15` 命令寄存器置位/清除故障；故障态仅放行“清除”命令 |
| `BSP/Inc/modbus_codec.h`、`BSP/Src/modbus_codec.c` | 纯 C、零 STM32 依赖的 `ABCD/CDAB/BADC/DCBA` 编解码：`Mb_CodecPutU32/GetU32`、`PutI32/GetI32`、`PutF32/GetF32` 及 `*Regs` 寄存器对版本 |
| `BSP/Inc/modbus_counter.h`、`BSP/Src/modbus_counter.c` | TIM4 50 kHz 更新中断自增 32 位计数器；`MbCounter_Snapshot()` 用 PRIMASK 临界区一次读取；种子 `0x0000FF00` 使首次低位进位在 ~5.12 ms 内发生，之后每 ~1.31 s 一次 |
| `BSP/Src/modbus_device.c` | 从站映射切到新分区；挂接 `MbCounter_Snapshot`；新增 SWD 可写 `g_mb_fault_request`（1=置故障，2=清除）；新增 `BSP_MODBUS_SLAVE_UI` 编译开关，压测固件关闭 OLED 刷新以避免主循环阻塞 |
| `BSP/Src/modbus_test.c`、`BSP/Inc/modbus_test.h` | 21 步多阶段脚本（含 02/03/04、空洞/只读、广播、异站号、坏 CRC、4 字节序 12 组往返、故障置位/清除）；21 步后自动执行 2,000–10,000 次 `HR6/HR7` 压测并统计 `torn/crossings` |
| `BSP/Inc/modbus_port.h`、`BSP/Src/modbus_port.c` | 新增 `MbPort_FlushRx()`，主站每次发送前丢弃超时/迟到残帧，避免 `ready_len` 永久占住发送路径 |
| `Core/Src/stm32f1xx_it.c` | 新增 `TIM4_IRQHandler` → `MbCounter_TimerIrq()` |
| `CMakeLists.txt` | 加入 `modbus_codec.c`、`modbus_counter.c`；新增 `BSP_MB_STRESS_READS`、`BSP_MODBUS_SLAVE_UI` 选项 |
| `tests/host/test_modbus.c`、`tests/host/README.md` | 新增 4 字节序、写前越界、空洞/只读、命令 04、单快照对抗钩子测试；更新 `g_mb_stats` 偏移断言到 `sizeof==112` |
| `Obsidian/…/STM32-ModbusLab-规范.md` | **已更新**：USART2 `PA2/PA3` 唯一通信口、自动流向模块、双 ST-Link 台架；固化永久硬件边界与“已知限制/待办不得复读”禁令 |

关键接口：

```c
size_t   Mb_Process(MbDevice *dev, const uint8_t *rx, size_t len,
                    uint8_t tx[MB_RTU_MAX_ADU]);
void     Mb_SetCounter(MbDevice *dev, uint32_t value);
void     Mb_SetCounterHook(MbDevice *dev, uint32_t (*read)(void));
uint32_t MbCounter_Snapshot(void);
void     Mb_CodecPutU32Regs(MbByteOrder order, uint32_t value, uint16_t regs[2]);
uint32_t Mb_CodecGetU32Regs(MbByteOrder order, uint16_t reg0, uint16_t reg1);
void     MbPort_FlushRx(void);
```

---

## 3. 工业寄存器分区（`register_map.csv`）

| 地址 | 区域 | 权限 | 说明 |
|---|---|---|---|
| `0x0000–0x0005` | 读写参数区 | RW | `ENABLE/PERIOD/THRESHOLD/HEARTBEAT` + 32 位 scratch（`0x0004/0x0005`） |
| `0x0006–0x0007` | 只读状态区 | RO | 32 位动态计数器高/低字，单请求单快照 |
| `0x0008–0x000B` | 空洞 | — | 任何读/写、跨区访问 → 异常 `02` |
| `0x000C–0x000E` | 状态区 | RO | FW 版本 `0x0400`、最后异常码、成功写计数 |
| `0x000F` | 命令区 | WO | `0x00F4` 置故障（后续请求 04）、`0x0000` 清除；读回 0 |

行为判据：

- 写 `0x0006/0x0007`、`0x000C–0x000E` 或跨越 `0x0008–0x000B` → `MB_EX_ILLEGAL_ADDRESS (02)`；
- `ENABLE>2`、`PERIOD=0`、`THRESHOLD>1000`、`HEARTBEAT=0` → `MB_EX_ILLEGAL_VALUE (03)`，原寄存器保持不变；
- FC10 多写先全量校验，任何一项非法则整帧拒绝，不产生部分写入；
- 故障态下仅 `FC06` 写 `HR15=0x0000` 被放行，保证主站可恢复从站。

---

## 4. 32 位原子快照与 4 种字节序

- **快照**：从站 `TIM4` 50 kHz 更新 `g_mb_counter`（+1/20 µs）。`Mb_Process` 在任何一次请求中只调用一次 `counter_read()`，把 32 位值锁存到局部变量后再拆成 `HR6/HR7`；MCU 侧 `MbCounter_Snapshot()` 用 `PRIMASK` 关中断读取。主机侧压测以“后一次值不得小于前一次”检测半新半旧撕裂，并统计低位进位次数。
- **字节序映射**（`0x12345678`）：

| 顺序 | `reg0` | `reg1` |
|---|---|---|
| `ABCD` | `0x1234` | `0x5678` |
| `CDAB` | `0x5678` | `0x1234` |
| `BADC` | `0x3412` | `0x7856` |
| `DCBA` | `0x7856` | `0x3412` |

- Host 侧覆盖 `uint32/int32/float` 与 `0x0000FFFF/0x00010000/0xFFFFFFFF` 等边界；总线侧每个波特率执行 4 顺序 × 3 类型 = 12 组 `FC10 写 + FC03 读 + 解码比对`。

---

## 5. 构建与资源

| 配置 | Flash | RAM | 说明 |
|---|---|---|---|
| Debug 默认从站 | 29,240 B / 64 KiB = **44.62%** | 4,888 B / 20 KiB = **23.87%** | `-O0 -g3`，UI 开启 |
| Release 默认从站 | 17,536 B / 64 KiB = **26.76%** | 4,880 B / 20 KiB = **23.83%** | `-Os -g0`，UI 开启 |
| 从站测试（UI 关闭，115200/9600） | 24,944 B = **38.06%** | 4,472 B = **21.84%** | 压测固件 |
| 主站脚本 115200 | 31,512 B = **48.08%** | 4,920 B = **24.02%** | 含压测 |
| 主站脚本 9600 | 31,508 B = **48.07%** | 4,920 B = **24.02%** | 压测 2,000 次 |
| 单板回环 | 32,132 B = **49.03%** | 5,488 B = **26.80%** | 仅作本地自检 |

- Debug/Release 均 0 error；仅 `BSP/Src/oled_data.c` 的 2 条既有 `-Wmissing-braces`，本轮新增/修改文件 0 warning。
- 全部配置 Flash ≤ 80%、RAM ≤ 80%。

---

## 6. `g_mb_stats` 地址与偏移

| 配置 | 地址 | 大小 |
|---|---|---|
| Debug | `0x20000728` | `0x70` (112 B) |
| Release | `0x20000720` | `0x70` (112 B) |
| 从站测试 UI 关闭 | `0x2000058c` | `0x70` |
| 主站脚本 | `0x20000728` | `0x70` |

偏移（Host `_Static_assert` 冻结）：`requests@0`、`responses@4`、`errors@8`；Stage 4 尾部 `snapshot_reads@88`、`counter_reads@92`、`torn_reads@96`、`counter_crossings@100`、`codec_roundtrips@104`、`codec_errors@108`，`sizeof==112`。

---

## 7. 双板物理总线实测

### 7.1 115200 8E1

| 观测 | 主站 `1-3.3` | 从站 `1-3.2` |
|---|---|---|
| 21 步 | `step=21 pass=21 fail=0 skip=0 fail_mask=0` | — |
| 压测 | 10,000 次，`stress_errors=0`、`torn_reads=0`、`crossings=56` | `snapshot_reads=10000` |
| 字节序 | `codec_roundtrips=12`、`codec_errors=0` | — |
| 事务总账 | `master_requests=10051`、`master_ok=10042`、`broadcasts=1`、`exceptions=6`、`timeouts=2` | `requests=10049`、`responses=10048`、`frames_rx=10051`、`errors=7` |
| 错误细分 | `crc=0`、`bad_frames=0`、`tx_errors=0`、`port_tx_frames=10051`、`t15=0` | `crc_errors=1`（注入）、`frame_errors=0`、`ignored=1`、`uart_errors=0` |
| USART2 / TIM3 | `BRR=0x0139`、`CR1=0x352C`、`TIM3 ARR=0x0735` | 同左 |

### 7.2 9600 8E1

| 观测 | 主站 `1-3.3` | 从站 `1-3.2` |
|---|---|---|
| 21 步 | `step=21 pass=21 fail=0 skip=0 fail_mask=0` | — |
| 压测 | 2,000 次，`stress_errors=0`、`torn_reads=0`、`crossings=47` | `snapshot_reads=2000` |
| 字节序 | `codec_roundtrips=12`、`codec_errors=0` | — |
| 事务总账 | `master_requests=2051`、`master_ok=2042`、`broadcasts=1`、`exceptions=6`、`timeouts=2` | `requests=2049`、`responses=2048`、`frames_rx=2051`、`errors=7` |
| 错误细分 | `crc=0`、`bad_frames=0`、`tx_errors=0`、`port_tx_frames=2051`、`t15=0` | `crc_errors=1`（注入）、`frame_errors=0`、`ignored=1`、`uart_errors=0` |
| USART2 / TIM3 | `BRR=0x0EA6`(3750)、`TIM3 ARR=0x0FAA`(4010) | 同左 |

判读：

- 两档 21 步 `fail_mask=0`，异常 04 由 `HR15=0x00F4` 置位、读回 04、`0x0000` 清除后恢复，属于真实总线注入，不再是 `skip`。
- 两档压测 `torn_reads=0`，且分别观测到 56/47 次真实低位进位，证明计数器确实在运行并跨越 `0x0000FFFF→0x00010000`，不是“读不到变化所以 0 撕裂”。
- 从站 `requests + ignored + crc = frames_rx`、`responses + 1(broadcast) + 1(ignored) + 1(crc) = frames_rx` 闭合；主站 `ok + broadcasts + exceptions + timeouts = requests` 闭合。
- 测后恢复：`1-3.2` 回写烧录前全片备份（131,072 B，Verify OK）；`1-3.3` 回写默认 Debug 从站固件（Verify OK）。

---

## 8. 证据文件

| 文件 | 内容 |
|---|---|
| `raw/host_build.log` / `raw/host_run.log` | Host 严格编译与运行 |
| `raw/build_debug.log` / `raw/build_release.log` | 全量构建、warning 计数、Flash/RAM |
| `raw/build_slave_*_noui.log` / `raw/build_master_*.log` | 各测试 profile 构建 |
| `raw/symbols_final.txt` | 各 profile `g_mb_stats`、`Mb_Process`、`MbCounter_Snapshot`、`Mb_CodecPutU32Regs` 地址 |
| `raw/env_probe.log` | 工具链、双 ST-Link 位置、串口节点 |
| `raw/flash_slave_115200.log` / `raw/flash_master_115200.log` | 115200 双板烧录与 Verify |
| `raw/flash_slave_9600.log` / `raw/flash_master_9600.log` | 9600 双板烧录与 Verify |
| `raw/swd_master_115200.log` / `raw/swd_slave_115200.log` | 115200 21 步、压测、字节序、统计、USART2/GPIO/TIM3 |
| `raw/swd_master_9600.log` / `raw/swd_slave_9600.log` | 9600 同上 |
| `raw/swd_loopback.log` | 单板回环 21/21 |
| `raw/backup_132.log` / `raw/restore_132.log` / `raw/restore_133.log` | 备份与恢复 |
| `summary_115200.csv` / `summary_9600.csv` / `resources.csv` / `register_map.csv` | 结果、资源、寄存器分区汇总 |

---

## 9. 已知限制与下一步（仅代码侧）

1. 32 位快照当前只覆盖 `HR6/HR7` 一个计数器；输入寄存器或第二组动态量若也要防撕裂，需要复用同一“单请求单快照”模式并补 Host 对抗用例。
2. `HR15` 目前只支持故障置位/清除两个命令；通用诊断、回环自检、波特率切换等命令尚未定义。
3. Host 测试是单线程 + 对抗钩子模型，没有做抢占式多线程撕裂压力；MCU 侧由 `PRIMASK` 临界区保证。
4. 主站 21 步脚本仍会在每步刷新 OLED，单板回环约 20 s；可把显示刷新移到总线空闲态以缩短脚本时间。
5. 9600/115200 以外的波特率未构建复跑；`MbPort_SetBaud()` 低波特率分支仍只有 9600 这一档实测。
