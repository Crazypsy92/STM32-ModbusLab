# Stage 3：Modbus RTU 帧 / 核心功能码 / 主从引擎验证记录

- 记录时间：2026-12-13 11:47–12:10；物理链路复检 12:19–12:27；USART2 PA2/PA3 重绑与双板实测 12:38–12:45（Asia/Shanghai）
- 目标：完成 MCU 无关 RTU 协议核、FC01~FC10、异常码、广播语义、非阻塞主站，并做 Host、固件构建、单板回环与双板物理总线验证。
- 结论先行：
  - **HOST PASS**：GCC + `-Werror` + ASan/UBSan，全部向量通过（含 `g_mb_stats` 新旧偏移断言）。
  - **BUILD PASS**：Debug / Release 均 0 error；仅 `oled_data.c` 2 条历史 warning；Flash/RAM 均 < 80%。
  - **TARGET LOOPBACK PASS**：单板 `BSP_MODBUS_LOOPBACK=ON`，21/21 步通过，含异常 04。该测试绕过 UART 与物理总线，**不能单独记为 `BUS PASS`**。
  - **BUS PASS（第三轮，PA2/PA3）**：两块 STM32F103C8T6 + 自动流向 RS485 模块，USART2 `PA2=TX`/`PA3=RX`，115200 8E1。主站 21 步中 20 通过、0 失败、1 跳过（异常 04 无远端注入钩子）；从站 `frames_rx=20`、`requests=18`、`responses=17`，丢包/CRC 错/超时/串口错误计数与预期逐项吻合；两轮独立运行结果逐字节一致。
  - **历史结论**：第一/二轮基于 USART1 `PA9/PA10` + `PA8` 手动 DE 的尝试为 `BUS BLOCKED`（从站 `PA10` 悬空），已被第三轮取代，保留为历史证据。

---

## 1. 结果分栏

| 项目 | 状态 | 证据 |
|---|---|---|
| Host 协议测试（8 FC / 异常 01–04 / 广播 / CRC / 4–256 B 边界 / 主站） | **HOST PASS** | `raw/host_test.log`、`raw/host_test_round2.log`、`raw/host_test_pa2a3.log` |
| Debug 全量干净构建（USART2 PA2/PA3） | **BUILD PASS**，0 error，2 条历史 warning | `raw/build_pa2a3_debug.log` |
| Release 全量干净构建（USART2 PA2/PA3） | **BUILD PASS**，0 error，2 条历史 warning | `raw/build_pa2a3_release.log` |
| `arm-none-eabi-nm` 复核 `g_mb_stats` | **PASS**，Debug `0x20000728` / Release `0x20000720`，均为 `0x58` B | `raw/symbols_nm_pa2a3.txt`、`raw/symbols_nm_roles_pa2a3.txt` |
| 单板软件回环（主站引擎 + 本地从站，PA2/PA3 构建） | **TARGET LOOPBACK PASS**，21/21，fail=0 | `raw/swd_pa2a3_loop_133.log` |
| **双板 USART2 PA2/PA3 物理总线（第三轮）** | **BUS PASS**：20 pass / 0 fail / 1 skip（异常 04），两轮一致 | `raw/swd_pa2a3_master_final.log`、`raw/swd_pa2a3_slave_final.log`、`raw/swd_pa2a3_*_round2.log`、`raw/bus_pa2a3_summary.csv` |
| 历史：双板 USART1 PA9/PA10 + PA8 手动 DE（第一/二轮） | **BUS BLOCKED / NOT TESTED**（已由第三轮取代） | `raw/flash_master_133_round2.log`、`raw/swd_bus_run_round2.log`、`raw/pa10_probe_round2.log`、`raw/bus_attempt_summary.csv` |
| 逻辑分析仪时序 / 多档波特率物理联调 / 异常 04 总线注入 | **NOT TESTED** | 见 §8 |

---

## 2. 代码变更与接口

**2026-12-13 12:38–12:45 USART2 PA2/PA3 重绑轮：**合入此前已验证的 RS485 收发/帧边界/错误恢复、RTU 协议核、FC01~FC10、异常 01–04、广播零回复、多写预校验与主从测试能力，并把唯一总线通道从 USART1 `PA9/PA10` + `PA8` 手动 DE 切到 USART2 `PA2/PA3` + 自动流向模块；协议核、主站引擎与 Host 测试向量本身未改语义。下表为 Stage 3 累计变更。

| 文件 | 变更 |
|---|---|
| `BSP/Inc/modbus.h` | 新协议核 API、`MbStats`、异常码、主站/传输抽象；统计前三字段顺序冻结；本轮追加 `port_tx_frames`、`t15_violations` 至尾部 |
| `BSP/Src/modbus.c` | CRC-16/MODBUS、ADU 4..256 校验、从站 FC01/02/03/04/05/06/0F/10、异常 01–04、广播零回复、多写预校验 |
| `BSP/Src/modbus_master.c` | 非阻塞主站状态机：发送→等待→校验/超时；区分正常、异常、超时、CRC、站号/FC/长度错误 |
| `BSP/Inc/modbus_port.h`、`BSP/Src/modbus_port.c` | 端口重绑 USART2 `PA2=TX`/`PA3=RX`（`APB1_HZ=36 MHz`），`PA3` 输入上拉；删除 `PA8` DE//RE 与 `BSP_MODBUS_RS485`；`MbPort_SendAsync()` 异步发送 + TC 后重开接收；运行期 `MbPort_SetBaud()`；按波特率计算 t1.5/t3.5；UART 错误与 t1.5 违例统计 |
| `Core/Src/stm32f1xx_it.c` | `USART1_IRQHandler` → `USART2_IRQHandler`；TIM3 不变 |
| `BSP/Src/modbus_device.c` | 接入新 API；OLED 显示站号/波特率/请求/回复/错误/CRC/UART |
| `BSP/Src/modbus_test.c`、`BSP/Inc/modbus_test.h` | 脚本主站测试；UART 双板模式 / 单板回环模式；SWD 可读测试计数 |
| `Core/Src/main.c`、`CMakeLists.txt` | 主站测试 profile 与构建选项（`BSP_MODBUS_MASTER_TEST`、`BSP_MODBUS_LOOPBACK`、`BSP_MODBUS_BAUD`、`BSP_MODBUS_UNIT_ID`）；移除 `BSP_MODBUS_RS485` |
| `tests/host/test_modbus.c`、`tests/host/README.md` | 扩展 Host 测试：边界、异常、广播、主站、统计新旧偏移静态断言（`port_tx_frames@80`、`t15_violations@84`、`sizeof==88`） |

关键接口：

```c
size_t   Mb_Process(MbDevice *dev, const uint8_t *rx, size_t len,
                    uint8_t tx[MB_RTU_MAX_ADU]);
int      MbMaster_Poll(MbMaster *m, const MbTransport *tr, void *ctx);
int      MbMaster_Read/WriteCoil/WriteRegister/WriteCoils/WriteRegisters(...);
size_t   Mb_AduFinish(uint8_t *adu, size_t unit_pdu_len);
MbAduStatus Mb_AduParse(const uint8_t *adu, size_t len, MbAdu *out);
```

`g_mb_stats` 字段顺序：`requests, responses, errors` 保持前 3 个 32 位槽位，其后追加 `frames_rx...master_tx_errors`。Host 侧用 `_Static_assert(offsetof(...))` 固定；ARM 侧地址见 §4。

---

## 3. 构建与资源

第三轮 PA2/PA3 重绑后的实测占用（`arm-none-eabi-size`，全量构建）：

| 配置 | Flash | RAM | 说明 |
|---|---|---|---|
| Debug（默认从站） | 27 932 B / 64 KiB = **42.62%** | 4 832 B / 20 KiB = **23.59%** | `-O0 -g3` |
| Release（默认从站） | 17 092 B / 64 KiB = **26.08%** | 4 824 B / 20 KiB = **23.55%** | `-Os -g0` |
| Debug 主站脚本（PA2/PA3） | 29 024 B / 64 KiB = 44.29% | 4 848 B / 20 KiB = 23.67% | `BSP_MODBUS_MASTER_TEST=ON` |
| Debug 单板回环 | 29 980 B / 64 KiB = 45.75% | 5 400 B / 20 KiB = 26.37% | `BSP_MODBUS_MASTER_TEST=ON` + `BSP_MODBUS_LOOPBACK=ON` |

- 全量构建 0 error；2 条 warning 均为 `BSP/Src/oled_data.c` 既有 `-Wmissing-braces`，本轮新增/修改文件无告警。
- Flash/RAM 均低于 80% 红线；相较第一/二轮 USART1 版本仅增加 76 B Flash、8 B RAM（新增 2 个统计字段与 PA3 上拉配置）。

---

## 4. `g_mb_stats` 地址与 SWD 观测

`arm-none-eabi-nm`（完整输出 `raw/symbols_nm_pa2a3.txt`、`raw/symbols_nm_roles_pa2a3.txt`）：

| 配置 | 符号 | 地址 | 大小 |
|---|---|---|---|
| Debug | `g_mb_stats` | `0x20000728` | `0x58` (88 B) |
| Release | `g_mb_stats` | `0x20000720` | `0x58` (88 B) |
| Debug | `Mb_Process` | `0x08004f58` | `0x680` |
| Debug（master_test） | `MbMaster_Poll` | `0x08005110` | `0x12C` |
| Debug 回环 | `g_mbtest_step/pass/fail/skip/last_result/fail_mask/done` | `0x20000aa0..0x20000ab8` | 7×4 B |

新增尾部字段偏移（Host `_Static_assert` 冻结）：`master_tx_errors@76`、`port_tx_frames@80`、`t15_violations@84`，`sizeof(MbStats)==88`。原 `requests/responses/errors` 仍位于 0/4/8，旧按偏移采样的工具不受影响。

---

## 5. 单板软件回环（第一轮 USART1 构建；PA2/PA3 构建见 §7.3）

- 固件：`build/loopback_debug/STM32-ModbusLab.elf`，板卡 USB 位置 `1-3.3`。
- 方式：主站 `MbMaster` 经 `MbTransport` 直接调用本地从站 `Mb_Process()`；不经过 USART/TIM3/RS485，不能证明物理层。
- 覆盖 21 步：FC03/FC06/FC01/FC05/FC02/FC04/FC0F/FC10、异常 01/02/03/04、坏 CRC 静默、异站号静默、广播写零回复并回读、连续事务。
- SWD 结果（`raw/swd_loopback.log`）：

```text
step=21  pass=21  fail=0  skip=0  last_result=6  fail_mask=0  done=1
g_mb_stats: requests=19 responses=18 errors=6 frames_rx=21
           crc_errors=1 ignored=1 broadcast_writes=1 exception_replies=5
           master_requests=21 master_ok=13 master_broadcasts=1
           master_exceptions=5 master_timeouts=2
```

`last_result=6` 是最后一步异常 04 的预期结果；`master_timeouts=2` 对应异站号与坏 CRC 的预期静默；无失败位。

---

## 6. 历史尝试：USART1 PA9/PA10 + PA8 手动 DE（BUS BLOCKED，已被 §7 取代）

> 本节保留第一/二轮证据，不再是当前总线的状态。第三轮已改用 USART2 PA2/PA3 + 自动流向模块并取得 `BUS PASS`，见 §7。

### 6.1 环境

- 两个 ST-Link/V2：USB 位置 `1-3.2`、`1-3.3`，均可连接 STM32F103C8T6。
- `lsusb` 无 CH340/CP210x/FTDI 等 USB 串口；无 `/dev/ttyUSB*`、`/dev/ttyACM*`；无 `pyserial`/`pymodbus`。
- 因此无法从主机侧注入/抓取串口流量；改为主/从板对板实测。

### 6.2 实际执行

1. 备份 `1-3.2` 原 128 KiB Flash 到 `/tmp/board_132_flash.bin`（`raw/backup_board_132.log`）。
2. `1-3.2` 烧录从站 RS485 固件 `build/slave_rs485_debug`；`1-3.3` 烧录主站脚本固件 `build/master_debug`（`BSP_MODBUS_RS485=ON`，主站 1 s 启动等待）。
3. 主站依次执行 21 步测试；SWD 读取主站测试计数与双方 `g_mb_stats`。
4. 恢复：`1-3.3` 恢复默认 Debug 从站固件；`1-3.2` 用备份文件恢复并 Verify OK。第二轮复检后同样恢复（`raw/restore_board_*_round2.log`）。

### 6.3 结果与判据

| 观测 | 主站 `1-3.3` | 从站 `1-3.2` |
|---|---|---|
| 测试计数 | `step=21 pass=3 fail=17 skip=1 last=1 fail_mask=0x0002ffff` | — |
| 主站请求 | `master_requests=20` | — |
| 主站成功/超时 | `master_ok=0`，`master_timeouts=19`，`master_broadcasts=1` | — |
| 从站帧计数 | — | `frames_rx=0`、`requests=0`、`responses=0`、`errors=0` |
| USART1 | `SR=0x00C0`、`BRR=0x0271`(115200)、`CR1=0x352C`、`CR3=0x0001` | 同左 |
| TIM3 | `PSC=0x47`、`ARR=0x0735`（1846 µs） | 同左 |
| GPIOA CRH | `0x888444B3`（PA9 AF、PA10 浮空、PA8 输出） | 同左 |

主站确实配置并尝试发送，但从站一个完整帧都未收到；`fail_mask` 的 bit0–15、17 覆盖正常读写步骤，bit16（广播写）通过、bit18/19（异站号/坏 CRC 预期静默）通过。第一轮结论：**物理链路未建立，不能记为 BUS PASS**；当时没有足够证据区分“未接线 / A-B 极性 / 模块供电 / 终端偏置”中的具体原因。第二轮在 §6.4 补做了引脚级电气探测。

原始日志：`raw/swd_bus_attempt.log`、`raw/bus_attempt_summary.csv`、`raw/flash_master_133.log`、`raw/flash_slave_132.log`。

### 6.4 第二轮复检与 `PA10` 电气定位（12:19–12:25）

复检动作与第一轮一致：`1-3.2` 烧 `build/slave_rs485_debug`，`1-3.3` 烧 `build/master_debug`（均 Program/Verify OK），复位运行约 6 s 后 SWD halt 读取。结果逐位复现第一轮：

- 主站：`step=21 pass=3 fail=17 skip=1 last=1 fail_mask=0x0002ffff done=1`；`master_requests=20 master_ok=0 master_timeouts=19 master_broadcasts=1 master_crc_errors=0 master_bad_frames=0 master_tx_errors=0`。
- 从站：`g_mb_stats` 20 个字全 0（`requests/responses/errors/frames_rx/uart_errors/rx_overflows` 均 0）。
- 双方寄存器一致：`BRR=0x0271`(115200)、`CR1=0x352C`(UE|M|PCE|PEIE|RXNEIE|TE|RE)、`CR3=0x0001`、`GPIOA_CRH=0x888444B3`（PA8 推挽输出、PA9 AF 推挽、PA10 浮空输入）、`GPIOA_ODR=0xA000`（PA8=0，空闲接收）、`TIM3_PSC=0x47`、`TIM3_ARR=0x735`。
- 证据：`raw/swd_bus_run_round2.log`、`raw/flash_master_133_round2.log`、`raw/flash_slave_132_round2.log`、`raw/bus_attempt_summary.csv` 第 3 行。

为区分“没接线 / 极性 / 供电”，在 halt 状态下对 `PA10`（USART1_RX；从站侧为 RS485 模块 RO）做内部上/下拉探测：把 `GPIOA_CRH` 的 PA10 半字节由 `0x4`（浮空输入）改为 `0x8`（输入+上下拉），`ODR[10]=0` 为下拉、`ODR[10]=1` 为上拉，读 `GPIOA_IDR[10]`，随后恢复 `CRH=0x888444B3`、`ODR=0xA000`。

| 板 | 角色 | PA10 空闲 | 内部下拉 | 内部上拉 | 判读 |
|---|---|---|---|---|---|
| `1-3.2` | 从站 | 1 | **0** | 1 | **悬空，无外部驱动** |
| `1-3.3` | 主站 | 1 | **1** | 1 | **外部上拉或驱动为高**（方法正对照，无法区分二者） |

两次独立探测结果一致（`raw/pa10_probe_round2.log`）。

随后做“绕过固件”的原始字节注入：halt 主站，强制 `PA8=1`（DE），直接写 `USART1_DR=0x55`（8E1 帧），100 ms 后释放 DE；主站发送后 `SR=0x00C0`（TXE|TC，字节已由 USART 移出）。从站 halt 读 `USART1_SR=0x00C0`、`DR=0x0000`，无 RXNE/FE/NE/ORE，即**零字节到达**（`raw/raw_inject_round2.log`）。

另在主站强制 `PA8=1`（DE 高）后重做 `PA10` 上下拉探测：`PA10` 仍为高（`raw/pa10_de_tristate_round2.log`）。该结果**不能区分**“模块 RO 三态但 RO 线上有外部上拉”与“/RE 未随 DE 释放”，因此不能据此判定主站 `PA8→DE/RE` 接线正确；需万用表/示波器确认。

判读：

- 从站 `PA10` 无外部驱动，直接解释 `frames_rx=0` 且 `uart_errors=0`：不是 CRC/波特率/站号问题，而是 RX 引脚从未收到电平变化。
- 主站 `PA10` 被外部上拉/驱动保持高，说明探测方法有效；但无法区分 RO 主动驱动与 RO 三态时的上拉，故该结果不能证明主站 DE/DI/A-B 接线正确。
- 仍需人工确认（SWD 无法观测）：从站 RS485 模块 VCC/GND、RO→PA10、DE 与 /RE 是否并接并连到 PA8、DI→PA9、A+/B- 同名端与共地、终端/偏置。
- 本轮无源码改动；以上均为现场寄存器与引脚电平，**不构成 `BUS PASS`**。

---

## 7. 第三轮：USART2 PA2/PA3 双板物理总线（BUS PASS）

### 7.1 冻结接线与参数

| 项目 | 配置 |
|---|---|
| MCU 侧 | USART2：`PA2=TX`、`PA3=RX`；`PA3` 内部上拉；不使用 USART1 `PA9/PA10`，不使用 `PA8` |
| 电平/帧 | 115200、8 数据位、偶校验、1 停止位（8E1），无流控 |
| 收发器 | 宽压自动流向 TTL↔RS485 模块，无手动 DE//RE；`A+`↔`A+`、`B-`↔`B-`、共地 |
| 板卡 | `1-3.2` 从站（unit 1），`1-3.3` 主站脚本；两板各自独立供电 |
| 帧定时 | TIM3 1 MHz 时基，`PSC=0x47`、`ARR=0x735`（1846 µs 关帧） |

`USART2->BRR=0x0139`（313 = 36 MHz / 115200），`CR1=0x352C`、`CR3=0x0001`；`GPIOA_CRL=0x44448B44`（PA2 = `0xB` 复用推挽，PA3 = `0x8` 输入上下拉），`ODR=0xA008`（PA3 上拉有效）。以上与 `modbus_port.c` 的 `MbPort_Init()` 逐项吻合。

### 7.2 执行方式

1. 两个板卡全片备份至 `/tmp/board_1-3.2_pre_pa2a3.bin`、`/tmp/board_1-3.3_pre_pa2a3.bin`（各 131 072 B）。
2. `1-3.2` 烧 `build/pa2a3_slave/STM32-ModbusLab.elf`，`1-3.3` 烧 `build/pa2a3_master/STM32-ModbusLab.elf`，均 Program/Verify OK。
3. 先复位从站、再复位主站，运行 20 s 后 SWD halt，读取 `g_mbtest_*`、双方 `g_mb_stats` 与 USART2/GPIO/TIM3 寄存器。
4. 独立重复一轮（run_b），随后恢复两块板卡原固件并 Verify OK。

### 7.3 结果（run_a/run_b 完全一致）

| 观测 | 主站 `1-3.3` | 从站 `1-3.2` |
|---|---|---|
| 测试计数 | `step=21 pass=20 fail=0 skip=1 last=1 fail_mask=0 done=1` | — |
| 主站事务 | `master_requests=20`、`master_ok=13`、`master_broadcasts=1`、`master_exceptions=4`、`master_timeouts=2`、`master_crc_errors=0`、`master_bad_frames=0`、`master_tx_errors=0` | — |
| 从站帧 | — | `frames_rx=20`、`requests=18`、`responses=17`、`errors=5` |
| 错误细分 | — | `crc_errors=1`（注入坏 CRC）、`frame_errors=0`、`ignored_frames=1`（异站号）、`broadcast_writes=1`、`exception_replies=4` |
| 串口/溢出/发送失败 | `port_tx_frames=20`、`t15_violations=0` | `uart_errors=0`、`rx_overflows=0`、`slave_tx_drops=0`、`port_tx_frames=17` |

判据核对：

- 20 个事务中 13 个正常应答、4 个预期异常（01/02/03 与多写校验异常 03）、1 个广播写零回复、2 个预期超时（异站号、坏 CRC）；总账 `13+4+1+2=20` 闭合。
- 从站收到全部 20 帧：18 帧命中本机/广播，1 帧异站号静默，1 帧坏 CRC 静默；回 17 帧（广播写不回复），4 帧异常。
- **丢包、CRC 错（非注入）、帧错误、UART 错误、溢出均为 0**；`skip=1` 是异常 04 在 UART 模式没有远端故障注入钩子，属设计内跳过，不是失败。
- 异常 04 由同一协议核的单板回环覆盖：`step=21 pass=21 fail=0 skip=0 last_result=6`（`raw/swd_pa2a3_loop_133.log`）。

### 7.4 结论与边界

**BUS PASS**：双板、双自动流向 RS485 模块、USART2 `PA2/PA3` 的真实物理总线上，正常读写、异常 01/02/03、异站号静默、坏 CRC 静默、广播写零回复均按 RTU 语义闭环，两轮独立运行结果一致。

不覆盖：异常 04 的总线远端注入、逻辑分析仪级 t1.5/t3.5 与首字节延迟、多档波特率、长线/终端/偏置与工业 EMI。这些不改变本轮 `BUS PASS` 的适用范围，但仍是 §9 的待办。

---

## 8. 证据文件

| 文件 | 内容 |
|---|---|
| `raw/host_test.log` | Host 严格编译与运行结果 |
| `raw/build_debug_clean.log` / `raw/build_release_clean.log` | 全量构建与 warning 计数 |
| `raw/symbols_nm.txt` | `g_mb_stats`、`Mb_Process`、`size` |
| `raw/env_probe_stage3.log` | 工具链、USB、串口节点、ST-Link 位置 |
| `raw/flash_loopback.log` / `raw/swd_loopback.log` | 回环烧录与 SWD 计数 |
| `raw/loopback_summary.csv` | 回环结果 CSV |
| `raw/flash_master_133.log` / `raw/flash_slave_132.log` | 双板烧录 |
| `raw/swd_bus_attempt.log` / `raw/bus_attempt_summary.csv` | 第一轮双板总线尝试与 CSV |
| `raw/bus_attempt_summary.csv` | 双板总线尝试 CSV（两轮） |
| `raw/flash_master_133_round2.log` / `raw/flash_slave_132_round2.log` | 第二轮双板烧录与 Verify OK |
| `raw/swd_bus_run_round2.log` | 第二轮主/从测试计数与 USART1/TIM3/GPIO 快照 |
| `raw/pa10_probe_round2.log` | 两轮 `PA10` 内部上/下拉驱动探测 |
| `raw/pa10_de_tristate_round2.log` | 主站 DE 强制高时的 `PA10` 探测（结果不可区分，记为限制） |
| `raw/raw_inject_round2.log` | 主站强制 DE 注入 `0x55` 与从站 RX 结果 |
| `raw/bus_link_diag_round2.csv` | 引脚探测与注入结果汇总 CSV |
| `raw/host_test_round2.log` | 本轮 Host 复测输出 |
| `raw/restore_board_133.log` / `raw/restore_board_132.log` | 板卡恢复记录 |
| `raw/restore_board_133_round2.log` / `raw/restore_board_132_round2.log` | 第二轮复检后恢复（1-3.2 原固件、1-3.3 默认从站） |
| `raw/backup_board_132.log` | 原固件备份证明 |
| `raw/host_test_pa2a3.log` | 第三轮 Host 复测（含新统计偏移断言） |
| `raw/build_pa2a3_debug.log` / `raw/build_pa2a3_release.log` | PA2/PA3 Debug/Release 全量构建 |
| `raw/build_pa2a3_slave.log` / `raw/build_pa2a3_master.log` / `raw/build_pa2a3_loop.log` | 从站/主站/回环三 profile 构建 |
| `raw/symbols_nm_pa2a3.txt` / `raw/symbols_nm_roles_pa2a3.txt` | `g_mb_stats` 与三 profile 符号地址 |
| `raw/env_probe_pa2a3.log` | 第三轮环境探测（USB/串口/工具链） |
| `/tmp/board_1-3.2_pre_pa2a3.bin`、`/tmp/board_1-3.3_pre_pa2a3.bin` | 烧录前全片备份（各 131 072 B，未入仓） |
| `raw/flash_pa2a3_slave_132.log` / `raw/flash_pa2a3_master_133.log` | 第三轮双板烧录与 Verify OK |
| `raw/swd_pa2a3_master_final.log` / `raw/swd_pa2a3_slave_final.log` | run_a 双方测试计数、`g_mb_stats`、USART2/GPIO/TIM3 快照 |
| `raw/swd_pa2a3_master_round2.log` / `raw/swd_pa2a3_slave_round2.log` | run_b 复现结果 |
| `raw/swd_pa2a3_loop_133.log` | PA2/PA3 构建的单板回环 21/21（含异常 04） |
| `raw/bus_pa2a3_summary.csv` / `raw/bus_pa2a3_slave_stats.csv` | 双板与回环结果 CSV |
| `raw/pa2a3_register_snapshot.csv` | 双方 USART2/GPIOA/TIM3 寄存器 CSV |
| `raw/summary_pa2a3.log` | 第三轮结论摘要 |
| `raw/restore_pa2a3_1-3.2.log` / `raw/restore_pa2a3_1-3.3.log` | 实测后原固件恢复并 Verify OK |

---

## 9. 已知限制与下一轮待办

1. **异常 04 未在物理总线注入**：UART 主站模式没有远端故障钩子，当前 `skip=1`；回环已覆盖。下一轮可在从站加 SWD/命令触发的 `Mb_SetFault()` 钩子后重跑，目标 `pass=21 fail=0`。
2. **时序未上示波器/逻辑分析仪**：t1.5/t3.5、自动流向模块的收发切换延时、首字节延迟仅由固件计数与寄存器佐证，未做眼图/边沿测量。
3. **仅验证 115200 8E1**：9600/19200/38400/57600 未构建复跑；运行期 `MbPort_SetBaud()` 与低波特率 t1.5/t3.5 分支尚未实测。
4. **未验证长线、终端/偏置与工业 EMI**：当前为短接线、桌面环境；120 Ω 终端、失效保护偏置、屏蔽/共模与多节点尚未覆盖。
5. **依赖自动流向模块的具体型号**：本轮结论只对该模块的切换行为成立；换用带 DE//RE 的手动模块需重新引入方向控制（本轮已按任务单删除 `PA8` 路径）。
6. **无主机侧串口抓包**：`lsusb` 无 USB-RS485/串口适配器，`tools/hw/fc03_probe.py` 无法在本环境执行；全部证据来自双板 SWD。若接入 USB-RS485，可用该脚本做主机侧独立交叉验证（需按 PA2/PA3 接线说明更新为 RS485 差分接线）。
7. **OLED 历史告警**：`BSP/Src/oled_data.c` 仍有 2 条 `-Wmissing-braces`，非本轮引入；如要求全仓 warning 清零需单独处理。
