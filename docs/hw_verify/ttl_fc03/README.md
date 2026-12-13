# TTL 真机 FC03 验证记录（STM32-ModbusLab）

- 记录时间：2026-12-13 11:20–11:26；第二轮复检 11:39–11:42（Asia/Shanghai）
- 目标：按工程验证顺序做 **TTL 真机 FC03（读保持寄存器）** 实测，并核实固件在真实板上的运行状态。
- 结论先行：**Host PASS、Build PASS、烧录+SWD 存活观测 PASS；FC03 总线实测 `BLOCKED`（本机无 USB-TTL 适配器），未产生任何总线流量，严禁记为 `BUS PASS`。**
- 第二轮复检（§7）：仍无 USB-TTL 节点，FC03 / FC05 / FC02 / 连续收发 / 异常帧全部维持 `BLOCKED` / `NOT TESTED`。

---

## 1. 判据（与工程基线一致）

| 项 | 值 |
|---|---|
| 固件 profile | `BSP_MODBUS_ENABLE=ON`（默认）、`BSP_MODBUS_RS485=OFF` |
| 物理层 | 3.3 V TTL，TXD→PA10(USART1_RX)、RXD→PA9(USART1_TX)、共地（禁 RS232 / 5 V TTL） |
| 串口参数 | 115200、8 数据位、偶校验、1 停止位、无流控 |
| 从站地址 | 1 |
| 帧边界 | t3.5 ≈ 1846 µs（TIM3 1 MHz，1750 µs 规范值 + 96 µs 字符保护）；发送前静默 ≥ t3.5 |
| CRC | CRC-16/MODBUS，低字节先发 |
| 通过条件 | 响应 CRC 正确、站号=1、功能码=0x03、字节数=2×N、返回值与预期一致 |

### 本轮固定向量（已用 host 侧算法独立算出，与固件同源）

| 帧 | Hex |
|---|---|
| FC03 请求 HR0 ×1 | `01 03 00 00 00 01 84 0A` |
| 预期响应（HR0=1） | `01 03 02 00 01 79 84` |
| FC03 请求 HR0 ×2 | `01 03 00 00 00 02 C4 0B` |
| 预期响应（HR0..1 = 1,10） | `01 03 04 00 01 00 0A 2B F4` |

> 预期值来自 `Mb_Init()` 默认：`holding[0]=1, [1]=10, [2]=500, [4]=100`，已由 SWD 现场读取交叉确认（见 §4）。

---

## 2. 结果分栏

| 项目 | 状态 | 证据 |
|---|---|---|
| Host 协议测试（GCC + ASan/UBSan + `-Werror`） | **HOST PASS** | `raw/host_test.log`（`Modbus core vectors PASS`，exit 0） |
| Debug 全量干净构建 | **BUILD PASS**，0 error，2 条历史 warning（`oled_data.c`） | `raw/build_debug_clean.log` |
| Release 全量干净构建 | **BUILD PASS**，0 error，同上 2 条 | `raw/build_release_clean.log` |
| 烧录 + 校验 | **PASS**（Program/Verify OK，device id `0x20036410`，Flash 128 KiB，目标电压 3.141 V） | `raw/flash_debug.log` |
| 固件存活（SysTick 1 ms、主循环、USART1/TIM3/GPIO 寄存器） | **PASS**（见 §3–§4） | `raw/swd_tick_delta.log`、`raw/swd_state.log` |
| **TTL 真机 FC03** | **BUS BLOCKED / NOT TESTED**：本机无 USB-TTL 适配器 | `raw/env_probe.log`、`raw/fc03_probe.log`、`raw/recheck.log` |
| FC03 探测脚本逻辑自检 | PASS（仅 CRC/帧逻辑，非总线） | `raw/fc03_probe.log`、`raw/recheck.log` |
| 第二轮复检（设备/构建/SWD 计数） | 设备仍缺失 → `BLOCKED`；其余非总线项 PASS（§7） | `raw/recheck.log`、`raw/build_recheck.log`、`raw/swd_recheck.log` |
| 连续收发 / FC05 / FC02 / 异常帧 / t3.5 边界 / RS485(`ON`) | **NOT TESTED**（无总线通联前提） | 仅 `raw/recheck.log` 中 host 侧向量 |

### BLOCKED 的具体依据（不是推测）

- `lsusb` 只有两个 `0483:3748 ST-LINK/V2`，无 CH340/CP210x/FTDI 等 USB-TTL；
- 系统无 `/dev/ttyUSB*`、无 `/dev/ttyACM*`、无 `/dev/serial/by-id/*`（只有主板 `/dev/ttyS*`，未接线且为 RS232 电平，禁止直连）；
- Python 环境无 `pyserial`/`pymodbus`，故本轮探测脚本写成纯 `termios` 实现，不依赖安装。

---

## 3. 板级存活证据（SWD 非总线观测）

`raw/swd_tick_delta.log`：先 halt 读 `g_sys_tick`，`resume` 运行 1000 ms 后再 halt 读一次。

| 采样点 | `g_sys_tick` @ `0x20000020` | 十进制 |
|---|---|---|
| A | `0x0001F51B` | 128 283 ms |
| B（运行 1000 ms 后） | `0x0001F904` | 129 284 ms |

Δ = **1001 ms / 1000 ms 运行窗口**，说明 SysTick 1 ms 与主循环 `MbApp_Poll()` 正常；不是"烧完就静止"。

---

## 4. 外设寄存器现场快照（`raw/swd_state.log`）

| 寄存器 | 值 | 解读 |
|---|---|---|
| `USART1_SR` @0x40013800 | `0x00C0` | TXE\|TC，发送器空闲 |
| `USART1_DR` | `0x0000` | 无残留数据 |
| `USART1_BRR` | `0x0271` (625) | 72 MHz / 115200 8E1 → USARTDIV 39.0625，与 `MbPort_Init()` 公式一致 |
| `USART1_CR1` | `0x352C` | UE\|M(8 位)\|PCE(偶校验)\|PEIE\|RXNEIE\|TE\|RE，与基线完全一致 |
| `USART1_CR3` | `0x0001` | EIE（错误中断使能） |
| `TIM3_CR1` @0x40000400 | `0x0000` | 无帧在收，OPM 已自停（关帧后 CNT 归零） |
| `TIM3_DIER` | `0x0001` | UIE |
| `TIM3_PSC` / `ARR` | `0x47`(71) / `0x735`(1845) | 1 MHz 计数、1846 µs 超时 = t3.5 关帧窗口 |
| `GPIOA_CRH` | `0x888444B4` | PA8 浮空输入（RS485 关）、PA9 复用推挽 50 MHz（TX）、PA10 浮空输入（RX） |
| `dev.holding[0..7]` | `1, 10, 500, 0, 100, 0, 0, 0` | 与 `Mb_Init()` 默认值一致；HR0=1 即 FC03 应读到的值 |
| `dev.input[0]` | `0x0101` | mode=1、bit8=软件采样告警已置位（采样数已超 500） |
| `dev.input[1]` | `0xAAA0` | 运行 ms 低 16 位，与当时 tick 自洽 |
| `dev.requests / responses / errors` | `0 / 0 / 0` | **证实至今没有任何总线请求与响应**，与 BLOCKED 结论一致 |

---

## 5. 接线到位后的复现步骤（下一轮直接执行）

1. 接线（断电操作，3.3 V 逻辑）：USB-TTL `TXD→PA10`、`RXD→PA9`、`GND↔GND`；开发板独立供电，TTL 的 VCC 不接。
2. 确认固件为 Modbus profile（本仓库默认）：`cmake --preset Debug && cmake --build --preset Debug`，烧录 `build/Debug/STM32-ModbusLab.elf`。
3. 确认适配器节点：`python3 tools/hw/fc03_probe.py --list-ports`。
4. 执行 FC03：

   ```sh
   python3 tools/hw/fc03_probe.py --port /dev/ttyUSB0 --expect 1
   ```

   成功输出应为：`请求: 01 03 00 00 00 01 84 0A` → `响应: 01 03 02 00 01 79 84` → `BUS PASS: ...`。
5. 扩展：`--addr 0 --count 2 --expect 1,10` 验证多寄存器与 t3.5 关帧（响应应为 `01 03 04 00 01 00 0A 2B F4`）。

**只有第 4/5 步真正出现 `BUS PASS` 后，本文件的状态栏才允许由 `BLOCKED` 改为 `BUS PASS`，并在下方追加带时间戳的实测记录。**

---

## 6. 证据文件

| 文件 | 内容 |
|---|---|
| `raw/env_probe.log` | `lsusb`、串口节点、Python 库、工具链版本 |
| `raw/flash_debug.log` | OpenOCD 烧录与 Verify OK |
| `raw/swd_state.log` | §4 的完整寄存器/内存快照原始输出 |
| `raw/swd_tick_delta.log` | §3 的 tick 双采样原始输出 |
| `raw/swd_regs.log` | 首次 reset-run 采样（tick 802→1302 ms，含 `dev` 初值） |
| `raw/host_test.log` | Host 协议测试命令与结果 |
| `raw/build_debug_clean.log` / `raw/build_release_clean.log` | 全量干净构建日志（告警仅 `oled_data.c` 两条历史项） |
| `raw/symbols_nm.txt` | `arm-none-eabi-nm` 关键符号地址与 `size` 占用 |
| `raw/fc03_probe.log` | 脚本 self-test、dry-run、无端口 BLOCKED 的实际输出 |
| `raw/recheck.log` | 第二轮设备复检（`lsusb`、节点、`--list-ports`、`--port` BLOCKED）与 host 侧下一轮向量 |
| `raw/swd_recheck.log` | 第二轮 SWD tick 双采样、USART1 快照、`dev.requests/responses/errors` 复读 |
| `raw/build_recheck.log` | 第二轮 Debug/Release 增量构建（`ninja: no work to do`） |

---

## 7. 第二轮复检（2026-12-13 11:39–11:42）：仍为 BLOCKED

### 7.1 串口设备复检（结论：无任何总线流量）

| 检查 | 实际结果 |
|---|---|
| `/dev/ttyUSB*` / `/dev/ttyACM*` / `/dev/serial/by-id/*` | 三者均不存在 |
| `lsusb` | 仍只有两个 `0483:3748 ST-LINK/V2`，无 CH340/CP210x/FTDI 等 USB-TTL |
| `fc03_probe.py --list-ports` | `（无 /dev/ttyUSB* /dev/ttyACM* /dev/serial/by-id/*）`，退出码 2 |
| `fc03_probe.py --port /dev/ttyUSB0` | `BLOCKED: 端口不存在 /dev/ttyUSB0`，退出码 2 |
| `fc03_probe.py --self-test` | `SELF TEST PASS`（仅 CRC/帧逻辑） |
| FC03 单/多寄存器、FC05、FC02、连续收发、异常帧 | **NOT TESTED**（无物理通路，一帧都未发出） |

板载 `/dev/ttyS*` 为 RS232 电平且未接线，禁止直连，不作为替代通道。

### 7.2 非总线项复检（全部 PASS 且可追溯）

| 项目 | 结果 | 证据 |
|---|---|---|
| Host 协议测试重跑（GCC + ASan/UBSan + `-Werror`） | **HOST PASS**（`Modbus core vectors PASS`，exit 0） | `raw/host_test.log`；本轮终端复跑 exit 0 |
| Debug / Release 增量构建 | **BUILD PASS**（`ninja: no work to do`，源码自 11:25 干净构建后未变） | `raw/build_recheck.log`、`raw/build_debug_clean.log`、`raw/build_release_clean.log` |
| 固件存活（SWD） | tick `0x000F85F7` → `0x000F89E0`，Δ=**1001 ms / 1000 ms 窗口** | `raw/swd_recheck.log` |
| USART1 现场状态 | `SR=0x00C0`(TXE\|TC)、`DR=0`、`BRR=0x0271`、`CR1=0x352C`，与首轮一致 | `raw/swd_recheck.log` |
| 总线事务计数 | `dev.requests / responses / errors = 0 / 0 / 0` | `raw/swd_recheck.log` |
| RX 缓冲 | `rx_len / ready_len = 0 / 0` | `raw/swd_recheck.log` |

采样时 tick≈1,017,335 ms（约 17 分钟运行），`dev` 计数仍全为 0，从固件侧独立佐证"至今没有任何 RTU 请求到达 USART1"，与 BLOCKED 结论一致。

### 7.3 下一轮待执行向量（host 侧 CRC 已核对，**未上总线**）

| 用例 | 请求 Hex | 预期响应 / 行为 |
|---|---|---|
| FC03 HR0 ×1 | `01 03 00 00 00 01 84 0A` | `01 03 02 00 01 79 84` |
| FC03 HR0 ×2 | `01 03 00 00 00 02 C4 0B` | `01 03 04 00 01 00 0A 2B F4` |
| FC05 Coil0 ON | `01 05 00 00 FF 00 8C 3A` | 原帧回显（`01 05 00 00 FF 00 8C 3A`） |
| FC01 Coil0 回读 | `01 01 00 00 00 01 FD CA` | `01 01 01 01 90 48`（LED 亮）/ `01 01 01 00 ...`（灭） |
| FC05 Coil0 OFF | `01 05 00 00 00 00 CD CA` | 原帧回显 |
| FC02 DI0..3 | `01 02 00 00 00 04 79 C9` | `01 02 01 0X <CRC>`，X 的 bit0/1=KEY1/2、bit2=EEPROM 在线、bit3=0 |
| 非法数据地址（异常 02） | `01 03 00 08 00 01 05 C8` | `01 83 02 C0 F1` |
| 非法数据值（异常 03） | `01 03 00 00 00 00 45 CA` | `01 83 03 01 31` |
| 非法写值（异常 03） | `01 05 00 00 12 34 C0 BD` | `01 85 03 02 91` |
| 异站号（无响应） | `02 03 00 00 00 01 84 39` | 静默（不回复） |
| 坏 CRC（无响应） | `01 03 00 00 00 01 84 0B`（末字节被翻转） | 静默（不回复） |
| 连续收发 | 重复 FC03 帧 N 次（建议 100 次，帧间 ≥ t3.5） | 逐帧 CRC/站号/功能码正确，错误计数不增长 |

> 这些向量仅表示"主机侧 CRC 自洽、帧已备好"；**没有任何一条经过物理总线**，不得据此写 `BUS PASS`。

### 7.4 工具缺口（下一轮前置动作）

`tools/hw/fc03_probe.py` 目前只实现 FC03 请求/响应。FC05/FC02/FC01 回读、异常帧（02/03）与连续收发需要在下一轮先给脚本补 `--fc`/原始帧发送与"预期静默"判定，或按上表 hex 手动发送；扩展并自检通过前，上述用例保持 `NOT TESTED`。
